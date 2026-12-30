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

using Points = std::vector<synth::AutomationLane::Breakpoint>;

double clampBpm(double bpm) { return std::clamp(bpm, TransportService::kMinBpm, TransportService::kMaxBpm); }

// A song always has a tempo at its start, so a first point moved in time goes back there instead of leaving bar 1's
// tempo behind as a second point. Beat 0 without a point and with a point somewhere new is that move (the earliest new
// one: it may have passed a neighbour); with nothing new it was deleted.
Points withFirstPointAtStart(Points points, const synth::TransportDoc& current, const synth::TempoMapData& map) {
    if (sameTempoBeat(points.front().beat, 0.0))
        return points;
    const auto before = tempoLanePoints(current, map);
    const auto moved = std::find_if(points.begin(), points.end(), [&](const auto& p) {
        return std::none_of(before.begin(), before.end(), [&](const auto& b) { return sameTempoBeat(b.beat, p.beat); });
    });
    if (moved == points.end())
        return points;
    moved->beat = 0.0;
    std::stable_sort(points.begin(), points.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
    return points;
}
} // namespace

bool sameTempoBeat(double a, double b) noexcept { return std::abs(a - b) < 0.5 / synth::kTempoTicksPerBeat; }

std::vector<synth::AutomationLane::Breakpoint> tempoLanePoints(const synth::TransportDoc& doc,
                                                               const synth::TempoMapData& map) {
    std::vector<synth::AutomationLane::Breakpoint> points{{0.0, doc.bpm, 0.0f, kHold}};
    for (int i = 0; i < doc.changes.count; ++i) {
        const auto& change = doc.changes.items[(std::size_t)i];
        if (change.bpm <= 0.0)
            continue;
        const double beat = map.beatOf(change.position());
        // Two offsets past the end of a shortened bar play as the later one alone.
        if (points.size() > 1 && points.back().beat == beat)
            points.pop_back();
        // A segment's curve sits on its left point: Linear there is a ramp into this change.
        points.back().curve = change.ramp ? kLinear : kHold;
        points.push_back({beat, change.bpm, 0.0f, kHold});
    }
    return points;
}

// A point still where the song's own change plays keeps that change's stored position, with any it hides: an offset
// held back by a shortened bar comes back when the bar does. Bezier counts as a ramp (tempo ramps are always straight)
// and Jump as a jump: the lane reloads what the song plays.
std::optional<synth::TransportDoc> tempoFromLanePoints(const std::vector<synth::AutomationLane::Breakpoint>& drawn,
                                                       const synth::TransportDoc& current,
                                                       const synth::TempoMapData& map) {
    if (drawn.empty())
        return current;
    const auto points = withFirstPointAtStart(drawn, current, map);
    std::map<synth::TempoPosition, synth::TempoChange> tempos;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const int curveBefore = i > 0 ? points[i - 1].curve : kHold;
        const bool ramp = curveBefore == kLinear || curveBefore == static_cast<int>(synth::BreakpointCurve::Bezier);
        auto position = map.positionOf(points[i].beat);
        for (int c = 0; c < current.changes.count; ++c) {
            const auto& change = current.changes.items[(std::size_t)c];
            if (change.bpm <= 0.0 || !sameTempoBeat(map.beatOf(change.position()), points[i].beat))
                continue;
            position = change.position();
            tempos[position] = change;
        }
        auto& tempo = tempos[position];
        tempo.bar = position.bar;
        tempo.offset = position.offsetBeats();
        tempo.bpm = clampBpm(points[i].value);
        tempo.ramp = ramp;
    }

    auto out = current;
    // The tempo before the first point holds the first point's value, so that is bar 1's.
    out.bpm = tempos.begin()->second.bpm;
    synth::TempoChangeList changes;
    for (int i = 0; i < current.changes.count; ++i) {
        auto meter = current.changes.items[(std::size_t)i];
        if (meter.numerator <= 0)
            continue;
        meter.bpm = 0.0;
        meter.ramp = false;
        changes.put(meter);
    }
    for (const auto& [position, tempo] : tempos) {
        if (position == synth::TempoPosition())
            continue;
        auto change = tempo;
        const auto* meter = changes.at(position);
        change.numerator = meter != nullptr ? meter->numerator : 0;
        change.denominator = meter != nullptr ? meter->denominator : 0;
        if (!changes.put(change))
            return std::nullopt;
    }
    if (!synth::isValidTempoChangeList(changes))
        return current;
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
