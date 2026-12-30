#pragma once

#include "TempoMap.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

// Concern: which bars a span of beats covers, as the timeline ruler numbers them: through every time signature
// change of `map`, and in 4/4 when `map` is null; and how a position in a bar is worded. Message thread.
namespace synth::bars {

// A beat this close to a bar line is on it.
inline constexpr double kOnLine = 1.0e-6;

inline const TempoMapData& orFourFour(const TempoMapData* map) {
    static const TempoMapData fourFour;
    return map != nullptr ? *map : fourFour;
}

/** The number, counted from 1, of the bar holding `beat`. */
inline std::int64_t numberAt(const TempoMapData* map, double beat) {
    return orFourFour(map).barAtBeat(beat + kOnLine) + 1;
}

/** The number of the bar holding the last beat of [start, end); never before the bar `start` is in. */
inline std::int64_t lastNumber(const TempoMapData* map, double start, double end) {
    return std::max(numberAt(map, start), orFourFour(map).barAtBeat(end - kOnLine) + 1);
}

/** The first beat of the bar holding `beat`. */
inline double startOfBarAt(const TempoMapData* map, double beat) {
    return orFourFour(map).beatOfBar(numberAt(map, beat) - 1);
}

/** The bar line that closes [start, end): `end` itself when it is on one. */
inline double endOfBarsCovering(const TempoMapData* map, double start, double end) {
    return orFourFour(map).beatOfBar(lastNumber(map, start, end));
}

/** `beat` as bar.beat, both from 1: "3" on bar 3's line, "3.2" from its second beat. With `ticks` (960 to the beat) a
 *  position between two beats adds them, as the transport readout does: "3.2.480". */
inline juce::String positionText(const TempoMapData& map, double beat, bool ticks) {
    const auto bar = map.barAtBeat(beat);
    const double into = beat - map.beatOfBar(bar);
    juce::String text(bar + 1);
    if (!ticks)
        return into > kOnLine ? text + "." + juce::String(1 + (int)std::floor(into + kOnLine)) : text;
    constexpr int kTicks = 960;
    const int last = (int)std::lround(map.segmentAtBar(bar).beatsPerBar() * kTicks) - 1;
    const int tick = std::clamp((int)std::lround(into * kTicks), 0, last);
    if (into <= kOnLine)
        return text;
    text << "." << juce::String(1 + tick / kTicks);
    if (tick % kTicks != 0)
        text << "." << juce::String(tick % kTicks).paddedLeft('0', 3);
    return text;
}

} // namespace synth::bars
