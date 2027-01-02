#pragma once

#include "../Transport/BlockTimeInfo.h"
#include "AudioEngine/MidiInputSources.h"
#include "AudioEngine/SpscRing.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <array>
#include <atomic>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

class AppUndoManager; // Forward declaration (Source/AppUndoManager.h)

namespace synth {

class CanvasMidiSources;

class MidiTakeLog;   // Source/Timeline/MidiTakeLog.h
struct TakeClip;     // Source/Timeline/MidiTakeLog.h
struct PunchWindow;  // Source/Timeline/MidiTakeLog.h
struct TakePosition; // Source/Timeline/MidiTakeLog.h

/**
 * @brief Records external MIDI into a new timeline clip, as one undo step.
 *
 * External MIDI reaches the graph by TWO paths out of AudioEngine::handleIncomingMidiMessage: a
 * direct `pushMidiMessage()` copy into any ExternalMidiModule node, and
 * `midiMessageCollector.addMessageToQueue()`, drained once per callback into the buffer
 * `AudioEngine::renderNextBlock` hands the graph. `captureBlock()` reads ONLY that collector-merged
 * buffer (see AudioEngine::setMidiCaptureSink / renderNextBlock) — never the ExternalMidiModule
 * push-path copies — so every external note is captured exactly once; recording from both paths
 * would double-record any note whose source also has an ExternalMidi node bound to it.
 *
 * -- Threading contract --
 * captureBlock() — AUDIO THREAD ONLY, called once per callback. Lock-free, no allocation, no
 * logging (see the "No high-frequency logging" rule in CLAUDE.md).
 * startRecording() / stopAndCommit() — MESSAGE THREAD ONLY.
 * The armed-and-recording flag and the punch-in beat are plain relaxed atomics, written once by
 * startRecording() before `recording` flips true and never mutated again until the next
 * startRecording() — captureBlock() can never observe a punch-in value from a different take. The
 * only data crossing threads besides that is the SPSC ring.
 *
 * -- What a "take" is --
 * A take records into one or more targets, each a track with its input filter
 * (docs/timeline/transport.md#recording-from-one-input): the merged stream (every input), or one
 * device's notes from the engine's MidiInputSources lanes, optionally on one channel only.
 * stopAndCommit() pairs NoteOn/NoteOff events by (target, pitch, channel) into notes, then creates
 * one new clip per target that captured notes, named "Take", all in one undo step. A note still held down when
 * recording stops is closed at the take's latest position (MidiTakeLog), with a floor of 1/32 beat so it is never
 * emitted with zero or negative length. A stray NoteOff with no matching NoteOn is ignored. An
 * empty take commits nothing and returns false.
 */
class MidiRecorder {
public:
    MidiRecorder();
    ~MidiRecorder();

    // Capacity of the audio-to-message event ring between two drainLive() calls; overflow drops (see hadOverrun()).
    static constexpr int kRingCapacity = 4096;

    // Floor applied to a dangling note's length (an on with no matching off by stop time) so a
    // note recorded right at the moment of stopping is never emitted with zero length.
    static constexpr double kMinNoteLengthBeats = 1.0 / 32.0;

    static constexpr int kMaxTargets = 16;
    static constexpr int kAnySource = -2; // a target's source: the merged stream of every input
    // A target's source is kAnySource, a MidiInputSources number (a device or a canvas module), or
    // MidiInputSources::kNoSource (records nothing).
    struct TakeTarget {
        TrackId track;
        int source = kAnySource;
        int channel = 0; // 0 = any channel, else 1..16
    };

    /** One device callback's per-device notes, windowed to the render pass `offset`..`offset + length`. */
    struct SourcedNotes {
        const MidiInputSources::Event* events = nullptr;
        int count = 0;
        int offset = 0;
        int length = 0;
    };

    // -- Audio thread --------------------------------------------------------
    // Called once per callback (see AudioEngine::renderNextBlock). A no-op unless armed-and-
    // recording AND the transport is playing. For every NoteOn/NoteOff in `midi`, computes its
    // absolute beat from `info` (wrap-aware: a sample at or after info.loopWrapSample uses the
    // post-wrap range); an event played before the take first reached `punchInBeat` (a count-in
    // pre-roll) is dropped rather than pushed; after that every note counts, so a later loop pass
    // records from the loop start. Never allocates, never blocks, never logs.
    // `sourced` feeds the targets filtered to one device; the merged `midi` feeds the others.
    //
    // A block is three calls in this order: captureInputs() before the graph renders, captureCanvas() after it with
    // the notes its modules sent out, endBlock() last. captureBlock() is a block without canvas notes.
    void captureInputs(const juce::MidiBuffer& midi, const BlockTimeInfo& info, const SourcedNotes& sourced) noexcept;
    void captureCanvas(const CanvasMidiSources& canvas, const BlockTimeInfo& info) noexcept;
    void endBlock(const BlockTimeInfo& info) noexcept;
    void captureBlock(const juce::MidiBuffer& midi, const BlockTimeInfo& info, const SourcedNotes& sourced) noexcept {
        captureInputs(midi, info, sourced);
        endBlock(info);
    }
    void captureBlock(const juce::MidiBuffer& midi, const BlockTimeInfo& info) noexcept {
        captureBlock(midi, info, SourcedNotes());
    }

