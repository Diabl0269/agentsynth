// OnCardEditorKeyboardTests.cpp -- nudging a focused control with the arrow keys, Esc, Tab through the session with
// real key delivery, and the shortcut actions the keys are bound through.

#include "../../../Layout/NativeWindowTestGuard.h"
#include "../../../Layout/RealKeyDelivery.h"
#include "OnCardTestHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutAddPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutEditBar.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutMath.h"

using namespace oncard_test;

namespace {

bool press(CardLayoutOnCardEditor& editor, const juce::String& key, int keyCode, int mods = 0) {
    return editor.getOutlineForTest(key)->keyPressed(juce::KeyPress(keyCode, juce::ModifierKeys(mods), 0));
}

} // namespace

TEST(OnCardEditorKeyboard, RightArrowMovesTheControlOnePixelAndShiftRightEightWrittenOnceTheKeysSettle) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    const auto start = editor->getCellRectForTest("cutoff");

    EXPECT_TRUE(press(*editor, "cutoff", juce::KeyPress::rightKey));
    EXPECT_EQ(editor->getCellRectForTest("cutoff").getX(), start.getX() + 1) << "the control moves under the key";
    EXPECT_EQ(editor->getLastAnnouncementForTest(), "Cutoff moved right 1");
    EXPECT_TRUE(editor->hasPendingNudgeForTest());
    EXPECT_FALSE(rig.storedLayout(id).has_value()) << "nothing is written until the keys settle";

    editor->flushNudgeForTest();
    EXPECT_FALSE(editor->hasPendingNudgeForTest());
    const auto layout = rig.storedLayout(id);
    ASSERT_TRUE(layout.has_value());
    EXPECT_EQ(editor->getCellRectForTest("cutoff").getX(), start.getX() + 1);
    EXPECT_EQ(widgetOf(*rig.card(id), "cutoff")->getX(), start.getX() + 1);

    EXPECT_TRUE(press(*editor, "cutoff", juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier));
    EXPECT_EQ(editor->getLastAnnouncementForTest(), "Cutoff moved right 8");
    editor->flushNudgeForTest();
    EXPECT_EQ(editor->getCellRectForTest("cutoff").getX(), start.getX() + 9);
}

TEST(OnCardEditorKeyboard, HeldArrowsAreOneWriteAndEveryDirectionMoves) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    const auto start = editor->getCellRectForTest("outputLevel");

    for (int i = 0; i < 3; ++i)
        press(*editor, "outputLevel", juce::KeyPress::downKey);
    press(*editor, "outputLevel", juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier);
    press(*editor, "outputLevel", juce::KeyPress::upKey);
    EXPECT_EQ(editor->getCellRectForTest("outputLevel").getPosition(), start.getPosition() + juce::Point<int>(-8, 2));
    editor->flushNudgeForTest();
    EXPECT_EQ(editor->getCellRectForTest("outputLevel").getPosition(), start.getPosition() + juce::Point<int>(-8, 2));
}

TEST(OnCardEditorKeyboard, NudgingOntoANeighbourPushesItAsideButANudgeWithRoomMovesNothingElse) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    const auto keyTrack = editor->getCellRectForTest("keyTrack");
    const auto resonance = editor->getCellRectForTest("resonance");

    // Output Level has free room on its right: nudging it moves it and nothing else.
    press(*editor, "outputLevel", juce::KeyPress::rightKey);
    editor->flushNudgeForTest();
    EXPECT_EQ(editor->getCellRectForTest("keyTrack"), keyTrack) << "its neighbour did not budge";

    // Cutoff stands flush against Resonance in the tone row: nudging onto it pushes it aside.
    press(*editor, "cutoff", juce::KeyPress::rightKey);
    editor->flushNudgeForTest();
    EXPECT_NE(editor->getCellRectForTest("resonance"), resonance) << "Cutoff now overlaps it";
    EXPECT_FALSE(
        synth::ui::oncard::tooClose(editor->getCellRectForTest("cutoff"), editor->getCellRectForTest("resonance")));
}

