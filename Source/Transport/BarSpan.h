#pragma once

#include "TempoMap.h"
#include <algorithm>
#include <cstdint>

// Concern: which bars a span of beats covers, as the timeline ruler numbers them: through every time signature
// change of `map`, and in 4/4 when `map` is null. Message thread.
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

} // namespace synth::bars
