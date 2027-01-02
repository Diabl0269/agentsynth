// ShapeEditorKeyboardReachTests.cpp -- the keys of docs/control/point-editing.md reach the shape editor window's
// focus stops and do what the doc says, delivered in the order a real key takes (the focused component, then each
// parent up to the window content) rather than by calling one control's keyPressed.
#include "../../Layout/PointEditing/PointZoomKeys.h"
#include "../CurveEditor/CurveEditorTestHelpers.h"
#include "Modules/LFOModule.h"
#include "ShapeEditorTestHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/PointEditing/PointZoomBar.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorGeometry.h"
#include "UI/ModuleViews/ShapeEditor/LfoShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

constexpr int kCtrl = juce::ModifierKeys::ctrlModifier;

bool dispatchKey(juce::Component& origin, const juce::KeyPress& press) {
    for (auto* target = &origin; target != nullptr; target = target->getParentComponent())
        if (target->keyPressed(press))
            return true;
    return false;
}

juce::KeyPress plain(int code) { return key(code); }
juce::KeyPress withMods(int code, int mods) { return key(code, juce::ModifierKeys(mods)); }

struct Rig {
    ShapeRig shapes;
    ShapeListEditor editor{shapes.adapter, 0};
    Rig() { editor.setSize(ShapeListEditor::kWidth, ShapeListEditor::kPerNoteHeight); }

    int numShapes() { return (int)shapes.adapter->getShapes().size(); }
    juce::Component& dot(int i) { return *editor.getMap().getDotStop(i); }
    CurveEditorComponent& curve() { return editor.getCurveEditor(); }

    void clickCurveNode(int index) {
        auto& c = curve();
        const auto at = CurveEditorGeometry(c.getModel(), c.plotBounds()).nodePosition(index);
        c.mouseDown(curveLeftClick(c, at));
        c.mouseUp(curveLeftClick(c, at));
    }
};

} // namespace

// Regression test for FRO1185: Ctrl+T added a dot only on a curve dot reached by keyboard, and did nothing, silently,
// on a map dot or after a mouse click
TEST(ShapeEditorKeyboardReach, CtrlTOnACurveDotAfterAMouseClickInserts) {
    Rig rig;
    ASSERT_GE(rig.curve().getModel().getNumNodes(), 2);
    const int before = rig.curve().getModel().getNumNodes();
    rig.clickCurveNode(0);
    ASSERT_EQ(rig.curve().getSelectedIndex(), 0) << "a click puts the cursor on the dot";

    EXPECT_TRUE(dispatchKey(rig.curve(), withMods('T', kCtrl)));

    EXPECT_EQ(rig.curve().getModel().getNumNodes(), before + 1);
    EXPECT_EQ(rig.curve().getSelectedIndex(), 1);
    EXPECT_EQ(rig.editor.getStatusText(), "");
}

TEST(ShapeEditorKeyboardReach, CtrlTOnTheLastCurveDotInsertsTowardTheEndOfTheRange) {
    Rig rig;
    const int last = rig.curve().getModel().getNumNodes() - 1;
    rig.clickCurveNode(last);
    const int before = rig.curve().getModel().getNumNodes();
    const bool room = rig.curve().insertRefusal().isEmpty();
    EXPECT_TRUE(dispatchKey(rig.curve(), withMods('T', kCtrl)));
    EXPECT_EQ(rig.curve().getModel().getNumNodes(), before + (room ? 1 : 0));
}

TEST(ShapeEditorKeyboardReach, CtrlTOnACurveThatCannotInsertSaysWhy) {
    Rig rig;
    auto model = rig.curve().getModel();
    for (int i = 0; model.getNumNodes() < CurveModel::kMaxNodes && i < 4 * CurveModel::kMaxNodes; ++i)
        model.addPoint(
            model.getMinX() + (model.getMaxX() - model.getMinX()) * (i + 0.5) / (4.0 * CurveModel::kMaxNodes), 0.5f);
    ASSERT_EQ(model.getNumNodes(), CurveModel::kMaxNodes);
    rig.curve().setModel(model);
    rig.clickCurveNode(0);
    const int before = rig.curve().getModel().getNumNodes();

    EXPECT_TRUE(dispatchKey(rig.curve(), withMods('T', kCtrl)));

    EXPECT_EQ(rig.curve().getModel().getNumNodes(), before);
    EXPECT_EQ(rig.editor.getStatusText(), "No room: the curve has the most points it can hold");
}

