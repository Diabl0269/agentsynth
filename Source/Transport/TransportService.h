#pragma once

#include "BlockTimeInfo.h"
#include "MonitorGuardReports.h"
#include "TempoMap.h"
#include "TransportDoc.h"
#include <array>
#include <atomic>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>
#include <optional>

namespace synth {

template <typename T>
class SpscRing; // AudioEngine/SpscRing.h, included by TransportService.cpp only

struct TimelineSnapshot;
class AudioClipStreamer;

// The one clock. Owns play state, sample position, BPM, time signature, their changes along the song and
// loop bounds (in beats). The message thread posts commands through a lock-free
// SPSC FIFO; the audio thread drains them at the top of every callback via tick(),
// which also publishes the block's BlockTimeInfo. No locks, no allocation on the
// audio path.
//
// TransportService is a juce::AudioPlayHead: AudioEngine installs it once with
// graph.setPlayHead(), and juce::AudioProcessorGraph re-applies it to every node
// processor on every render pass — so every module (however it was created:
// fresh drop, preset load, undo restore) can read the transport through the
// standard getPlayHead() API with no per-node injection bookkeeping.
//
// Threading contract:
//   - play()/stop()/locateBeat()/setLoop()/setBpm()/setTimeSignature(): one
//     producer thread only (the message thread). Non-blocking; returns false if
//     the FIFO is full and the command was dropped.
//   - prepare()/tick()/getCurrentBlockInfo(): audio thread (or any single thread
//     with no concurrent tick, e.g. an offline render driver).
//   - getPositionSnapshot()/getPosition(): any thread (seqlock read).
class TransportService : public juce::AudioPlayHead {
public:
    TransportService();
    ~TransportService(); // out of line: commandRing is held by pointer to a type this header only forward-declares

    // -- Message-thread API (single producer) -------------------------------
    bool play();
    bool stop();
    bool locateBeat(double beat);
    bool setLoop(double startBeat, double endBeat, bool enabled);
    bool setBpm(double newBpm);
    bool setTimeSignature(int numerator, int denominator);
    // setBpm/setTimeSignature above set the song's own values (from bar 1). These two set the value in effect at
    // `beat`: the change that governs it, or the song's own when there is none before it.
    bool setBpmAt(double beat, double newBpm);
    bool setTimeSignatureAt(double beat, int numerator, int denominator);
    // Replaces every tempo and time-signature change along the song. False (nothing changed) for an invalid list.
    bool setTempoChanges(const TempoChangeList& changes);
    // Message thread: the map built from the requested state (see getDocumentState). The reference stays valid for
    // the service's lifetime and its contents follow every setter.
    const TempoMapData& getTempoMap() const noexcept { return documentMap_; }
    // Message thread: counts the changes of getTempoMap(), so a view can tell it has to repaint.
    std::uint32_t getTempoMapRevision() const noexcept { return tempoMapRevision_; }

    // Message thread only. Fires after a time signature that differs from the last requested one, the song's first or a
    // change along it, was queued, from every path (the transport bar, the ruler, a project load, undo), so an owner
    // can republish what depends on the bar length.
    std::function<void()> onTimeSignatureChanged;

    // Message thread only. Sets or clears (nullopt = No key) the song key; never touches the audio thread or any note.
    void setSongKey(const std::optional<MusicalScale>& key);
    // Message thread only. Fires after the song key changed, from every path (the picker, a project load, undo).
    std::function<void()> onSongKeyChanged;

    // Any thread. The song key last set, packed: 0 = No key, else bit 16 set, root in bits 12-15, mask in bits 0-11.
    // The name is not carried; a message-thread reader takes getDocumentState().songKey instead.
    std::uint32_t getSongKeyPacked() const noexcept { return songKeyPacked_.load(std::memory_order_acquire); }
    static std::uint32_t packSongKey(const std::optional<MusicalScale>& key) noexcept;
    static std::optional<MusicalScale> unpackSongKey(std::uint32_t packed);

    // Message thread only. Sets the punch range (kept while off) and whether takes punch; false when asked to switch
    // on with no range. See the .cpp for the contract: nothing reaches the audio thread.
    bool setPunch(double startBeat, double endBeat, bool enabled);

    // Message thread only. The tempo, time signature, loop and song key last requested, valid immediately.
    const TransportDoc& getDocumentState() const noexcept { return documentState_; }
    // Message thread only. Sets the song key and posts time signature, bpm and loop; true if all three were queued.
    bool applyDocumentState(const TransportDoc& doc);

