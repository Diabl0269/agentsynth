// PointPressAddTests.cpp -- what each editor does with the point the second press of a double-click adds, beyond the
// shared matrix columns (double-click-add, double-click-add-then-drag): the lane keeps it out of the document until the
// release, a tempo change is one undo step, Escape takes it back, and a drag does not disturb its grow-in.
#include "../../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "AudioEngine/AudioEngine.h"
#include "DoubleClickSequence.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Transport/TransportService.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include <gtest/gtest.h>

using synth::ui::AutomationLaneEditor;
using synth::ui::test::clickCountEvent;

namespace {

struct FullMotionScope {
    FullMotionScope() { synth::ui::setAnimationMode(synth::ui::AnimationMode::full); }
    ~FullMotionScope() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }
};

/** The first click and the second press at `p`, the button left down. */
void pressTwice(juce::Component& c, juce::Point<float> p) {
    synth::ui::test::sendClicks(c, p, 1);
    c.mouseDown(clickCountEvent(c, p, p, 2, false));
}
void dragTo(juce::Component& c, juce::Point<float> p, juce::Point<float> from) {
    c.mouseDrag(clickCountEvent(c, p, from, 1, true));
}
void release(juce::Component& c, juce::Point<float> p, juce::Point<float> from) {
    c.mouseUp(clickCountEvent(c, p, from, 1, true));
}

struct PressLane : automation_lanes_test::LanesPanel {
    synth::LaneId lane;
    AutomationLaneEditor* editor = nullptr;
    PressLane() {
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane = addLane(track, "cutoff");
        panel.setTrackAutomationExpanded(track, true);
        editor = panel.laneEditorForTest(lane);
        editor->setTool(AutomationLaneEditor::Tool::Pointer);
    }
    juce::Point<float> at(double beat, double value) {
        return {(float)panel.getViewState().beatToX(beat), (float)editor->valueToY(value)};
    }
    size_t inDoc() const { return doc.getLane(lane)->points.size(); }
};

} // namespace

TEST(PointPressAdd, ALanePointIsShownWhileHeldAndReachesTheDocumentOnceOnRelease) {
    PressLane f;
    const auto from = f.at(2.0, 60.0), to = f.at(4.0, 30.0);
    const int steps = f.undo.getEditSerial();
    pressTwice(*f.editor, from);
    ASSERT_EQ(f.editor->getPointsForTest().size(), 1u) << "the point shows at the press";
    EXPECT_EQ(f.inDoc(), 0u) << "the document gets it on release";
    dragTo(*f.editor, to, from);
    release(*f.editor, to, from);
    ASSERT_EQ(f.inDoc(), 1u);
    EXPECT_EQ(f.doc.getLane(f.lane)->points[0].beat, 4.0) << "where it was dropped";
    EXPECT_EQ(f.undo.getEditSerial(), steps + 1);
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.inDoc(), 0u) << "one undo takes the point away, not only its move";
}

// Empty space is every spot off a dot: the second press adds on the flat line, on the curve and on a stretch handle
// too, where one press would drag the line, bend the segment or stretch the selection.
TEST(PointPressAdd, ASecondPressOnTheLineAddsAPointThereInsteadOfBendingIt) {
    PressLane f;
    const auto addAt = [&](juce::Point<float> from, juce::Point<float> to, size_t expected, const char* where) {
        const int steps = f.undo.getEditSerial();
        pressTwice(*f.editor, from);
        EXPECT_EQ(f.editor->getPointsForTest().size(), expected) << where << ": before the release";
        dragTo(*f.editor, to, from);
        release(*f.editor, to, from);
        ASSERT_EQ(f.inDoc(), expected) << where;
        EXPECT_EQ(f.undo.getEditSerial(), steps + 1) << where;
        for (const auto& p : f.doc.getLane(f.lane)->points)
            EXPECT_EQ(p.tension, 0.0f) << where << ": nothing was bent";
    };
    addAt(f.at(1.0, 50.0), f.at(2.0, 50.0), 1, "the flat line of an empty lane");
    addAt(f.at(9.0, 50.0), f.at(10.0, 50.0), 2, "the line past the last point");
    addAt(f.at(6.0, 50.0), f.at(3.0, 80.0), 3, "a segment between two points");
    ASSERT_EQ(f.inDoc(), 3u);
    const auto& points = f.doc.getLane(f.lane)->points;
    EXPECT_EQ(points[0].beat, 2.0);
    EXPECT_EQ(points[1].beat, 3.0) << "the new point was dragged";
    EXPECT_EQ(points[2].beat, 10.0);

    f.editor->getPointSelection().setSelection({2.0, 3.0, 10.0});
    f.editor->resized(); // the box settles
    const auto handle = f.editor->getStretchHandleRectForTest(synth::ui::StretchHandle::Top).getCentre();
    f.editor->mouseDown(clickCountEvent(*f.editor, handle, handle, 1, false));
    ASSERT_TRUE(f.editor->getStretchForTest().isActive()) << "one press there stretches";
    f.editor->mouseUp(clickCountEvent(*f.editor, handle, handle, 1, false));
    f.editor->mouseDown(clickCountEvent(*f.editor, handle, handle, 2, false));
    EXPECT_EQ(f.editor->getPointsForTest().size(), 4u) << "on a stretch handle";
    f.editor->mouseUp(clickCountEvent(*f.editor, handle, handle, 2, false));
}

