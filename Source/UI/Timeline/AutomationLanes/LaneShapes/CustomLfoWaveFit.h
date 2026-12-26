#pragma once

#include <functional>
#include <vector>

namespace synth::ui {

// The few-points-and-curves reading of a lane range for "Create custom LFO": which points of the drawn curve the wave
// keeps, and the bend of each stretch between them. Pure math, in heights: 0 is the lowest the drawn move reaches and
// 1 the highest, measured in the CV the LFO has to send. docs/timeline/automation.md#create-custom-lfo-from-a-range

/** A lane breakpoint strictly inside the range: the height just before it and from it on (they differ at a step). */
struct LaneBreak {
    double beat;
    double before;
    double after;
};

struct RangeCurve {
    double start = 0.0; // beats
    double end = 0.0;
    double startHeight = 0.0;
    double endHeight = 0.0;
    std::vector<LaneBreak> breaks;               // in beat order
    std::function<double(double beat)> heightAt; // the curve itself
    bool freehand = false;                       // no breakpoint is a point of its own, however few there are
};

struct WavePoint {
    double beat;
    double height;
    float bend; // of the stretch from this point to the next; 0 on a straight one and on a step
};

/** The wave's points, both range ends included, a step as two points at one beat; never more than `maxPoints`. */
std::vector<WavePoint> fitWavePoints(const RangeCurve& curve, int maxPoints);

} // namespace synth::ui
