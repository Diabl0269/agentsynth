// UndoGlideSurfacesLaneBend.cpp -- an automation lane's line when a segment's shape is restored: a bend (tension), a
// Hold, and a dot moved and bent in one step, each undone and redone through the real AppUndoManager; and a dot dragged
// two grid steps and let go. drawn() is the line's height in the middle of the changed segment (for the drag, the x of
// the line's peak), so a line that lands on the new shape at once (or cross-fades into it) fails the registry's glide
// checks.
#include "../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"
#include "UndoGlideSurfaces.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

namespace undo_glide_test {

namespace {

using synth::ui::AutomationLaneEditor;

/** A Cutoff lane with dots at beats 1, 2, 3 and 4; the edit re-shapes the segment from beat 2 to 3. */
class LaneShapeSurface : public Surface {
public:
    enum class Edit { Bend, Hold, MoveAndBend, DragStep };

    explicit LaneShapeSurface(Edit edit)
        : edit_(edit) {
        const auto bass = panel_.doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane_ = panel_.addLane(bass, "cutoff");
        panel_.panel.setTrackAutomationExpanded(bass, true);
        editor_ = panel_.panel.laneEditorForTest(lane_);
        editor_->setTool(AutomationLaneEditor::Tool::Pointer);
        for (const auto& [beat, value] : {std::pair{1.0, 10.0}, {2.0, 95.0}, {3.0, 5.0}, {4.0, 60.0}})
            panel_.doc.addBreakpoint(lane_, beat, value);
        editor_->forceGlideAnimateForTest(true);
        editor_->laneDocChanged();
        const auto& view = panel_.panel.getViewState();
        probeX_ = (float)view.beatToX(2.5);
    }

    void move() override {
        if (edit_ == Edit::DragStep) {
            press();
            release();
            return;
        }
        const auto lane = lane_;
        auto& doc = panel_.doc;
        const auto edit = edit_;
        // One undo step, written the way the lane's own commits write it (a whole point re-added at its beat).
        panel_.undo.recordTimelineChange(doc, [&doc, lane, edit] {
            if (edit == Edit::Bend)
                doc.addBreakpoint(lane, 2.0, 95.0, 1.5f);
            else if (edit == Edit::Hold)
                doc.addBreakpoint(lane, 2.0, 95.0, 0.0f, static_cast<int>(synth::BreakpointCurve::Hold));
            else
                doc.addBreakpoint(lane, 2.0, 15.0, 0.7f);
        });
        editor_->laneDocChanged();
    }
    // The dot at beat 2 pressed and dragged two grid steps right, the button still down. Not the registry's dragStep:
    // a mouse drag of a lane dot follows the pointer, it has no snapped step to ease.
    void press() {
        const auto& view = panel_.panel.getViewState();
        grab_ = {(float)view.beatToX(2.0), (float)editor_->valueToY(95.0)};
        dragged_ = {(float)view.beatToX(2.5), grab_.y};
        editor_->mouseDown(makeClickEvent(*editor_, grab_, automation_lanes_test::leftButton()));
        for (int i = 1; i <= 4; ++i)
            editor_->mouseDrag(makeDragEvent(*editor_, grab_ + (dragged_ - grab_) * ((float)i / 4.0f), grab_,
                                             automation_lanes_test::leftButton()));
    }
    void release() {
        editor_->mouseUp(makeDragEvent(*editor_, dragged_, grab_, automation_lanes_test::leftButton()));
        editor_->laneDocChanged();
    }
    bool undo() override { return restore(panel_.undo.undo()); }
    bool redo() override { return restore(panel_.undo.redo()); }
    // The line's height mid-segment; for the drag, the x of the line's peak (the dragged dot, drawn where it glides).
    double drawn() const override {
        const auto line = editor_->getDrawnLineForTest();
        if (edit_ != Edit::DragStep)
            return synth::ui::line_morph::lineYAt(line, probeX_);
        const auto peak = std::min_element(line.begin(), line.end(), [](auto a, auto b) { return a.y < b.y; });
        return peak != line.end() ? peak->x : 0.0;
    }
    bool gliding() const override {
        return editor_->getPointGlideForTest().isRunning() || editor_->getPointTweenForTest().isAnimating() ||
               editor_->getTensionTweenForTest().isAnimating() || editor_->getShapeTweenForTest().isAnimating();
    }
    void stepTo(double elapsedMs) override {
        editor_->getPointGlideForTest().stepForTest(elapsedMs);
        editor_->getPointTweenForTest().stepForTest(elapsedMs);
        editor_->getTensionTweenForTest().stepForTest(elapsedMs);
        editor_->getShapeTweenForTest().stepForTest(elapsedMs);
    }
    // Under Reduce Motion a restored shape melts in (the new curve's opacity) and a restored dot fades in.
    float alpha() const override {
        const auto& glide = editor_->getPointGlideForTest();
        const float melt = glide.isMelting() ? glide.amount() : 1.0f;
        float dots = 1.0f;
        for (const auto& p : panel_.doc.getLane(lane_)->points)
            dots = std::min(dots, editor_->getPointTweenForTest().alphaFor(synth::ui::lane_key::tweenKey(p.beat)));
        return std::min(melt, dots);
    }
    juce::Component* paintedComponent() override { return editor_; }

private:
    bool restore(bool did) {
        editor_->laneDocChanged(); // the lane pool forwards the doc notification
        return did;
    }

    Edit edit_;
    automation_lanes_test::LanesPanel panel_;
    synth::LaneId lane_;
    AutomationLaneEditor* editor_ = nullptr;
    float probeX_ = 0.0f;
    juce::Point<float> grab_, dragged_;
};

} // namespace

// The drop of a dot drag: the line is drawn on the release frame exactly where the drag drew it last.
TEST(LaneLineGlide, ReleasingADotDragLeavesTheLineWhereItWasDrawn) {
    LaneShapeSurface s(LaneShapeSurface::Edit::DragStep);
    s.press();
    const double held = s.drawn();
    s.release();
    EXPECT_NEAR(s.drawn(), held, 0.5) << "the drop does not jump";
    EXPECT_FALSE(s.gliding()) << "nothing restarts at the drop";
}

std::unique_ptr<Surface> makeLaneBend() { return std::make_unique<LaneShapeSurface>(LaneShapeSurface::Edit::Bend); }
std::unique_ptr<Surface> makeLaneHold() { return std::make_unique<LaneShapeSurface>(LaneShapeSurface::Edit::Hold); }
std::unique_ptr<Surface> makeLaneMoveAndBend() {
    return std::make_unique<LaneShapeSurface>(LaneShapeSurface::Edit::MoveAndBend);
}
std::unique_ptr<Surface> makeLaneDragRelease() {
    return std::make_unique<LaneShapeSurface>(LaneShapeSurface::Edit::DragStep);
}

} // namespace undo_glide_test