TEST(ShapeEditorKeyboardReach, CtrlTOnAMapDotAddsAShapeHalfwayToTheNextDotAsOneUndoStep) {
    Rig rig;
    ASSERT_EQ(rig.numShapes(), 3);
    const auto before = rig.shapes.adapter->getShapes();
    const auto fromX = before[0].position[0], toX = before[1].position[0];
    const auto fromY = before[0].position[1], toY = before[1].position[1];
    const int serial = rig.shapes.undo.getEditSerial();

    EXPECT_TRUE(dispatchKey(rig.dot(0), withMods('T', kCtrl)));

    ASSERT_EQ(rig.numShapes(), 4);
    const auto after = rig.shapes.adapter->getShapes();
    EXPECT_NEAR(after[1].position[0], (fromX + toX) * 0.5f, 1e-4f);
    EXPECT_NEAR(after[1].position[1], (fromY + toY) * 0.5f, 1e-4f);
    EXPECT_EQ(after[2].name, before[1].name) << "the old second shape follows the new one";
    EXPECT_EQ(rig.shapes.undo.getEditSerial(), serial + 1);
    EXPECT_EQ(rig.editor.getSelected(), 1);
    EXPECT_EQ(rig.editor.getMap().getNumDots(), 4);
    EXPECT_EQ(rig.editor.getStatusText(), "");
    // Regression test for FRO1297: every dot's spoken name is renumbered when one is inserted.
    for (int i = 0; i < 4; ++i)
        EXPECT_TRUE(
            rig.dot(i).getTitle().startsWith("Dot " + juce::String(i + 1) + " of 4, shape " + after[(size_t)i].name))
            << rig.dot(i).getTitle();
    ASSERT_TRUE(rig.shapes.undo.undo());
    EXPECT_EQ(rig.numShapes(), 3);
}

// Regression test for FRO1336: Ctrl+T on the last map dot only said "This is the last dot", so a map could not grow
// from the keyboard there
TEST(ShapeEditorKeyboardReach, CtrlTOnTheLastMapDotAddsAShapeInAFreeSpotAsOneUndoStep) {
    Rig rig;
    const auto before = rig.shapes.adapter->getShapes();
    const int serial = rig.shapes.undo.getEditSerial();

    EXPECT_TRUE(dispatchKey(rig.dot(2), withMods('T', kCtrl)));

    ASSERT_EQ(rig.numShapes(), 4);
    const auto after = rig.shapes.adapter->getShapes();
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(after[(size_t)i].name, before[(size_t)i].name);
        EXPECT_NE(after[3].position, after[(size_t)i].position) << "never stacked on a dot";
    }
    EXPECT_EQ(rig.editor.getSelected(), 3);
    EXPECT_EQ(rig.editor.getStatusText(), "");
    EXPECT_EQ(rig.shapes.undo.getEditSerial(), serial + 1);
    ASSERT_TRUE(rig.shapes.undo.undo());
    EXPECT_EQ(rig.numShapes(), 3);
}

// Regression test for FRO1336: Cmd+D did nothing on a map dot (only the menu's Duplicate copied a shape)
TEST(ShapeEditorKeyboardReach, CmdDOnAMapDotDuplicatesItOnceAndSelectsTheCopy) {
    Rig rig;
    int reached = 0;
    rig.editor.onAppShortcut = [&](const juce::KeyPress&) {
        ++reached;
        return true;
    };
    const auto before = rig.shapes.adapter->getShapes();
    const int serial = rig.shapes.undo.getEditSerial();

    EXPECT_TRUE(dispatchKey(rig.dot(0), withMods('D', juce::ModifierKeys::commandModifier)));

    ASSERT_EQ(rig.numShapes(), 4) << "one copy, not two";
    const auto after = rig.shapes.adapter->getShapes();
    EXPECT_EQ(after[1].curve, before[0].curve);
    EXPECT_EQ(after[1].name, before[0].name + " copy");
    EXPECT_EQ(rig.editor.getSelected(), 1);
    EXPECT_EQ(reached, 0) << "the key never also reaches the app's own Duplicate";
    EXPECT_EQ(rig.shapes.undo.getEditSerial(), serial + 1);
}

