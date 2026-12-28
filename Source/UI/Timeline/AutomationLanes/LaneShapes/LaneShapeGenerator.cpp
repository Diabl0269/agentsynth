#include "LaneShapeGenerator.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace synth::ui {

namespace {

constexpr double kTwoPi = 6.283185307179586;
constexpr double kBeatEpsilon = 1e-9;
constexpr int kLinear = static_cast<int>(synth::BreakpointCurve::Linear);
constexpr int kHold = static_cast<int>(synth::BreakpointCurve::Hold);

// One breakpoint of a cycle: where in the cycle (0..1, or an absolute beat offset back from the end for
// the saw's top) and what it holds.
struct CyclePoint {
    double fraction = 0.0;
    double value = 0.0;
    int curve = kLinear;
    double beatsBeforeEnd = 0.0; // > 0: placed this far before the cycle's end instead of at `fraction`
};

// A formula's cycle. Where its end differs from its start, the end is the saw's: a held point just before the next
// cycle.
std::vector<CyclePoint> formulaCyclePoints(const synth::LfoCustomWave& wave, double cycleBeats, double lo, double hi) {
    std::vector<CyclePoint> points;
    const bool jumps = std::abs(wave.points.back().y - wave.points.front().y) > 1e-4f;
    const double drop = jumps ? sawDropBeats(cycleBeats) : 0.0;
    // A step inside the cycle is two points at one place, and beats are unique on a lane: the first one holds its
    // value from just before, like the saw's top.
    const double stepDrop = sawDropBeats(cycleBeats);
    for (size_t i = 0; i < wave.points.size(); ++i) {
        const auto& p = wave.points[i];
        const double beat = (double)p.x * cycleBeats, value = lo + (hi - lo) * (double)p.y;
        const bool steps = i + 1 < wave.points.size() && wave.points[i + 1].x == p.x;
        if (steps && beat > stepDrop && (i == 0 || (double)wave.points[i - 1].x * cycleBeats < beat - stepDrop))
            points.push_back({1.0, value, kHold, cycleBeats - beat + stepDrop});
        else if (!steps && beat < cycleBeats - drop)
            points.push_back({(double)p.x, value, kLinear, 0.0});
    }
    if (jumps)
        points.push_back({1.0, lo + (hi - lo) * (double)wave.points.back().y, kHold, drop});
    return points;
}

std::vector<CyclePoint> cyclePointsFor(DrawShape shape, double cycleBeats, double lo, double hi, int sinePointsPerCycle,
                                       const synth::LfoCustomWave& formula) {
    std::vector<CyclePoint> points;
    switch (shape) {
    case DrawShape::Sine: {
        // Starts at the middle going up: phase 0 of sin().
        const double mid = (lo + hi) * 0.5;
        const double amp = (hi - lo) * 0.5;
        for (int k = 0; k < sinePointsPerCycle; ++k) {
            const double f = (double)k / (double)sinePointsPerCycle;
            points.push_back({f, mid + amp * std::sin(kTwoPi * f), kLinear, 0.0});
        }
        break;
    }
    case DrawShape::Triangle:
        points.push_back({0.0, lo, kLinear, 0.0});
        points.push_back({0.5, hi, kLinear, 0.0});
        break;
    case DrawShape::Saw:
        // Beats are unique on a lane, so the drop can't be two points on one beat: the top point holds
        // its value for the last sliver of the cycle and the next cycle's start is the bottom.
        points.push_back({0.0, lo, kLinear, 0.0});
        points.push_back({1.0, hi, kHold, sawDropBeats(cycleBeats)});
        break;
    case DrawShape::Square:
        points.push_back({0.0, hi, kHold, 0.0});
        points.push_back({0.5, lo, kHold, 0.0});
        break;
    case DrawShape::Formula:
        return formulaCyclePoints(formula, cycleBeats, lo, hi);
    case DrawShape::Free:
    case DrawShape::Line:
    case DrawShape::Noise: // not one cycle repeated: generateNoisePoints()
    case DrawShape::Steps:
        break;
    }
    return points;
}

// The shape's value approaching `phase` from the left (phase 1 = the end of a whole cycle), which is
// what the closing point at the span's end must hold so the last stretch reads as the shape.
double valueBefore(DrawShape shape, double phase, double lo, double hi, const synth::LfoCustomWave& formula) {
    switch (shape) {
    case DrawShape::Sine:
        return (lo + hi) * 0.5 + (hi - lo) * 0.5 * std::sin(kTwoPi * phase);
    case DrawShape::Triangle:
        return phase <= 0.5 ? lo + (hi - lo) * 2.0 * phase : hi - (hi - lo) * 2.0 * (phase - 0.5);
    case DrawShape::Saw:
        return lo + (hi - lo) * phase;
    case DrawShape::Square:
        return phase <= 0.5 ? hi : lo;
    case DrawShape::Formula:
        return lo + (hi - lo) * (double)(phase >= 1.0 ? formula.points.back().y : formula.evaluate((float)phase));
    case DrawShape::Free:
    case DrawShape::Line:
    case DrawShape::Noise:
    case DrawShape::Steps:
        break;
    }
    return lo;
}

bool validSpan(DrawShape shape, double startBeat, double endBeat, double cycleBeats,
               const synth::LfoCustomWave& formula) {
    return isPeriodicShape(shape) && (shape != DrawShape::Formula || formula.points.size() >= 2) &&
           std::isfinite(startBeat) && std::isfinite(endBeat) && std::isfinite(cycleBeats) && cycleBeats > 0.0 &&
           endBeat - startBeat > kBeatEpsilon;
}

// Where step `step` of a smoothed Noise stroke is `fraction` of the way through itself: it eases (smoothstep, so no
// overshoot) from the step before it over the first `smooth` of the step, then holds. Step 0 has nothing to ease from.
double noiseValueAt(const NoiseStroke& noise, long long step, double fraction, double lo, double hi) {
    const double to = noiseStepValue(noise.seed, step);
    const double from = step > 0 ? noiseStepValue(noise.seed, step - 1) : to;
    const double smooth = juce::jlimit(0.0, 1.0, noise.smooth);
    const double x = smooth > 0.0 ? juce::jlimit(0.0, 1.0, fraction / smooth) : 1.0;
    const double eased = x * x * (3.0 - 2.0 * x);
    return lo + (hi - lo) * (from + (to - from) * eased);
}

std::vector<synth::AutomationLane::Breakpoint> generateNoisePoints(double startBeat, double endBeat, double stepBeats,
                                                                   double lo, double hi, const NoiseStroke& noise) {
    std::vector<synth::AutomationLane::Breakpoint> out;
    const double smooth = juce::jlimit(0.0, 1.0, noise.smooth);
    long long last = 0;
    for (long long k = 0;; ++k) {
        const double stepStart = startBeat + (double)k * stepBeats;
        if (stepStart >= endBeat - kBeatEpsilon)
            break;
        last = k;
        if (smooth <= 0.0) {
            out.push_back({stepStart, noiseValueAt(noise, k, 0.0, lo, hi), 0.0f, kHold});
            continue;
        }
        // A ramp that fills the step ends where the next step's first point sits, so it is left to that one.
        const int points = smooth < 1.0 ? kNoiseRampPoints + 1 : kNoiseRampPoints;
        for (int j = 0; j < points; ++j) {
            const double fraction = smooth * (double)j / (double)kNoiseRampPoints;
            const double beat = stepStart + fraction * stepBeats;
            if (beat >= endBeat - kBeatEpsilon)
                break;
            out.push_back({beat, noiseValueAt(noise, k, fraction, lo, hi), 0.0f, kLinear});
        }
    }
    const double phase = (endBeat - (startBeat + (double)last * stepBeats)) / stepBeats;
    out.push_back({endBeat, noiseValueAt(noise, last, phase, lo, hi), 0.0f, kLinear});
    return out;
}

} // namespace