TEST(PointPressAdd, EscapeWhileHoldingANewLanePointTakesItBack) {
    PressLane f;
    const auto from = f.at(2.0, 60.0), to = f.at(3.0, 30.0);
    const int steps = f.undo.getEditSerial();
    pressTwice(*f.editor, from);
    dragTo(*f.editor, to, from);
    EXPECT_TRUE(f.editor->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey))) << "no other key acts meanwhile";
    ASSERT_EQ(f.editor->getPointsForTest().size(), 1u);
    EXPECT_TRUE(f.editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_TRUE(f.editor->getPointsForTest().empty());
    EXPECT_TRUE(f.editor->getPointSelection().isEmpty());
    release(*f.editor, to, from);
    EXPECT_EQ(f.inDoc(), 0u);
    EXPECT_EQ(f.undo.getEditSerial(), steps) << "nothing was edited";

    // Let go without a drag, the double-click still arrives: it must not add the point again.
    pressTwice(*f.editor, from);
    f.editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    f.editor->mouseUp(clickCountEvent(*f.editor, from, from, 2, false));
    f.editor->mouseDoubleClick(clickCountEvent(*f.editor, from, from, 2, false));
    EXPECT_EQ(f.inDoc(), 0u);
}

TEST(PointPressAdd, ANewLanePointGoesOnGrowingInThroughItsDragAndRelease) {
    const FullMotionScope motion;
    PressLane f;
    f.editor->forceGlideAnimateForTest(true);
    const auto from = f.at(2.0, 60.0), to = f.at(4.0, 30.0);
    auto& glide = f.editor->getPointGlideForTest();
    pressTwice(*f.editor, from);
    ASSERT_TRUE(glide.isRunning());
    EXPECT_LT(glide.presence(2.0), 0.05f) << "the first frame after the press has no dot yet";
    glide.stepForTest(40.0);
    const float before = glide.presence(2.0);
    EXPECT_GT(before, 0.02f);
    EXPECT_LT(before, 0.98f);
    dragTo(*f.editor, to, from);
    EXPECT_FLOAT_EQ(glide.presence(2.0), before) << "a drag neither restarts nor ends it";
    release(*f.editor, to, from);
    ASSERT_TRUE(glide.isRunning()) << "nor does the release";
    EXPECT_FLOAT_EQ(glide.presence(4.0), before) << "it goes on where the point was dropped";
}

TEST(PointPressAdd, AnAddWithItsDragInTheTempoLaneIsOneChangeOfTheSong) {
    synth::TransportService transport;
    synth::ui::TimelineViewState view;
    view.pixelsPerBeat = 20.0;
    synth::ui::TempoLane lane(view);
    lane.setTransport(&transport);
    lane.setOpen(true, false);
    lane.setSize(1000, synth::ui::TempoLane::kOpenHeight);
    lane.sync();
    int edits = 0;
    synth::TransportDoc last;
    lane.onEdit = [&](const synth::TransportDoc& doc) {
        ++edits;
        last = doc;
        EXPECT_TRUE(transport.applyDocumentState(doc));
    };
    auto& editor = lane.curveEditor();
    ASSERT_GT(editor.getHeight(), 0);
    const juce::Point<float> from((float)view.beatToX(8.0), (float)editor.getHeight() * 0.7f);
    const juce::Point<float> to((float)view.beatToX(16.0), (float)editor.getHeight() * 0.3f);
    pressTwice(editor, from);
    EXPECT_EQ(edits, 0) << "the song changes on the release";
    dragTo(editor, to, from);
    release(editor, to, from);
    EXPECT_EQ(edits, 1);
    ASSERT_EQ(last.changes.count, 1);
    EXPECT_EQ(last.changes.items[0].bar, 4) << "on bar 5, where it was dropped";
}

TEST(PointPressAdd, ANewEqBandGoesOnGrowingInThroughItsDrag) {
    const FullMotionScope motion;
    AudioEngine engine;
    auto* eq = new ParametricEQModule();
    const auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(eq));
    EQCurveComponent curve(*eq);
    curve.setBounds(0, 0, 400, 160);
    curve.getBandGlideForTest().forceAnimateForTest(true);
    int starts = 0, ends = 0;
    curve.onGestureStart = [&] { ++starts; };
    curve.onGestureEnd = [&] { ++ends; };
    const juce::Point<float> from(200.0f, 40.0f), to(240.0f, 110.0f);
    pressTwice(curve, from);
    const int band = curve.getSelectedBand();
    ASSERT_GE(band, 0);
    ASSERT_TRUE(eq->isBandEnabled(band));
    curve.getBandGlideForTest().stepForTest(40.0);
    const float before = curve.getDrawnBandAlpha(band);
    EXPECT_GT(before, 0.02f);
    EXPECT_LT(before, 0.98f);
    dragTo(curve, to, from);
    EXPECT_FLOAT_EQ(curve.getDrawnBandAlpha(band), before);
    release(curve, to, from);
    EXPECT_EQ(starts, 1);
    EXPECT_EQ(ends, 1);
    EXPECT_NEAR(curve.bandPosition(eq->getBandSnapshots()[(size_t)band]).x, to.x, 2.0f);
}

// JUCE counts a press soon after a quick drag from the same spot as a second click: two boxes in a row must not add.
TEST(PointPressAdd, APressRightAfterADragFromTheSameSpotStartsAnotherDragAndAddsNothing) {
    PressLane f;
    const auto from = f.at(6.0, 90.0), to = f.at(9.0, 60.0);
    synth::ui::test::sendDoubleClick(*f.editor, f.at(1.0, 50.0));
    ASSERT_EQ(f.inDoc(), 1u);
    f.editor->mouseDown(clickCountEvent(*f.editor, from, from, 1, false));
    dragTo(*f.editor, to, from);
    release(*f.editor, to, from);
    f.editor->mouseDown(clickCountEvent(*f.editor, from, from, 2, false));
    EXPECT_EQ(f.editor->getPointsForTest().size(), 1u);
    dragTo(*f.editor, to, from);
    release(*f.editor, to, from);
    EXPECT_EQ(f.inDoc(), 1u);
}
