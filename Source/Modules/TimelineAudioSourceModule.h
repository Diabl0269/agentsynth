#pragma once

#include "../Timeline/AudioClipEdgeDeclick.h"
#include "../Timeline/AudioClipStreamer.h"
#include "../Timeline/FadeCurve.h"
#include "../Timeline/TimelineSnapshot.h"
#include "../Timeline/TrackInputMonitor.h"
#include "../Transport/TransportService.h"
#include "ClipSwapFader.h"
#include "ModuleBase.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <juce_audio_basics/juce_audio_basics.h>

/**
 * @brief "Track Audio" — the graph-side end of a timeline AUDIO track.
 *
 * One node per audio track, bound to the track by the node's uuid, exactly like "Track In" is for
 * a MIDI track. Nothing schedules audio into it: every block it reads the transport's
 * BlockTimeInfo, TimelineSnapshot and synth::AudioClipStreamer off the playhead, finds the track
 * whose bindingUuid matches its own uuid, and renders whichever clips overlap the block's beat
 * range, so a locate/tempo/edit takes effect next block. The only per-clip state is the last envelope each clip
 * played and what is left of its ramp (a small fixed table, see "Summing and fades").
 *
 * INTERNAL-ONLY like "Track In"/"Rec Tap": not in the library, not offered by the replace menu,
 * non-authorable by the AI (`kNonAuthorableModuleTypes`) — a model that could author one could
 * point playback at a file of its choosing.
 *
 * THE RAM CONTRACT: never holds more than the rings (one `AudioClipStreamer::kRingFrames` ring,
 * ~1 MiB, regardless of file/clip length) — unlike `SamplerModule`'s whole-file-in-RAM model,
 * which is wrong for an arrangement. Nothing here calls a file API. A clip with no stream yet
 * (just added/seeked, or past `kMaxStreams`) renders SILENCE, never stale audio or a stall.
 *
 * SAMPLE RATE: source positions are playback frames at the ENGINE's sample rate; the streamer
 * resamples a file whose header rate differs (see its class comment), so an imported file plays at
 * its true pitch and length at any device rate.
 *
 * Loop wrap: a block crossing the loop end is TWO beat ranges (same decomposition as Track In,
 * same multi-wrap bound); each range renders independently and the results SUM.
 *
 * Swaps: an edit during playback that replaces what is sounding (mute, unmute, Reverse, a processed part) cross-fades
 * from the old audio to the new over the same time (synth::ClipSwapFader); the old clip is read on from its held
 * stream. A clip that starts or ends by itself does not fade.
 *
 * Hard cuts: a stop/locate/wrap renders exactly what the new position says, with no declick ramp. A clip EDGE that cuts
 * into its file does get a few-ms ramp (synth::clipEdgeRamps). A position the ring cannot serve is silence, never
 * a mix of two file positions.
 *
 * Summing and fades: overlapping clips SUM. Each clip is scaled by its own `gainLinear` and a
 * per-sample fade from `fadeInBeats`/`fadeOutBeats` measured from the clip's own edges, bent by
 * its curve (synth::fadeCurveGain, the same function the lane draws), unclamped against clip length
 * (a fade longer than the clip never reaches unity). When a clip's gain, fades or curves change
 * between blocks while it plays (a handle dragged live, Normalize, undo, redo), its level ramps from where
 * it was to the new value over kEnvelopeRampSeconds, whatever the block size, so the edit never clicks. A
 * start, a locate or an offline render takes the new value at once; an unchanged clip renders exactly as before.
 *
 * Live input: it also adds the track's own device input (synth::TrackInputMonitor) whenever the
 * track's Monitor mode says the track hears it, playing or stopped; a muted or solo-gated track
 * hears nothing. While the input is heard it REPLACES the track's clips (never summed with them); a tripped
 * guard or a vanished input falls back to the clips. Sustained clipping on that input mutes it until the track is armed
 * again.
 */
class TimelineAudioSourceModule : public ModuleBase {
public:
    /** Channels the node carries. Fixed for its lifetime (JUCE settles the bus layout in the
     *  ModuleBase constructor, and renegotiating it would drop every connection the node has). */
    static constexpr int kNumChannels = 2;