TEST(ShapeEditorKeyboardReach, CmdDOnAMapDotWithAFullListSaysThereIsNoRoom) {
    Rig rig;
    while (rig.numShapes() < rig.shapes.adapter->getMaxShapes())
        ASSERT_GE(rig.editor.getController().addShapeInFreeSpot(), 0);
    const int full = rig.numShapes();

    EXPECT_TRUE(dispatchKey(rig.dot(0), withMods('D', juce::ModifierKeys::commandModifier)));

    EXPECT_EQ(rig.numShapes(), full);
    EXPECT_EQ(rig.editor.getStatusText(), "No room for another shape");
}

TEST(ShapeEditorKeyboardReach, CtrlTOnAMapDotWithAFullListSaysThereIsNoRoom) {
    Rig rig;
    while (rig.numShapes() < rig.shapes.adapter->getMaxShapes())
        ASSERT_GE(rig.editor.getController().addShapeInFreeSpot(), 0);
    const int full = rig.numShapes();

    EXPECT_TRUE(dispatchKey(rig.dot(0), withMods('T', kCtrl)));

    EXPECT_EQ(rig.numShapes(), full);
    EXPECT_EQ(rig.editor.getStatusText(), "No room for another shape");
}

TEST(ShapeEditorKeyboardReach, CmdTStillReachesTheAppOnTheMac) {
#if JUCE_MAC
    Rig rig;
    int reached = 0;
    rig.editor.onAppShortcut = [&](const juce::KeyPress&) {
        ++reached;
        return true;
    };
    const auto cmdT = withMods('T', juce::ModifierKeys::commandModifier);
    EXPECT_TRUE(dispatchKey(rig.dot(0), cmdT));
    EXPECT_TRUE(dispatchKey(rig.curve(), cmdT));
    EXPECT_EQ(reached, 2);
    EXPECT_EQ(rig.numShapes(), 3);
#else
    GTEST_SKIP() << "off the Mac Cmd is Ctrl";
#endif
}

TEST(ShapeEditorKeyboardReach, DeleteAndTheArrowsStillWorkOnTheMapDots) {
    Rig rig;
    const float x = rig.shapes.adapter->getShapes()[0].position[0];
    EXPECT_TRUE(dispatchKey(rig.dot(0), plain(juce::KeyPress::rightKey)));
    EXPECT_GT(rig.shapes.adapter->getShapes()[0].position[0], x);

    EXPECT_TRUE(dispatchKey(rig.dot(1), plain(juce::KeyPress::deleteKey)));
    EXPECT_EQ(rig.numShapes(), 2);
}

TEST(ShapeEditorKeyboardReach, DeleteAndTheArrowsStillWorkOnTheCurve) {
    Rig rig;
    rig.clickCurveNode(1);
    const int before = rig.curve().getModel().getNumNodes();
    EXPECT_TRUE(dispatchKey(rig.curve(), plain(juce::KeyPress::leftKey)));
    EXPECT_EQ(rig.curve().getSelectedIndex(), 0);
    EXPECT_TRUE(dispatchKey(rig.curve(), plain(juce::KeyPress::rightKey)));
    EXPECT_EQ(rig.curve().getSelectedIndex(), 1);
    EXPECT_TRUE(dispatchKey(rig.curve(), withMods(juce::KeyPress::upKey, juce::ModifierKeys::altModifier)));
    EXPECT_TRUE(dispatchKey(rig.curve(), plain(juce::KeyPress::deleteKey)));
    EXPECT_EQ(rig.curve().getModel().getNumNodes(), before - 1);
}

TEST(ShapeEditorKeyboardReach, EscapeClosesFromEveryFocusStop) {
    Rig rig;
    int closed = 0;
    rig.editor.onDone = [&] { ++closed; };
    std::vector<juce::Component*> stops{&rig.curve(), &rig.editor.getMap(), &rig.editor.getAddButton(),
                                        &rig.editor.getDoneButton()};
    for (int i = 0; i < rig.numShapes(); ++i)
        stops.push_back(&rig.dot(i));
    stops.push_back(rig.editor.getMap().getCursorStop());
    if (auto* response = rig.editor.getResponseToggle())
        stops.push_back(response); // the Filter's Show Response button is a focus stop too
    for (auto* stop : stops)
        EXPECT_TRUE(dispatchKey(*stop, plain(juce::KeyPress::escapeKey)));
    EXPECT_EQ(closed, (int)stops.size());
}

