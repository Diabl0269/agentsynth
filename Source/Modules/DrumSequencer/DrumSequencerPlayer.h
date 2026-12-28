// Plays the Drum Sequencer's tables along a beat clock. Audio thread only; never allocates.
#pragma once

#include "DrumSequencerBank.h"
#include "Modules/Sequencer/SequencerClock.h"
#include <array>
#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>

namespace synth {

/** The whole-beat controls at one sample, cables included. */
struct DrumSequencerControls {
    double density = 0.5;
    double chance = 1.0;
    double variation = 0.0;
    double swing = 0.0; ///< 0..1, on top of the swing drawn in the pattern
    int pattern = 0;    ///< 0-based pick
};

/** Reads the controls at a sample of the current block. */
class DrumSequencerControlReader {
public:
    virtual ~DrumSequencerControlReader() = default;
    virtual DrumSequencerControls at(int sample) const noexcept = 0;
};

/** The transport loop as the player needs it; all zero when running free. */
struct DrumSequencerLoop {
    double lengthBeats = 0.0;
    bool wrapsAtBlockEnd = false; ///< BlockTimeInfo::wrapsAtBlockEnd
};

/** Decides each hit once, when the playhead reaches it: Density, Chance, Variation and Swing are read on that sample
 *  and the hit's events then wait in a fixed list, so a control that moves can neither repeat nor split a hit. */
class DrumSequencerPlayer {
public:
    static constexpr int kMaxHeld = 128;
    static constexpr int kMaxPending = 1024;

    /** `clock` counts beats. Every note-on written is matched by a note-off here or in a later call. */
    void render(const SequencerClockBlock& clock, const DrumSequencerLoop& loop, const DrumSequencerTables& tables,
                const DrumSequencerControlReader& controls, juce::MidiBuffer& midi, int numSamples) noexcept;
    /** Releases every held note at `sample` and forgets what was still to come. */
    void flush(juce::MidiBuffer& midi, int sample = 0) noexcept;
    /** flush() at sample 0, and the next block starts over from the picked pattern, pass 0. */
    void stop(juce::MidiBuffer& midi) noexcept;
    /** Call when new tables were adopted: the position and the notes already decided stay as they are. */
    void tablesChanged() noexcept { rebase_ = true; }

    int pattern() const noexcept { return pattern_; }
    /** The pass Chance, conditions and Variation roll on; keeps counting through the transport's loop. */
    std::int64_t pass() const noexcept { return pass_ + wraps_ * passesPerLoop_; }
    /** Beats into the pattern at the end of the last block. */
    double beatInPattern() const noexcept { return reached_ - passStart_; }
    int heldNotes() const noexcept { return numHeld_; }

private:
    struct Note {
        double start = 0.0, end = 0.0; // clock beats
        int pitch = 0, velocity = 0, channel = 1;
    };
    // Where a clock segment sits in the block.
    struct Range {
        double start, beatsPerSample;
        int offset, lastSample;
        int sampleOf(double beat) const noexcept;
    };

    void startAt(const SequencerSegment& segment, int pick, const DrumSequencerTables& tables,
                 double loopBeats) noexcept;
    void setPass(std::int64_t pass, double length) noexcept;
    void rebase(const DrumSequencerTables& tables, double loopBeats) noexcept;
    void renderSegment(const SequencerSegment& segment, const DrumSequencerTables& tables, double loopBeats,
                       const DrumSequencerControlReader& controls, juce::MidiBuffer& midi, int lastSample) noexcept;
    void decide(const DrumCandidateHit& hit, const DrumSequencerTables& tables, const Range& range,
                const DrumSequencerControlReader& controls) noexcept;
    void addPending(const Note& note) noexcept;
    void emitUntil(double end, const Range& range, juce::MidiBuffer& midi) noexcept;

    std::array<Note, kMaxHeld> held_{};
    std::array<Note, kMaxPending> pending_{}; // sorted by start
    int numHeld_ = 0;
    int numPending_ = 0;

    int pattern_ = 0;
    double origin_ = 0.0; // the clock beat this pattern counts its passes from
    std::int64_t pass_ = 0;
    double passStart_ = 0.0;
    std::size_t nextHit_ = 0;
    double startedAt_ = 0.0; // events before this beat are over: playback jumped in after them
    double reached_ = 0.0;
    std::int64_t wraps_ = 0; // transport loop wraps since the last start or locate
    std::int64_t passesPerLoop_ = 0;
    bool foldedAtBlockEnd_ = false;
    bool rebase_ = false;
};

} // namespace synth
