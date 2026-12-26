#include "TempoLanePoints.h"

#include "Transport/TempoMap.h"
#include "Transport/TransportService.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace synth::ui {

namespace {
constexpr int kHold = static_cast<int>(synth::BreakpointCurve::Hold);
constexpr int kLinear = static_cast<int>(synth::BreakpointCurve::Linear);
constexpr double kRangeRoomBpm = 20.0;
constexpr double kRangeStepBpm = 20.0;
// The range most songs never leave. It stays put while tempos are edited and undone inside it, so the curve's scale
// never jumps and every undo and redo glides the points (the lane is rebuilt only when its range changes).
constexpr double kUsualLowBpm = 40.0;
constexpr double kUsualHighBpm = 200.0;

// The bar line nearest `beat`; bar lines move only with the meter, so a tempo edit never moves them.
int nearestBar(const synth::TempoMapData& map, double beat) {
    const auto bar = std::max<std::int64_t>(0, map.barAtBeat(std::max(0.0, beat)));
    const double here = map.beatOfBar(bar);
    const double next = map.beatOfBar(bar + 1);
    const auto nearest = beat - here <= next - beat ? bar : bar + 1;
    return (int)std::min<std::int64_t>(nearest, synth::kMaxTempoChangeBar);
}

double clampBpm(double bpm) { return std::clamp(bpm, TransportService::kMinBpm, TransportService::kMaxBpm); }
} // namespace

std::vector<synth::AutomationLane::Breakpoint> tempoLanePoints(const synth::TransportDoc& doc,
                                                               const synth::TempoMapData& map) {
    std::vector<synth::AutomationLane::Breakpoint> points{{0.0, doc.bpm, 0.0f, kHold}};
    for (int i = 0; i < doc.changes.count; ++i) {
        const auto& change = doc.changes.items[(std::size_t)i];
        if (change.bpm <= 0.0)
            continue;
        // A segment's curve sits on its left point: Linear there is a ramp into this change.
        if (change.ramp)
            points.back().curve = kLinear;
        points.push_back({map.beatOfBar(change.bar), change.bpm, 0.0f, kHold});
    }
    return points;
}

// Bezier counts as a ramp (tempo ramps are always straight) and Jump as a jump: the lane reloads what the song plays.
std::optional<synth::TransportDoc> tempoFromLanePoints(const std::vector<synth::AutomationLane::Breakpoint>& points,
                                                       const synth::TransportDoc& current,
                                                       const synth::TempoMapData& map) {
    if (points.empty())
        return current;
    struct Tempo {
        double bpm;
        bool ramp;
    };
    std::map<int, Tempo> byBar;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const int curveBefore = i > 0 ? points[i - 1].curve : kHold;
        const bool ramp = curveBefore == kLinear || curveBefore == static_cast<int>(synth::BreakpointCurve::Bezier);
        byBar[nearestBar(map, points[i].beat)] = {clampBpm(points[i].value), ramp};
    }

    auto out = current;
    // The tempo before the first point holds the first point's value, so that is bar 1's.
    out.bpm = byBar.count(0) != 0 ? byBar.at(0).bpm : byBar.begin()->second.bpm;
    synth::TempoChangeList changes;
    for (int i = 0; i < current.changes.count; ++i) {
        auto meter = current.changes.items[(std::size_t)i];
        if (meter.numerator <= 0)
            continue;
        meter.bpm = 0.0;
        meter.ramp = false;
        changes.put(meter);
    }
    for (const auto& [bar, tempo] : byBar) {
        if (bar == 0)
            continue;
        synth::TempoChange change;
        if (const auto* meter = changes.atBar(bar))
            change = *meter;
        change.bar = bar;
        change.bpm = tempo.bpm;
        change.ramp = tempo.ramp;
        if (!changes.put(change))
            return std::nullopt;
    }
    if (!synth::isValidTempoChangeList(changes))
        return std::nullopt;
    out.changes = changes;
    return out;
}

std::pair<double, double> tempoLaneRange(const synth::TransportDoc& doc) {
    double lo = doc.bpm;
    double hi = doc.bpm;
    for (int i = 0; i < doc.changes.count; ++i)
        if (const double bpm = doc.changes.items[(std::size_t)i].bpm; bpm > 0.0) {
            lo = std::min(lo, bpm);
            hi = std::max(hi, bpm);
        }
    const double low = std::min(kUsualLowBpm, std::floor((lo - kRangeRoomBpm) / kRangeStepBpm) * kRangeStepBpm);
    const double high = std::max(kUsualHighBpm, std::ceil((hi + kRangeRoomBpm) / kRangeStepBpm) * kRangeStepBpm);
    return {std::max(TransportService::kMinBpm, low), std::min(TransportService::kMaxBpm, high)};
}

} // namespace synth::ui