// SplitMix64 of the seed and the step: a step's value never depends on how many steps the stroke has.
double noiseStepValue(std::uint64_t seed, long long step) noexcept {
    std::uint64_t z = seed + (static_cast<std::uint64_t>(step) + 1u) * 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) / 9007199254740991.0; // 2^53 - 1: both range ends are reachable
}

double sawDropBeats(double cycleBeats) noexcept { return std::min(cycleBeats * 0.01, 1.0 / 960.0); }

long long estimateShapePointCount(DrawShape shape, double startBeat, double endBeat, double cycleBeats,
                                  int sinePointsPerCycle, double noiseSmooth, const synth::LfoCustomWave& formula) {
    if (!validSpan(shape, startBeat, endBeat, cycleBeats, formula))
        return 0;
    const double cycles = std::ceil((endBeat - startBeat) / cycleBeats - kBeatEpsilon);
    if (!std::isfinite(cycles) || cycles > 1e12)
        return std::numeric_limits<long long>::max();
    long long perCycle = shape == DrawShape::Sine ? std::max(1, sinePointsPerCycle) : 2;
    if (shape == DrawShape::Noise)
        perCycle = noiseSmooth > 0.0 ? kNoiseRampPoints + 1 : 1;
    if (shape == DrawShape::Formula)
        perCycle = (long long)formula.points.size();
    return (long long)cycles * perCycle + 1;
}

std::vector<synth::AutomationLane::Breakpoint> generateShapePoints(DrawShape shape, double startBeat, double endBeat,
                                                                   double cycleBeats, double lo, double hi,
                                                                   int sinePointsPerCycle, NoiseStroke noise,
                                                                   const synth::LfoCustomWave& formula) {
    std::vector<synth::AutomationLane::Breakpoint> out;
    if (!validSpan(shape, startBeat, endBeat, cycleBeats, formula))
        return out;
    if (shape == DrawShape::Noise)
        return generateNoisePoints(startBeat, endBeat, cycleBeats, lo, hi, noise);

    const auto cycle = cyclePointsFor(shape, cycleBeats, lo, hi, std::max(1, sinePointsPerCycle), formula);
    for (long long k = 0;; ++k) {
        const double cycleStart = startBeat + (double)k * cycleBeats;
        if (cycleStart >= endBeat - kBeatEpsilon)
            break;
        for (const auto& p : cycle) {
            const double beat = p.beatsBeforeEnd > 0.0 ? cycleStart + cycleBeats - p.beatsBeforeEnd
                                                       : cycleStart + p.fraction * cycleBeats;
            if (beat >= endBeat - kBeatEpsilon)
                break;
            out.push_back({beat, p.value, 0.0f, p.curve});
        }
    }

    double phase = std::fmod((endBeat - startBeat) / cycleBeats, 1.0);
    if (phase < kBeatEpsilon)
        phase = 1.0; // a whole number of cycles: the end is the close of the last one
    out.push_back({endBeat, valueBefore(shape, phase, lo, hi, formula), 0.0f, kLinear});
    return out;
}

} // namespace synth::ui