TEST(OnCardEditorKeyboard, EscapeWithNoDragCancelsTheSessionAndOtherKeysAreLeftAlone) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    EXPECT_FALSE(press(*editor, "cutoff", 'x'));
    EXPECT_TRUE(press(*editor, "cutoff", juce::KeyPress::escapeKey));
    EXPECT_TRUE(editor->isClosed());
}

TEST(OnCardEditorKeyboard, ReturnOnAControlAsksForItsOptions) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    juce::String asked;
    editor->onControlOptions = [&](const juce::String& paramId) { asked = paramId; };
    EXPECT_TRUE(press(*editor, "resonance", juce::KeyPress::returnKey));
    EXPECT_EQ(asked, "resonance");
}

TEST(OnCardEditorKeyboard, TheNudgeKeysAreRebindableActionsBoundToTheArrowsByDefault) {
    ShortcutManager shortcuts;
    for (const auto* action : {"layoutEditorNudgeLeft", "layoutEditorNudgeRight", "layoutEditorNudgeUp",
                               "layoutEditorNudgeDown", "layoutEditorNudgeLeftBig", "layoutEditorNudgeRightBig",
                               "layoutEditorNudgeUpBig", "layoutEditorNudgeDownBig"}) {
        SCOPED_TRACE(action);
        EXPECT_NE(shortcuts.getBinding(action), juce::KeyPress()) << "has a default";
        EXPECT_NE(ShortcutManager::getActionDescription(action), juce::String(action)) << "has a plain-language name";
    }
    EXPECT_EQ(shortcuts.getBinding("layoutEditorNudgeRightBig"),
              juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0));
}

TEST(OnCardEditorKeyboard, BackspaceRemovesTheFocusedControlLikeHideFromCardAndUndoBringsItBack) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    ASSERT_NE(editor->getOutlineForTest("drive"), nullptr);

    EXPECT_TRUE(press(*editor, "drive", juce::KeyPress::backspaceKey));
    ASSERT_TRUE(rig.storedLayout(id).has_value());
    EXPECT_TRUE(rig.storedLayout(id)->hidden.contains("drive"));
    EXPECT_EQ(editor->getOutlineForTest("drive"), nullptr) << "it left the card";
    EXPECT_FALSE(widgetOf(*rig.card(id), "drive")->isVisible());
    EXPECT_EQ(editor->getLastAnnouncementForTest(), "Drive removed");

    ASSERT_TRUE(rig.canvas.undo.undo());
    editor->runQueuedSyncForTest();
    EXPECT_FALSE(rig.storedLayout(id).has_value()) << "one Cmd+Z puts it back";
    EXPECT_NE(editor->getOutlineForTest("drive"), nullptr);
    EXPECT_TRUE(widgetOf(*rig.card(id), "drive")->isVisible());
}

TEST(OnCardEditorKeyboard, ForwardDeleteRemovesToo) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    EXPECT_TRUE(press(*editor, "resonance", juce::KeyPress::deleteKey));
    EXPECT_TRUE(rig.storedLayout(id)->hidden.contains("resonance"));
}

TEST(OnCardEditorKeyboard, ABackspaceWithCommandHeldIsLeftAlone) {
    OnCardRig rig;
    const auto id = rig.add(std::make_unique<FilterModule>());
    auto* editor = rig.openOnCard(id);
    ASSERT_NE(editor, nullptr);
    EXPECT_FALSE(press(*editor, "drive", juce::KeyPress::backspaceKey, juce::ModifierKeys::commandModifier));
    EXPECT_FALSE(rig.storedLayout(id).has_value());
}

TEST(OnCardEditorKeyboard, RemoveControlIsARebindableActionBoundToBackspace) {
    ShortcutManager shortcuts;
    EXPECT_TRUE(ShortcutManager::keyPressMatches(shortcuts.getBinding("layoutEditorRemoveControl"),
                                                 juce::KeyPress(juce::KeyPress::backspaceKey)));
    EXPECT_NE(ShortcutManager::getActionDescription("layoutEditorRemoveControl"),
              juce::String("layoutEditorRemoveControl"));
}

