// Concern: the MIDI clock stream (clocks, Start, Continue, Song Position, Stop) derived from the transport's blocks.
#include "Transport/MidiClockGenerator.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {
// A clock whose beat lands within this many clocks of a block edge belongs to the block that starts there, so a clock
// is never sent twice or skipped when two blocks meet (their positions agree to far less than this).
constexpr double kEdgeClocks = 1.0e-4;
// A block that starts within this many beats of where the last one ended continues it.
constexpr double kContinuityBeats = 1.0e-5;

constexpr std::uint8_t kClock = 0xF8;
constexpr std::uint8_t kStart = 0xFA;
constexpr std::uint8_t kContinue = 0xFB;
constexpr std::uint8_t kStop = 0xFC;
constexpr std::uint8_t kSongPosition = 0xF2;

std::int64_t firstClockAtOrAfter(double beat) noexcept {
    return (std::int64_t)std::ceil(beat * MidiClockGenerator::kClocksPerBeat - kEdgeClocks);
}
} // namespace

struct MidiClockGenerator::Writer {
    MidiClockEvent* out;
    int capacity;
    int count = 0;

    void add(int offset, std::uint8_t status, std::uint8_t d1 = 0, std::uint8_t d2 = 0, std::uint8_t size = 1) {
        if (count >= capacity)
            return;
        auto& e = out[count++];
        e.sampleOffset = offset;
        e.data[0] = status;
        e.data[1] = d1;
        e.data[2] = d2;
        e.size = size;
    }
};

int MidiClockGenerator::songPositionFor(double beat) noexcept {
    const auto clock = std::max<std::int64_t>(0, firstClockAtOrAfter(beat));
    return (int)std::min<std::int64_t>(clock / kClocksPerSongPositionStep, 0x3FFF);
}

int MidiClockGenerator::generate(const BlockTimeInfo& block, MidiClockEvent* out, int capacity) noexcept {
    Writer w{out, capacity};
    if (!block.playing || block.numSamples <= 0) {
        if (playing_)
            w.add(0, kStop);
        playing_ = false;
        return w.count;
    }

    // One range per stretch of the block with no jump in it: the whole block, or the part before and the part after a
    // loop wrap.
    struct Range {
        int startSample;
        double startBeat;
        double endBeat;
        double beatsPerSample;
    };
    std::array<Range, 2> ranges{};
    int numRanges = 1;
    const double nextBeat = block.nextStartPpq >= 0.0 ? block.nextStartPpq : block.endPpq;
    if (block.loopWrapSample >= 0) {
        ranges[0] = {0, block.startPpq, block.loopEndPpq, block.beatsPerSample()};
        ranges[1] = {block.loopWrapSample, block.loopStartPpq, nextBeat, block.beatsPerSampleAfterWrap()};
        numRanges = 2;
    } else {
        ranges[0] = {0, block.startPpq, block.endPpq, block.beatsPerSample()};
    }

    for (int r = 0; r < numRanges; ++r) {
        const auto& range = ranges[(std::size_t)r];
        const bool continues = playing_ && !announce_ && std::abs(range.startBeat - expectedBeat_) <= kContinuityBeats;
        const std::int64_t first = firstClockAtOrAfter(range.startBeat);
        if (!continues) {
            if (first <= 0) {
                w.add(range.startSample, kStart);
            } else {
                const int position = songPositionFor(range.startBeat);
                w.add(range.startSample, kSongPosition, (std::uint8_t)(position & 0x7F),
                      (std::uint8_t)((position >> 7) & 0x7F), 3);
                w.add(range.startSample, kContinue);
            }
        }
        const double perSample = range.beatsPerSample > 0.0 ? range.beatsPerSample : 1.0e-9;
        for (std::int64_t k = first; (double)k / kClocksPerBeat < range.endBeat - kEdgeClocks / kClocksPerBeat; ++k) {
            const double beat = (double)k / kClocksPerBeat;
            const int offset = range.startSample + (int)std::lround((beat - range.startBeat) / perSample);
            w.add(std::clamp(offset, range.startSample, block.numSamples - 1), kClock);
        }
        playing_ = true;
        announce_ = false;
        expectedBeat_ = range.endBeat;
    }
    return w.count;
}

} // namespace synth
