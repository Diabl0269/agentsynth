// AutomationLanesTypedValueTests.cpp -- the ways to type a point's value: the point menu, the lane header's value
// slot (one or several points, also scrolled out of view) and the hover value label. Mouse events and keys on the real
// panel.

#include "AutomationLanesAmountFixture.h"
#include "AutomationLanesMenuFixture.h"
#include "AutomationLanesTestFixture.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/SelectedValueEntry.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneTypedValue.h"
#include <array>

using namespace automation_lanes_test;
using lane_menu_test::MenuCapture;
using synth::TrackKind;
using synth::ui::AutomationLaneEditor;
using synth::ui::AutomationLaneHeaderComponent;
using synth::ui::PointValueField;

namespace {

// One lane with points at beats 1, 2 and 3 valued 20, 60 and 40, in a 0..100 range.
struct TypedLanes : LanesPanel {
    synth::TrackId bass;
    synth::LaneId lane;
    AutomationLaneEditor* editor = nullptr;
    AutomationLaneHeaderComponent* header = nullptr;

    TypedLanes() {
        synth::ui::setReducedMotionForTest(true);
        bass = doc.addTrack(TrackKind::Midi, "Bass");
        lane = addLane(bass, "cutoff");
        for (int i = 0; i < 3; ++i)
            doc.addBreakpoint(lane, 1.0 + i, std::array{20.0, 60.0, 40.0}[(size_t)i]);
        panel.setTrackAutomationExpanded(bass, true);
        editor = panel.laneEditorForTest(lane);
        header = panel.laneHeaderForTest(lane);
        editor->setTool(AutomationLaneEditor::Tool::Pointer);
    }
    ~TypedLanes() { synth::ui::setReducedMotionForTest(std::nullopt); }

    std::vector<double> values() const {
        std::vector<double> out;
        for (const auto& p : doc.getLane(lane)->points)
            out.push_back(p.value);
        return out;
    }
    double rangeMax() const { return doc.getLane(lane)->range.maxValue; }
    double rangeMin() const { return doc.getLane(lane)->range.minValue; }
    juce::Point<float> at(double beat, double value) {
        return {(float)panel.getViewState().beatToX(beat), (float)editor->valueToY(value)};
    }
    void move(juce::Point<float> p) { editor->mouseMove(makeClickEvent(*editor, p, juce::ModifierKeys())); }
    void press(juce::Point<float> p) {
        editor->mouseDown(makeClickEvent(*editor, p, leftButton()));
        editor->mouseUp(makeClickEvent(*editor, p, leftButton()));
    }
    PointValueField& headerField() { return header->getValueEntry().getFieldForTest(); }
    // Presses the header's value slot with the mouse, types `text` and presses Return.
    void typeInHeader(const juce::String& text) {
        auto& readout = header->getReadout();
        const auto centre = readout.getLocalBounds().getCentre().toFloat();
        readout.mouseUp(makeClickEvent(readout, centre, leftButton()));
        ASSERT_TRUE(headerField().isOpen());
        headerField().setText(text, false);
        headerField().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    }
};

} // namespace