namespace {

const juce::KeyPress kTab(juce::KeyPress::tabKey, juce::ModifierKeys(), 0);
const juce::KeyPress kShiftTab(juce::KeyPress::tabKey, juce::ModifierKeys(juce::ModifierKeys::shiftModifier), 0);

/** Stands where the app's region cycle stands, above the canvas: it takes any Tab that bubbles this far. */
struct RegionCycle : juce::KeyListener {
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (key.getKeyCode() != juce::KeyPress::tabKey)
            return false;
        ++taken;
        return true;
    }
    int taken = 0;
};

/** A Filter in an open session on a real window, with the region cycle above the canvas. */
struct KeyboardSession {
    KeyboardSession() {
        rig.canvas.editor.setSize(1200, 800);
        rig.canvas.editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        rig.canvas.editor.addKeyListener(&regions);
        editor = rig.openOnCard(rig.add(std::make_unique<FilterModule>(), 200, 200));
    }
    ~KeyboardSession() {
        rig.canvas.editor.removeKeyListener(&regions);
        rig.canvas.editor.removeFromDesktop();
    }
    OnCardRig rig;
    RegionCycle regions;
    CardLayoutOnCardEditor* editor = nullptr;
};

} // namespace

namespace real_keys = synth::test::real_keys;

TEST(OnCardEditorKeyboard, TabWalksTheBarAndTheControlsInsteadOfLeavingForTheAppsRegions) {
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    KeyboardSession session;
    ASSERT_NE(session.editor, nullptr);
    auto traverser = session.editor->createKeyboardFocusTraverser();
    const auto stops = traverser->getAllComponents(session.editor);
    ASSERT_GT(stops.size(), 5u);
    auto& done = session.editor->getEditBarForTest().getDoneButton();
    auto* control = stops[4]; // the first stop past the bar's four buttons
    if (!real_keys::takeFocus(*control))
        GTEST_SKIP() << "no window to hold focus";

    EXPECT_TRUE(real_keys::deliver(*control, kShiftTab).handled);
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), &done)
        << "Shift+Tab from the first stop past the bar is Done";
    real_keys::deliver(done, kTab);
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), control);
    for (size_t i = 0; i < stops.size(); ++i)
        real_keys::deliver(*juce::Component::getCurrentlyFocusedComponent(), kTab);
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), control) << "a full walk comes back round";
    EXPECT_EQ(session.regions.taken, 0);
}

TEST(OnCardEditorKeyboard, ClosingFromTheBarByKeyGivesTheKeyboardBackToTheCanvas) {
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    for (const auto& key : {real_keys::kReturn, real_keys::kEscape}) {
        KeyboardSession session;
        ASSERT_NE(session.editor, nullptr);
        auto& done = session.editor->getEditBarForTest().getDoneButton();
        if (!real_keys::takeFocus(done))
            GTEST_SKIP() << "no window to hold focus";
        real_keys::deliver(done, key);
        EXPECT_TRUE(session.editor->isClosed()) << key.getTextDescription();
        EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), &session.rig.canvas.editor)
            << key.getTextDescription();
    }
}

// A call-out takes the keyboard with it when it goes; with no owner, Tab and every editor key are dead.
TEST(OnCardEditorKeyboard, EscOnACallOutGivesTheKeyboardBackToWhatOpenedIt) {
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    KeyboardSession session;
    ASSERT_NE(session.editor, nullptr);
    auto& done = session.editor->getEditBarForTest().getDoneButton();
    const juce::KeyPress esc(juce::KeyPress::escapeKey);
    press(*session.editor, "drive", juce::KeyPress::backspaceKey); // something for Add control to list

    auto& add = session.editor->getAddButtonForTest();
    add.onClick();
    ASSERT_NE(session.editor->getAddPanelForTest(), nullptr);
    if (!real_keys::takeFocus(done))
        GTEST_SKIP() << "no window to hold focus";
    session.editor->getAddPanelForTest()->keyPressed(esc);
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), &add);

    press(*session.editor, "cutoff", juce::KeyPress::returnKey);
    ASSERT_NE(session.editor->getControlPanelForTest(), nullptr);
    ASSERT_TRUE(real_keys::takeFocus(done));
    session.editor->getControlPanelForTest()->keyPressed(esc);
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), session.editor->getOutlineForTest("cutoff"));
}
