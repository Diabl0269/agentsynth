#include "Timeline/ControllerLanes.h"

#include "Timeline/AutomationKernel.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr double kCcBeatEpsilon = 1e-9;
// Where the left curve ends when the right clip starts exactly at its end: one beat cannot hold both values.
constexpr double kCcJoinStep = 1.0 / 1024.0;

// The point at `beat` that replaces whatever sat there: `value`, shaped like the segment it cuts.
CcPoint boundaryPoint(const std::vector<CcPoint>& points, double beat) {
    CcPoint out{beat, evaluateCc(points, beat), 0.0f, static_cast<int>(BreakpointCurve::Linear)};
    for (const auto& p : points) {
        if (p.beat > beat + kCcBeatEpsilon)
            break;
        out.curve = p.curve;
        out.tension = p.tension;
    }
    return out;
}

void putPoint(std::vector<CcPoint>& points, const CcPoint& point) {
    const auto it = std::lower_bound(points.begin(), points.end(), point.beat,
                                     [](const CcPoint& p, double beat) { return p.beat < beat - kCcBeatEpsilon; });
    if (it != points.end() && std::abs(it->beat - point.beat) <= kCcBeatEpsilon)
        *it = point;
    else
        points.insert(it, point);
}
} // namespace

const CcLane* findCcLane(const std::vector<CcLane>& lanes, int controller) noexcept {
    for (const auto& lane : lanes)
        if (lane.controller == controller)
            return &lane;
    return nullptr;
}

double evaluateCc(const std::vector<CcPoint>& points, double beat) {
    if (points.empty())
        return 0.0;
    std::vector<TimelineSnapshot::Point> run;
    run.reserve(points.size());
    for (const auto& p : points)
        run.push_back({p.beat, p.value, p.tension, p.curve});
    AutomationCursor cursor;
    return AutomationKernel::evaluate(run.data(), static_cast<int>(run.size()), beat, run.front().value, cursor);
}

std::optional<std::vector<CcPoint>> normalisedCcPoints(std::vector<CcPoint> points) {
    for (auto& p : points) {
        if (!std::isfinite(p.beat) || p.beat < 0.0 || !std::isfinite(p.value) || !std::isfinite(p.tension) ||
            p.curve < static_cast<int>(BreakpointCurve::Hold) || p.curve > kLastBreakpointCurve)
            return std::nullopt;
        p.value = juce::jlimit(0.0, 127.0, p.value);
        p.tension = juce::jlimit(-kMaxLaneTension, kMaxLaneTension, p.tension);
    }
    std::stable_sort(points.begin(), points.end(), [](const CcPoint& a, const CcPoint& b) { return a.beat < b.beat; });
    std::vector<CcPoint> unique;
    unique.reserve(points.size());
    for (const auto& p : points) {
        if (!unique.empty() && std::abs(unique.back().beat - p.beat) <= kCcBeatEpsilon)
            unique.back() = p;
        else
            unique.push_back(p);
    }
    return unique;
}

std::vector<CcLane> ccBefore(const std::vector<CcLane>& lanes, double at) {
    std::vector<CcLane> out;
    for (const auto& lane : lanes) {
        CcLane kept{lane.controller, {}};
        for (const auto& p : lane.points)
            if (p.beat <= at + kCcBeatEpsilon)
                kept.points.push_back(p);
        if (kept.points.size() < lane.points.size())
            putPoint(kept.points, boundaryPoint(lane.points, at));
        out.push_back(std::move(kept));
    }
    return out;
}

std::vector<CcLane> ccAfter(const std::vector<CcLane>& lanes, double at) {
    std::vector<CcLane> out;
    for (const auto& lane : lanes) {
        CcLane kept{lane.controller, {}};
        for (const auto& p : lane.points)
            if (p.beat >= at - kCcBeatEpsilon)
                kept.points.push_back(p);
        if (kept.points.size() < lane.points.size())
            putPoint(kept.points, boundaryPoint(lane.points, at));
        for (auto& p : kept.points)
            p.beat = std::max(0.0, p.beat - at);
        out.push_back(std::move(kept));
    }
    return out;
}

std::vector<CcLane> ccShifted(const std::vector<CcLane>& lanes, double delta) {
    auto out = lanes;
    for (auto& lane : out)
        for (auto& p : lane.points)
            p.beat += delta;
    return out;
}

std::vector<CcLane> ccStretched(const std::vector<CcLane>& lanes, double factor) {
    auto out = lanes;
    for (auto& lane : out)
        for (auto& p : lane.points)
            p.beat *= factor;
    return out;
}

std::vector<CcLane> ccJoined(const std::vector<CcLane>& a, const std::vector<CcLane>& b, double lengthA,
                             double rebase) {
    std::vector<CcLane> out;
    const int hold = static_cast<int>(BreakpointCurve::Hold);
    for (int controller = 0; controller <= kMaxClipController; ++controller) {
        const auto* left = findCcLane(a, controller);
        const auto* right = findCcLane(b, controller);
        if (left == nullptr && right == nullptr)
            continue;
        CcLane lane{controller, {}};
        if (left != nullptr) {
            const double end = right != nullptr ? std::min(lengthA, rebase - kCcJoinStep) : lengthA;
            lane.points = ccBefore({*left}, end).front().points;
            if (right != nullptr) // the left half holds its value up to where the right one takes over
                putPoint(lane.points, {end, evaluateCc(left->points, lengthA), 0.0f, hold});
        } else {
            // Nothing of its own: the left half keeps resting at the controller's default.
            lane.points.push_back({0.0, static_cast<double>(controllerDefaultValue(controller)), 0.0f, hold});
        }
        if (right != nullptr) {
            putPoint(lane.points,
                     {rebase, right->points.front().value, 0.0f, static_cast<int>(BreakpointCurve::Linear)});
            for (auto p : right->points) {
                p.beat += rebase;
                putPoint(lane.points, p);
            }
        }
        out.push_back(std::move(lane));
    }
    return out;
}

} // namespace synth
