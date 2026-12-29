// AutomationLanesNoiseTests.cpp -- the Noise draw shape: its seeded random steps, what Smooth does to them, the
// stroke that draws them, the Smooth row under the shape list and the one in an LFO row's Shape menu.

#include "../../../TestMode/TestModeRig.h"
#include "../../../TestWait.h"
#include "AutomationLanesModulatorHost.h"
#include "AutomationLanesTestFixture.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/LaneShapeGenerator.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/SmoothRow.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorBand.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorShapeBox.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <set>

using namespace automation_lanes_test;
using namespace modulator_rows_test;
using synth::AutomationLane;
using synth::TrackKind;
using synth::ui::DrawShape;
using synth::ui::DrawShapeFlyout;
using synth::ui::EditTool;
using synth::ui::generateShapePoints;

namespace {

constexpr int kNoiseHold = static_cast<int>(synth::BreakpointCurve::Hold);

std::vector<AutomationLane::Breakpoint> noisePoints(double end, std::uint64_t seed, double smooth) {
    return generateShapePoints(DrawShape::Noise, 0.0, end, 1.0, 0.0, 100.0, synth::ui::kSinePointsPerCycle,
                               {seed, smooth});
}

std::vector<double> valuesOf(const std::vector<AutomationLane::Breakpoint>& points) {
    std::vector<double> values;
    for (const auto& p : points)
        values.push_back(p.value);
    return values;
}

// An open track with one [0, 100] lane, Draw picked with Noise, and seeds the test chooses.
struct NoiseLane : LanesPanel {
    synth::LaneId lane;
    synth::ui::AutomationLaneEditor* editor = nullptr;
    std::unique_ptr<DrawShapeFlyout> flyout;
    std::uint64_t nextSeed = 1;

    NoiseLane() {
        const auto bass = doc.addTrack(TrackKind::Midi, "Bass");
        lane = addLane(bass, "cutoff");
        panel.setTrackAutomationExpanded(bass, true);
        editor = panel.laneEditorForTest(lane);
        editor->getShapeGesture().setNoiseSeedSourceForTest([this] { return nextSeed++; });
        synth::ui::test_hooks::drawShapeFlyoutHookForTest() = [this](std::unique_ptr<DrawShapeFlyout> opened) {
            flyout = std::move(opened);
        };
        panel.setActiveTool(EditTool::Draw);
        panel.setDrawShape(DrawShape::Noise);
    }
    ~NoiseLane() { synth::ui::test_hooks::drawShapeFlyoutHookForTest() = nullptr; }

    const std::vector<AutomationLane::Breakpoint>& points() const { return doc.getLane(lane)->points; }
    float xAt(double beat) { return (float)panel.getViewState().beatToX(beat); }
    juce::Point<float> at(double beat, double value) { return {xAt(beat), (float)editor->valueToY(value)}; }
    void box(double from, double to) { dragAcross(*editor, at(from, 90.0), at(to, 10.0), 6); }
};

} // namespace

TEST(NoiseShapeGenerator, TheSameSeedDrawsTheSameValuesAndAnotherSeedDoesNot) {
    EXPECT_EQ(valuesOf(noisePoints(8.0, 7, 0.0)), valuesOf(noisePoints(8.0, 7, 0.0)));
    EXPECT_NE(valuesOf(noisePoints(8.0, 7, 0.0)), valuesOf(noisePoints(8.0, 8, 0.0)));
}

TEST(NoiseShapeGenerator, MoreStepsKeepTheValuesOfTheStepsThereAlready) {
    const auto four = noisePoints(4.0, 7, 0.0);
    const auto eight = noisePoints(8.0, 7, 0.0);
    for (std::size_t i = 0; i < 4; ++i)
        EXPECT_DOUBLE_EQ(four[i].value, eight[i].value) << "step " << i;
}

