#pragma once

#include "../Timeline/AudioClipStreamer.h"
#include "../Timeline/TimelineSnapshot.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace synth {

/**
 * @brief Cross-fades a track's clips when an edit swaps what is playing: mute, unmute, Reverse, a processed part.
 *
 * It keeps one entry per clip the track is sounding. When a new snapshot no longer holds an entry's audio while the
 * playhead is still inside it, that entry plays on from its old description and stream and fades out, and a clip that
 * appears already under the playhead fades in, linearly over the same ten milliseconds. A clip that starts or ends by
 * itself never fades. Audio thread only; no allocation, no locks.
 */
class ClipSwapFader {
public:
    using Clip = TimelineSnapshot::AudioClipInfo;

    // How long the swap takes, and the longest the old audio is held while the new clip's data is still loading.
    static constexpr double kFadeSeconds = 0.010;
    static constexpr double kMaxHoldSeconds = 0.250;
    static constexpr int kMaxVoices = 32;

    enum class State { free, steady, fadingIn, fadingOut };

    struct Voice {
        Clip clip{};
        const AudioClipStreamer::StreamHandle* handle = nullptr; // the stream that last served this clip
        std::uint64_t assetKey = 0;
        State state = State::free;
        float gain = 1.0f, from = 1.0f, to = 1.0f;
        int position = -1; // samples into the ramp; negative while it waits
        int waited = 0;
        float lastLeft = 0.0f, lastRight = 0.0f; // the last source sample it played

        bool isFading() const noexcept { return state == State::fadingIn || state == State::fadingOut; }
    };

    void reset() noexcept {
        for (auto& voice : voices_)
            voice.state = State::free;
        primed_ = false;
    }

    /** Compares what was sounding with `track`'s clips at `now`, the block's first beat. Call once per audible block,
     *  before rendering it. The first call after reset() takes what it finds as already sounding. */
    void update(const TimelineSnapshot& snapshot, const TimelineSnapshot::TrackInfo& track, double now, double blockEnd,
                double beatsPerSample, double sampleRate) noexcept {
        fadeSamples_ = juce::jmax(1, juce::roundToInt(kFadeSeconds * sampleRate));
        holdSamples_ = juce::roundToInt(kMaxHoldSeconds * sampleRate);
        const double slack = 2.0 * beatsPerSample;

        const int first = track.firstAudioClip;
        const int last = juce::jmin(first + track.numAudioClips, (int)snapshot.audioClips.size());

        bool changed = false;
        for (auto& voice : voices_) {
            if (voice.state == State::free || voice.state == State::fadingOut)
                continue;
            if (const auto* clip = findSame(snapshot, first, last, voice.clip, now)) {
                voice.clip = *clip;
            } else if (endOf(voice.clip) <= now + slack) {
                voice.state = State::free; // it ran out by itself
            } else {
                voice.state = State::fadingOut;
                changed = true;
            }
        }

        for (int i = first; i < last; ++i) {
            const auto& clip = snapshot.audioClips[(std::size_t)i];
            if (clip.startBeat >= blockEnd)
                break;
            if (clip.assetRef[0] == '\0' || !(clip.lengthBeats > 0.0) || !(endOf(clip) > now))
                continue;
            changed = add(clip, primed_ && clip.startBeat < now - slack) || changed;
        }
        primed_ = true;

        // One clock for everything in flight: each ramp restarts from the level it is heard at now, so a second edit
        // carries on from there and the parts of a swap still add up.
        if (changed)
            for (auto& voice : voices_)
                if (voice.isFading()) {
                    voice.from = voice.gain;
                    voice.to = voice.state == State::fadingIn ? 1.0f : 0.0f;
                    voice.position = -1;
                    voice.waited = 0;
                }
    }

    Voice* voiceFor(const Clip& clip) noexcept {
        for (auto& voice : voices_)
            if (voice.state != State::free && voice.state != State::fadingOut && sameAudio(voice.clip, clip))
                return &voice;
        return nullptr;
    }

    std::array<Voice, kMaxVoices>& voices() noexcept { return voices_; }

    /** An incoming clip's data has arrived: its ramp starts with this block. */
    static void arrived(Voice& voice) noexcept {
        if (voice.state == State::fadingIn && voice.position < 0)
            voice.position = 0;
    }

    /** Starts the outgoing ramps once every incoming clip has its data, or the old audio has been held long enough.
     *  Call after the block's current clips and before its outgoing ones. */
    void releaseOutgoing() noexcept {
        bool waiting = false;
        for (const auto& voice : voices_)
            waiting = waiting || (voice.state == State::fadingIn && voice.position < 0);
        for (auto& voice : voices_)
            if (voice.state == State::fadingOut && voice.position < 0 && (!waiting || voice.waited >= holdSamples_))
                voice.position = 0;
    }

    /** The voice's level `sample` samples into the current block. */
    float gainAt(const Voice& voice, int sample) const noexcept {
        if (voice.position < 0)
            return voice.from;
        const float done = juce::jmin(1.0f, (float)(voice.position + sample + 1) / (float)fadeSamples_);
        return voice.from + (voice.to - voice.from) * done;
    }

    void advance(int numSamples) noexcept {
        for (auto& voice : voices_) {
            if (!voice.isFading())
                continue;
            if (voice.position < 0) {
                voice.waited += numSamples;
                continue;
            }
            voice.gain = gainAt(voice, numSamples - 1);
            voice.position += numSamples;
            if (voice.position >= fadeSamples_)
                voice.state = voice.state == State::fadingIn ? State::steady : State::free;
        }
    }

private:
    static double endOf(const Clip& clip) noexcept { return clip.startBeat + clip.lengthBeats; }

    // The same audio at the same place: level, fades and length may differ (the envelope ramp covers those).
    static bool sameAudio(const Clip& a, const Clip& b) noexcept {
        return a.clipId == b.clipId && a.startBeat == b.startBeat && a.sourceStartSeconds == b.sourceStartSeconds &&
               a.sourceBpm == b.sourceBpm && a.pitchSemitones == b.pitchSemitones &&
               std::strncmp(a.assetRef, b.assetRef, sizeof(a.assetRef)) == 0;
    }

    static const Clip* findSame(const TimelineSnapshot& snapshot, int first, int last, const Clip& wanted,
                                double now) noexcept {
        for (int i = first; i < last; ++i) {
            const auto& clip = snapshot.audioClips[(std::size_t)i];
            if (sameAudio(clip, wanted) && endOf(clip) > now)
                return &clip;
        }
        return nullptr;
    }

    // True when this changed what is sounding in a way that has to be faded.
    bool add(const Clip& clip, bool fadeIn) noexcept {
        if (voiceFor(clip) != nullptr)
            return false;
        Voice* slot = nullptr;
        for (auto& voice : voices_) {
            if (voice.state == State::fadingOut && sameAudio(voice.clip, clip)) {
                voice.state = State::fadingIn; // back again mid-fade: it turns round from where it is
                voice.clip = clip;
                return true;
            }
            if (voice.state == State::free && slot == nullptr)
                slot = &voice;
        }
        if (slot == nullptr)
            return false;
        *slot = Voice{};
        slot->clip = clip;
        slot->assetKey = AudioClipStreamer::assetKeyOf(clip.assetRef);
        slot->state = fadeIn ? State::fadingIn : State::steady;
        slot->gain = slot->from = fadeIn ? 0.0f : 1.0f;
        return fadeIn;
    }

    std::array<Voice, kMaxVoices> voices_{};
    int fadeSamples_ = 1;
    int holdSamples_ = 0;
    bool primed_ = false;
};

} // namespace synth
