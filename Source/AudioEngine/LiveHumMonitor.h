#pragma once

#include "AudioEngine/MidiInputSources.h"
#include "Music/MusicalScale.h"
#include "Timeline/Melody/LiveHumFollower.h"
#include "Timeline/Melody/PitchTracker.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TransportService.h"
#include "Transport/VoiceNoteTable.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <vector>

namespace synth {

/** The MidiInputSources identifier of a voice track's lane: its hummed notes are recorded from it. */
inline juce::String voiceLaneName(TrackId id) { return "voice:" + juce::String((juce::int64)id.value); }

/**
 * @brief Plays an instrument from a voice: pitch-tracks the device input of every MIDI track that has one.
 *
 * Once per render pass (runPass, audio thread) each voice track the monitor rule says is listening (the same rule an
 * Audio track monitors by) runs its input through a LiveHumFollower. The notes go to the pass's VoiceNoteTable, which
 * the track's Track In node merges, and to the sourced MIDI block on the track's voice lane, so MidiRecorder records
 * them like a keyboard. Whatever stops the voice (disarm, input removed, mode or snap change, track removed) sends its
 * owed note-off in the same pass. At most kMaxSlots voice tracks follow at once. docs/architecture/audio-engine.md.
 *
 * The notes of a RECORDED clip are not the follower's: while a track is armed, the transport plays and recording is
 * engaged, a second PitchTracker with Convert to MIDI's own settings stores the take's pitch frames, and the recorder
 * turns them into notes with the same rules as Convert (framesToMelody) when the take stops.
 *
 * Threads: prepare() message thread with the device stopped; runPass() audio thread; claimTakeFrames() message thread;
 * the rest any thread. A slot's take store (frames, start, tempo) is written only by the audio thread, and only at the
 * start of a take (seqlock `takeSerial`: odd while it resets) and by appending frames beyond the published count
 * `takeCount` (release). The audio thread never touches frames [0, takeCount) again until the next take starts, which
 * needs the transport to roll with recording engaged: after MidiRecorder::stopAndCommit returned on the message thread
 * in every normal flow. A start that races a pending commit is caught by the serial and the copy reports failure.
 */
class LiveHumMonitor {
public:
    static constexpr int kMaxSlots = VoiceNoteTable::kMaxTracks;
    /** Hummed notes needed (seconds of notes held 0.15 s or more) before a key is suggested. */
    static constexpr double kMinKeySeconds = 1.0;

    LiveHumMonitor() = default;

    void prepare(double sampleRate);

    /** Runs this render pass; `inputSampleOffset` is where the pass sits in the device callback. */
    void runPass(const TransportService& transport, MidiInputSources::Block& sourced, int inputSampleOffset,
                 int numSamples) noexcept;

    /** This pass's notes, for TransportService::setVoiceNotesForBlock. */
    const VoiceNoteTable& table() const noexcept { return table_; }

    /** Frames per second of the take frames (the tracker's hop is 10 ms). */
    static constexpr int kTakeFramesPerSecond = 100;
    /** Longest take whose frames are kept, the same cap Convert to MIDI puts on the audio it analyses. */
    static constexpr double kMaxTakeSeconds = 600.0;

    /** The pitch frames of the track's current or last take, in Convert to MIDI's tracker settings. */
    struct TakeFrames {
        std::vector<melody::PitchFrame> frames;
        double startBeat = 0.0;      // the timeline beat of the first analysed sample (the clip window's start)
        double secondsPerBeat = 0.5; // the tempo when the take started
    };
    /** Message thread, at record-on: where the take's clip may start (the punch-in beat) and the round trip an audio
     *  take is shifted back by. The take's frames then start where the audio clip's window starts (its trim), so they
     *  sit on the same sample windows Convert to MIDI reads from the recorded file, and `startBeat` is the clip's. */
    void setTakeAnchor(double punchBeat, int latencySamples) noexcept;
    /** Message thread. Hands out a copy of the frames [0, count) the audio thread published, once per take: false when
     *  the track has no take, it was already handed out, or a new take began while copying. */
    bool claimTakeFrames(TrackId track, TakeFrames& out) const;

    /** The key the track's hummed notes best fit, once enough were sung. */
    std::optional<MusicalScale> suggestedVoiceKey(TrackId track) const;
    /** Forgets the notes the suggestion was built from (takes effect on the next pass). */
    void clearVoiceKeyWeights(TrackId track);
    /** The track's sounding voice pitch, -1 for none. */
    int soundingPitch(TrackId track) const noexcept;
    /** Note-ons and note-offs sent for the track since it was claimed (tests, diagnostics). */
    int noteOnCount(TrackId track) const noexcept;
    int noteOffCount(TrackId track) const noexcept;

private:
    struct Slot {
        melody::LiveHumFollower follower;
        std::atomic<std::int64_t> trackId{0};
        std::atomic<int> sounding{-1};
        std::atomic<int> noteOns{0};
        std::atomic<int> noteOffs{0};
        mutable std::atomic<bool> clearRequested{false}; // set by clearVoiceKeyWeights
        std::array<std::atomic<double>, 12> weights{};
        bool claimed = false;
        bool seen = false;
        bool running = false; // the follower holds audio of a listening track
        // The take store (see the class comment).
        melody::PitchTracker takeTracker;
        std::vector<melody::PitchFrame> takeFrames; // fixed size in prepare(), written by index
        std::vector<melody::PitchFrame> takeScratch;
        std::atomic<std::uint32_t> takeSerial{0};
        std::atomic<int> takeCount{0};
        std::atomic<double> takeStartBeat{0.0};
        std::atomic<double> takeSecondsPerBeat{0.5};
        mutable std::atomic<bool> takeClaimed{false}; // the message thread took this take's frames
        bool takeRunning = false;                     // audio thread: a take is being captured
        std::int64_t takeSkip = 0;                    // audio thread: samples of the take still before the clip window
        int lane = MidiInputSources::kNoSource;
        std::uint32_t snapConfig = 0; // the packed song key when snapping, else 0
        std::uint32_t publishedVersion = 0;
        std::array<std::int8_t, 128> snapTable{};
    };

    Slot* claim(std::int64_t trackId) noexcept;
    const Slot* find(TrackId track) const noexcept;
    void runTrack(Slot& slot, const TimelineSnapshot::TrackInfo& track, const TransportService& transport,
                  MidiInputSources::Block& sourced, int passOffset, int numSamples) noexcept;
    void stop(Slot& slot, MidiInputSources::Block& sourced, int passOffset, VoiceNoteTable::Entry* entry) noexcept;
    void emit(Slot& slot, const melody::LiveNoteEvent* events, int count, MidiInputSources::Block& sourced,
              int passOffset, VoiceNoteTable::Entry* entry) noexcept;
    void publishWeights(Slot& slot) noexcept;
    void captureTake(Slot& slot, const BlockTimeInfo& block, const float* input, int samples, bool capturing) noexcept;

    double sampleRate_ = 48000.0;
    std::atomic<double> anchorPunchBeat_{0.0};
    std::atomic<int> anchorLatencySamples_{0};

    std::array<Slot, kMaxSlots> slots_;
    VoiceNoteTable table_;
    bool prepared_ = false;
};

} // namespace synth