    // -- Message thread --------------------------------------------------------
    // Clears the ring and any prior take's state, arms recording onto `armedTrack`. `punchInBeat` is
    // BOTH the caller's own bookkeeping value (e.g. UI punch-in display) AND the audio thread's
    // filter threshold: until the take reaches it, captureBlock() drops every event, which is what makes a
    // count-in's pre-roll bars silent in the committed take even though the transport (and the
    // recorder's armed-and-recording flag) are already live through them. Pass the CURRENT position
    // for "no pre-roll" (record engaged while already playing, or count-in off) — nothing before
    // "now" can arrive anyway, so the filter is then a no-op. The committed clip's bounds are still
    // derived from the captured notes themselves, never from this value.
    void startRecording(TrackId armedTrack, double punchInBeat);
    // The same, recording into every target at once (at most kMaxTargets; the rest are ignored).
    void startRecording(const std::vector<TakeTarget>& targets, double punchInBeat);
    // As above, inside a punch range (docs/timeline/punch.md).
    void startRecording(const std::vector<TakeTarget>& targets, double punchInBeat, const PunchWindow& punch);

    // Message thread (or any thread — see the class comment: this is the one piece of "message-
    // thread-only" bookkeeping a caller also needs to read live, to know when a count-in pre-roll is
    // over). Mirrors whatever punchInBeat startRecording() was last called with.
    double getPunchInBeat() const noexcept { return punchInBeat_.load(std::memory_order_relaxed); }

    // Disarms recording, drains the ring, and — if anything was captured — commits ONE new clip on
    // the armed track as a single undo step via undo.recordTimelineChange(). Returns false (and
    // commits nothing) if no events were captured, mirroring recordTimelineChange's own "no-op
    // commits nothing" contract.
    bool stopAndCommit(TimelineDoc& doc, AppUndoManager& undo);

    // True if the ring overflowed since the last startRecording() — the take is still committed,
    // just truncated. Surfaced by the caller as a dropped-take warning.
    bool hadOverrun() const noexcept { return overrunFlag.load(std::memory_order_relaxed); }

    // Message-thread probe for "is a take currently armed?" — MainComponent's 10 Hz poll
    // uses this to detect a transport stop happening WHILE recording (Space/Stop rather than the
    // record button itself) and route it through the same stopAndCommit path. Safe from the
    // message thread: it only ever reads its own atomic, which the message thread itself writes
    // (startRecording/stopAndCommit); the audio thread never writes `recording` from here.
    bool isRecording() const noexcept { return recording.load(std::memory_order_relaxed); }

    void drainLive(); // message thread, while recording: moves what was captured so far into the take

    std::vector<TakeClip> livePreview() const; // message thread: the clips stopAndCommit would make now

private:
    struct Event {
        int target = 0;
        double beat = 0.0;
        double loopEndBeat = 0.0;
        int pass = 0; // loop passes since the take began
        int pitch = 0;
        int velocity = 0;
        int channel = 1;
        bool isNoteOn = false;
    };

    std::atomic<bool> recording{false};
    std::atomic<bool> overrunFlag{false};

    // SPSC ring: audio thread writes (captureBlock), message thread reads (stopAndCommit). A
    // synth::SpscRing, pre-allocated: TSan-clean, unlike juce::AbstractFifo.
    SpscRing<Event> ring{kRingCapacity};

    enum class Timing { AsPlayed, OnTheGrid };
    void captureNote(int source, const std::uint8_t* bytes, int samplePosition, const BlockTimeInfo& info,
                     Timing timing = Timing::AsPlayed) noexcept;
    bool captures(const BlockTimeInfo& info) const noexcept;
    bool hasTargetOn(int source) const noexcept;
    void pushEvent(const Event& event) noexcept;

    // Message-thread-only: each target's track, set by startRecording and read by stopAndCommit.
    std::array<TrackId, kMaxTargets> targetTracks_;
    // Each target's filter, read by the audio thread; atomics so a new take never tears one.
    std::array<std::atomic<int>, kMaxTargets> targetSources_{};
    std::array<std::atomic<int>, kMaxTargets> targetChannels_{};
    std::atomic<int> targetCount_{0};
    std::unique_ptr<MidiTakeLog> take_;  // message thread only: the take's events so far
    std::unique_ptr<PunchWindow> punch_; // message thread only: the punch range this take records into (inactive: none)
    bool clipForTarget(int target, const TakePosition& stopAt, TakeClip& out) const;
    std::atomic<int> pass_{0};              // audio thread: loop wraps seen since startRecording
    std::atomic<bool> punchReached_{false}; // audio thread: an earlier block of this take reached the punch
    void pushPosition(const BlockTimeInfo& info) noexcept;
    bool movedAway(const BlockTimeInfo& info) const noexcept; // audio thread: a take that ends at a jump has met one
    std::atomic<bool> endsAtJump_{false};                     // set by startRecording, read by the audio thread
    std::atomic<double> nextBeat_{-1.0}; // audio thread: where the next block starts; below 0: unknown

    // Written by startRecording() (message thread), read by BOTH stopAndCommit() (message
    // thread, informational) and captureBlock() (audio thread, the actual pre-roll filter) — a
    // relaxed atomic double, the same cross-thread-signal-value convention TransportService's
    // simpler settings (masterMuted_, transportEnabled_) use, rather than the full seqlock its own
    // multi-field PositionSnapshot needs.
    std::atomic<double> punchInBeat_{0.0};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiRecorder)
};

} // namespace synth
