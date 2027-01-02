#pragma once

// Where a block sits on the transport, for a module that plays notes against it: whether it carries on from the block
// before, and which sample a beat falls on. One set of rules, so two modules never place the same beat a sample apart.

#include "Transport/BlockTimeInfo.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace synth {

/** The transport sample of `beat`: through its tempo map, or at one tempo for a hand-built block with none. */
inline std::int64_t transportSampleOfBeat(double beat, const BlockTimeInfo& info) noexcept {
    if (info.tempoMap != nullptr && info.tempoMap->hasTempoChanges())
        return (std::int64_t)std::llround(info.tempoMap->secondsFromBeat(beat) * info.sampleRate);
    return (info.bpm > 0.0) ? (std::int64_t)std::llround(beat * 60.0 * info.sampleRate / info.bpm) : 0;
}

/** Where the NEXT block will start, mirroring TransportService::tick()'s loop fold exactly (same inputs, all of them
    published in BlockTimeInfo, and the same rounding), so a loop wrap is never read as a locate. */
inline std::int64_t predictNextBlockStart(const BlockTimeInfo& info) noexcept {
    if (!info.playing || info.numSamples <= 0)
        return info.blockStartSample; // a stopped transport republishes the same position
    if (info.nextStartSample >= 0)
        return info.nextStartSample;

    std::int64_t endSample = info.blockStartSample + info.numSamples;
    if (info.looping && info.loopEndPpq > info.loopStartPpq) {
        const std::int64_t loopStartSample = transportSampleOfBeat(info.loopStartPpq, info);
        const std::int64_t loopEndSample = transportSampleOfBeat(info.loopEndPpq, info);
        const std::int64_t loopLength = std::max<std::int64_t>(1, loopEndSample - loopStartSample);
        // Wrap only when the block crosses the loop end from INSIDE the loop; a locate past the
        // end just plays on. The modulo is what folds a loop shorter than the block.
        if (info.blockStartSample < loopEndSample && endSample >= loopEndSample)
            endSample = loopStartSample + (endSample - loopEndSample) % loopLength;
    }
    return endSample;
}

/** Beat -> block-relative sample offset, clamped into [baseOffset, lastSample]. The clamp on the beat distance keeps
    llround away from an out-of-range double (a locate plus a tempo change can make it astronomically large). */
inline int blockOffsetOfBeat(double beat, double rangeStart, double beatsPerSample, int baseOffset,
                             int lastSample) noexcept {
    const double rel = std::clamp((beat - rangeStart) / beatsPerSample, -1.0e9, 1.0e9);
    const std::int64_t offset = (std::int64_t)baseOffset + std::llround(rel);
    return (int)std::clamp<std::int64_t>(offset, baseOffset, std::max(baseOffset, lastSample));
}

} // namespace synth