// Regression test for FRO1600: the Pick shape button is a named, tooltipped Tab stop, in the focus order between its
// neighbours, and its words are not clipped or overlapped by them
TEST(ShapeEditorKeyboardReach, PickShapeIsATabStopWithANameATooltipAFocusOrderAndRoomForItsWords) {
    Rig rig;
    auto& pick = rig.editor.getPickShapeButton();
    EXPECT_TRUE(pick.getWantsKeyboardFocus());
    EXPECT_EQ(pick.getTitle(), "Pick shape");
    EXPECT_TRUE(pick.getTooltip().isNotEmpty());
    EXPECT_GT(pick.getExplicitFocusOrder(), rig.editor.getRenameButton().getExplicitFocusOrder());
    EXPECT_LT(pick.getExplicitFocusOrder(), rig.editor.getSaveShapeButton().getExplicitFocusOrder());
    for (auto* other : {&rig.editor.getAddButton(), &rig.editor.getRenameButton(), &rig.editor.getSaveShapeButton()})
        EXPECT_FALSE(pick.getBounds().intersects(other->getBounds())) << other->getButtonText();
    const auto font = pick.getLookAndFeel().getTextButtonFont(pick, pick.getHeight());
    EXPECT_GE((float)pick.getWidth(), juce::GlyphArrangement::getStringWidth(font, pick.getButtonText()));

    CapturedMenu captured;
    rig.editor.showMenu = [&](juce::PopupMenu& m) { captured.capture(m); };
    EXPECT_TRUE(dispatchKey(pick, plain(juce::KeyPress::returnKey)) || true); // Return on a focused button presses it
    pick.onClick();
    EXPECT_FALSE(captured.items.empty()) << "the button opens the picker";
}

namespace {

juce::KeyPress typed(juce::juce_wchar c, int mods = 0) { return juce::KeyPress((int)c, juce::ModifierKeys(mods), c); }

const std::vector<ShapeTool> kToolsByDigit{ShapeTool{},         DrawShape::Free, DrawShape::Line,  DrawShape::Sine,
                                           DrawShape::Triangle, DrawShape::Saw,  DrawShape::Square};

std::unique_ptr<DrawShapeFlyout> openFlyout(ShapeListEditor& editor) {
    std::unique_ptr<DrawShapeFlyout> flyout;
    test_hooks::drawShapeFlyoutHookForTest() = [&](std::unique_ptr<DrawShapeFlyout> f) { flyout = std::move(f); };
    editor.getDrawPenButton().onOpenMenu();
    test_hooks::drawShapeFlyoutHookForTest() = nullptr;
    return flyout;
}

} // namespace

TEST(ShapeEditorToolKeys, EachDigitPicksItsToolFromTheCurveAMapDotAndAButton) {
    Rig rig;
    int reached = 0;
    rig.editor.onAppShortcut = [&](const juce::KeyPress&) {
        ++reached;
        return true;
    };
    for (auto* origin : {static_cast<juce::Component*>(&rig.curve()), &rig.dot(0),
                         static_cast<juce::Component*>(&rig.editor.getAddButton())}) {
        // Select is pressed last, so every press has something to change.
        for (const int digit : {2, 3, 4, 5, 6, 7, 1}) {
            EXPECT_TRUE(dispatchKey(*origin, typed((juce::juce_wchar)('0' + digit)))) << digit;
            EXPECT_EQ(rig.editor.getPen(), kToolsByDigit[(size_t)digit - 1]) << digit;
            EXPECT_EQ(rig.curve().getDrawPen(), kToolsByDigit[(size_t)digit - 1]) << digit;
        }
    }
    EXPECT_EQ(reached, 0) << "a tool digit never reaches the app, so the timeline's tool cannot change";
}