    /** Frames of per-clip mixing scratch. Bounds the stack/heap footprint of one block: a block
     *  longer than this is rendered in several passes rather than allocating. */
    static constexpr int kScratchFrames = 2048;
    // How far from 1 a tempo ratio must be before a clip that follows the tempo is stretched.
    static constexpr double kWarpRatioEpsilon = 1.0e-6;
    // How long a playing clip takes to reach a changed level.
    static constexpr double kEnvelopeRampSeconds = 0.010;

    TimelineAudioSourceModule()
        : ModuleBase("Track Audio", 0, kNumChannels) {
        scratch_.setSize(kNumChannels, kScratchFrames);
        scratch_.clear();
        enableVisualBuffer(true);
    }

    ~TimelineAudioSourceModule() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        juce::ignoreUnused(sampleRate, samplesPerBlock);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        renderTrackBlock(buffer, midiMessages);
        // Every exit path of the render leaves the block in `buffer` (silence included), so the tap never goes stale.
        if (auto* tap = outputTap_.load(std::memory_order_acquire); tap != nullptr && tap->getNumChannels() >= 2) {
            const int frames = juce::jmin(buffer.getNumSamples(), tap->getNumSamples());
            for (int channel = 0; channel < 2; ++channel)
                tap->copyFrom(channel, 0, buffer, juce::jmin(channel, buffer.getNumChannels() - 1), 0, frames);
        }
    }

    /** Message thread arms, audio thread writes: the track's own clip mix of every block (comp crossfades, clip gains
     *  and fades, before anything downstream) is copied into `buffer`, a stereo buffer that outlives every block
     *  rendered while armed. "Make a sound" renders a track with no mixer channel from this. nullptr disarms. */
    void setOutputTapBuffer(juce::AudioBuffer<float>* buffer) noexcept {
        outputTap_.store(buffer, std::memory_order_release);
    }
    juce::AudioBuffer<float>* getOutputTapBuffer() const noexcept { return outputTap_.load(std::memory_order_acquire); }

    void renderTrackBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
        midiMessages.clear(); // a pure audio source: whatever the graph handed us is not ours to pass on

        const int numSamples = buffer.getNumSamples();

        // Bypass: a pure source with NO dry audio path, so both branches clear (the documented
        // exception in docs/architecture/module-base.md#bypassmute-contract). The buffer the graph
        // hands a source node is scratch whose contents are undefined, so clearing is not optional
        // on any path out of here.
        buffer.clear();
        if (isBypassed()) {
            silent(numSamples);
            return;
        }

        auto* transport = dynamic_cast<synth::TransportService*>(getPlayHead());
        if (transport == nullptr || numSamples <= 0) {
            silent(numSamples);
            return;
        }

        const synth::BlockTimeInfo& info = transport->getCurrentBlockInfo();
        // Both borrowed for THIS BLOCK ONLY — never cached in a member (the exchange frees a
        // superseded snapshot two callbacks after retirement).
        const synth::TimelineSnapshot* snapshot = transport->getCurrentTimelineSnapshot();
        synth::AudioClipStreamer* streamer = transport->getAudioClipStreamer();

        // The track is looked up even while stopped: a stopped transport plays no clips, but an armed track still
        // plays its own input live (TrackInputMonitor).
        const synth::TimelineSnapshot::TrackInfo* track = snapshot != nullptr ? findMyTrack(*snapshot) : nullptr;
        if (track == nullptr || track->muted || (snapshot->anySoloed && !track->soloed)) {
            silent(numSamples);
            return;
        }

        // Monitor: a track whose input is heard plays the input INSTEAD of its clips, so the old take never sounds
        // under the new one. The clips are still read (into nowhere) so the streamer keeps prefetching at the
        // playhead and they come back at once when the monitor lets go.
        const bool inputHeard = monitor_.wouldHear(*transport, *track, info.playing);
        const bool playsClips = info.playing && streamer != nullptr;
        ++blockCount_;
        // A locate (or anything else that does not carry on from the last block) is a fresh start: no ramp across it.
        if (!playsClips || info.blockStartSample != expectedStart_)
            forgetEnvelopes();
        expectedStart_ = playsClips ? predictNextBlockStart(info) : -1;
        if (playsClips)
            renderBlock(*snapshot, *track, info, *streamer, buffer, /*audible=*/!inputHeard);
        // The guard tripping on this block (or the input vanishing) adds nothing: the clips play, not silence.
        if (!monitor_.process(*transport, *track, info.playing, buffer) && inputHeard && playsClips)
            renderBlock(*snapshot, *track, info, *streamer, buffer, /*audible=*/true);

        float peak = 0.0f;
        for (int channel = 0; channel < juce::jmin(kNumChannels, buffer.getNumChannels()); ++channel)
            peak = juce::jmax(peak, buffer.getMagnitude(channel, 0, numSamples));
        pushActivity(numSamples, peak);
    }

    /** The uuid the snapshot's track must carry to be this node's: the node's own, unless a frozen track's player
     *  inside a channel strip answers with the strip's (docs/timeline/freeze.md). */
    virtual const char* bindingId() const noexcept { return getNodeUuid(); }

    /** Any thread. Whether sustained clipping muted this track's live input (re-arming the track clears it). */
    bool isMonitorGuardLatched() const noexcept { return monitor_.isGuardLatched(); }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModuleType getModuleType() const override { return ModuleType::TimelineAudioSource; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }

    juce::String getOutputPortLabel(int channelIndex) const override { return channelIndex == 0 ? "Left" : "Right"; }

    LogicalPort mapOutputChannel(int rawChannel) const override {
        LogicalPort port;
        port.visibleJackIndex = juce::jlimit(0, kNumChannels - 1, rawChannel);
        port.role = PortRole::Audio;
        port.isPolyGroupHead = true;
        port.polyVoiceSpan = 1;
        return port;
    }

