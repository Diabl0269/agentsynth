// AutomationLanesFormulaTests.cpp -- the Draw pen's "Draw your own..." on an automation lane: the list's last row opens
// the "Draw or type" box, using it fills a lane range or arms the pen, and a mistake changes nothing.

#include "AutomationLanesTestFixture.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"
#include "UI/Timeline/EditToolStrip.h"

using namespace automation_lanes_test;
using synth::TrackKind;
using synth::ui::AutomationLaneEditor;
using synth::ui::DrawShape;
using synth::ui::DrawShapeFlyout;
using synth::ui::EditTool;
using synth::ui::FormulaPanel;

namespace {

struct FormulaLane : LanesPanel {
    synth::LaneId lane;
    AutomationLaneEditor* editor = nullptr;
    std::unique_ptr<DrawShapeFlyout> flyout;
    std::unique_ptr<juce::Component> opened;

    FormulaLane() {
        const auto bass = doc.addTrack(TrackKind::Midi, "Bass");
        lane = addLane(bass, "cutoff");
        panel.setTrackAutomationExpanded(bass, true);
        editor = panel.laneEditorForTest(lane);
        synth::ui::test_hooks::drawShapeFlyoutHookForTest() = [this](std::unique_ptr<DrawShapeFlyout> f) {
            flyout = std::move(f);
        };
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> c,
                                                                 juce::Rectangle<int>) {
            opened = std::move(c);
            return nullptr;
        };
        undo.clearUndoHistory();
    }
    ~FormulaLane() {
        synth::ui::test_hooks::drawShapeFlyoutHookForTest() = nullptr;
        synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
    }

    float xAt(double beat) { return (float)panel.getViewState().beatToX(beat); }
    float yAt(double value) { return (float)editor->valueToY(value); }

    /** The keyboard path: the list, End, Return. */
    FormulaPanel* openBox() {
        opened.reset();
        panel.openShapeFlyout();
        flyout->keyPressed(juce::KeyPress(juce::KeyPress::endKey));
        flyout->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        return dynamic_cast<FormulaPanel*>(opened.get());
    }
    const std::vector<synth::AutomationLane::Breakpoint>& points() { return doc.getLane(lane)->points; }
};

} // namespace

TEST(AutomationLanesFormulaTest, TheListsLastRowIsFormulaWithNoShortcutAndOpensTheBoxWithoutChangingThePen) {
    FormulaLane f;
    const auto pen = f.panel.getDrawShape();
    auto* box = f.openBox();
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getUseButton().getButtonText(), "Use on lane");
    EXPECT_EQ(f.panel.getDrawShape(), pen);
    auto* row = f.flyout->getRow(DrawShape::Formula);
    ASSERT_NE(row, nullptr);
    auto* noise = f.flyout->getRow(DrawShape::Noise);
    EXPECT_GT(row->getY(), noise->getBottom()) << "a rule sits between them";
    EXPECT_GE(f.flyout->getHeight(), row->getBottom());
}

TEST(AutomationLanesFormulaTest, UseFillsTheLaneRangeInOneUndoStep) {
    FormulaLane f;
    f.panel.setActiveTool(EditTool::Range);
    dragAcross(*f.editor, {f.xAt(0.0), 10.0f}, {f.xAt(4.0), 10.0f}, 6);
    auto* box = f.openBox();
    ASSERT_NE(box, nullptr);

    box->setText("sin(3*pi*x");
    box->use();
    EXPECT_TRUE(f.points().empty()) << "a mistake changes nothing";
    EXPECT_FALSE(f.undo.canUndo());

    box->setText("x");
    box->use();
    EXPECT_EQ(f.panel.getDrawShape(), DrawShape::Formula);
    EXPECT_EQ(f.panel.getActiveTool(), EditTool::Draw);
    ASSERT_GE(f.points().size(), 3u);
    EXPECT_DOUBLE_EQ(f.points().front().beat, 0.0);
    EXPECT_NEAR(f.points().front().value, 0.0, 1e-6) << "the lane's minimum";
    EXPECT_NEAR(f.points()[1].value, 100.0, 1e-4) << "its maximum at the end of the cycle";
    EXPECT_DOUBLE_EQ(f.points().back().beat, 4.0);
    f.undo.undo();
    EXPECT_TRUE(f.points().empty()) << "one step takes it off";
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(AutomationLanesFormulaTest, WithNoRangeUseArmsThePenAndTheNextBoxStampsIt) {
    FormulaLane f;
    auto* box = f.openBox();
    ASSERT_NE(box, nullptr);
    box->setText("sin(pi*x)");
    box->use();
    EXPECT_TRUE(f.points().empty());
    EXPECT_EQ(f.editor->getDrawShape(), DrawShape::Formula);

    const juce::Point<float> from{f.xAt(0.0) + 3.0f, f.yAt(80.0)}, to{f.xAt(4.0) - 3.0f, f.yAt(20.0)};
    f.editor->mouseDown(makeClickEvent(*f.editor, from, leftButton()));
    f.editor->mouseDrag(makeDragEvent(*f.editor, to, from, leftButton()));
    f.editor->mouseUp(makeDragEvent(*f.editor, to, from, leftButton()));
    ASSERT_GT(f.points().size(), 8u);
    EXPECT_NEAR(f.points().front().value, 50.0, 3.0) << "sin(-pi) is the middle";
    f.undo.undo();
    EXPECT_TRUE(f.points().empty());
}

TEST(AutomationLanesFormulaTest, TheBoxOpensAgainWithTheFormulaLastUsed) {
    FormulaLane f;
    auto* box = f.openBox();
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(box->getField().getText().isEmpty());
    box->setText("x^3");
    box->use();
    box = f.openBox();
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getField().getText(), "x^3");
}

// A lane opened after the formula was used, and one that was already there, both stamp it.
TEST(AutomationLanesFormulaTest, ALaneAddedLaterStampsTheSameFormula) {
    FormulaLane f;
    auto* box = f.openBox();
    ASSERT_NE(box, nullptr);
    box->setText("x");
    box->use();
    const auto later = f.doc.addTrack(TrackKind::Midi, "Lead");
    const auto lane = f.addLane(later, "resonance");
    f.panel.setTrackAutomationExpanded(later, true);
    auto* editor = f.panel.laneEditorForTest(lane);
    ASSERT_NE(editor, nullptr);
    EXPECT_EQ(editor->getDrawShape(), DrawShape::Formula);
    EXPECT_EQ(editor->getShapeGesture().getFormulaWave()->points.size(), 2u);
}