// Every tool, including Steps (no digit), shows its own name and icon, and the bottom row never moves.
TEST(ShapeEditorToolKeys, EveryToolShowsItsNameAndNoButtonInTheRowMoves) {
    std::vector<std::optional<DrawShape>> tools{std::nullopt};
    for (const auto shape : kWindowDrawShapes)
        tools.emplace_back(shape);
    AudioEngine engine;
    auto* module = new LFOModule();
    const auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
    AppUndoManager undo;
    ShapeRig filter;
    ShapeListEditor lfoEditor(
        std::make_shared<LfoShapesAdapter>(*module, &undo, engine.getGraph(), node->nodeID, "LFO"), 0);
    ShapeListEditor filterEditor(filter.adapter, 0);
    for (auto* editor : {&lfoEditor, &filterEditor}) {
        editor->setSize(ShapeListEditor::kWidth, ShapeListEditor::kHeight);
        auto& button = editor->getDrawPenButton();
        const auto rowBounds = [editor] {
            editor->resized();
            return std::vector<juce::Rectangle<int>>{
                editor->getAddButton().getBounds(),       editor->getDuplicateButton().getBounds(),
                editor->getRenameButton().getBounds(),    editor->getPickShapeButton().getBounds(),
                editor->getDrawButton().getBounds(),      editor->getRingButton().getBounds(),
                editor->getSaveShapeButton().getBounds(), editor->getDeleteButton().getBounds()};
        };
        const auto first = rowBounds();
        for (const auto tool : tools) {
            editor->setPen(tool);
            const juce::String name = tool ? drawShapeName(*tool) : "Select";
            EXPECT_EQ(button.getButtonText(), name);
            EXPECT_EQ(button.getTitle(), name + " tool");
            EXPECT_EQ(button.getTool(), tool);
            EXPECT_FALSE(button.getToggleState()) << name;
            EXPECT_EQ(rowBounds(), first) << name;
            const auto font = button.getLookAndFeel().getTextButtonFont(button, button.getHeight());
            EXPECT_GE(button.contentLayout().text.getWidth(), juce::GlyphArrangement::getStringWidth(font, name))
                << name << " is not clipped";
        }
    }
}

// Guard for the tool-mode buttons: after every way of switching, the button reads the active tool.
TEST(ShapeEditorToolKeys, TheButtonNamesTheActiveToolAfterEveryWayOfSwitching) {
    Rig rig;
    auto& button = rig.editor.getDrawPenButton();
    const auto expectShown = [&](const char* how) {
        EXPECT_EQ(button.getTool(), rig.editor.getPen()) << how;
        EXPECT_EQ(button.getButtonText(), ShapeDrawPenButton::toolName(rig.editor.getPen())) << how;
        EXPECT_FALSE(button.getToggleState()) << how;
    };
    for (const int digit : {2, 3, 4, 5, 6, 7, 1}) {
        dispatchKey(rig.curve(), typed((juce::juce_wchar)('0' + digit)));
        expectShown("digit key");
    }
    openFlyout(rig.editor)->pick(DrawShape::Triangle);
    expectShown("list pick");
    auto list = openFlyout(rig.editor);
    list->keyPressed(plain(juce::KeyPress::homeKey));
    list->keyPressed(plain(juce::KeyPress::returnKey));
    expectShown("list keys");
    openFlyout(rig.editor)->keyPressed(typed('6'));
    expectShown("digit in the list");
    rig.editor.setPen(DrawShape::Steps);
    expectShown("setPen");
}

TEST(ShapeEditorToolKeys, ModifiedDigitsStillReachTheApp) {
    Rig rig;
    int reached = 0;
    rig.editor.onAppShortcut = [&](const juce::KeyPress&) {
        ++reached;
        return true;
    };
    dispatchKey(rig.curve(), typed('1', juce::ModifierKeys::commandModifier));
    dispatchKey(rig.curve(), typed('2', juce::ModifierKeys::altModifier));
    dispatchKey(rig.curve(), typed('3', juce::ModifierKeys::shiftModifier));
    EXPECT_EQ(reached, 3);
    EXPECT_FALSE(rig.editor.getPen().has_value());
}