    // -- Audio-thread API ----------------------------------------------------
    // Called from the engine's prepareToPlay path (never concurrently with
    // tick). Preserves the musical position: the sample position is re-derived
    // from the current beat position at the new sample rate.
    void prepare(double sampleRate, int maxBlockSize);

    // Advance the transport by one block. Drains pending commands (in posting
    // order), publishes the block's BlockTimeInfo and the cross-thread position
    // snapshot, then advances the position (handling loop wrap). Commands take
    // effect at sample 0 of the block; sample-accurate event scheduling within a
    // block is the consumers' job, driven by the returned BlockTimeInfo.
    const BlockTimeInfo& tick(int numSamples);

    // The BlockTimeInfo published by the most recent tick(). Audio thread only.
    const BlockTimeInfo& getCurrentBlockInfo() const noexcept { return currentBlock; }

    // -- This block's timeline snapshot ---------------------------------------
    // The playhead is the ONLY thing every module already has a pointer to, so it is also how a
    // module reaches the timeline: AudioEngine::renderNextBlock opens the block's snapshot
    // (TimelineSnapshotExchange::beginAudioBlock(), exactly once per callback — the epoch
    // reclamation contract) and parks the borrowed pointer here, right after tick(). A module then
    // downcasts getPlayHead() to TransportService and reads getCurrentBlockInfo() and
    // getCurrentTimelineSnapshot() together, from the same object.
    //
    // Threading: written and read on the AUDIO THREAD ONLY, in that order, within one callback —
    // hence a plain pointer and not an atomic. No other thread may touch it.
    //
    // Lifetime: the pointee is owned by the exchange and is valid for the CURRENT BLOCK ONLY.
    // Caching it in a module member and reading it next block is a use-after-free (the exchange
    // frees a superseded snapshot two callbacks after it retires it). It is also legitimately
    // null — nothing has been published yet, a build with the timeline compiled out, or a module
    // driven by a bare TransportService in a unit test — so every reader must null-check.
    void setCurrentTimelineSnapshot(const TimelineSnapshot* snapshot) noexcept { currentTimelineSnapshot = snapshot; }
    const TimelineSnapshot* getCurrentTimelineSnapshot() const noexcept { return currentTimelineSnapshot; }

    // -- The audio-clip streamer ----------------------------------------------
    // The second passenger on the same carrier, and for the same reason: TimelineAudioSourceModule
    // needs the engine's synth::AudioClipStreamer, and the playhead is the only handle it already
    // has. Unlike the snapshot above this pointer is NOT per-block — the streamer is owned by the
    // engine for its whole lifetime, so the engine installs it once and it stays valid until
    // shutdown. It is still written and read on the audio thread only (AudioEngine::renderPass sets
    // it alongside the snapshot), hence a plain pointer rather than an atomic.
    //
    // Legitimately null: a bare TransportService in a unit test, or an engine that never installed
    // one. Every reader must null-check.
    void setAudioClipStreamer(AudioClipStreamer* streamer) noexcept { audioClipStreamer = streamer; }
    AudioClipStreamer* getAudioClipStreamer() const noexcept { return audioClipStreamer; }

    // -- This block's DEVICE INPUT ---------------------------------------------
    // The same carrier idea as the timeline snapshot above, for a different payload and for a
    // reason that has nothing to do with the timeline: the playhead is the only handle every module
    // already has, so it is also how AudioInputModule reaches the audio the device (or the host)
    // delivered for this block. Device input is not a timeline feature.
    //
    // The pointers are into the engine's own preallocated INPUT SNAPSHOT, taken before the graph
    // runs — never into the render buffer. The graph renders IN PLACE over that buffer, so a module
    // reading it mid-graph would see partially-rendered output where the input used to be.
    //
    // Threading and lifetime: written and read on the AUDIO THREAD ONLY, within one render pass
    // (AudioEngine::renderPass sets it before the graph and clears it after), hence plain members
    // and no atomics. Legitimately absent — no device input channels, a build whose engine never
    // installs the playhead, or a bare TransportService in a unit test — so every reader must cope
    // with getNumDeviceInputChannels() == 0.
    static constexpr int kMaxDeviceInputChannels = 8;

