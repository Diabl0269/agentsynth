// UndoGlideSurfacesTempoLane.cpp -- the tempo lane's curve when a jump becomes a ramp: the edit goes through the
// lane's own point editor into the song (one undo step on the real AppUndoManager), and Cmd+Z and Cmd+Shift+Z bring
// the song back, which the lane reloads as the panel's tempo poll does. drawn() is the curve's height halfway through
// the ramp, so a curve that lands on the restored shape at once fails the registry's glide checks.
#include "../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "AppUndoManager.h"
#include "Transport/TransportService.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UndoGlideSurfaces.h"
#include <algorithm>
#include <gtest/gtest.h>

namespace undo_glide_test {

namespace {

using synth::ui::TempoLane;

/** The ramp's middle (beat 8) goes from 120 to 90 bpm. Curve: 120 with a jump to 60 at bar 5, which the lane's own
 *  curve menu makes a ramp (the point count stays). Added: 120 all through, and the ruler's editor adds a ramp to 60
 *  at bar 5 (the undo takes that point away again). Moved: a ramp to 60 ending on beat 3 of bar 5 has its end dragged
 *  earlier with Snap off, to a place between grid lines. */
class TempoLaneRampSurface : public Surface {
public:
    enum class Edit { Curve, Added, Moved };

    explicit TempoLaneRampSurface(Edit edit)
        : edit_(edit) {
        transport_.prepare(48000.0, 512);
        synth::TempoChangeList changes;
        if (edit_ == Edit::Curve)
            changes.put({4, 60.0, 0, 0});
        if (edit_ == Edit::Moved)
            changes.put({4, 60.0, 0, 0, true, 2.0});
        transport_.setTempoChanges(changes);
        view_.pixelsPerBeat = 24.0;
        view_.snapEnabled = edit_ != Edit::Moved;
        lane_.setTransport(&transport_);
        lane_.setRestoreSource(&undo_);
        lane_.setHeaderWidth(100);
        lane_.setOpen(true, false);
        lane_.setSize(100 + 600, TempoLane::kDefaultHeight);
        committed_ = transport_.getDocumentState();
        lane_.onEdit = [this](const synth::TransportDoc& doc) {
            const auto before = committed_;
            transport_.applyDocumentState(doc);
            undo_.recordTransportChange([this](const synth::TransportDoc& d) { transport_.applyDocumentState(d); },
                                        before, doc);
            committed_ = doc;
        };
        lane_.curveEditor().forceGlideAnimateForTest(true);
        lane_.sync();
        probeX_ = (float)view_.beatToX(8.0);
    }

    void move() override {
        if (edit_ == Edit::Added) {
            auto doc = transport_.getDocumentState();
            synth::TempoChange ramp{4, 60.0, 0, 0};
            ramp.ramp = true;
            doc.changes.put(ramp);
            lane_.onEdit(doc); // the editor's Apply, recorded as one step the way the app records it
        } else if (edit_ == Edit::Moved) {
            auto& editor = lane_.curveEditor();
            const juce::Point<float> from((float)view_.beatToX(18.0), (float)editor.valueToY(60.0));
            automation_lanes_test::dragAcross(editor, from, from - juce::Point<float>(173.0f, 0.0f));
        } else {
            lane_.curveEditor().applySegmentCurveChoice(0.0, static_cast<int>(synth::BreakpointCurve::Linear));
        }
        lane_.sync(); // the reload the lane runs once the gesture has unwound
        stepTo(5000.0);
    }
    bool undo() override { return reload(undo_.undo()); }
    bool redo() override { return reload(undo_.redo()); }
    double drawn() const override {
        return synth::ui::line_morph::lineYAt(lane_.curveEditor().getDrawnLineForTest(), probeX_);
    }
    bool gliding() const override {
        auto& editor = lane_.curveEditor();
        return editor.getPointGlideForTest().isRunning() || editor.getPointTweenForTest().isAnimating() ||
               editor.getTensionTweenForTest().isAnimating() || editor.getShapeTweenForTest().isAnimating();
    }
    void stepTo(double elapsedMs) override {
        auto& editor = lane_.curveEditor();
        editor.getPointGlideForTest().stepForTest(elapsedMs);
        editor.getPointTweenForTest().stepForTest(elapsedMs);
        editor.getTensionTweenForTest().stepForTest(elapsedMs);
        editor.getShapeTweenForTest().stepForTest(elapsedMs);
    }
    // Under Reduce Motion a restored shape melts in, and a moved point fades in at its place.
    float alpha() const override {
        if (edit_ == Edit::Moved) {
            return const_cast<TempoLane&>(lane_).curveEditor().getPointTweenForTest().alphaFor(
                synth::ui::lane_key::tweenKey(18.0));
        }
        const auto& glide = lane_.curveEditor().getPointGlideForTest();
        return glide.isMelting() || glide.fadesOnly() ? glide.amount() : 1.0f;
    }
    juce::Component* paintedComponent() override { return &lane_.curveEditor(); }

private:
    bool reload(bool did) {
        lane_.sync(); // the panel's tempo poll after the song changed
        return did;
    }

    Edit edit_;
    synth::TransportService transport_;
    AppUndoManager undo_;
    synth::ui::TimelineViewState view_;
    mutable TempoLane lane_{view_};
    synth::TransportDoc committed_;
    float probeX_ = 0.0f;
};

} // namespace

// Regression test for FRO2871: undoing a ramp in the tempo lane redrew the curve on the restored shape at once.
TEST(TempoLaneUndoGlide, UndoingARampGlidesTheCurveBackThroughTheMiddle) {
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    synth::ui::setReducedMotionForTest(false);
    for (const auto edit : {TempoLaneRampSurface::Edit::Curve, TempoLaneRampSurface::Edit::Added}) {
        TempoLaneRampSurface s(edit);
        const double jump = s.drawn();
        s.move();
        const double ramp = s.drawn();
        ASSERT_GT(ramp - jump, 4.0) << "a ramp draws beat 8 lower (90 bpm, larger y) than the jump held it (120 bpm)";
        ASSERT_TRUE(s.undo());
        EXPECT_TRUE(s.gliding());
        EXPECT_NEAR(s.drawn(), ramp, 1.5) << "the first frame is where the ramp was drawn";
        s.stepTo(40.0);
        const double fraction = (ramp - s.drawn()) / (ramp - jump);
        EXPECT_GT(fraction, 0.02) << "mid-frame: on its way back up";
        EXPECT_LT(fraction, 0.98) << "mid-frame: not yet at the held 120";
        s.stepTo(1000.0);
        EXPECT_NEAR(s.drawn(), jump, 1.5);
    }
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    synth::ui::setReducedMotionForTest(std::nullopt);
}

std::unique_ptr<Surface> makeTempoLaneRamp() {
    return std::make_unique<TempoLaneRampSurface>(TempoLaneRampSurface::Edit::Curve);
}
std::unique_ptr<Surface> makeTempoLaneRampAdded() {
    return std::make_unique<TempoLaneRampSurface>(TempoLaneRampSurface::Edit::Added);
}

std::unique_ptr<Surface> makeTempoLanePointMoved() {
    return std::make_unique<TempoLaneRampSurface>(TempoLaneRampSurface::Edit::Moved);
}

} // namespace undo_glide_test