TEST(NoiseShapeGenerator, SmoothZeroIsOneHeldValuePerStepInRange) {
    const auto points = noisePoints(12.0, 3, 0.0);
    ASSERT_EQ(points.size(), 13u) << "a point per step and the closing one";
    std::set<double> distinct;
    for (std::size_t i = 0; i < 12; ++i) {
        EXPECT_DOUBLE_EQ(points[i].beat, (double)i);
        EXPECT_EQ(points[i].curve, kNoiseHold);
        EXPECT_GE(points[i].value, 0.0);
        EXPECT_LE(points[i].value, 100.0);
        distinct.insert(points[i].value);
    }
    EXPECT_GT(distinct.size(), 6u);
    EXPECT_DOUBLE_EQ(points.back().value, points[11].value) << "the end holds the last step";
}

TEST(NoiseShapeGenerator, SmoothEasesFromTheStepBeforeWithoutOvershootAtHalfAndFull) {
    for (const double smooth : {0.5, 1.0}) {
        const auto hard = noisePoints(8.0, 11, 0.0);
        const auto points = noisePoints(8.0, 11, smooth);
        EXPECT_LE((long long)points.size(), synth::ui::estimateShapePointCount(DrawShape::Noise, 0.0, 8.0, 1.0,
                                                                               synth::ui::kSinePointsPerCycle, smooth));
        for (std::size_t i = 1; i < points.size(); ++i)
            EXPECT_LT(points[i - 1].beat, points[i].beat) << smooth;
        for (const auto& p : points) {
            const auto step = std::min((std::size_t)p.beat, (std::size_t)7);
            const double to = hard[step].value;
            const double from = step > 0 ? hard[step - 1].value : to;
            EXPECT_GE(p.value, std::min(from, to) - 1e-9) << smooth << " at " << p.beat;
            EXPECT_LE(p.value, std::max(from, to) + 1e-9) << smooth << " at " << p.beat;
        }
    }
    const auto half = noisePoints(8.0, 11, 0.5);
    const auto hard = noisePoints(8.0, 11, 0.0);
    const auto atThreeHalfBeats = std::find_if(half.begin(), half.end(), [](const auto& p) { return p.beat == 3.5; });
    ASSERT_NE(atThreeHalfBeats, half.end());
    EXPECT_DOUBLE_EQ(atThreeHalfBeats->value, hard[3].value) << "at 50% the step has arrived half way through";
}

TEST(AutomationLanesNoiseTest, ABoxStrokeDrawsStepsThePreviewShowedAsOneUndoStep) {
    NoiseLane f;
    ASSERT_NE(f.editor, nullptr);
    f.undo.clearUndoHistory();
    const auto from = f.at(0.0, 90.0), to = f.at(4.0, 10.0);
    f.editor->mouseDown(makeClickEvent(*f.editor, from, leftButton()));
    f.editor->mouseDrag(makeDragEvent(*f.editor, to, from, leftButton()));
    const auto seed = f.editor->getShapeGesture().getNoiseSeedForTest();
    EXPECT_TRUE(f.editor->getShapeGesture().getChipText().startsWith("4 steps"))
        << f.editor->getShapeGesture().getChipText();
    const auto preview = f.editor->getShapeGesture().drawnPreviewLine();
    f.editor->mouseDrag(makeDragEvent(*f.editor, to, from, leftButton()));
    EXPECT_EQ(f.editor->getShapeGesture().drawnPreviewLine(), preview) << "a redraw does not reshuffle";
    f.editor->mouseUp(makeClickEvent(*f.editor, to, leftButton()));

    const auto drawn = valuesOf(f.points());
    ASSERT_EQ(drawn.size(), 5u);
    // The box's ends as the editor reads them: a press lands on a whole pixel, not on the asked-for value.
    const double lo = f.editor->yToValue(juce::roundToInt(to.y)), hi = f.editor->yToValue(juce::roundToInt(from.y));
    for (std::size_t i = 0; i < 4; ++i)
        EXPECT_NEAR(drawn[i], lo + (hi - lo) * synth::ui::noiseStepValue(seed, (long long)i), 1.0) << "step " << i;
    EXPECT_TRUE(f.undo.undo());
    EXPECT_TRUE(f.points().empty()) << "one stroke, one undo step";
    EXPECT_TRUE(f.undo.redo());
    EXPECT_EQ(valuesOf(f.points()), drawn) << "redo brings back the same values";
}