    void setDeviceInputForBlock(const float* const* channels, int numChannels, int numSamples) noexcept {
        numDeviceInputChannels = juce::jlimit(0, kMaxDeviceInputChannels, channels != nullptr ? numChannels : 0);
        numDeviceInputSamples = numDeviceInputChannels > 0 ? juce::jmax(0, numSamples) : 0;
        for (int i = 0; i < numDeviceInputChannels; ++i)
            deviceInputChannels[(std::size_t)i] = channels[i];
        for (int i = numDeviceInputChannels; i < kMaxDeviceInputChannels; ++i)
            deviceInputChannels[(std::size_t)i] = nullptr;
    }

    /** This block's samples for one device input channel, or null when that channel is absent. */
    const float* getDeviceInputChannel(int index) const noexcept {
        return (index >= 0 && index < numDeviceInputChannels) ? deviceInputChannels[(std::size_t)index] : nullptr;
    }

    int getNumDeviceInputChannels() const noexcept { return numDeviceInputChannels; }

    /** How many samples of each channel above are valid — the current render pass's length. */
    int getNumDeviceInputSamples() const noexcept { return numDeviceInputSamples; }

    // -- This pass's TRACK INPUT MONITORING context ----------------------------
    // What an audio track's Track Audio node needs to play its own input live (TimelineAudioSourceModule): which
    // packed channel above each device input landed in, whether a take is being recorded (Auto monitors while
    // stopped or recording), which input device is open, and where the track's feedback guard reports a trip.
    // Same audio-thread-only, set-before-the-graph contract as the device input above. The default is "no input
    // mapped", what a bare TransportService in a unit test should give.
    struct InputMonitorContext {
        std::array<int, kMaxDeviceInputChannels> deviceToPacked{-1, -1, -1, -1, -1, -1, -1, -1}; // -1 = input off
        bool recording = false;
        int inputDeviceHash = 0; // juce::String::hashCode() of the open input device; 0 = unnamed, matches any choice
        MonitorGuardReports* guardReports = nullptr; // engine-owned; null outside an engine
    };
    void setInputMonitorContextForBlock(const InputMonitorContext& context) noexcept { inputMonitorContext = context; }
    const InputMonitorContext& getInputMonitorContext() const noexcept { return inputMonitorContext; }
    /** This pass's samples for 0-based DEVICE input `channel` (not a packed index), or null when it is off. */
    const float* getDeviceInputForDeviceChannel(int channel) const noexcept {
        return channel >= 0 && channel < kMaxDeviceInputChannels
                   ? getDeviceInputChannel(inputMonitorContext.deviceToPacked[(std::size_t)channel])
                   : nullptr;
    }

    // -- This block's INPUT MONITORING flag -------------------------------------
    // The same carrier idea as the device input above, for a different reason: AudioEngine decides,
    // once per render pass, whether AudioInputModule's graph output should be gated (recording taps
    // the graph, so "monitoring enabled" IS the record path for input chains — this is what keeps an
    // idle mic out of the speakers) and parks the answer here so the module can read it off the
    // playhead it already has, with no per-node injection. Like device input above, this is an
    // input-path property, not a timeline one.
    //
    // Threading and lifetime: written and read on the AUDIO THREAD ONLY, within one render pass —
    // AudioEngine::renderPass sets it before the graph runs, right alongside the device-input
    // publish. Unlike the device-input pointers above there is nothing to invalidate afterwards (a
    // stale bool carries no dangling-pointer risk), so it is not reset at the end of the pass.
    //
    // Defaults to false, which is exactly the silent behaviour every reader already falls back to
    // when there is no transport at all (a foreign host, or a bare TransportService in a unit test).
    void setInputMonitoringEnabledForBlock(bool enabled) noexcept { inputMonitoringEnabledForBlock = enabled; }
    bool isInputMonitoringEnabledForBlock() const noexcept { return inputMonitoringEnabledForBlock; }

    // -- This block's MIXER SOLO flag ------------------------------------------
    // "Is any ChannelStrip soloed?" (docs/mixer/mixer.md#solo-is-a-render-time-gate), carried exactly like the
    // input-monitoring flag above: AudioEngine owns the count (AudioEngine::refreshSoloGate, message thread), reads it
    // once per render pass and parks the answer here BEFORE the graph runs, so every strip and
    // Master's Direct input agree on the same answer for the whole pass. Audio thread only; not
    // reset at the end of the pass. Defaults to false — no transport (a foreign host, a bare unit
    // test) means no solo gating, which is also what an app with no soloed strip gets.
    void setMixerSoloActiveForBlock(bool active) noexcept { mixerSoloActiveForBlock = active; }
    bool isMixerSoloActiveForBlock() const noexcept { return mixerSoloActiveForBlock; }

