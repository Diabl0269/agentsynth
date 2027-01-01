// AutomationLaneEditor -- where each point is drawn: its preview place while a drag, stretch or key hold moves it,
// plus the eased offset of a step, an undo or a redo. The dot and every marker around it (the keyboard cursor's focus
// ring, the selection box) take their place from here, so they cannot drift apart. How big
// each dot is drawn is here too: crowded dots shrink with the room they have on screen (PointCrowding.h), one in use is
// full size, and a size that jumps glides (PointDotSizes.h). The class is declared in AutomationLaneEditor.h.

#include "AutomationLaneEditor.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointDotSizes.h"
#include "UI/Layout/PointEditing/PointStack.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"

namespace synth::ui {

std::map<double, LaneBreakpoint> AutomationLaneEditor::movedPointsByRestingBeat() const {
    std::map<double, LaneBreakpoint> moved;
    if (dragMode_ == DragMode::MoveHandle) {
        const auto now = dragMovedPoints();
        for (std::size_t i = 0; i < dragPoints_.size() && i < now.size(); ++i)
            moved[dragPoints_[i].beat] = now[i];
    } else if (dragMode_ == DragMode::Stretch) {
        const auto& result = stretch_.result();
        for (std::size_t i = 0; i < result.moved.size(); ++i)
            moved[stretch_.original()[i].beat] = result.moved[i];
        for (std::size_t i = 0; i < result.pushed.size(); ++i)
            moved[result.pushedFrom[i]] = result.pushed[i];
    }
    return moved;
}

// The eased offset is keyed by the beat the point rests at, the key a step or a restore retargets.
juce::Point<float> AutomationLaneEditor::drawnPointPosition(const LaneBreakpoint& point,
                                                            const std::map<double, LaneBreakpoint>& moved) const {
    const auto it = moved.find(point.beat);
    return pointPosition(it != moved.end() ? it->second : point) +
           pointTween_.offsetFor(lane_key::tweenKey(point.beat));
}

// The grabbed point is the one whose resting beat the move measures from (dragOriginalBeat_).
std::optional<juce::Point<float>> AutomationLaneEditor::grabbedPointDrawnAt() const {
    if (dragMode_ != DragMode::MoveHandle)
        return std::nullopt;
    const auto moved = movedPointsByRestingBeat();
    for (const auto& point : dragPoints_)
        if (point.beat == dragOriginalBeat_)
            return drawnPointPosition(point, moved);
    return std::nullopt;
}

juce::Rectangle<float> AutomationLaneEditor::drawnSelectionBounds() const {
    const auto* points = lanePoints();
    if (points == nullptr)
        return {};
    const auto moved = movedPointsByRestingBeat();
    std::vector<juce::Point<float>> drawn;
    for (const auto& point : *points)
        if (selection_.contains(point.beat))
            drawn.push_back(drawnPointPosition(point, moved));
    if (drawn.empty())
        return {};
    auto box = juce::Rectangle<float>(drawn.front(), drawn.front());
    for (const auto& p : drawn)
        box = juce::Rectangle<float>::leftTopRightBottom(std::min(box.getX(), p.x), std::min(box.getY(), p.y),
                                                         std::max(box.getRight(), p.x), std::max(box.getBottom(), p.y));
    return box;
}

// The ring is around the keyboard cursor's dot where that dot is drawn, or around the whole lane when there is none.
void AutomationLaneEditor::paintKeyboardCursorRing(juce::Graphics& g) {
    if (!showsFocusRing(*this))
        return;
    const auto cursor = selection_.getCursor();
    const auto* points = lanePoints();
    if (cursor.has_value() && points != nullptr) {
        const auto moved = movedPointsByRestingBeat();
        for (const auto& point : *points)
            if (point.beat == *cursor) {
                const auto at = drawnPointPosition(point, moved);
                const auto area = juce::Rectangle<float>(at, at).expanded(kHandleRadiusPx + 2.0f);
                paintFocusRing(g, area, *this, area.getWidth() / 2.0f);
                return;
            }
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this);
}

// topBeat_ outlives a deselect (Escape drops the cursor), which keeps the point touched last on top.
std::vector<int> AutomationLaneEditor::handleStackOrder(const synth::AutomationLane& lane) const {
    return pointStackOrder((int)lane.points.size(), [&](int i) {
        const double beat = lane.points[(size_t)i].beat;
        if (topBeat_ == beat)
            return 2;
        return selection_.contains(beat) ? 1 : 0;
    });
}

std::vector<juce::Point<float>> AutomationLaneEditor::handleScreenPositions(const synth::AutomationLane& lane) const {
    std::vector<juce::Point<float>> screen;
    screen.reserve(lane.points.size());
    for (const auto& bp : lane.points)
        screen.push_back({(float)viewState_.beatToX(bp.beat), (float)valueToY(bp.value)});
    return screen;
}

// A point a drag, a stretch or a scrub is changing now.
bool AutomationLaneEditor::isPointActive(double beat, const std::map<double, LaneBreakpoint>& moved) const {
    return moved.count(beat) > 0 || (dragMode_ == DragMode::TensionScrub && beat == tensionSegLeftBeat_);
}

std::vector<PointDot> AutomationLaneEditor::dotsAtRest() const {
    std::vector<PointDot> dots;
    const auto* lane = doc_ != nullptr && laneId_.isValid() ? doc_->getLane(laneId_) : nullptr;
    if (lane == nullptr)
        return dots;
    const auto moved = movedPointsByRestingBeat();
    const auto places = handleScreenPositions(*lane);
    const auto spacings = point_crowding::spacings(places);
    std::vector<std::size_t> picked;
    std::vector<juce::Point<float>> pickedPlaces;
    dots.reserve(spacings.size());
    for (std::size_t i = 0; i < spacings.size(); ++i) {
        const auto& bp = lane->points[i];
        const bool whole =
            hoveredBeat_ == bp.beat || (dragMode_ == DragMode::MoveHandle && dragOriginalBeat_ == bp.beat);
        if (!whole && (isPointActive(bp.beat, moved) || selection_.contains(bp.beat) ||
                       (dragMode_ == DragMode::Eraser && erasedBeats_.count(bp.beat) > 0))) {
            picked.push_back(i);
            pickedPlaces.push_back(places[i]);
        }
        dots.push_back({lane_key::tweenKey(bp.beat),
                        {bp.beat, bp.value},
                        whole ? kHandleRadiusPx : point_crowding::radiusFor(spacings[i], kHandleRadiusPx)});
    }
    const auto pickedRadii = point_crowding::groupRadii(pickedPlaces, kHandleRadiusPx);
    for (std::size_t k = 0; k < picked.size(); ++k)
        dots[picked[k]].radius = pickedRadii[k];
    return dots;
}

void AutomationLaneEditor::glideDotSizes() {
    dotSizes_->changed(dotsAtRest());
    repaint();
}

std::vector<float> AutomationLaneEditor::drawnDotRadiiForTest() const {
    std::vector<float> radii;
    for (const auto& dot : dotsAtRest())
        radii.push_back(dotSizes_->drawn(dot.key, dot.radius));
    return radii;
}

} // namespace synth::ui