private:
    // The snapshot track bound to THIS node: an AUDIO track whose bindingUuid equals our node uuid.
    // An empty node uuid matches nothing — an unsaved node has no identity yet, and "" would
    // otherwise match every unbound track in the document.
    const synth::TimelineSnapshot::TrackInfo* findMyTrack(const synth::TimelineSnapshot& snapshot) const noexcept {
        const char* myUuid = bindingId();
        if (myUuid[0] == '\0')
            return nullptr;

        for (const auto& track : snapshot.tracks)
            if (track.kind == static_cast<int>(synth::TrackKind::Audio) && std::strcmp(track.bindingUuid, myUuid) == 0)
                return &track;

        return nullptr;
    }

    // One block = one beat range, or two when it wraps the loop. Mirrors
    // TimelineMidiSourceModule::emitBlock exactly — same fields, same clamping, same multi-wrap
    // bound — because the two modules must agree on which beats belong to this block or a MIDI
    // track and an audio track would drift apart across a loop.
    void renderBlock(const synth::TimelineSnapshot& snapshot, const synth::TimelineSnapshot::TrackInfo& track,
                     const synth::BlockTimeInfo& info, synth::AudioClipStreamer& streamer,
                     juce::AudioBuffer<float>& buffer, bool audible) {
        const double beatsPerSample = info.beatsPerSample();
        if (!(beatsPerSample > 0.0) || !(info.sampleRate > 0.0))
            return;

        const bool wraps = info.loopWrapSample >= 0;
        const int lastSample = juce::jmax(0, info.numSamples - 1);

        // PRIMARY range, capped at the loop end when this block wraps: info.endPpq is the UNWRAPPED
        // virtual end and overshoots loopEndPpq, so using it here would render beats the transport
        // never plays.
        const double primaryEnd = wraps ? info.loopEndPpq : info.endPpq;
        if (audible)
            followSwaps(snapshot, track, info, primaryEnd, beatsPerSample);
        else
            swaps_.reset();
        renderRange(snapshot, track, info, streamer, buffer, info.startPpq, primaryEnd,
                    /*baseOffset=*/0, beatsPerSample, audible);
        if (audible)
            renderOutgoing(info, streamer, buffer, primaryEnd, beatsPerSample);

        if (!wraps)
            return;
        swaps_.reset(); // the wrapped range is a new position: it takes the clips as they are

        const int wrapOffset = juce::jlimit(0, lastSample, info.loopWrapSample);
        // WRAPPED range: from the loop start to where the transport ACTUALLY lands after this block,
        // so the two ranges tile the timeline exactly with no beat rendered twice and none skipped.
        const double wrappedEnd =
            info.nextStartPpq >= 0.0 ? info.nextStartPpq : beatFromSample(predictNextBlockStart(info), info);
        renderRange(snapshot, track, info, streamer, buffer, info.loopStartPpq, wrappedEnd, wrapOffset,
                    info.beatsPerSampleAfterWrap(), audible);
    }

    // Finds what an edit swapped since the last block. A position that went back (a loop wrapping on a block edge) and
    // an offline render take the clips as they are.
    void followSwaps(const synth::TimelineSnapshot& snapshot, const synth::TimelineSnapshot::TrackInfo& track,
                     const synth::BlockTimeInfo& info, double primaryEnd, double beatsPerSample) noexcept {
        if (isNonRealtime() || info.startPpq < lastStartPpq_)
            swaps_.reset();
        lastStartPpq_ = info.startPpq;
        swaps_.update(snapshot, track, info.startPpq, primaryEnd, beatsPerSample, info.sampleRate);
    }

    // The clips an edit took away, still fading out. Runs after the current clips, which say whether the new audio is
    // there yet.
    void renderOutgoing(const synth::BlockTimeInfo& info, synth::AudioClipStreamer& streamer,
                        juce::AudioBuffer<float>& buffer, double primaryEnd, double beatsPerSample) {
        swaps_.releaseOutgoing();
        for (auto& voice : swaps_.voices()) {
            if (voice.state != synth::ClipSwapFader::State::fadingOut)
                continue;
            if (!(voice.clip.startBeat + voice.clip.lengthBeats > info.startPpq)) {
                voice.state = synth::ClipSwapFader::State::free;
                continue;
            }
            renderClip(voice.clip, info, streamer, buffer, info.startPpq, primaryEnd, /*baseOffset=*/0, beatsPerSample,
                       /*audible=*/true, &voice);
        }
        swaps_.advance(info.numSamples);
    }

    void renderRange(const synth::TimelineSnapshot& snapshot, const synth::TimelineSnapshot::TrackInfo& track,
                     const synth::BlockTimeInfo& info, synth::AudioClipStreamer& streamer,
                     juce::AudioBuffer<float>& buffer, double rangeStart, double rangeEnd, int baseOffset,
                     double beatsPerSample, bool audible) {
        if (!(rangeEnd > rangeStart))
            return;

        const int first = track.firstAudioClip;
        const int last = track.firstAudioClip + track.numAudioClips;

        for (int i = first; i < last && i < (int)snapshot.audioClips.size(); ++i) {
            const auto& clip = snapshot.audioClips[(std::size_t)i];
            if (clip.assetRef[0] == '\0' || !(clip.lengthBeats > 0.0))
                continue;
            if (clip.startBeat >= rangeEnd)
                break; // the run is sorted by startBeat: everything after this one is later still

            renderClip(clip, info, streamer, buffer, rangeStart, rangeEnd, baseOffset, beatsPerSample, audible,
                       audible ? swaps_.voiceFor(clip) : nullptr);
        }
    }

    void renderClip(const synth::TimelineSnapshot::AudioClipInfo& clip, const synth::BlockTimeInfo& info,
                    synth::AudioClipStreamer& streamer, juce::AudioBuffer<float>& buffer, double rangeStart,
                    double rangeEnd, int baseOffset, double beatsPerSample, bool audible,
                    synth::ClipSwapFader::Voice* voice) {
        const double clipEnd = clip.startBeat + clip.lengthBeats;
        const double overlapStart = juce::jmax(rangeStart, clip.startBeat);
        const double overlapEnd = juce::jmin(rangeEnd, clipEnd);
        if (!(overlapEnd > overlapStart))
            return;

        const int blockSamples = buffer.getNumSamples();
        const int startOffset = beatToOffset(overlapStart, rangeStart, beatsPerSample, baseOffset, blockSamples);
        const int endOffset = beatToOffset(overlapEnd, rangeStart, beatsPerSample, baseOffset, blockSamples);
        const int frames = endOffset - startOffset;
        if (frames <= 0)
            return;

        // Beat -> PLAYBACK FRAME (engine rate), through the shared mapping the streamer's offline priming also uses:
        // the two must agree on which frame a beat reads, or a primed ring is primed at the wrong
        // place. See synth::sourceFrameForClipBeat.
        const double bpm = info.bpmFrom(baseOffset > 0);
        const double sourcePosition = synth::sourcePositionForClipBeat(
            clip.startBeat, clip.sourceStartSeconds, clip.sourceBpm, overlapStart, bpm, info.sampleRate, info.tempoMap);
        const std::int64_t sourceFrame = (std::int64_t)std::llround(sourcePosition);
        // A clip that follows the song's tempo reads `warpRatio` source frames per output frame, stretched at the same
        // pitch; at exactly its own tempo it plays the file as it is.
        const double warpRatio = clip.sourceBpm > 0.0 && bpm > 0.0 ? bpm / clip.sourceBpm : 1.0;
        // A pitch-shifted clip goes through the same stretch, at ratio 1 when it also keeps its own tempo; pitch 0 and
        // a ratio of 1 keep the plain read, bit for bit.
        const double pitch = clip.pitchSemitones;
        const bool warped = std::abs(warpRatio - 1.0) > kWarpRatioEpsilon || pitch != 0.0;

        // A clip on its way out is read through the handle it was playing from; the snapshot no longer streams it.
        const bool outgoing = voice != nullptr && voice->state == synth::ClipSwapFader::State::fadingOut;
        const std::uint64_t assetKey =
            voice != nullptr ? voice->assetKey : synth::AudioClipStreamer::assetKeyOf(clip.assetRef);
        const auto* handle = outgoing ? nullptr : streamer.acquire(clip.clipId, assetKey);
        const auto* held = voice != nullptr && voice->handle != handle ? voice->handle : nullptr;
        const auto* known = handle != nullptr ? handle : held;
        const auto ramps =
            synth::clipEdgeRamps(clip, bpm, info.sampleRate, info.tempoMap,
                                 known != nullptr && known->assetKey.load(std::memory_order_acquire) == assetKey
                                     ? (double)known->playbackLengthFrames.load(std::memory_order_acquire)
                                     : 0.0);

        if (buffer.getNumChannels() <= 0)
            return;
        float* destLeft = buffer.getWritePointer(0);
        // A one-channel buffer (a host or test that prepared the graph mono) gets the left channel
        // only rather than a fold-down: the node declares two outputs, and inventing a mix here
        // would make what "channel 0" carries depend on the render format.
        float* destRight = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;

        const Envelope now = envelopeOf(clip);
        EnvelopeSlot* ramp = nullptr;

        // Rendered in scratch-sized chunks so a block longer than kScratchFrames costs another pass
        // rather than an allocation on the audio thread.
        for (int done = 0; done < frames; done += kScratchFrames) {
            const int chunk = juce::jmin(kScratchFrames, frames - done);
            float* left = scratch_.getWritePointer(0);
            float* right = scratch_.getWritePointer(1);

            const ChunkSource source{sourcePosition + (double)done * warpRatio, sourceFrame + done, warpRatio, pitch,
                                     warped};
            int got = 0;
            if (handle != nullptr && warped) {
                got = streamer.readWarpedFrames(handle, source.position, warpRatio, left, right, chunk, pitch);
            } else if (handle != nullptr) {
                got = streamer.readFrames(handle, source.frame, left, right, chunk);
                streamer.fadeOutOfWarp(handle, source.frame, left, right, chunk);
            } else {
                // No stream: the clip is beyond the pool cap, unresolvable, or not open yet.
                std::memset(left, 0, sizeof(float) * (std::size_t)chunk);
                std::memset(right, 0, sizeof(float) * (std::size_t)chunk);
            }
            if (voice != nullptr)
                followVoice(*voice, clip.clipId, streamer, handle, held, source, got, left, right, chunk);

            if (!audible)
                continue; // read only to steer the prefetch (a monitored input replaces the clip)
            if (done == 0 && !outgoing)
                ramp = followEnvelope(clip, now, overlapStart, info.sampleRate);

            // Gain x fade, per sample, then SUM into the block. The beat is stepped rather than
            // recomputed from the offset so the envelope is exactly a function of the beat. A clip
            // whose envelope changed carries the difference on top, fading it out once per frame.
            double beat = overlapStart + (double)done * beatsPerSample;
            for (int i = 0; i < chunk; ++i, beat += beatsPerSample) {
                float envelope = envelopeAt(now, clip.startBeat, clipEnd, beat);
                if (ramp != nullptr && ramp->framesLeft > 0) {
                    --ramp->framesLeft;
                    envelope =
                        juce::jmax(0.0f, envelope + ramp->offset * (float)ramp->framesLeft / (float)ramp->frames);
                }
                envelope *= edgeGainAt(clip, ramps, beat);
                const int index = startOffset + done + i;
                if (voice != nullptr && voice->isFading())
                    envelope *= swaps_.gainAt(*voice, index);
                destLeft[index] += left[i] * envelope;
                if (destRight != nullptr)
                    destRight[index] += right[i] * envelope;
            }
        }
    }

    // Where one chunk of a clip reads from its file.
    struct ChunkSource {
        double position = 0.0;  // playback frames, for a stretched clip
        std::int64_t frame = 0; // and for a plain one
        double ratio = 1.0, pitch = 0.0;
        bool warped = false;
    };

    // Keeps a swap voice fed. `got` frames of the chunk came from the clip's own stream (`live`): all that the file has
    // there means its data has arrived. Short of that the stream the voice held before serves the chunk, and a voice
    // with neither, on its way out, goes on from its last sample, which its fade takes to nothing.
    void followVoice(synth::ClipSwapFader::Voice& voice, std::int64_t clipId, synth::AudioClipStreamer& streamer,
                     const synth::AudioClipStreamer::StreamHandle* live,
                     const synth::AudioClipStreamer::StreamHandle* held, const ChunkSource& source, int got,
                     float* left, float* right, int chunk) noexcept {
        const std::int64_t length =
            live != nullptr ? live->playbackLengthFrames.load(std::memory_order_acquire) : std::int64_t{0};
        const std::int64_t need = juce::jlimit<std::int64_t>(0, chunk, length - source.frame);
        const bool served = live != nullptr && live->ready.load(std::memory_order_acquire) && got >= need;
        if (served) {
            synth::ClipSwapFader::arrived(voice);
            voice.handle = live;
        } else if (held != nullptr && !(source.warped && sharedWithLiveClip(voice, held))) {
            got = source.warped ? streamer.readHeldWarped(held, voice.assetKey, clipId, source.position, source.ratio,
                                                          left, right, chunk, source.pitch)
                                : streamer.readHeld(held, voice.assetKey, source.frame, left, right, chunk);
        }
        // A current clip the ring cannot serve stays silent; only audio on its way out is carried on from a sample.
        if (!served && got <= 0 && voice.state == synth::ClipSwapFader::State::fadingOut) {
            juce::FloatVectorOperations::fill(left, voice.lastLeft, chunk);
            juce::FloatVectorOperations::fill(right, voice.lastRight, chunk);
        } else {
            voice.lastLeft = left[chunk - 1];
            voice.lastRight = right[chunk - 1];
        }
    }

    // A stretch has one read position, so a voice may not pull it while a current clip plays from the same stream.
    bool sharedWithLiveClip(const synth::ClipSwapFader::Voice& voice,
                            const synth::AudioClipStreamer::StreamHandle* handle) noexcept {
        for (auto& other : swaps_.voices())
            if (&other != &voice && other.handle == handle && other.state != synth::ClipSwapFader::State::free &&
                other.state != synth::ClipSwapFader::State::fadingOut)
                return true;
        return false;
    }

    // What shapes a clip's level: its gain, its fade lengths (beats) and its fade curves as power-curve exponents
    // (synth::fadeCurveExponent, worked out once per clip per block rather than per sample).
    struct Envelope {
        float gainLinear = 1.0f;
        double fadeInBeats = 0.0, fadeOutBeats = 0.0;
        double fadeInExponent = 1.0, fadeOutExponent = 1.0;
        bool operator==(const Envelope&) const = default;
    };

    static Envelope envelopeOf(const synth::TimelineSnapshot::AudioClipInfo& clip) noexcept {
        return {clip.gainLinear, clip.fadeInBeats, clip.fadeOutBeats, synth::fadeCurveExponent(clip.fadeInCurve),
                synth::fadeCurveExponent(clip.fadeOutCurve)};
    }

    // Gain x fades measured from the clip's own edges, in beats. Deliberately NOT clamped against
    // the clip length: a fade longer than the clip never reaches unity, which is exactly what
    // TimelineDoc::setClipFades stores and what a later resize must not silently rewrite. A straight
    // fade (exponent 1) is the plain linear ramp, bit for bit.
    static float envelopeAt(const Envelope& e, double clipStart, double clipEnd, double beat) noexcept {
        float gain = 1.0f;
        if (e.fadeInBeats > 0.0)
            gain *= (float)synth::fadeCurveGainWithExponent((beat - clipStart) / e.fadeInBeats, e.fadeInExponent);
        if (e.fadeOutBeats > 0.0)
            gain *= (float)synth::fadeCurveGainWithExponent((clipEnd - beat) / e.fadeOutBeats, e.fadeOutExponent);
        return e.gainLinear * gain;
    }

    struct EnvelopeSlot {
        std::int64_t clipId = 0;
        Envelope envelope;
        std::uint64_t block = 0;
        bool used = false;
        float offset = 0.0f; // what is still added to `envelope`, shrinking to nothing over `frames`
        int framesLeft = 0, frames = 0;
    };

    // The slot of `clip`, kept in a fixed table (no allocation on the audio thread), with its ramp set up for this
    // block: a clip that played the block before with another envelope starts from the level it had at `beat`. Only an
    // audible render calls this, so the monitor path's silent pre-read never spends the ramp; a loop wrap's second
    // range finds the envelope unchanged and carries the same ramp on.
    EnvelopeSlot* followEnvelope(const synth::TimelineSnapshot::AudioClipInfo& clip, const Envelope& now, double beat,
                                 double sampleRate) noexcept {
        EnvelopeSlot* slot = nullptr;
        EnvelopeSlot* oldest = &envelopes_[0];
        for (auto& candidate : envelopes_) {
            if (candidate.clipId == clip.clipId && candidate.used) {
                slot = &candidate;
                break;
            }
            if (!candidate.used || (oldest->used && candidate.block < oldest->block))
                oldest = &candidate;
        }
        // First heard, pushed out of the table, or silent for a block or more: nothing to ramp from.
        if (slot == nullptr || slot->block + 1 < blockCount_) {
            slot = slot != nullptr ? slot : oldest;
            *slot = {clip.clipId, now, blockCount_, true};
            return slot;
        }
        if (!(slot->envelope == now)) {
            const double end = clip.startBeat + clip.lengthBeats;
            const float left = slot->framesLeft > 0 ? (float)slot->framesLeft / (float)slot->frames : 0.0f;
            const float heard = envelopeAt(slot->envelope, clip.startBeat, end, beat) + slot->offset * left;
            slot->offset = heard - envelopeAt(now, clip.startBeat, end, beat);
            slot->frames = juce::jmax(1, juce::roundToInt(kEnvelopeRampSeconds * sampleRate));
            slot->framesLeft = isNonRealtime() ? 0 : slot->frames;
            slot->envelope = now;
        }
        slot->block = blockCount_;
        return slot;
    }

    // The automatic edge ramp, on top of the fades (it is only ever set on an edge with no fade).
    static float edgeGainAt(const synth::TimelineSnapshot::AudioClipInfo& clip, const synth::ClipEdgeRamps& ramps,
                            double beat) noexcept {
        float gain = 1.0f;
        if (ramps.inBeats > 0.0)
            gain *= (float)juce::jlimit(0.0, 1.0, (beat - clip.startBeat) / ramps.inBeats);
        if (ramps.outBeats > 0.0)
            gain *= (float)juce::jlimit(0.0, 1.0, (clip.startBeat + clip.lengthBeats - beat) / ramps.outBeats);
        return gain;
    }

    // Beat -> block-relative sample offset, clamped into [baseOffset, blockSamples]. The
    // intermediate clamp on the beat distance keeps llround away from an out-of-range double (a
    // locate plus a tempo change can make the raw difference astronomically large). Unlike Track
    // In's version the upper bound is blockSamples, not blockSamples - 1: this returns a RANGE end,
    // and a clip filling the block must be allowed to reach one past the last sample.
    static int beatToOffset(double beat, double rangeStart, double beatsPerSample, int baseOffset,
                            int blockSamples) noexcept {
        const double rel = juce::jlimit(-1.0e9, 1.0e9, (beat - rangeStart) / beatsPerSample);
        const std::int64_t offset = (std::int64_t)baseOffset + std::llround(rel);
        return (int)juce::jlimit<std::int64_t>(baseOffset, juce::jmax(baseOffset, blockSamples), offset);
    }

    static double beatFromSample(std::int64_t samplePosition, const synth::BlockTimeInfo& info) noexcept {
        if (info.tempoMap != nullptr && info.tempoMap->hasTempoChanges() && info.sampleRate > 0.0)
            return info.tempoMap->beatFromSeconds((double)samplePosition / info.sampleRate);
        return (info.sampleRate > 0.0) ? (double)samplePosition * info.bpm / (60.0 * info.sampleRate) : 0.0;
    }

    static std::int64_t sampleFromBeat(double beat, const synth::BlockTimeInfo& info) noexcept {
        if (info.tempoMap != nullptr && info.tempoMap->hasTempoChanges())
            return (std::int64_t)std::llround(info.tempoMap->secondsFromBeat(beat) * info.sampleRate);
        return (info.bpm > 0.0) ? (std::int64_t)std::llround(beat * 60.0 * info.sampleRate / info.bpm) : 0;
    }

    // Where the NEXT block will start, mirroring TransportService::tick()'s loop fold exactly — the
    // same function TimelineMidiSourceModule uses, for the same reason: the wrapped range's end is
    // precisely this position expressed in beats, which is what makes the two ranges tile.
    static std::int64_t predictNextBlockStart(const synth::BlockTimeInfo& info) noexcept {
        if (!info.playing || info.numSamples <= 0)
            return info.blockStartSample;
        if (info.nextStartSample >= 0)
            return info.nextStartSample;

        std::int64_t endSample = info.blockStartSample + info.numSamples;
        if (info.looping && info.loopEndPpq > info.loopStartPpq) {
            const std::int64_t loopStartSample = sampleFromBeat(info.loopStartPpq, info);
            const std::int64_t loopEndSample = sampleFromBeat(info.loopEndPpq, info);
            const std::int64_t loopLength = juce::jmax<std::int64_t>(1, loopEndSample - loopStartSample);
            if (info.blockStartSample < loopEndSample && endSample >= loopEndSample)
                endSample = loopStartSample + (endSample - loopEndSample) % loopLength;
        }
        return endSample;
    }

    // Also drops the swap fades: both only make sense while playback carries on.
    void forgetEnvelopes() noexcept {
        envelopes_.fill({});
        swaps_.reset();
    }

    // A silenced block: no clips, no input, and the input guard's run starts again afterwards.
    std::atomic<juce::AudioBuffer<float>*> outputTap_{nullptr};

    void silent(int numSamples) {
        forgetEnvelopes();
        monitor_.resetRun();
        pushActivity(numSamples, 0.0f);
    }

    void pushActivity(int numSamples, float level) {
        if (auto* vb = getVisualBuffer())
            vb->pushConstant(level, numSamples);
    }

    // Per-clip mixing scratch, sized once in the constructor. processBlock never resizes it.
    juce::AudioBuffer<float> scratch_;
    // The last envelope of each recently heard clip, for the ramp (followEnvelope). Cleared whenever the clips stop
    // playing or the position jumps, so a stop, a start, a locate or a bypass never ramps from stale values.
    static constexpr int kEnvelopeSlots = 32;
    std::array<EnvelopeSlot, kEnvelopeSlots> envelopes_{};
    std::uint64_t blockCount_ = 0;
    synth::ClipSwapFader swaps_;
    double lastStartPpq_ = 0.0;
    std::int64_t expectedStart_ = -1;  // where the next block starts if the transport just carries on
    synth::TrackInputMonitor monitor_; // the track's own input, played live

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineAudioSourceModule)
};