TEST(AutomationLanesNoiseTest, EveryNewStrokeTakesNewValues) {
    NoiseLane f;
    f.box(0.0, 4.0);
    const auto first = valuesOf(f.points());
    f.box(0.0, 4.0);
    EXPECT_NE(valuesOf(f.points()), first);
}

TEST(AutomationLanesNoiseTest, TheShapeListShowsSmoothOnlyForNoiseAndDownReachesIt) {
    NoiseLane f;
    f.panel.setDrawShape(DrawShape::Square);
    f.panel.openShapeFlyout();
    ASSERT_NE(f.flyout, nullptr);
    EXPECT_EQ(f.flyout->getSmoothRow(), nullptr);

    f.panel.setDrawShape(DrawShape::Noise);
    f.panel.openShapeFlyout();
    ASSERT_NE(f.flyout, nullptr);
    auto* smooth = f.flyout->getSmoothRow();
    ASSERT_NE(smooth, nullptr);
    EXPECT_EQ(smooth->getSlider().getTitle(), "Smooth");
    EXPECT_EQ(smooth->getSlider().getTextFromValue(smooth->getValue()), "0%");
    EXPECT_GT(smooth->getY(), f.flyout->getRow(DrawShape::Noise)->getBottom()) << "under the list, after a rule";

    EXPECT_TRUE(f.flyout->keyPressed(juce::KeyPress(juce::KeyPress::endKey)));
    EXPECT_TRUE(smooth->getSlider().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_NEAR(f.panel.getAutomationLanes().getNoiseSmooth(), 0.05, 1e-9);
    EXPECT_NEAR(f.editor->getShapeGesture().getNoiseSmooth(), 0.05, 1e-9);
    EXPECT_FALSE(smooth->getSlider().keyPressed(juce::KeyPress(juce::KeyPress::upKey))) << "Up goes back to the list";

    f.panel.openShapeFlyout();
    ASSERT_NE(f.flyout->getSmoothRow(), nullptr);
    EXPECT_NEAR(f.flyout->getSmoothRow()->getValue(), 0.05, 1e-9) << "remembered for the next stroke";
}

TEST(AutomationLanesNoiseTest, DownFromTheNoiseRowReachesFormulaThenSmoothInsteadOfWrapping) {
    NoiseLane f;
    f.panel.openShapeFlyout();
    ASSERT_NE(f.flyout, nullptr);
    EXPECT_TRUE(f.flyout->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_EQ(f.flyout->getFocusedShape(), DrawShape::Formula);
    EXPECT_TRUE(f.flyout->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(f.flyout->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(f.panel.getDrawShape(), DrawShape::Noise) << "Return on Smooth keeps the shape; a wrap would pick Free";
    EXPECT_TRUE(f.flyout->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_EQ(f.flyout->getFocusedShape(), DrawShape::Formula);
}

TEST(AutomationLanesNoiseTest, ASmoothStrokeCommitsTheEasedPoints) {
    NoiseLane f;
    f.panel.getAutomationLanes().setNoiseSmooth(1.0);
    f.box(0.0, 4.0);
    ASSERT_GT(f.points().size(), 5u) << "ramps, not one held point a step";
    for (const auto& p : f.points()) {
        EXPECT_GE(p.value, 10.0 - 1.0);
        EXPECT_LE(p.value, 90.0 + 1.0);
    }
}

TEST(AutomationLanesNoiseTest, ACloseBracketDuringTheDragKeepsTheEarlierSteps) {
    NoiseLane f;
    f.panel.getViewState().snapEnabled = false;
    const auto from = f.at(0.0, 90.0), to = f.at(4.0, 10.0);
    f.editor->mouseDown(makeClickEvent(*f.editor, from, leftButton()));
    f.editor->mouseDrag(makeDragEvent(*f.editor, to, from, leftButton()));
    EXPECT_TRUE(f.editor->keyPressed(juce::KeyPress(']', juce::ModifierKeys::noModifiers, ']')));
    const auto seed = f.editor->getShapeGesture().getNoiseSeedForTest();
    EXPECT_TRUE(f.editor->getShapeGesture().getChipText().startsWith("5 steps"))
        << f.editor->getShapeGesture().getChipText();
    f.editor->mouseUp(makeClickEvent(*f.editor, to, leftButton()));
    EXPECT_EQ(seed, 1u) << "one stroke, one seed";
    ASSERT_EQ(f.points().size(), 6u);
    // The box's ends as the editor reads them: a press lands on a whole pixel, not on the asked-for value.
    const double lo = f.editor->yToValue(juce::roundToInt(to.y)), hi = f.editor->yToValue(juce::roundToInt(from.y));
    for (std::size_t i = 0; i < 5; ++i)
        EXPECT_NEAR(f.points()[i].value, lo + (hi - lo) * synth::ui::noiseStepValue(seed, (long long)i), 1.0) << i;
}

TEST(AutomationLanesNoiseTest, AStampOverARangeTakesAFreshSeedAndIsOneUndoStep) {
    NoiseLane f;
    f.panel.setActiveTool(EditTool::Range);
    dragAcross(*f.editor, {f.xAt(0.0), 10.0f}, {f.xAt(4.0), 10.0f}, 6);
    f.undo.clearUndoHistory();
    f.panel.pickDrawShape(DrawShape::Noise);
    const auto first = valuesOf(f.points());
    ASSERT_EQ(first.size(), 5u);
    f.panel.pickDrawShape(DrawShape::Noise);
    EXPECT_NE(valuesOf(f.points()), first);
    EXPECT_TRUE(f.undo.undo());
    EXPECT_EQ(valuesOf(f.points()), first);
}

TEST(AutomationLanesNoiseTest, SmoothReachesALaneEditorMadeAfterItWasSet) {
    NoiseLane f;
    f.panel.getAutomationLanes().setNoiseSmooth(0.4);
    const auto lead = f.doc.addTrack(TrackKind::Midi, "Lead");
    const auto other = f.addLane(lead, "resonance");
    f.panel.setTrackAutomationExpanded(lead, true);
    auto* editor = f.panel.laneEditorForTest(other);
    ASSERT_NE(editor, nullptr);
    EXPECT_DOUBLE_EQ(editor->getShapeGesture().getNoiseSmooth(), 0.4);
}

TEST(AutomationLanesNoiseTest, SmoothReachesAModulatorBandsEditor) {
    HostedLanes h;
    h.host.modulators = {lfoInfo("1")};
    auto& f = h.f;
    f.panel.getAutomationLanes().setNoiseSmooth(0.4);
    const auto bass = f.doc.addTrack(TrackKind::Midi, "Bass");
    const auto cutoff = f.addLane(bass, "cutoff");
    f.panel.setTrackAutomationExpanded(bass, true);
    auto* band = f.panel.modulatorBandForTest(cutoff, 0);
    ASSERT_NE(band, nullptr);
    ASSERT_NE(band->getEditor(), nullptr);
    EXPECT_DOUBLE_EQ(band->getEditor()->getShapeGesture().getNoiseSmooth(), 0.4);
}

TEST(AutomationLanesNoiseTest, ShiftSevenPicksNoise) {
    NoiseLane f;
    f.panel.setDrawShape(DrawShape::Free);
    EXPECT_TRUE(f.panel.keyPressed(juce::KeyPress('7', juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_EQ(f.panel.getDrawShape(), DrawShape::Noise);
}

TEST(AutomationLanesNoiseTest, AnLfoRowsMenuOffersSmoothForSampleAndHoldOnlyAndWritesGlide) {
    HostedLanes h;
    h.host.modulators = {lfoInfo("1")};
    auto& f = h.f;
    const auto bass = f.doc.addTrack(TrackKind::Midi, "Bass");
    const auto cutoff = f.addLane(bass, "cutoff");
    f.panel.setTrackAutomationExpanded(bass, true);
    auto* row = f.panel.modulatorRowForTest(cutoff, 0);
    ASSERT_NE(row, nullptr);
    auto& shape = row->getShapeCombo();

    const auto count = [](const juce::PopupMenu& menu) {
        juce::PopupMenu::MenuItemIterator it(menu);
        int n = 0;
        while (it.next())
            ++n;
        return n;
    };
    const int shapesOnly = count(shape.popupMenuForShowing());

    h.host.values["lfo-1.shape"] = 4.0f;
    row->refreshValues();
    EXPECT_EQ(count(shape.popupMenuForShowing()), shapesOnly + 2) << "a separator and the Smooth row";
    EXPECT_EQ(shape.getNumItems(), shapesOnly) << "never one of the combo's own items";

    h.host.phases.clear();
    shape.onSmoothChange(0.4);
    EXPECT_FLOAT_EQ(h.host.values["lfo-1.glide"], 0.4f);
    ASSERT_EQ(h.host.phases.size(), 1u);
    EXPECT_EQ(h.host.phases.front(), ParameterEditPhase::Once) << "a key press is one whole edit";

    h.host.phases.clear();
    shape.onSmoothDragStart();
    shape.onSmoothChange(0.6);
    shape.onSmoothDragEnd();
    EXPECT_EQ(h.host.phases, (std::vector<ParameterEditPhase>{ParameterEditPhase::Begin, ParameterEditPhase::Change,
                                                              ParameterEditPhase::End}))
        << "a drag is one undo step";
}

// The keys on a real menu window: the arrows skip a row no click triggers, so Down from the last shape has to reach the
// bar by itself, and Return has to close the menu without picking the shape still highlighted behind it.
TEST(AutomationLanesNoiseTest, ReturnOnTheSmoothRowClosesTheShapeMenuAndKeepsSampleAndHold) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        GTEST_SKIP() << "no native menu window in this environment";
    HostedLanes h;
    h.host.modulators = {lfoInfo("1")};
    auto& f = h.f;
    const auto bass = f.doc.addTrack(TrackKind::Midi, "Bass");
    const auto cutoff = f.addLane(bass, "cutoff");
    f.panel.setTrackAutomationExpanded(bass, true);
    auto* row = f.panel.modulatorRowForTest(cutoff, 0);
    ASSERT_NE(row, nullptr);
    h.host.values["lfo-1.shape"] = 4.0f;
    row->refreshValues();
    auto& shape = row->getShapeCombo();

    auto& desktop = juce::Desktop::getInstance();
    const auto smoothRowIn = [](juce::Component& window) -> synth::ui::SmoothRow* {
        for (auto* item : window.getChildren())
            for (auto* custom : item->getChildren())
                for (auto* child : custom->getChildren())
                    if (auto* smooth = dynamic_cast<synth::ui::SmoothRow*>(child))
                        return smooth;
        return nullptr;
    };
    juce::Component::SafePointer<juce::Component> window;
    shape.showPopup();
    ASSERT_TRUE(synth::test::waitUntil(
        [&] {
            for (int i = 0; i < desktop.getNumComponents(); ++i)
                if (smoothRowIn(*desktop.getComponent(i)) != nullptr)
                    window = desktop.getComponent(i);
            return window != nullptr;
        },
        2000));
    auto* smooth = smoothRowIn(*window);
    ASSERT_NE(smooth, nullptr);
    const auto press = [&](int code) {
        window->getPeer()->handleKeyPress(juce::KeyPress(code));
        testmode_rig::pump(20);
    };

    press(juce::KeyPress::downKey); // S&H, highlighted on open, to Custom
    press(juce::KeyPress::downKey); // on to the bar
    EXPECT_TRUE(smooth->isKeyed());
    const auto before = h.host.values["lfo-1.glide"];
    press(juce::KeyPress::rightKey);
    EXPECT_GT(h.host.values["lfo-1.glide"], before);
    press(juce::KeyPress::returnKey);
    EXPECT_TRUE(synth::test::waitUntil([&] { return window == nullptr || !window->isVisible(); }, 2000));
    EXPECT_EQ(shape.getSelectedId(), 5) << "Sample & Hold stays";
    juce::PopupMenu::dismissAllActiveMenus();
    testmode_rig::pump(50);
}
