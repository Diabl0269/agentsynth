// Concern: the pure math behind "Create custom LFO" -- see CustomLfoFromRange.h.
#include "UI/Timeline/AutomationLanes/LaneShapes/CustomLfoFromRange.h"

#include "Modules/LfoRateDivisions.h"
#include "Timeline/AutomationKernel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/CustomLfoWaveFit.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

using Breakpoint = synth::AutomationLane::Breakpoint;
constexpr int kHold = static_cast<int>(synth::BreakpointCurve::Hold);
constexpr int kLinear = static_cast<int>(synth::BreakpointCurve::Linear);

constexpr double kLeftLimit = 1e-9;     // beats: "just before" a beat
constexpr double kBeatTolerance = 1e-9; // beats: two beats this close are the same beat
constexpr double kPinGap = 1e-6;        // beats: the lane's value is pinned this far before the range starts
constexpr double kFlatHeight = 1e-4;    // CV: a range that moves less than this is flat
constexpr double kLevelStep = 0.01;     // the LFO's Level knob moves in steps of this

// The lane's value as playback computes it (the audio kernel, a fresh cursor per read).
struct LaneCurve {
    explicit LaneCurve(const synth::AutomationLane& lane)
        : fallback(lane.range.defaultValue) {
        points.reserve(lane.points.size());
        for (const auto& bp : lane.points)
            points.push_back({bp.beat, bp.value, bp.tension, bp.curve});
    }
    double at(double beat) const {
        AutomationCursor cursor{};
        return AutomationKernel::evaluate(points.data(), (int)points.size(), std::max(0.0, beat), fallback, cursor);
    }
    std::vector<synth::TimelineSnapshot::Point> points;
    double fallback;
};

// The range in the parameter's own units: its two ends and both sides of every breakpoint inside, with the lowest and
// highest the curve reaches there (its segments never overshoot their breakpoints).
struct RangeValues {
    double startValue = 0.0;
    double endValue = 0.0;
    std::vector<LaneBreak> breaks; // values, not yet heights
    double low = 0.0;
    double high = 0.0;
};

RangeValues readRange(const synth::AutomationLane& lane, const LaneCurve& curve, double start, double end) {
    RangeValues out;
    out.startValue = curve.at(start);
    out.endValue = curve.at(end - kLeftLimit);
    out.low = std::min(out.startValue, out.endValue);
    out.high = std::max(out.startValue, out.endValue);
    for (const auto& bp : lane.points) {
        if (bp.beat <= start + kBeatTolerance || bp.beat >= end - kBeatTolerance)
            continue;
        const LaneBreak br{bp.beat, curve.at(bp.beat - kLeftLimit), curve.at(bp.beat)};
        out.low = std::min({out.low, br.before, br.after});
        out.high = std::max({out.high, br.before, br.after});
        out.breaks.push_back(br);
    }
    return out;
}

// The wave for the range: x in cycles from the range start, y in 0..1 of the drawn move's CV. A range shorter than the
// cycle holds its last value to the cycle's end, so the wave always spans [0, 1].
synth::LfoCustomWave buildWave(const RangeValues& values, const LaneCurve& curve, double start, double end,
                               double divisionBeats, const CvForValue& cvFor, double height) {
    const auto heightOf = [&](double value) { return std::clamp(cvFor(values.low, value) / height, 0.0, 1.0); };
    RangeCurve range;
    range.start = start;
    range.end = end;
    range.startHeight = heightOf(values.startValue);
    range.endHeight = heightOf(values.endValue);
    for (const auto& br : values.breaks)
        range.breaks.push_back({br.beat, heightOf(br.before), heightOf(br.after)});
    range.heightAt = [&](double beat) { return heightOf(curve.at(beat)); };

    const bool needsTail = (end - start) / divisionBeats < 1.0 - 1e-6;
    synth::LfoCustomWave wave;
    for (const auto& p : fitWavePoints(range, synth::LfoCustomWave::kMaxPoints - (needsTail ? 1 : 0))) {
        const double x = std::clamp((p.beat - start) / divisionBeats, 0.0, 1.0);
        wave.points.push_back({(float)x, (float)p.height, p.bend});
    }
    if (needsTail)
        wave.points.push_back({1.0f, wave.points.back().y, 0.0f});
    else
        wave.points.back().x = 1.0f;
    wave.sanitise();
    return wave;
}

// The smallest straight division that holds the range: the triplets and dotted values sit after the straight ones in
// the list, and a drawn range keeps becoming a straight cycle.
int divisionFor(double rangeBeats) {
    const int count = synth::kLfoStraightRateDivisionCount;
    for (int i = 0; i < count; ++i)
        if ((double)synth::lfoRateDivisionBeats(i) >= rangeBeats - 1e-6)
            return i;
    return count - 1;
}