TEST(AutomationLanesTypedValueTest, TheSlotIsAButtonOnlyWhileAPointIsSelected) {
    TypedLanes f;
    auto& readout = f.header->getReadout();
    EXPECT_FALSE(readout.isButton());
    EXPECT_FALSE(readout.getWantsKeyboardFocus());
    EXPECT_FALSE(readout.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(f.headerField().isOpen());

    f.editor->getPointSelection().setSelection({2.0});
    EXPECT_TRUE(readout.isButton());
    EXPECT_TRUE(readout.getWantsKeyboardFocus());
    EXPECT_FALSE(readout.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space stays the transport";
    EXPECT_TRUE(readout.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(f.headerField().isOpen());
    EXPECT_EQ(f.headerField().getText(), "60.0");
    EXPECT_TRUE(f.headerField().keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(f.values(), (std::vector<double>{20.0, 60.0, 40.0})) << "Escape writes nothing";
}

TEST(AutomationLanesTypedValueTest, AValueTypedInTheHeaderReachesAPointScrolledOutOfView) {
    TypedLanes f;
    f.editor->getPointSelection().setSelection({2.0});
    f.panel.getViewState().scrollBeats(40.0);
    ASSERT_LT(f.panel.getViewState().beatToX(2.0), 0.0);
    ASSERT_TRUE(f.header->getReadout().isButton());
    f.typeInHeader("0.5");
    EXPECT_EQ(f.values(), (std::vector<double>{20.0, 0.5, 40.0}));
}

TEST(AutomationLanesTypedValueTest, OutOfRangeLandsOnTheEndAndWordsAreRefused) {
    TypedLanes f;
    f.editor->getPointSelection().setSelection({2.0});
    f.typeInHeader("100000");
    EXPECT_DOUBLE_EQ(f.values()[1], f.rangeMax());

    f.editor->getPointSelection().setSelection({2.0});
    f.typeInHeader("loud");
    EXPECT_TRUE(f.headerField().isOpen()) << "the box stays open";
    EXPECT_TRUE(f.headerField().isInvalid());
    EXPECT_DOUBLE_EQ(f.values()[1], f.rangeMax()) << "the old value stays";
}

TEST(AutomationLanesTypedValueTest, APlainValueForSeveralSetsTheFirstAndMovesTheRestInOneUndoStep) {
    TypedLanes f;
    AppUndoManager undo;
    f.panel.setUndoManager(&undo);
    f.panel.resized(); // the rebuilt headers need their bounds before a press lands
    f.editor = f.panel.laneEditorForTest(f.lane);
    f.header = f.panel.laneHeaderForTest(f.lane);
    f.editor->getPointSelection().setSelection({1.0, 2.0, 3.0});
    ASSERT_EQ(f.header->getReadout().getDisplayedText(), "3 points");
    f.typeInHeader("25");
    EXPECT_EQ(f.values(), (std::vector<double>{25.0, 65.0, 45.0}));
    EXPECT_EQ(f.editor->getPointSelection().size(), 3) << "the points stay selected";
    undo.undo();
    EXPECT_EQ(f.values(), (std::vector<double>{20.0, 60.0, 40.0}));
}

TEST(AutomationLanesTypedValueTest, PlusAndMinusMoveEverySelectedPointEachClamped) {
    TypedLanes f;
    const double max = f.rangeMax(), min = f.rangeMin();
    f.editor->getPointSelection().setSelection({1.0, 2.0, 3.0});
    f.typeInHeader("+10");
    EXPECT_EQ(f.values(), (std::vector<double>{30.0, 70.0, 50.0}));
    f.editor->getPointSelection().setSelection({1.0, 2.0, 3.0});
    f.typeInHeader("-500000");
    EXPECT_EQ(f.values(), (std::vector<double>{min, min, min}));
    f.editor->getPointSelection().setSelection({1.0, 2.0, 3.0});
    f.typeInHeader("+500000");
    EXPECT_EQ(f.values(), (std::vector<double>{max, max, max}));
}

TEST(AutomationLanesTypedValueTest, TextLeftAsItWasWritesNothingForSeveral) {
    TypedLanes f;
    f.editor->getPointSelection().setSelection({1.0, 2.0});
    const auto before = f.doc.getRevision();
    auto& readout = f.header->getReadout();
    readout.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    ASSERT_TRUE(f.headerField().isOpen());
    f.headerField().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_FALSE(f.headerField().isOpen());
    EXPECT_EQ(f.doc.getRevision(), before);
}

TEST(AutomationLanesTypedValueTest, ASinglePointReadsAMinusAsANegativeValue) {
    TypedLanes f;
    f.editor->getPointSelection().setSelection({2.0});
    f.typeInHeader("-500000");
    EXPECT_DOUBLE_EQ(f.values()[1], f.rangeMin()) << "a value, clamped, not a change of -500000 from 60";
}

TEST(AutomationLanesTypedValueTest, ThePointMenuOpensTheBoxAboveDeleteAndTheMenuKeyReachesIt) {
    TypedLanes f;
    MenuCapture menu;
    f.editor->getPointSelection().setSelection({2.0});
    f.editor->getPointSelection().setCursor(2.0);
    ASSERT_TRUE(f.editor->showContextMenuForKeyboardFocus());
    const auto title = juce::String::fromUTF8("Edit value\xe2\x80\xa6");
    ASSERT_EQ(menu.itemTexts(), juce::StringArray(title, "", "Delete point"));
    const auto* edit = findMenuItem(menu.menu, title);
    ASSERT_NE(edit, nullptr);
    EXPECT_EQ(edit->shortcutKeyDescription, juce::String::fromUTF8("\xe2\x86\xa9"));
    edit->action();
    EXPECT_TRUE(f.editor->getValueFieldForTest().isOpen());
    EXPECT_EQ(f.editor->getValueFieldForTest().getText(), "60.0");
}

TEST(AutomationLanesTypedValueTest, TheLabelStaysUnderThePointerAndAClickTurnsItIntoTheBox) {
    TypedLanes f;
    const auto dot = f.at(2.0, 60.0);
    f.move(dot);
    auto& bubble = f.editor->getPointBubbleForTest();
    ASSERT_TRUE(bubble.isShown());
    const auto label = bubble.getBounds().toFloat().getCentre();

    // Half way up, in the gap: still there.
    f.move({dot.x, (dot.y + label.y) * 0.5f});
    EXPECT_TRUE(bubble.isShown());
    f.move(label);
    EXPECT_TRUE(bubble.isShown());
    EXPECT_TRUE(bubble.isHovered());
    EXPECT_EQ(f.editor->getMouseCursor(), juce::MouseCursor(juce::MouseCursor::PointingHandCursor));

    f.press(label);
    ASSERT_TRUE(f.editor->getValueFieldForTest().isOpen());
    EXPECT_EQ(f.editor->getValueFieldForTest().getText(), "60.0");
    EXPECT_TRUE(f.editor->getValueFieldForTest().getBounds().contains(label.roundToInt()));
    EXPECT_EQ(f.values(), (std::vector<double>{20.0, 60.0, 40.0})) << "the press added no point";
}

TEST(AutomationLanesTypedValueTest, TheLabelGoesAwayOnceThePointerLeavesIt) {
    TypedLanes f;
    f.move(f.at(2.0, 60.0));
    auto& bubble = f.editor->getPointBubbleForTest();
    ASSERT_TRUE(bubble.isShown());
    const auto box = bubble.getBounds().toFloat();
    f.move({box.getRight() + 40.0f, box.getCentreY()});
    EXPECT_FALSE(bubble.isShown());
}

TEST(AutomationLanesTypedValueTest, APointUnderTheLabelKeepsItsOwnDrag) {
    TypedLanes f;
    f.move(f.at(2.0, 60.0));
    const auto box = f.editor->getPointBubbleForTest().getBounds().toFloat();
    const auto centre = box.getCentre();
    // A second point exactly where the label of the first is drawn.
    const double beat = f.panel.getViewState().xToBeat((double)centre.x);
    const double value = f.editor->yToValue((double)centre.y);
    f.doc.addBreakpoint(f.lane, beat, value);
    f.move(f.at(2.0, 60.0));
    f.press(centre);
    EXPECT_FALSE(f.editor->getValueFieldForTest().isOpen());
    EXPECT_TRUE(f.editor->getPointSelection().contains(beat)) << "the press grabbed the neighbour";
}

TEST(LaneTypedValueTest, ASignedNumberIsAChangeInTheUnitTheValuesAreReadIn) {
    const auto percent = [](const juce::String& text) -> std::optional<double> {
        return juce::jlimit(0.0, 1.0, text.getDoubleValue() / 100.0);
    };
    EXPECT_DOUBLE_EQ(*synth::ui::relativeDelta("+10", 0.0, 1.0, percent), 0.1);
    EXPECT_DOUBLE_EQ(*synth::ui::relativeDelta("-10 %", 0.0, 1.0, percent), -0.1);
    const auto hertz = [](const juce::String& text) -> std::optional<double> {
        const double scale = text.containsChar('k') ? 1000.0 : 1.0;
        return juce::jlimit(20.0, 20000.0, text.getDoubleValue() * scale);
    };
    EXPECT_DOUBLE_EQ(*synth::ui::relativeDelta("+5", 20.0, 20000.0, hertz), 5.0) << "not clamped up to 20 Hz";
    EXPECT_DOUBLE_EQ(*synth::ui::relativeDelta("-1 kHz", 20.0, 20000.0, hertz), -1000.0);
    EXPECT_FALSE(synth::ui::relativeDelta("500", 0.0, 1.0, percent).has_value());
    EXPECT_FALSE(synth::ui::relativeDelta("+", 0.0, 1.0, percent).has_value());
}

TEST_F(TimelinePanelIntegrationTest, AModulatorRowShowsTheSelectedAmountsAsAButtonThatTypesThem) {
    amount_test::AmountScene s;
    s.penStroke(8.0, -0.5, 24.0, 0.5);
    s.panel().setActiveTool(synth::ui::EditTool::Select);
    ASSERT_NE(s.amountLane(), nullptr);
    auto* band = s.band();
    auto* row = s.row();
    ASSERT_NE(row, nullptr);
    auto& readout = row->getSelectedReadout();
    EXPECT_FALSE(readout.isVisible()) << "no selection: the amount stays plain text";

    std::vector<double> beats, before;
    for (const auto& p : s.amountLane()->points) {
        beats.push_back(p.beat);
        before.push_back(p.value);
    }
    ASSERT_GT(beats.size(), 1u);
    band->getEditor()->getPointSelection().setSelection(beats);
    ASSERT_TRUE(readout.isVisible());
    EXPECT_TRUE(readout.isButton());
    EXPECT_EQ(readout.getDisplayedText(), juce::String((int)beats.size()) + " points");

    ASSERT_TRUE(readout.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    auto& field = row->getValueEntry().getFieldForTest();
    ASSERT_TRUE(field.isOpen());
    field.setText("-10", false);
    field.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    ASSERT_EQ(s.amountLane()->points.size(), before.size());
    for (std::size_t i = 0; i < before.size(); ++i)
        EXPECT_NEAR(s.amountLane()->points[i].value, juce::jmax(-1.0, before[i] - 0.1), 1.0e-4);
    ASSERT_TRUE(s.undo().undo());
    for (std::size_t i = 0; i < before.size(); ++i)
        EXPECT_NEAR(s.amountLane()->points[i].value, before[i], 1.0e-6) << "one undo step";
}