    // Same carrier idiom as the solo flag above (see docs/mixer/mixer.md#pan-law).
    void setMixerPanLawCompensatedForBlock(bool compensated) noexcept { mixerPanLawCompensatedForBlock = compensated; }
    bool isMixerPanLawCompensatedForBlock() const noexcept { return mixerPanLawCompensatedForBlock; }

    // -- Any-thread reads ----------------------------------------------------
    struct PositionSnapshot {
        double ppq = 0.0;
        std::int64_t samplePosition = 0;
        double bpm = 120.0;
        double sampleRate = 44100.0;
        int timeSigNumerator = 4;
        int timeSigDenominator = 4;
        bool playing = false;
        bool looping = false;
        double loopStartPpq = 0.0;
        double loopEndPpq = 0.0;
        // Counts the locates the audio thread has applied; a change between two snapshots is a jump, not playback.
        std::uint32_t locateCount = 0;
        double lastLocateBeat = 0.0; // where the latest of them put the transport
        double barStartPpq = 0.0;    // the start of the bar holding ppq, and that bar's 0-based index
        std::int64_t barIndex = 0;
        // juce::Time::getMillisecondCounterHiRes() when the audio thread published this snapshot (0 = never stamped,
        // as in a hand-built snapshot). The UI uses it to extrapolate the position between blocks.
        double publishedAtMs = 0.0;
    };

    // Consistent snapshot of the position at the start of the current block.
    PositionSnapshot getPositionSnapshot() const noexcept;

    // -- Auditions (any thread) ----------------------------------------------
    // A soloed EQ band, a suggestion being tried out: heard by whoever is listening now, never part of the song. While
    // an export or a host's offline render runs, a module drops its own at the first sample of the block. Read from
    // here, and not from each module's non-realtime flag, because the graph sets that only on the modules it holds.
    bool areAuditionsSuspended() const noexcept {
        return auditionSuspends_.load(std::memory_order_acquire) > 0 || hostOffline_.load(std::memory_order_acquire);
    }
    // One suspendAuditions() per resumeAuditions(); use AuditionSuspendGuard.
    void suspendAuditions() noexcept { auditionSuspends_.fetch_add(1, std::memory_order_acq_rel); }
    void resumeAuditions() noexcept { auditionSuspends_.fetch_sub(1, std::memory_order_acq_rel); }
    // The plugin, before every block: its host is rendering to a file.
    void setHostOffline(bool offline) noexcept { hostOffline_.store(offline, std::memory_order_release); }

    // -- What the UI shows (message thread only) ------------------------------
    // An offline render with no progress window (a flatten) drives this same transport. While held, the UI reads the
    // position from before it, stopped; the render keeps reading getPositionSnapshot(). The UI also posts no
    // play/stop/seek while held, or it would steer the render.
    void holdDisplaySnapshot() noexcept {
        displayHold = getPositionSnapshot();
        displayHold->playing = false;
    }
    void releaseDisplaySnapshot() noexcept { displayHold.reset(); }
    bool isDisplayHeld() const noexcept { return displayHold.has_value(); }
    /** Message thread, for a render the app stays usable during: `hook` ends it before any setter above acts. The
     * render installs it after its own transport calls and takes it away before the next ones. */
    void setGiveWay(std::function<void()> hook) { giveWay_ = std::move(hook); }
    void giveWay();
    /** Message thread, first in every transport action of the user's: a render that can give way ends here; true when
     *  one that cannot (a flatten, a freeze) still steers the transport, so the action must do nothing. */
    bool refusesUser() {
        giveWay();
        return isDisplayHeld();
    }
    bool disableLoopForRender();
    bool restoreLoopAfterRender();
    PositionSnapshot getDisplaySnapshot() const noexcept { return displayHold ? *displayHold : getPositionSnapshot(); }

    // juce::AudioPlayHead — modules call getPlayHead()->getPosition() in
    // processBlock; implemented off the snapshot so it is safe from any thread.
    juce::Optional<juce::AudioPlayHead::PositionInfo> getPosition() const override;

    // Audio thread only (races with prepare() elsewhere); other threads read the
    // sample rate from getPositionSnapshot().
    double getSampleRate() const noexcept { return tempoMap.getSampleRate(); }