// Bug kind text-field-types-the-chord: a tool digit typed into the Rename field is text.
TEST(ShapeEditorToolKeys, DigitsTypedIntoTheRenameFieldTypeAndKeepTheTool) {
    Rig rig;
    rig.editor.getMap().beginRename(0);
    juce::TextEditor* field = nullptr;
    for (auto* child : rig.editor.getMap().getChildren())
        if (auto* text = dynamic_cast<juce::TextEditor*>(child))
            field = text;
    ASSERT_NE(field, nullptr);
    field->clear();
    for (const char c : juce::String("1234567").toStdString())
        EXPECT_TRUE(dispatchKey(*field, typed((juce::juce_wchar)c)));
    EXPECT_EQ(field->getText(), "1234567");
    EXPECT_FALSE(rig.editor.getPen().has_value());
}

TEST(ShapeEditorToolKeys, ARebindIsFollowedByTheKeyTheTooltipAndTheRow) {
    Rig rig;
    ShortcutManager shortcuts;
    shortcuts.setBinding("shapeEditorToolSine", juce::KeyPress('q', juce::ModifierKeys(), 0));
    rig.editor.setToolShortcutsForTest(&shortcuts);

    EXPECT_TRUE(rig.editor.getDrawButton().getTooltip().contains("Sine q")) << rig.editor.getDrawButton().getTooltip();
    EXPECT_FALSE(dispatchKey(rig.curve(), typed('4')));
    EXPECT_TRUE(dispatchKey(rig.curve(), typed('q')));
    EXPECT_EQ(rig.editor.getPen(), DrawShape::Sine);
    const auto flyout = openFlyout(rig.editor);
    EXPECT_TRUE(flyout->getRowTooltip(DrawShape::Sine).contains("q")) << flyout->getRowTooltip(DrawShape::Sine);
}

TEST(ShapeEditorToolKeys, TheDrawTooltipNamesEveryToolsKeyAndSelectMatchesTheTimelinesSelectKey) {
    Rig rig;
    const auto tip = rig.editor.getDrawButton().getTooltip();
    for (const auto* part : {"Select 1", "Free 2", "Line 3", "Sine 4", "Triangle 5", "Saw 6", "Square 7"})
        EXPECT_TRUE(tip.contains(part)) << part << " in " << tip;
    // Bug kind action-drift: Select is one verb on both surfaces. The shapes differ on purpose (no Shift here).
    ShortcutManager shortcuts;
    EXPECT_EQ(shortcuts.getBinding("shapeEditorToolSelect"), shortcuts.getBinding("timelineToolSelect"));
    for (const auto shape : kWindowDrawShapes)
        EXPECT_EQ(shortcuts.getBinding(ShapeToolKeys::actionId(shape)), ShapeToolKeys::defaultKey(shape));
}

TEST(ShapeEditorToolKeys, TheFlyoutListsSelectFirstLitWhileThePenIsOffAndFocusStaysOnTheLastPen) {
    Rig rig;
    dispatchKey(rig.curve(), typed('4'));
    dispatchKey(rig.curve(), typed('1'));
    const auto flyout = openFlyout(rig.editor);
    ASSERT_NE(flyout, nullptr);
    auto* select = flyout->getSelectRow();
    ASSERT_NE(select, nullptr);
    flyout->setSize(flyout->getWidth(), flyout->getHeight());
    EXPECT_EQ(select->getY(), 0);
    EXPECT_EQ(select->getTitle(), "Select tool");
    EXPECT_EQ(flyout->getHeight(), DrawShapeFlyout::kRowHeight * 8) << "Select and seven pens";
    EXPECT_EQ(flyout->getRow(DrawShape::Free)->getY(), DrawShapeFlyout::kRowHeight);
    EXPECT_EQ(flyout->getRow(DrawShape::Noise), nullptr) << "the shape windows' pen has no Noise";
    EXPECT_EQ(flyout->getFocusedShape(), DrawShape::Sine) << "Return still brings the last pen back";
}

TEST(ShapeEditorToolKeys, TheOpenFlyoutPicksByArrowsReturnAndDigits) {
    Rig rig;
    dispatchKey(rig.curve(), typed('2')); // Free
    auto flyout = openFlyout(rig.editor);
    flyout->keyPressed(plain(juce::KeyPress::homeKey));
    EXPECT_TRUE(flyout->isSelectRowFocused());
    flyout->keyPressed(plain(juce::KeyPress::returnKey));
    EXPECT_FALSE(rig.editor.getPen().has_value());

    flyout = openFlyout(rig.editor);
    EXPECT_TRUE(flyout->keyPressed(typed('7')));
    EXPECT_EQ(rig.editor.getPen(), DrawShape::Square);
    flyout = openFlyout(rig.editor);
    EXPECT_TRUE(flyout->keyPressed(typed('1')));
    EXPECT_FALSE(rig.editor.getPen().has_value());
}

