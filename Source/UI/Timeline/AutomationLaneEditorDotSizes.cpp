// AutomationLaneEditor -- how big each dot is drawn: crowded dots shrink with the room they have on screen
// (PointCrowding.h), the one being dragged, scrubbed, erased, pointed at or selected is always full size, and a size
// that jumps glides (PointDotSizes.h). The class is declared in AutomationLaneEditor.h.

#include "AutomationLaneEditor.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointDotSizes.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"

namespace synth::ui {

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
    const auto spacings = point_crowding::spacings(handleScreenPositions(*lane));
    dots.reserve(spacings.size());
    for (std::size_t i = 0; i < spacings.size(); ++i) {
        const auto& bp = lane->points[i];
        const bool whole = isPointActive(bp.beat, moved) || hoveredBeat_ == bp.beat || selection_.contains(bp.beat) ||
                           (dragMode_ == DragMode::Eraser && erasedBeats_.count(bp.beat) > 0);
        dots.push_back({lane_key::tweenKey(bp.beat),
                        {bp.beat, bp.value},
                        whole ? kHandleRadiusPx : point_crowding::radiusFor(spacings[i], kHandleRadiusPx)});
    }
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