    static constexpr double kMinBpm = 5.0;
    static constexpr double kMaxBpm = 990.0;
    static constexpr double kMinLoopLengthBeats = 1.0 / 16.0;

private:
    std::atomic<int> auditionSuspends_{0};
    std::atomic<bool> hostOffline_{false};
    struct Command {
        enum class Type : int { Play, Stop, LocateBeat, SetLoop, SetBpm, SetTimeSignature };
        Type type = Type::Stop;
        double a = 0.0;
        double b = 0.0;
        int i = 0;
        int j = 0;
        bool flag = false;
    };

    bool postCommand(const Command& command) noexcept;
    void drainCommands() noexcept;
    void applyCommand(const Command& command) noexcept;
    void publishSnapshot() noexcept;
    static void averageBlockTempo(BlockTimeInfo& block, double nextPpq) noexcept;
    void rebuildAudioMap() noexcept;
    void rebuildDocumentMap() noexcept;

    // Message thread only; see getDocumentState.
    TransportDoc documentState_;
    std::function<void()> giveWay_; // see setGiveWay()
    std::atomic<std::uint32_t> songKeyPacked_{0};
    TempoMapData documentMap_; // message thread only
    std::uint32_t tempoMapRevision_ = 0;

    // -- Audio-thread state ---------------------------------------------------
    PiecewiseTempoMap tempoMap;
    double bpm_ = 120.0; // the song's own tempo; changes_ apply on top of it
    TempoChangeList changes_;
    double ppqPosition = 0.0;        // canonical position, in beats
    std::int64_t samplePosition = 0; // always consistent with ppqPosition under tempoMap
    std::uint32_t locateCount = 0;   // LocateBeat commands applied so far (published in the snapshot)
    double lastLocateBeat = 0.0;
    bool playing = false;
    bool looping = false;
    double loopStartPpq = 0.0;
    double loopEndPpq = 4.0;
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;
    BlockTimeInfo currentBlock;

    // Borrowed, never owned; valid for the current block only. See setCurrentTimelineSnapshot.
    const TimelineSnapshot* currentTimelineSnapshot = nullptr;

    // Borrowed, never owned; owned by the engine and valid until its shutdown. See
    // setAudioClipStreamer.
    AudioClipStreamer* audioClipStreamer = nullptr;

    // Borrowed, never owned; valid for the current render pass only. See
    // setDeviceInputForBlock.
    std::array<const float*, kMaxDeviceInputChannels> deviceInputChannels{};
    int numDeviceInputChannels = 0;
    int numDeviceInputSamples = 0;

    // Audio thread only; see setInputMonitoringEnabledForBlock.
    bool inputMonitoringEnabledForBlock = false;
    InputMonitorContext inputMonitorContext; // audio thread only; see setInputMonitorContextForBlock

    // Audio thread only; see setMixerSoloActiveForBlock.
    bool mixerSoloActiveForBlock = false;

    // Audio thread only; see setMixerPanLawCompensatedForBlock.
    bool mixerPanLawCompensatedForBlock = false;

    // -- Command FIFO (message thread -> audio thread) ------------------------
    static constexpr int kFifoCapacity = 256;
    // Heap-held (built in the constructor, message thread) so this widely included header need not include SpscRing.h.
    std::unique_ptr<SpscRing<Command>> commandRing;
    static constexpr int kChangeFifoCapacity = 32;
    std::unique_ptr<SpscRing<TempoChangeList>> changeRing; // the newest list wins

    std::optional<PositionSnapshot> displayHold; // message thread only, never read by the audio thread

    // -- Seqlock-published snapshot (audio thread -> any thread) --------------
    // Individual atomics (no torn fields) + a version counter for cross-field
    // consistency. seq_cst everywhere: this runs once per block, so the cost is
    // noise and the correctness argument stays one line long.
    struct SharedPosition {
        std::atomic<double> ppq{0.0};
        std::atomic<std::int64_t> samplePosition{0};
        std::atomic<double> bpm{120.0};
        std::atomic<double> barStartPpq{0.0};
        std::atomic<std::int64_t> barIndex{0};
        std::atomic<double> sampleRate{44100.0};
        std::atomic<int> timeSigNumerator{4};
        std::atomic<int> timeSigDenominator{4};
        std::atomic<bool> playing{false};
        std::atomic<bool> looping{false};
        std::atomic<double> loopStartPpq{0.0};
        std::atomic<double> loopEndPpq{4.0};
        std::atomic<std::uint32_t> locateCount{0};
        std::atomic<double> lastLocateBeat{0.0};
        std::atomic<double> publishedAtMs{0.0};
    };
    SharedPosition shared;
    std::atomic<std::uint32_t> sharedVersion{0}; // odd while a write is in flight

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportService)
};

} // namespace synth
