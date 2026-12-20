#pragma once

#include "Transport/BlockTimeInfo.h"
#include <array>
#include <cstdint>

namespace synth {

/** One byte-sized message of the MIDI clock stream, placed at a sample inside the block that made it. */
struct MidiClockEvent {
    int sampleOffset = 0; // from sample 0 of the block handed to generate()
    std::uint8_t data[3] = {0, 0, 0};
    std::uint8_t size = 1;
};

/**
 * Turns the transport's blocks into the MIDI clock a hardware synth follows: 24 clocks per quarter note (0xF8) while
 * playing, and on every discontinuity -- Play, a locate during playback, a loop wrap -- the announcement that puts the
 * synth at the right place: Start (0xFA) when the position is the song's start, else Song Position Pointer (0xF2, in
 * sixteenths) followed by Continue (0xFB). Stop (0xFC) on the block where playback ends.
 *
 * A clock sits on every 1/24 of a beat, so it follows the tempo, tempo changes and loops by construction: the sample
 * of a clock is its beat's distance from the block start divided by the block's beats per sample. Pure and allocation
 * free, one instance per consumer; the audio thread owns it (a unit test may drive it from any single thread).
 */
class MidiClockGenerator {
public:
    /** The most events one block can yield; generous for the slowest buffers at the fastest tempos. */
    static constexpr int kMaxEventsPerBlock = 96;
    static constexpr int kClocksPerBeat = 24;
    static constexpr int kClocksPerSongPositionStep = 6; // a Song Position Pointer unit is a sixteenth note

    /** The next playing block announces its position again (a port was just switched on mid-song). */
    void resync() noexcept { announce_ = true; }

    /** Forgets everything, as at a device (re)start. */
    void reset() noexcept {
        playing_ = false;
        announce_ = true;
    }

    /** Fills `out` (capacity `capacity`) with the block's events in time order; returns how many. */
    int generate(const BlockTimeInfo& block, MidiClockEvent* out, int capacity) noexcept;

    /** The Song Position Pointer value (sixteenths) for a position in beats, rounded to the clock the stream resumes
     * on. */
    static int songPositionFor(double beat) noexcept;

private:
    struct Writer;

    bool playing_ = false;
    bool announce_ = true;
    double expectedBeat_ = 0.0;
};

} // namespace synth
