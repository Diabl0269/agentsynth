// Concern: a clip's controller curves -- the one mutation that writes a lane, and their JSON dialect.

#include "Timeline/ControllerLanes.h"
#include "TimelineDocInternal.h"

namespace synth {

bool TimelineDoc::setClipControllerLane(ClipId id, int controller, std::vector<CcPoint> points) {
    if (!isClipController(controller) || points.size() > static_cast<size_t>(kMaxBreakpointsPerLane))
        return false;
    auto normalised = normalisedCcPoints(std::move(points));
    auto* clip = findClip(id);
    if (!normalised || clip == nullptr || clip->assetRef.isNotEmpty())
        return false;

    auto lanes = clip->ccLanes;
    const auto at = std::lower_bound(lanes.begin(), lanes.end(), controller,
                                     [](const CcLane& lane, int c) { return lane.controller < c; });
    const bool exists = at != lanes.end() && at->controller == controller;
    if (normalised->empty()) {
        if (exists)
            lanes.erase(at);
    } else if (exists) {
        at->points = std::move(*normalised);
    } else {
        lanes.insert(at, CcLane{controller, std::move(*normalised)});
    }
    if (lanes == clip->ccLanes)
        return true; // already there: no revision bump, no notification

    return applyMutation([&] {
        clip->ccLanes = std::move(lanes);
        syncLinkedClips(*clip);
        return true;
    });
}

namespace detail {

// Written only when the clip has a curve, so a project without one saves byte for byte as before.
void writeClipControllerFields(juce::DynamicObject& out, const Clip& clip) {
    if (clip.ccLanes.empty())
        return;
    juce::Array<juce::var> lanes;
    for (const auto& lane : clip.ccLanes) {
        juce::Array<juce::var> points;
        for (const auto& point : lane.points) {
            juce::DynamicObject::Ptr p = new juce::DynamicObject();
            p->setProperty("beat", point.beat);
            p->setProperty("value", point.value);
            p->setProperty("tension", static_cast<double>(point.tension));
            p->setProperty("curve", point.curve);
            points.add(juce::var(p.get()));
        }
        juce::DynamicObject::Ptr l = new juce::DynamicObject();
        l->setProperty("controller", lane.controller);
        l->setProperty("points", points);
        lanes.add(juce::var(l.get()));
    }
    out.setProperty("controllers", lanes);
}

// Absent is a clip with no curves. A present but illegal entry makes the whole file malformed.
bool readClipControllerFields(const juce::DynamicObject& in, Clip& clip) {
    const auto value = in.getProperty("controllers");
    if (value.isVoid())
        return true;
    const auto* lanes = value.getArray();
    if (lanes == nullptr || lanes->size() > kMaxClipController + 1)
        return false;
    for (const auto& laneVar : *lanes) {
        const auto controller = laneVar.getProperty("controller", {});
        const auto* points = laneVar.getProperty("points", {}).getArray();
        if (!controller.isInt() && !controller.isInt64())
            return false;
        const int number = static_cast<int>(controller);
        if (!isClipController(number) || findCcLane(clip.ccLanes, number) != nullptr || points == nullptr ||
            points->isEmpty() || points->size() > TimelineDoc::kMaxBreakpointsPerLane)
            return false;
        std::vector<CcPoint> read;
        read.reserve(static_cast<size_t>(points->size()));
        for (const auto& pointVar : *points) {
            const auto isNumber = [](const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
            const auto beat = pointVar.getProperty("beat", {});
            const auto level = pointVar.getProperty("value", {});
            const auto tension = pointVar.getProperty("tension", 0.0);
            const auto curve = pointVar.getProperty("curve", static_cast<int>(BreakpointCurve::Linear));
            if (!isNumber(beat) || !isNumber(level) || !isNumber(tension) || !isNumber(curve))
                return false;
            read.push_back({static_cast<double>(beat), static_cast<double>(level),
                            static_cast<float>(static_cast<double>(tension)), static_cast<int>(curve)});
        }
        auto normalised = normalisedCcPoints(std::move(read));
        if (!normalised)
            return false;
        clip.ccLanes.push_back({number, std::move(*normalised)});
    }
    std::sort(clip.ccLanes.begin(), clip.ccLanes.end(),
              [](const CcLane& a, const CcLane& b) { return a.controller < b.controller; });
    return true;
}

} // namespace detail
} // namespace synth
