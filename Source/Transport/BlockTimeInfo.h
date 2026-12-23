#pragma once

#include <cstdint>
#include <type_traits>

namespace synth {

class TempoMapData;

// Immutable description of one audio block's position on the timeline, computed
// once per callback by TransportService::tick() before the graph runs. Audio-thread
// consumers read it for the duration of that block only; it is POD so publishing a
// copy never allocates.
struct BlockTimeInfo {
    std::int64_t blockStartSample = 0; // transport sample position at sample 0 of the block
    int numSamples = 0;

    double startPpq = 0.0; // beat position at sample 0 of the block
    // Beat position the transport would reach after numSamples with no loop wrap
    // (== startPpq while stopped). When loopWrapSample >= 0 the block actually covers
    // [startPpq, loopEndPpq) for samples [0, loopWrapSample) and continues from
    // loopStartPpq for the remainder.
    double endPpq = 0.0;

    double bpm = 120.0;
    double sampleRate = 44100.0;
    int timeSigNumerator = 4;
    int timeSigDenominator = 4;

    bool playing = false;
    bool looping = false;
    double loopStartPpq = 0.0;
    double loopEndPpq = 0.0;

    // Block-relative sample index at which the position wraps back to loopStartPpq,
    // or -1 if this block doesn't wrap. A wrap landing exactly on the block boundary
    // is reported as -1 (the next block simply starts at loopStartPpq) and sets
    // wrapsAtBlockEnd instead.
    int loopWrapSample = -1;

    // True when the loop end falls exactly at the end of this block: the transport has already
    // folded back to loopStartPpq, so the block covers [startPpq, loopEndPpq) in full and there is
    // no second range. Mutually exclusive with loopWrapSample >= 0.
    bool wrapsAtBlockEnd = false;

    // -- Tempo and meter changes -----------------------------------------------
    // `bpm` is the tempo of the samples before any wrap: exact inside one tempo, and the block's average when a
    // change falls inside it, so startPpq + n * beatsPerSample() still lands on the block's true end.
    // The transport's map, valid for this block only; null in a hand-built block.
    const TempoMapData* tempoMap = nullptr;
    double bpmAfterWrap = 0.0;         // the tempo of the samples after the wrap; 0 = same as bpm
    std::int64_t nextStartSample = -1; // where the next block starts; -1 in a hand-built block
    double nextStartPpq = -1.0;

    double beatsPerSample() const noexcept { return bpm / (60.0 * sampleRate); }
    double bpmFrom(bool afterWrap) const noexcept { return afterWrap && bpmAfterWrap > 0.0 ? bpmAfterWrap : bpm; }
    double beatsPerSampleAfterWrap() const noexcept { return bpmFrom(true) / (60.0 * sampleRate); }
};

static_assert(std::is_trivially_copyable_v<BlockTimeInfo>,
              "BlockTimeInfo is published by copy on the audio path and must stay POD");

} // namespace synth
