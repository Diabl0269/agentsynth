#pragma once

#include <cstdint>

namespace synth {

/** Whole bars, one after another, in which two channels clash. */
struct ClashPlace {
    std::int64_t firstBar = 1, lastBar = 1; // from 1, both included
    double startBeat = 0.0, endBeat = 0.0;  // the bar lines around them
    float frequencyHz = 0.0f;               // where it is strongest in the place
    float strength = 0.0f;                  // 0 to 1, there

    bool operator==(const ClashPlace&) const = default;
};

} // namespace synth