// The lane keeps its value outside [start, end] and plays flat at `base` inside; the point at `end` takes up the
// curve again, in the shape of the segment it sat in. A pin just before `start` keeps a sloped segment arriving at the
// range from bending towards the new flat value.
void planLaneEdit(CustomLfoPlan& plan, const synth::AutomationLane& lane, const LaneCurve& curve, double start,
                  double end) {
    const double pinBeat = start - kPinGap;
    const Breakpoint* before = nullptr; // the last point that stays on the left
    const Breakpoint* sitsIn = nullptr; // the last point strictly before `end`
    const Breakpoint* atEnd = nullptr;  // a point exactly at `end`
    for (const auto& bp : lane.points) {
        if (bp.beat >= pinBeat - kBeatTolerance && bp.beat <= end + kBeatTolerance)
            plan.removeBeats.push_back(bp.beat);
        else if (bp.beat < pinBeat)
            before = &bp;
        if (std::abs(bp.beat - end) <= kBeatTolerance)
            atEnd = &bp;
        else if (bp.beat < end)
            sitsIn = &bp;
    }

    if (pinBeat >= 0.0 && (before == nullptr || before->curve != kHold))
        plan.addPoints.push_back({pinBeat, curve.at(pinBeat), 0.0f, kHold});
    plan.addPoints.push_back({start, plan.baseValue, 0.0f, kHold});
    if (atEnd != nullptr)
        plan.addPoints.push_back(*atEnd);
    else
        plan.addPoints.push_back({end, curve.at(end), sitsIn != nullptr ? sitsIn->tension : 0.0f,
                                  sitsIn != nullptr ? sitsIn->curve : kLinear});
}

void planAmountLane(CustomLfoPlan& plan, double start, double end) {
    if (start > 0.0)
        plan.amountPoints.push_back({0.0, 0.0, 0.0f, kHold});
    plan.amountPoints.push_back({start, 1.0, 0.0f, kHold});
    plan.amountPoints.push_back({end, 0.0, 0.0f, kHold});
}

} // namespace

CustomLfoPlan planCustomLfoFromRange(const synth::AutomationLane& lane, double startBeat, double endBeat,
                                     const CvForValue& cvFor) {
    CustomLfoPlan plan;
    const double length = endBeat - startBeat;
    if (!(startBeat >= 0.0) || !(length > 0.0)) {
        plan.blocker = CustomLfoBlocker::NoRange;
        return plan;
    }
    if (length > kMaxCustomLfoBeats + 1e-9) {
        plan.blocker = CustomLfoBlocker::TooLong;
        return plan;
    }

    plan.divisionIndex = divisionFor(length);
    plan.divisionBeats = (double)synth::lfoRateDivisionBeats(plan.divisionIndex);
    const LaneCurve curve(lane);
    const auto values = readRange(lane, curve, startBeat, endBeat);
    const double height = cvFor(values.low, values.high);
    if (!(height >= kFlatHeight)) {
        plan.blocker = CustomLfoBlocker::Flat;
        return plan;
    }
    auto wave = buildWave(values, curve, startBeat, endBeat, plan.divisionBeats, cvFor, height);

    // The Level knob snaps to its step, so the knob is set to the next step up and the wave is drawn that much lower:
    // level * wave is still the CV the move needs.
    plan.level = std::min(1.0, std::ceil(height / kLevelStep - 1e-6) * kLevelStep);
    const float shrink = (float)std::min(1.0, height / plan.level);
    for (auto& point : wave.points)
        point.y *= shrink;
    plan.wave = std::move(wave);
    plan.baseValue = values.low;
    const double cycles = startBeat / plan.divisionBeats;
    const double fraction = cycles - std::floor(cycles);
    plan.phaseDegrees = fraction < 1e-9 ? 0.0 : (1.0 - fraction) * 360.0;

    planLaneEdit(plan, lane, curve, startBeat, endBeat);
    const auto kept = (long long)lane.points.size() - (long long)plan.removeBeats.size();
    if (kept + (long long)plan.addPoints.size() > synth::TimelineDoc::kMaxBreakpointsPerLane) {
        plan.blocker = CustomLfoBlocker::LaneFull;
        return plan;
    }
    planAmountLane(plan, startBeat, endBeat);
    plan.blocker = CustomLfoBlocker::None;
    return plan;
}

juce::String customLfoMenuText(CustomLfoBlocker blocker) {
    switch (blocker) {
    case CustomLfoBlocker::None:
        return "Create custom LFO";
    case CustomLfoBlocker::NoRange:
        return "Create custom LFO (select a range first)";
    case CustomLfoBlocker::TooLong:
        return "Create custom LFO (range longer than 8 bars)";
    case CustomLfoBlocker::Flat:
        return "Create custom LFO (range is flat)";
    case CustomLfoBlocker::LaneFull:
        return "Create custom LFO (lane has too many points)";
    }
    return "Create custom LFO";
}

} // namespace synth::ui
