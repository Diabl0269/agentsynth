// AutomationLanesAmountBandTests.cpp -- the modulator band as an amount lane, against a real MainComponent and
// real presses routed to whichever component takes them: no lane until the first stroke (which creates it with
// its points in one undo step), the knob drag, Up/Down and double-click while there is none, editing and erasing
// an existing lane (the last point takes the lane), the bipolar picture, and the band's keyboard and
// screen-reader surface.

#include "../../../TestWait.h"
#include "AudioEngine/ModulationName.h"
#include "AutomationLanesAmountFixture.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneBipolarGuide.h"

using namespace amount_test;

namespace {
juce::Image renderBand(AmountScene& s) {
    auto* editor = s.band()->getEditor();
    juce::Image image(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    editor->paintEntireComponent(g, false);
    return image;
}

const synth::ui::PointValueBubble& bandBubble(synth::ui::ModulatorBand& band) { return band.getKnobBubbleForTest(); }
} // namespace

TEST_F(TimelinePanelIntegrationTest, NoAmountLaneUntilTheFirstPenStrokeWhichCreatesItWithItsPointsInOneUndoStep) {
    AmountScene s;
    ASSERT_NE(s.band(), nullptr);
    ASSERT_TRUE(s.attenUuid.isNotEmpty());
    EXPECT_EQ(s.amountLane(), nullptr) << "a new modulator has no amount lane: its knob plays";
    const auto& proxy = s.band()->getProxyDoc();
    const auto* flat = proxy.getLane(s.band()->getEditor()->getActiveLane());
    ASSERT_NE(flat, nullptr);
    EXPECT_FLOAT_EQ(flat->range.defaultValue, 0.5f) << "the flat line sits at the knob's amount";
    EXPECT_TRUE(flat->points.empty());
    const auto before = s.doc().toVar();

    NotificationCounter counter;
    s.doc().addListener(&counter);
    s.penStroke(8.0, -0.5, 24.0, 0.5);
    s.doc().removeListener(&counter);

    const auto* lane = s.amountLane();
    ASSERT_NE(lane, nullptr) << "the stroke created the lane";
    ASSERT_GE(lane->points.size(), 2u);
    EXPECT_NEAR(lane->points.front().beat, 8.0, 0.2);
    EXPECT_NEAR(lane->points.front().value, -0.5, 0.05) << "below the centre line: inverted";
    EXPECT_NEAR(lane->points.back().beat, 24.0, 0.2);
    EXPECT_NEAR(lane->points.back().value, 0.5, 0.05);
    EXPECT_EQ(lane->recordMode, static_cast<int>(synth::LaneRecordMode::Read));
    EXPECT_EQ(s.doc().getTrackForLane(lane->id)->id, s.track) << "on the modulated lane's track";
    EXPECT_GT(counter.count, 0);
    EXPECT_EQ(s.panel().laneHeaderForTest(lane->id), nullptr) << "drawn as the band, never as a lane row";
    EXPECT_FLOAT_EQ(s.amount(), 0.5f) << "the knob itself is untouched";

    ASSERT_TRUE(s.undo().undo());
    EXPECT_EQ(s.amountLane(), nullptr) << "one undo takes the lane and its points together";
    EXPECT_TRUE(juce::JSON::toString(s.doc().toVar()) == juce::JSON::toString(before));
    EXPECT_EQ(s.nodesOf<LFOModule>().size(), 1u) << "and nothing before it";
    synth::test::waitUntil([&] {
        const auto* followed = proxy.getLane(s.band()->getEditor()->getActiveLane());
        return followed != nullptr && followed->points.empty();
    });
    EXPECT_TRUE(proxy.getLane(s.band()->getEditor()->getActiveLane())->points.empty()) << "the band follows";
    ASSERT_TRUE(s.undo().redo());
    ASSERT_NE(s.amountLane(), nullptr);
}

TEST_F(TimelinePanelIntegrationTest, WithNoLaneTheSelectToolDragsTheKnobAsOneGraphStepAndTheKeysNudgeIt) {
    AmountScene s;
    auto* band = s.band();
    ASSERT_NE(band, nullptr);
    const auto mid = juce::Point<float>(s.x(16.0), s.yFor(0.5));
    EXPECT_EQ(s.target(mid).first, band) << "with no lane and the pointer, the band itself takes the press";

    s.drag(mid, mid.translated(0.0f, (float)band->getHeight() / 2.0f), 10);
    EXPECT_NEAR(s.amount(), -0.5f, 1.0e-3f) << "half the band's height down is 100% down";
    EXPECT_EQ(s.amountLane(), nullptr) << "a knob drag creates no lane";
    ASSERT_TRUE(s.undo().undo());
    EXPECT_FLOAT_EQ(s.amount(), 0.5f) << "the whole drag is one step";

    band->grabKeyboardFocus();
    EXPECT_TRUE(band->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_NEAR(s.amount(), 0.51f, 1.0e-4f);
    EXPECT_TRUE(band->keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_NEAR(s.amount(), 0.509f, 1.0e-4f) << "Shift is the fine step";
    ASSERT_TRUE(s.undo().undo());
    EXPECT_NEAR(s.amount(), 0.51f, 1.0e-4f) << "each key press is its own step";
    s.tick();
    synth::test::waitUntil([&] {
        const auto* followed = s.band()->getProxyDoc().getLane(band->getEditor()->getActiveLane());
        return followed != nullptr && std::abs(followed->range.defaultValue - 0.51f) < 1.0e-4f;
    });
    EXPECT_FLOAT_EQ(s.band()->getProxyDoc().getLane(band->getEditor()->getActiveLane())->range.defaultValue, 0.51f)
        << "the flat line follows the knob";
}

TEST_F(TimelinePanelIntegrationTest, TheKnobDragShowsTheGrabbingHandAndTheValueBubbleOnlyWhileItDrags) {
    AmountScene s;
    auto* band = s.band();
    ASSERT_NE(band, nullptr);
    const auto mid = juce::Point<float>(s.x(16.0), s.yFor(0.5));
    ASSERT_EQ(s.target(mid).first, band);
    const auto normal = juce::MouseCursor(juce::MouseCursor::NormalCursor);

    band->mouseDown(makeClickEvent(*band, mid, leftButton()));
    EXPECT_EQ(band->getMouseCursor(), normal) << "a press alone is not a drag";
    EXPECT_FALSE(bandBubble(*band).isShown());

    const auto to = mid.translated(0.0f, (float)band->getHeight() / 4.0f);
    band->mouseDrag(makeDragEvent(*band, to, mid, leftButton()));
    EXPECT_EQ(band->getMouseCursor(), synth::ui::dragGrabCursor()) << "the hand from the first real move";
    EXPECT_TRUE(bandBubble(*band).isShown());
    EXPECT_EQ(bandBubble(*band).getText(), synth::ui::amountText(s.amount()));
    EXPECT_NEAR(s.amount(), 0.0f, 0.05f) << "a quarter of the height down from +50% is 0";

    band->mouseUp(makeDragEvent(*band, to, mid, leftButton()));
    EXPECT_EQ(band->getMouseCursor(), normal);
    EXPECT_FALSE(bandBubble(*band).isShown());

    // With a lane (even a single flat segment) the editor takes the press, so the band's knob path is not used.
    s.doubleClick({s.x(16.0), s.yFor(-0.25)});
    ASSERT_NE(s.amountLane(), nullptr);
    synth::test::waitUntil([&] { return (s.target(mid).first) == (s.band()->getEditor()); });
    EXPECT_EQ(s.target(mid).first, s.band()->getEditor());
}

TEST_F(TimelinePanelIntegrationTest, EscDuringTheKnobDragPutsTheValueBackAndEndsTheHandAndBubble) {
    AmountScene s;
    auto* band = s.band();
    ASSERT_NE(band, nullptr);
    const auto mid = juce::Point<float>(s.x(16.0), s.yFor(0.5));
    const auto to = mid.translated(0.0f, (float)band->getHeight() / 4.0f);
    band->mouseDown(makeClickEvent(*band, mid, leftButton()));
    band->mouseDrag(makeDragEvent(*band, to, mid, leftButton()));
    ASSERT_NEAR(s.amount(), 0.0f, 0.05f);

    EXPECT_TRUE(band->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_NEAR(s.amount(), 0.5f, 1.0e-3f) << "back to where the drag started";
    EXPECT_EQ(band->getMouseCursor(), juce::MouseCursor(juce::MouseCursor::NormalCursor));
    EXPECT_FALSE(band->getKnobBubbleForTest().isShown());

    band->mouseDrag(makeDragEvent(*band, to.translated(0.0f, 10.0f), mid, leftButton()));
    band->mouseUp(makeDragEvent(*band, to, mid, leftButton()));
    EXPECT_NEAR(s.amount(), 0.5f, 1.0e-3f) << "the rest of the cancelled drag does nothing";
    EXPECT_EQ(band->getMouseCursor(), juce::MouseCursor(juce::MouseCursor::NormalCursor));
}

TEST_F(TimelinePanelIntegrationTest, ADoubleClickWithTheSelectToolStartsTheLaneWithOnePoint) {
    AmountScene s;
    s.doubleClick({s.x(16.0), s.yFor(-0.25)});
    const auto* lane = s.amountLane();
    ASSERT_NE(lane, nullptr);
    ASSERT_EQ(lane->points.size(), 1u);
    EXPECT_EQ(lane->points[0].beat, 16.0) << "snapped to the bar";
    EXPECT_NEAR(lane->points[0].value, -0.25, 0.05);
    ASSERT_TRUE(s.undo().undo());
    EXPECT_EQ(s.amountLane(), nullptr);
}

TEST_F(TimelinePanelIntegrationTest, AnExistingLaneIsEditedThroughTheEditorAndErasingItsLastPointRemovesIt) {
    AmountScene s;
    s.doubleClick({s.x(16.0), s.yFor(-0.25)});
    ASSERT_NE(s.amountLane(), nullptr);
    synth::test::waitUntil([&] {
        return s.band() != nullptr && s.band()->getEditor() != nullptr &&
               !s.band()->getEditor()->getHandleRectForTest(16.0).getCentre().toFloat().isOrigin();
    });
    auto* editor = s.band()->getEditor();
    const auto handle = editor->getHandleRectForTest(16.0).getCentre().toFloat();
    ASSERT_FALSE(handle.isOrigin());
    EXPECT_EQ(s.target(handle).first, editor) << "with a lane, the curve editor takes the press";

    // Select: drag the point up to +75%, one step.
    s.drag(handle, {handle.x, s.yFor(0.75)}, 6);
    ASSERT_NE(s.amountLane(), nullptr);
    ASSERT_EQ(s.amountLane()->points.size(), 1u);
    EXPECT_NEAR(s.amountLane()->points[0].value, 0.75, 0.05);
    ASSERT_TRUE(s.undo().undo());
    EXPECT_NEAR(s.amountLane()->points[0].value, -0.25, 0.05);
    synth::test::waitUntil(
        [&] { return std::abs(editor->getHandleRectForTest(16.0).getCentre().toFloat().y - s.yFor(-0.25)) < 3.0f; });

    // Erase the only point: the lane goes in the same step, and the knob plays again.
    s.panel().setActiveTool(synth::ui::EditTool::Erase);
    const auto again = editor->getHandleRectForTest(16.0).getCentre().toFloat();
    s.drag(again, again.translated(2.0f, 0.0f), 2);
    EXPECT_EQ(s.amountLane(), nullptr) << "erasing the last point removes the lane";
    ASSERT_TRUE(s.undo().undo());
    ASSERT_NE(s.amountLane(), nullptr) << "one undo brings the lane and its point back";
    EXPECT_EQ(s.amountLane()->points.size(), 1u);
}

TEST_F(TimelinePanelIntegrationTest, TheBandIsBipolarWithADashedCentreLineAndScaleLabels) {
    AmountScene s;
    // The flat line well away from the centre and from the top label.
    s.band()->setKnobAmount(-0.5);
    s.tick();
    synth::test::waitUntil([&] {
        const auto* followed = s.band()->getProxyDoc().getLane(s.band()->getEditor()->getActiveLane());
        return followed != nullptr && std::abs(followed->range.defaultValue + 0.5f) < 1.0e-4f;
    });
    const auto image = renderBand(s);
    const int zeroY = juce::roundToInt(s.band()->getEditor()->valueToY(0.0));
    EXPECT_EQ(zeroY, image.getHeight() / 2) << "-100%..+100%: 0 is the middle";
    const auto background = image.getPixelAt(image.getWidth() - 4, 4);

    // Dashed: along the centre row the dashes alternate with what lies under them (the backdrop's plain grid
    // line), where a solid line would be one colour all the way.
    int changes = 0;
    for (int x = 61; x < 120; ++x)
        changes += image.getPixelAt(x, zeroY) != image.getPixelAt(x - 1, zeroY) ? 1 : 0;
    EXPECT_GE(changes, 10) << "a dashed centre line";

    // "+100%" at the top left.
    int text = 0;
    for (int y = 1; y < 11; ++y)
        for (int x = 3; x < 30; ++x)
            text += image.getPixelAt(x, y) != background ? 1 : 0;
    EXPECT_GT(text, 5) << "the +100% label is drawn";
}

// A row made shorter must not drop its scale labels between two frames.
TEST(AutomationLaneBipolarGuideTest, TheScaleLabelsFadeWithTheHeight) {
    const auto inkAt = [](int height) {
        juce::Component lane;
        lane.setSize(120, height);
        juce::Image image(juce::Image::ARGB, 120, height, true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            synth::ui::paintBipolarGuide(g, lane, -1.0, 1.0, (float)height * 0.5f);
        }
        int strongest = 0; // over the "+100%" label
        for (int y = 0; y < 11; ++y)
            for (int x = 0; x < 34; ++x)
                strongest = juce::jmax(strongest, (int)image.getPixelAt(x, y).getAlpha());
        return strongest;
    };
    EXPECT_EQ(inkAt(33), 0) << "gone where the three would touch";
    int last = 0;
    for (int height = 34; height <= 40; ++height) {
        const int ink = inkAt(height);
        EXPECT_GT(ink, last) << height << " px";
        EXPECT_LT(ink - last, 70) << height << " px: no jump";
        last = ink;
    }
    EXPECT_EQ(inkAt(41), last) << "whole from the default row height on";
    EXPECT_EQ(inkAt(54), last);
    EXPECT_FLOAT_EQ(synth::ui::bipolarLabelStrength(40), 1.0f);
}

TEST_F(TimelinePanelIntegrationTest, TheBandIsOneNamedTabStopWithAValueAndATooltip) {
    AmountScene s;
    auto* band = s.band();
    ASSERT_NE(band, nullptr);
    const auto title = s.row()->getInfo().sourceTitle;
    EXPECT_EQ(band->getTitle(), title + " to Filter Cutoff amount");
    EXPECT_TRUE(band->getWantsKeyboardFocus());
    EXPECT_FALSE(band->getEditor()->getWantsKeyboardFocus()) << "one Tab stop, not two";
    EXPECT_FALSE(band->getEditor()->isAccessible());
    EXPECT_EQ(band->getTooltip().upToFirstOccurrenceOf(".", false, false), "Drag to set how much " + title + " moves " +
                                                                               synth::modJoin("Filter", "Cutoff") +
                                                                               "; draw to change it over time");
    EXPECT_TRUE(band->getTooltip().contains("Up/Down"));

    // Built directly: JUCE hands out a component's handler only once it is on a native window.
    const auto handlerOwner = band->createAccessibilityHandler();
    auto* handler = handlerOwner.get();
    ASSERT_NE(handler, nullptr);
    EXPECT_EQ(handler->getRole(), juce::AccessibilityRole::slider);
    auto* value = handler->getValueInterface();
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(value->getCurrentValueAsString(), "+50%");
    EXPECT_FALSE(value->isReadOnly());
    value->setValue(-0.2);
    EXPECT_NEAR(s.amount(), -0.2f, 1.0e-4f) << "a screen reader sets the knob";

    s.panel().setActiveTool(synth::ui::EditTool::Draw);
    s.doubleClick({s.x(16.0), s.yFor(0.3)});
    s.tick(20.0);
    EXPECT_TRUE(value->isReadOnly()) << "the lane decides now";
    EXPECT_NEAR((double)value->getCurrentValue(), 0.3, 0.06) << "drawn by pixel, so within a pixel of 0.3";
    EXPECT_TRUE(band->getTooltip().startsWith("Draw to change how much"));
}

TEST_F(TimelinePanelIntegrationTest, AShapeBoxStampsOntoTheAmountLaneInOneUndoStep) {
    AmountScene s;
    ASSERT_NE(s.band(), nullptr);
    s.panel().setActiveTool(synth::ui::EditTool::Draw);
    s.panel().setDrawShape(synth::ui::DrawShape::Square);
    ASSERT_EQ(s.band()->getEditor()->getDrawShape(), synth::ui::DrawShape::Square) << "the band follows the shape";

    // Snap is one bar, so a box over bars 2-3 is two square cycles swinging -50%..+50%.
    s.drag({s.x(4.0), s.yFor(0.5)}, {s.x(12.0), s.yFor(-0.5)}, 12);
    synth::test::waitUntil([&] { return s.amountLane() != nullptr && s.amountLane()->points.size() == 2u * 2u + 1u; });

    const auto* lane = s.amountLane();
    ASSERT_NE(lane, nullptr) << "the stamp created the amount lane";
    ASSERT_EQ(lane->points.size(), 2u * 2u + 1u) << "two cycles and the close";
    EXPECT_NEAR(lane->points.front().beat, 4.0, 1.0e-6);
    EXPECT_NEAR(lane->points.front().value, 0.5, 0.05);
    EXPECT_NEAR(lane->points[1].value, -0.5, 0.05) << "below the centre: inverted half of the square";
    EXPECT_NEAR(lane->points.back().beat, 12.0, 1.0e-6);

    ASSERT_TRUE(s.undo().undo());
    EXPECT_EQ(s.amountLane(), nullptr) << "one undo takes the stamp and the lane";
}

// A modulator row's amount lane is edited by the same AutomationLaneEditor: pressing its line and letting go anywhere
// (every few rows of the band, past either edge, away from the last drag position, after standing still) commits
// exactly what the last drag event drew, as one undo step that the band writes into the real doc.
TEST_F(TimelinePanelIntegrationTest, TheAmountLaneBendCommitsTheLastDrawnFrameWhereverTheReleaseIs) {
    AmountScene s;
    s.doubleClick({s.x(8.0), s.yFor(0.75)});
    s.doubleClick({s.x(24.0), s.yFor(-0.5)});
    synth::test::waitUntil([&] { return s.amountLane() != nullptr && s.amountLane()->points.size() == 2u; });
    ASSERT_NE(s.amountLane(), nullptr);
    ASSERT_EQ(s.amountLane()->points.size(), 2u);
    auto* editor = s.band()->getEditor();
    const float midY = s.yFor(0.125); // the line's value half-way between 0.75 and -0.5
    const juce::Point<float> press{s.x(16.0), midY};
    ASSERT_EQ(s.target(press).first, editor) << "the editor takes a press on the line";
    const int height = editor->getHeight();
    int checked = 0;
    for (int variant = 0; variant < 5; ++variant)
        for (int row = -4; row <= height + 3; row += 7) {
            const auto before = s.doc().toVar();
            const float tensionBefore = s.amountLane()->points[0].tension;
            auto [hit, local] = s.target(press);
            ASSERT_EQ(hit, editor);
            hit->mouseDown(makeClickEvent(*hit, local, leftButton()));
            const float dir = (float)row > midY ? 1.0f : -1.0f;
            auto at = local;
            for (float y = midY + dir; dir > 0 ? y <= (float)row : y >= (float)row; y += dir * 3.0f) {
                at = {local.x, y};
                hit->mouseDrag(makeDragEvent(*hit, at, local, leftButton()));
            }
            if (variant == 4)
                for (int tick = 0; tick < 6; ++tick)
                    editor->tickEdgeScrollForTest();
            const auto drawn = editor->getBendPreviewPointsForTest();
            const juce::Point<float> ends[] = {
                at, {at.x, at.y + 7.0f}, {at.x, -20.0f}, {at.x, (float)height + 20.0f}, at};
            hit->mouseUp(makeDragEvent(*hit, ends[variant], local, leftButton()));
            const auto* lane = s.amountLane();
            ASSERT_NE(lane, nullptr);
            EXPECT_NEAR(lane->points[0].tension, drawn[0].tension, 1.0e-6f) << "variant " << variant << " row " << row;
            EXPECT_EQ(lane->points[0].curve, drawn[0].curve) << "variant " << variant << " row " << row;
            if (lane->points[0].tension != tensionBefore || lane->points[0].curve != 1) {
                ASSERT_TRUE(s.undo().undo()) << "one undo step";
                EXPECT_TRUE(juce::JSON::toString(s.doc().toVar()) == juce::JSON::toString(before))
                    << "undo restores variant " << variant << " row " << row;
            }
            ++checked;
        }
    EXPECT_GT(checked, 30);
}

// An amount row without a lane yet: the band takes the press, and the point it starts the lane with is held the same
// way.
TEST_F(TimelinePanelIntegrationTest, APressThatStartsAnAmountLaneHoldsItsFirstPoint) {
    AmountScene s;
    const juce::Point<float> from(s.x(16.0), s.yFor(-0.25)), to(s.x(24.0), s.yFor(0.5));
    juce::Component* band = s.band();
    ASSERT_NE(band, nullptr);
    synth::ui::test::sendClicks(*band, from, 1);
    band->mouseDown(synth::ui::test::clickCountEvent(*band, from, from, 2, false));
    EXPECT_EQ(s.band()->getEditor()->getPointsForTest().size(), 1u);
    EXPECT_EQ(s.amountLane(), nullptr) << "the lane starts on the release";
    band->mouseDrag(synth::ui::test::clickCountEvent(*band, to, from, 1, true));
    band->mouseUp(synth::ui::test::clickCountEvent(*band, to, from, 1, true));
    ASSERT_NE(s.amountLane(), nullptr);
    ASSERT_EQ(s.amountLane()->points.size(), 1u);
    EXPECT_EQ(s.amountLane()->points[0].beat, 24.0);
    EXPECT_NEAR(s.amountLane()->points[0].value, 0.5, 0.06);
    ASSERT_TRUE(s.undo().undo());
    EXPECT_EQ(s.amountLane(), nullptr) << "one undo step";
}