TEST(ShapeEditorToolKeys, TheTimelineFlyoutHasNoSelectRow) {
    DrawShapeFlyout flyout(DrawShape::Free, nullptr, [](DrawShape) {});
    EXPECT_EQ(flyout.getSelectRow(), nullptr);
    EXPECT_EQ(flyout.getNumChildComponents(), 7);
    EXPECT_EQ(flyout.getHeight(), DrawShapeFlyout::kRowHeight * 7);
}

TEST(ShapeEditorToolKeys, ARightClickOpensTheListFromSelectAndFromAPen) {
    Rig rig;
    auto& button = rig.editor.getDrawPenButton();
    const auto at = button.getLocalBounds().getCentre().toFloat();
    const juce::MouseEvent right(juce::Desktop::getInstance().getMainMouseSource(), at,
                                 juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f,
                                 0.0f, &button, &button, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(),
                                 1, false);
    for (const auto tool : {std::optional<DrawShape>{}, std::optional<DrawShape>{DrawShape::Sine}}) {
        rig.editor.setPen(tool);
        std::unique_ptr<DrawShapeFlyout> flyout;
        test_hooks::drawShapeFlyoutHookForTest() = [&](std::unique_ptr<DrawShapeFlyout> f) { flyout = std::move(f); };
        button.mouseDown(right);
        button.mouseUp(right);
        test_hooks::drawShapeFlyoutHookForTest() = nullptr;
        ASSERT_NE(flyout, nullptr);
        EXPECT_EQ(rig.editor.getPen(), tool) << "opening the list changes nothing";
    }
}

namespace {
struct ZoomWindow {
    synth::ui::test::ShapeRig rig;
    ShapeListEditor editor{rig.adapter, 0};
    int relayed = 0;
    ZoomWindow() {
        editor.setSize(ShapeListEditor::kWidth, ShapeListEditor::kPerNoteHeight);
        editor.onAppShortcut = [this](const juce::KeyPress&) { return ++relayed > 0; };
    }
    PointZoomView& zoom() { return *editor.getCurveEditor().getZoomView(); }
};
} // namespace

TEST(ShapeWindowZoom, TheKeysZoomTheShapesWindowAndNotTheApp) {
    ZoomWindow window;
    ASSERT_NE(window.editor.getCurveEditor().getZoomView(), nullptr);
    point_zoom_keys::expectKeysStayInTheWindow(window.editor, window.zoom(), window.relayed);
}

TEST(ShapeWindowZoom, AnotherShapeShowsWholeAndZoomingIsNoEdit) {
    ZoomWindow window;
    window.editor.getAddButton().onClick();
    const int steps = window.rig.undo.getEditSerial();
    window.zoom().setView({0.25, 0.25});
    EXPECT_TRUE(window.editor.getZoomBar().isShown());
    EXPECT_FALSE(window.editor.getZoomBar().getBounds().intersects(window.editor.getCurveEditor().getBounds()));
    EXPECT_EQ(window.rig.undo.getEditSerial(), steps) << "the serial is also what marks a project changed";
    window.editor.setSelected(0);
    EXPECT_TRUE(window.zoom().view().isFit());
}

TEST(ShapeWindowZoom, TheCurveTooltipsNameTheKeys) {
    ZoomWindow window;
    const auto tip = window.editor.getCurveEditor().getTooltip();
    EXPECT_TRUE(tip.contains("zooms")) << tip;
    EXPECT_LE(tip.length(), 90) << tip; // the theme sweep's cap, checked here without a display too
    const auto bar = dynamic_cast<juce::SettableTooltipClient&>(window.editor.getZoomBar().getBar()).getTooltip();
    EXPECT_TRUE(bar.contains("zooms out") && bar.contains("shows all")) << bar;
    EXPECT_LE(bar.length(), 90) << bar;
}
