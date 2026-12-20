// MixerZonesKeyboardTests.cpp: the Mixer's keyboard and accessibility paths added for the side pane
// and the section rows -- the Zones list's row cursor (Up/Down, Space, Alt+Up/Down, Esc), the Cmd+Shift+B
// toggle moving focus into the list, and the rebindable Ctrl+I/S/E section toggles and their tooltips.
// Drives a real off-screen MainComponent, so every edit goes through the real undo and rebuild path.
#include "../../TestWait.h"
#include "MainComponent/ToastHost.h"
#include "Mixer/MixerViewDoc.h"
#include "MixerNativeHost.h"
#include "MixerZonesTestRig.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/ModuleBase.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelToolbar.h"
#include <gtest/gtest.h>

namespace {
using synth::MixerZone;
using synth::ui::MixerSection;

juce::KeyPress plain(int code) { return juce::KeyPress(code, juce::ModifierKeys(), 0); }
juce::KeyPress withAlt(int code) {
    return juce::KeyPress(code, juce::ModifierKeys(juce::ModifierKeys::altModifier), 0);
}
} // namespace

TEST(MixerZonesKeyboardTests, ArrowsWalkTheListedRowsAndClampAtBothEnds) {
    MixerZonesRig r(2);
    auto& pane = r.panel->getZonesPaneForTest();
    const int rows = pane.getRowCountForTest();
    ASSERT_GE(rows, 3);

    EXPECT_TRUE(pane.keyPressed(plain(juce::KeyPress::downKey)));
    EXPECT_EQ(pane.getCursorIdForTest(), pane.getRowForTest(0)->getChannel().id) << "from no cursor: the first row";
    for (int i = 0; i < rows + 3; ++i)
        pane.keyPressed(plain(juce::KeyPress::downKey));
    EXPECT_EQ(pane.getCursorIdForTest(), pane.getRowForTest(rows - 1)->getChannel().id) << "clamped, never wraps";
    pane.keyPressed(plain(juce::KeyPress::upKey));
    EXPECT_EQ(pane.getCursorIdForTest(), pane.getRowForTest(rows - 2)->getChannel().id);
}

TEST(MixerZonesKeyboardTests, SpaceHidesAndShowsTheCursorChannelButNeverMaster) {
    MixerZonesRig r(2);
    auto& pane = r.panel->getZonesPaneForTest();
    const auto id = r.stripId(0);
    const int before = r.panel->getColumnCount();
    pane.keyPressed(plain(juce::KeyPress::downKey));
    ASSERT_EQ(pane.getCursorIdForTest(), id);

    EXPECT_TRUE(pane.keyPressed(plain(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(r.panel->getViewDoc().isHidden(id));
    EXPECT_EQ(r.panel->getColumnCount(), before - 1);
    EXPECT_EQ(pane.getCursorIdForTest(), id) << "the cursor survives the rebuild the edit causes";
    pane.keyPressed(plain(juce::KeyPress::spaceKey));
    EXPECT_FALSE(r.panel->getViewDoc().isHidden(id));

    for (int i = 0; i < 10; ++i)
        pane.keyPressed(plain(juce::KeyPress::downKey));
    ASSERT_EQ(pane.getCursorIdForTest(), juce::String(synth::MixerViewDoc::kMasterId)) << "Master is last";
    pane.keyPressed(plain(juce::KeyPress::spaceKey));
    EXPECT_FALSE(r.panel->getViewDoc().isHidden(synth::MixerViewDoc::kMasterId));
}

TEST(MixerZonesKeyboardTests, AltArrowsMoveTheCursorChannelOneGroupAtATime) {
    MixerZonesRig r(2);
    auto& pane = r.panel->getZonesPaneForTest();
    const auto id = r.stripId(1);
    pane.keyPressed(plain(juce::KeyPress::downKey));
    pane.keyPressed(plain(juce::KeyPress::downKey));
    ASSERT_EQ(pane.getCursorIdForTest(), id);

    EXPECT_TRUE(pane.keyPressed(withAlt(juce::KeyPress::upKey)));
    EXPECT_EQ(r.panel->getViewDoc().getZone(id), MixerZone::Left);
    pane.keyPressed(withAlt(juce::KeyPress::upKey));
    EXPECT_EQ(r.panel->getViewDoc().getZone(id), MixerZone::Left) << "already in the first group";
    pane.keyPressed(withAlt(juce::KeyPress::downKey));
    pane.keyPressed(withAlt(juce::KeyPress::downKey));
    EXPECT_EQ(r.panel->getViewDoc().getZone(id), MixerZone::Right);
    EXPECT_EQ(pane.getCursorIdForTest(), id) << "the cursor follows the channel into its new group";
    EXPECT_GT(r.row(id)->getY(), pane.getGroupHeaderForTest(MixerZone::Right).getY());
}

TEST(MixerZonesKeyboardTests, EscapeHandsFocusBackToTheMixer) {
    MixerZonesRig r(1);
    auto& pane = r.panel->getZonesPaneForTest();
    bool released = false;
    const auto previous = pane.onFocusReleased;
    pane.onFocusReleased = [&] { released = true; };
    EXPECT_TRUE(pane.keyPressed(plain(juce::KeyPress::escapeKey)));
    EXPECT_TRUE(released);
    pane.onFocusReleased = previous;
}

TEST(MixerZonesKeyboardTests, OpeningThePaneFromTheKeyboardPutsTheCursorOnARow) {
    MixerZonesRig r(2);
    auto& pane = r.panel->getZonesPaneForTest();
    if (r.panel->getSidePane().isOpen())
        r.panel->toggleSidePane();
    ASSERT_FALSE(r.panel->getSidePane().isOpen());
    EXPECT_TRUE(r.panel->toggleSidePane());
    EXPECT_TRUE(r.panel->getSidePane().isOpen());
    EXPECT_EQ(pane.getCursorIdForTest(), pane.getRowForTest(0)->getChannel().id);
}

TEST(MixerZonesKeyboardTests, RowsAndTheListAreNamedForScreenReaders) {
    MixerZonesRig r(1);
    auto* row = r.row(r.stripId(0));
    ASSERT_NE(row, nullptr);
    EXPECT_FALSE(row->getTitle().isEmpty());
    EXPECT_TRUE(row->getDescription().contains("Alt+Up"));
    EXPECT_TRUE(r.panel->getZonesPaneForTest().getWantsKeyboardFocus()) << "the list is reachable by keyboard";
}

TEST(MixerZonesKeyboardTests, GroupHeadingsAreDrawnInSentenceCase) {
    for (const auto zone : {MixerZone::Left, MixerZone::Scrolling, MixerZone::Right}) {
        synth::ui::MixerZonesGroupHeader header(zone);
        EXPECT_EQ(header.getDisplayText(), synth::ui::MixerZonesGroupHeader::titleFor(zone)) << "not upper-cased";
    }
    EXPECT_EQ(synth::ui::MixerZonesGroupHeader(MixerZone::Left).getDisplayText(), "Left zone");
}

// Regression test for FRO391: the audit of the live mixer's accessibility tree found these unnamed.
TEST(MixerZonesKeyboardTests, MixerControlsTheAuditFoundUnnamedNowCarryNames) {
    MixerZonesRig r(1);
    EXPECT_EQ(r.panel->getTitle(), "Mixer");
    auto* column = r.panel->getStripColumnForTest(0);
    ASSERT_NE(column, nullptr);
    const auto name = column->getTitle();
    EXPECT_EQ(column->getHeaderForTest().getNameLabelForTest().getTitle(), name + " name");
    EXPECT_EQ(column->getEqThumbnailForTest().getTitle(), name + " EQ curve, bypassed") << "a new EQ is bypassed";
    EXPECT_EQ(r.panel->getMasterColumnForTest()->getMeterReadoutForTest().getTitle(), "Master peak");
}

// ---- Section toggles ----

TEST(MixerSectionShortcutTests, CtrlLettersToggleInsertsSendsAndEqLikeTheToolbar) {
    MixerZonesRig r(1);
    auto& toolbar = r.panel->getToolbarForTest();
    struct Case {
        MixerSection section;
        const char* action;
    };
    for (const auto& c : {Case{MixerSection::Inserts, "mixerToggleInserts"},
                          Case{MixerSection::Sends, "mixerToggleSends"}, Case{MixerSection::Eq, "mixerToggleEq"}}) {
        const auto key = r.mc.getShortcutManager().getBinding(c.action);
        auto& toggle = toolbar.getSectionToggleForTest(c.section);
        const bool shown = toggle.getToggleState(); // the layout is persisted, so start from whatever it is
        EXPECT_TRUE(r.panel->keyPressed(key)) << c.action;
        EXPECT_NE(toggle.getToggleState(), shown) << c.action << ": the toolbar toggle follows the key";
        EXPECT_TRUE(r.panel->keyPressed(key));
        EXPECT_EQ(toggle.getToggleState(), shown);
    }
}

TEST(MixerSectionShortcutTests, DefaultsNeverShadowSaveAndLiveInTheMixerCategory) {
    ShortcutManager shortcuts;
    for (const auto* id : {"mixerToggleInserts", "mixerToggleSends", "mixerToggleEq"}) {
        EXPECT_EQ(ShortcutManager::getCategory(id), ShortcutCategory::Mixer) << id;
        EXPECT_NE(ShortcutManager::getActionDescription(id), juce::String(id)) << id << " has a readable name";
        EXPECT_FALSE(ShortcutManager::keyPressMatches(shortcuts.getBinding(id), shortcuts.getBinding("savePreset")))
            << id;
    }
#if JUCE_MAC
    EXPECT_EQ(shortcuts.getBinding("mixerToggleSends"), juce::KeyPress('s', juce::ModifierKeys::ctrlModifier, 0));
#endif
}

TEST(MixerSectionShortcutTests, ToggleTooltipsNameTheBindingAndFollowARebind) {
    MixerZonesRig r(1);
    auto& shortcuts = r.mc.getShortcutManager();
    auto& toggle = r.panel->getToolbarForTest().getSectionToggleForTest(MixerSection::Sends);
    EXPECT_TRUE(toggle.getTooltip().contains(
        ShortcutManager::keyPressToDisplayString(shortcuts.getBinding("mixerToggleSends"))))
        << toggle.getTooltip();

    const juce::KeyPress rebound('j', juce::ModifierKeys::ctrlModifier, 0);
    const auto original = shortcuts.getBinding("mixerToggleSends");
    shortcuts.setBinding("mixerToggleSends", rebound);
    // What the Settings tab's save fires, without writing the shared settings file.
    ASSERT_TRUE(shortcuts.onBindingsChanged);
    shortcuts.onBindingsChanged();
    EXPECT_TRUE(toggle.getTooltip().contains(ShortcutManager::keyPressToDisplayString(rebound))) << toggle.getTooltip();
    const bool shown = toggle.getToggleState();
    EXPECT_TRUE(r.panel->keyPressed(rebound));
    EXPECT_NE(toggle.getToggleState(), shown);
    shortcuts.setBinding("mixerToggleSends", original);
    r.panel->keyPressed(original);
}

// Pan and hide keys: the focused mixer column's pan keys (Option+Shift+Left / Option+Shift+Right by default) and hide
// key (H), both rebindable: the pan moves one step per press as one undo step, H hides the column and hands the focus
// to its neighbour, and H in the side pane's list shows the channel again. Column keys travel the real ComponentPeer
// dispatch on a native window holding the real panel of an off-screen MainComponent.

namespace {

using namespace synth::test::mixer;

juce::KeyPress right() { return juce::KeyPress(juce::KeyPress::rightKey); }
juce::KeyPress shiftArrow(int code) {
    return juce::KeyPress(code, juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
}
juce::KeyPress letter(char c) { return juce::KeyPress(c, juce::ModifierKeys::noModifiers, 0); }

double panOf(synth::ui::MixerPanelComponent& panel, int strip) {
    auto* column = panel.getStripColumnForTest(strip);
    EXPECT_NE(column, nullptr) << "no strip " << strip << " of " << panel.getColumnCount() << " columns";
    return column != nullptr ? column->getPanSliderForTest().getValue() : -99.0;
}

// The panel on a native window holding the keyboard, keys going to whatever the window has focused.
struct KeyRig {
    MixerZonesRig r;
    NativeHost host;
    int unhandled = 0;
    explicit KeyRig(int tracks)
        : r(tracks)
        , host(*r.panel) {
        host.onUnhandledKey = [this](const juce::KeyPress&) {
            ++unhandled;
            return true;
        };
        r.panel->grabKeyboardFocus();
    }
    bool hasKeyboard() const { return r.panel->hasKeyboardFocus(true); }
    bool press(const juce::KeyPress& key) { return pressThroughPeer(host, key); }
};

#define SKIP_WITHOUT_A_KEYBOARD_WINDOW(rig)                                                                            \
    if (!(rig).hasKeyboard())                                                                                          \
    GTEST_SKIP() << "this machine would not give a temporary window the keyboard"

} // namespace

// Regression test for FRO1310: a strip's pan had no key, so a keyboard user could not reach it.
TEST(MixerPanHideKeyTest, ShiftArrowsPanTheFocusedStripOneStepPerPressAsOneUndoStepEach) {
    if (nativeWindowsUnavailable())
        GTEST_SKIP() << "needs a display for a native window";
    KeyRig k(2);
    SKIP_WITHOUT_A_KEYBOARD_WINDOW(k);
    auto& panel = *k.r.panel;
    ASSERT_TRUE(k.press(right()));
    ASSERT_TRUE(k.press(right()));
    ASSERT_EQ(panel.getFocusedColumnIndexForTest(), 1);
    ASSERT_NEAR(panOf(panel, 1), 0.0, 1.0e-6);

    EXPECT_TRUE(k.press(shiftArrow(juce::KeyPress::rightKey)));
    EXPECT_NEAR(panOf(panel, 1), 0.1, 1.0e-4);
    EXPECT_EQ(panel.getFocusedColumnIndexForTest(), 1)
        << "Option+Shift+Right pans; it does not walk to the next column";
    EXPECT_TRUE(k.press(shiftArrow(juce::KeyPress::leftKey)));
    EXPECT_TRUE(k.press(shiftArrow(juce::KeyPress::leftKey)));
    EXPECT_NEAR(panOf(panel, 1), -0.1, 1.0e-4);
    EXPECT_NEAR(panOf(panel, 0), 0.0, 1.0e-6) << "only the focused strip moves";
    EXPECT_EQ(k.unhandled, 0);

    ASSERT_TRUE(k.r.mc.getUndoManager().undo());
    EXPECT_NEAR(panOf(panel, 1), 0.0, 1.0e-4) << "one undo takes back one press";
}

TEST(MixerPanHideKeyTest, ThePanKeysStopAtTheEndsAndBubbleOnMaster) {
    if (nativeWindowsUnavailable())
        GTEST_SKIP() << "needs a display for a native window";
    KeyRig k(1);
    SKIP_WITHOUT_A_KEYBOARD_WINDOW(k);
    auto& panel = *k.r.panel;
    k.press(right());
    for (int i = 0; i < 15; ++i)
        k.press(shiftArrow(juce::KeyPress::leftKey));
    EXPECT_NEAR(panOf(panel, 0), -1.0, 1.0e-4) << "hard left, clamped";

    for (int i = 1; i < panel.getColumnCount(); ++i)
        k.press(right());
    ASSERT_EQ(panel.getFocusedColumnIndexForTest(), panel.getColumnCount() - 1) << "Master, the last column";
    k.press(shiftArrow(juce::KeyPress::rightKey));
    EXPECT_EQ(k.unhandled, 1) << "Master's pan is its pan law, so the key goes on";
    EXPECT_EQ(panel.getFocusedColumnIndexForTest(), panel.getColumnCount() - 1);
}

// Regression test for FRO1310: hiding a channel needed the mouse on the side pane's eye.
TEST(MixerPanHideKeyTest, HHidesTheFocusedColumnAndTheFocusMovesToItsNeighbour) {
    if (nativeWindowsUnavailable())
        GTEST_SKIP() << "needs a display for a native window";
    KeyRig k(3);
    SKIP_WITHOUT_A_KEYBOARD_WINDOW(k);
    auto& panel = *k.r.panel;
    const int before = panel.getColumnCount();
    k.press(right());
    k.press(right());
    ASSERT_EQ(panel.getFocusedColumnIndexForTest(), 1);
    const auto hiddenId = k.r.stripId(1);
    const auto neighbour = panel.getStripColumnForTest(2)->getUuid();

    EXPECT_TRUE(k.press(letter('h')));
    synth::test::flushMessageQueue();
    EXPECT_TRUE(panel.getViewDoc().isHidden(hiddenId));
    EXPECT_EQ(panel.getColumnCount(), before - 1);
    ASSERT_EQ(panel.getFocusedColumnIndexForTest(), 1);
    EXPECT_EQ(panel.getStripColumnForTest(1)->getUuid(), neighbour) << "the right-hand neighbour takes the focus";

    ASSERT_TRUE(k.r.mc.getUndoManager().undo());
    EXPECT_FALSE(panel.getViewDoc().isHidden(hiddenId)) << "hiding is one undo step";
}

TEST(MixerPanHideKeyTest, HIsLeftToBubbleOnMaster) {
    if (nativeWindowsUnavailable())
        GTEST_SKIP() << "needs a display for a native window";
    KeyRig k(1);
    SKIP_WITHOUT_A_KEYBOARD_WINDOW(k);
    auto& panel = *k.r.panel;
    for (int i = 0; i < panel.getColumnCount(); ++i)
        k.press(right());
    ASSERT_EQ(panel.getFocusedColumnIndexForTest(), panel.getColumnCount() - 1);
    k.press(letter('h'));
    EXPECT_EQ(k.unhandled, 1);
    EXPECT_FALSE(panel.getViewDoc().isHidden(synth::MixerViewDoc::kMasterId));
}

TEST(MixerPanHideKeyTest, HInTheSidePaneListShowsAndHidesTheCursorChannel) {
    MixerZonesRig r(2);
    auto& pane = r.panel->getZonesPaneForTest();
    const auto id = r.stripId(0);
    pane.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    ASSERT_EQ(pane.getCursorIdForTest(), id);
    EXPECT_TRUE(pane.keyPressed(letter('h')));
    EXPECT_TRUE(r.panel->getViewDoc().isHidden(id));
    EXPECT_TRUE(pane.keyPressed(letter('h')));
    EXPECT_FALSE(r.panel->getViewDoc().isHidden(id)) << "the list's H shows a hidden channel again";
}

TEST(MixerPanHideKeyTest, TheKeysAreRebindableAndTheTooltipsNameThem) {
    MixerZonesRig r(1);
    auto& shortcuts = r.mc.getShortcutManager();
    for (const char* id : {"mixerPanLeft", "mixerPanRight", "mixerToggleChannelHidden"})
        EXPECT_EQ(ShortcutManager::getCategory(id), ShortcutCategory::Mixer) << id;
    EXPECT_EQ(shortcuts.getBinding("mixerPanLeft"), shiftArrow(juce::KeyPress::leftKey));
    EXPECT_EQ(shortcuts.getBinding("mixerPanRight"), shiftArrow(juce::KeyPress::rightKey));
    EXPECT_EQ(shortcuts.getBinding("mixerToggleChannelHidden"), letter('h'));

    auto& pan = r.panel->getStripColumnForTest(0)->getPanSliderForTest();
    auto* row = r.row(r.stripId(0));
    ASSERT_NE(row, nullptr);
    const auto panKeys = ShortcutManager::keyPressToDisplayString(shiftArrow(juce::KeyPress::leftKey)) + " / " +
                         ShortcutManager::keyPressToDisplayString(shiftArrow(juce::KeyPress::rightKey));
    EXPECT_TRUE(pan.getTooltip().contains(panKeys)) << pan.getTooltip();
    EXPECT_TRUE(row->getEyeForTest().getTooltip().contains("(H)")) << row->getEyeForTest().getTooltip();

    shortcuts.setBinding("mixerToggleChannelHidden", letter('j'));
    shortcuts.setBinding("mixerPanLeft", letter('['));
    // The Settings tab saves after a rebind, which notifies onBindingsChanged; saving here would write the user's file.
    ASSERT_TRUE(shortcuts.onBindingsChanged);
    shortcuts.onBindingsChanged();
    EXPECT_TRUE(row->getEyeForTest().getTooltip().contains("(J)")) << "the eye's tooltip follows a rebind";
    EXPECT_TRUE(pan.getTooltip().contains("[")) << pan.getTooltip();

    auto& pane = r.panel->getZonesPaneForTest();
    pane.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    EXPECT_FALSE(pane.keyPressed(letter('h'))) << "the old key no longer hides";
    EXPECT_TRUE(pane.keyPressed(letter('j')));
    EXPECT_TRUE(r.panel->getViewDoc().isHidden(r.stripId(0)));
}

// Regression test for FRO1529: the side pane's channel list had no key path in; hiding and regrouping channels was
// mouse-only. Left from the first strip enters it, Up/Down walk it, Space hides, Right or Escape return.
TEST(MixerZonesKeyboardTests, LeftFromTheFirstStripEntersTheSidePaneListAndRightOrEscapeComeBack) {
    if (nativeWindowsUnavailable())
        GTEST_SKIP() << "needs a display for a native window";
    MixerZonesRig r(2);
    r.panel->toggleSidePane(true);
    r.panel->rebuild();
    NativeHost host(*r.panel);
    r.panel->resized();
    auto& pane = r.panel->getZonesPaneForTest();
    ASSERT_TRUE(pane.isVisible());
    r.panel->grabKeyboardFocus();
    if (!r.panel->hasKeyboardFocus(false))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    ASSERT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::rightKey))); // strip 0
    ASSERT_EQ(r.panel->getFocusedColumnIndexForTest(), 0);
    ASSERT_TRUE(r.panel->isFocusedColumnOutlineShownForTest());

    EXPECT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::leftKey)));
    EXPECT_TRUE(pane.hasKeyboardFocus(false)) << "Left on the first strip lands in the list";
    EXPECT_FALSE(pane.getCursorIdForTest().isEmpty());
    EXPECT_FALSE(r.panel->isFocusedColumnOutlineShownForTest())
        << "the strip's ring is off while the list has the keys";
    EXPECT_EQ(r.panel->getStripColumnForTest(0)->isKeyboardFocusedForTest(), false);

    const auto first = pane.getCursorIdForTest();
    EXPECT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::downKey)));
    EXPECT_NE(pane.getCursorIdForTest(), first) << "Down walks the rows";
    EXPECT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(r.panel->getViewDoc().isHidden(pane.getCursorIdForTest())) << "Space hides the row's channel";
    EXPECT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::spaceKey)));

    EXPECT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::rightKey)));
    EXPECT_TRUE(r.panel->hasKeyboardFocus(false)) << "Right returns to the panel";
    EXPECT_EQ(r.panel->getFocusedColumnIndexForTest(), 0);
    EXPECT_TRUE(r.panel->isFocusedColumnOutlineShownForTest()) << "with the first strip's ring";

    ASSERT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::leftKey)));
    ASSERT_TRUE(pane.hasKeyboardFocus(false));
    EXPECT_TRUE(pressThroughPeer(host, plain(juce::KeyPress::escapeKey)));
    EXPECT_TRUE(r.panel->hasKeyboardFocus(false)) << "Escape returns too";
    EXPECT_TRUE(r.panel->isFocusedColumnOutlineShownForTest());
}

// With the side pane closed Left on the first strip stays on the strip (the key is clamped, as before).
TEST(MixerZonesKeyboardTests, LeftFromTheFirstStripDoesNothingWhenTheSidePaneIsClosed) {
    MixerZonesRig r(2);
    r.panel->toggleSidePane(true);
    r.panel->toggleSidePane(); // closed
    r.panel->resized();
    r.panel->keyPressed(plain(juce::KeyPress::rightKey));
    ASSERT_EQ(r.panel->getFocusedColumnIndexForTest(), 0);
    EXPECT_TRUE(r.panel->keyPressed(plain(juce::KeyPress::leftKey)));
    EXPECT_EQ(r.panel->getFocusedColumnIndexForTest(), 0);
}

// ---- Channel link (docs/mixer/channel-link.md): the panel, the key, the chip, Mute and Solo ----

namespace {
juce::AudioParameterFloat* gainOf(juce::AudioProcessorGraph::Node& node) {
    for (auto* param : node.getProcessor()->getParameters())
        if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(param); f != nullptr && f->paramID == "gain")
            return f;
    return nullptr;
}
using synth::ui::MixerColumnComponent;
} // namespace

namespace {

struct LinkRig : MixerZonesRig {
    explicit LinkRig(int tracks = 3)
        : MixerZonesRig(tracks) {}

    MixerColumnComponent& column(int i) { return *panel->getStripColumnForTest(i); }
    juce::AudioProcessorGraph& graph() { return mc.getAudioEngine().getGraph(); }
    juce::AudioProcessorGraph::Node* node(int i) { return graph().getNodeForId(column(i).getNodeId()); }
    float db(int i) { return gainOf(*node(i))->get(); }
    void setDb(int i, float value) {
        auto* p = gainOf(*node(i));
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }
    bool muted(int i) { return dynamic_cast<ModuleBase*>(node(i)->getProcessor())->isMuted(); }
    bool soloed(int i) { return dynamic_cast<ChannelStripModule*>(node(i)->getProcessor())->isSoloed(); }
    bool chip(int i) { return column(i).getHeaderForTest().isLinkChipShown(); }
    void press(int i, int mods = 0) { panel->pressStripHeaderForTest(i, juce::ModifierKeys(mods)); }
    bool key(int code, int mods = 0, juce::juce_wchar text = 0) {
        return panel->keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), text));
    }
    bool pressG() { return key('g'); }
    // Selects strips `first` and `second` and focuses `second` (the last press), then links them with the key.
    void linkWithKey(int first, int second) {
        press(first);
        press(second, juce::ModifierKeys::commandModifier);
        ASSERT_TRUE(pressG());
    }
    AppUndoManager& undo() { return mc.getUndoManager(); }
};

} // namespace

TEST(MixerChannelLinkPanel, SelectingTwoStripsAndPressingTheLinkKeyLinksThemInOneUndoStep) {
    LinkRig r;
    r.linkWithKey(0, 1);
    const auto a = r.stripId(0);
    const auto b = r.stripId(1);
    EXPECT_EQ(r.panel->getViewDoc().getLinkGroup(a), (synth::MixerViewDoc::LinkGroup{a, b}));
    EXPECT_FALSE(r.panel->getViewDoc().isLinked(r.stripId(2)));
    EXPECT_TRUE(r.chip(0));
    EXPECT_TRUE(r.chip(1));
    EXPECT_FALSE(r.chip(2));
    EXPECT_NE(r.column(0).getHeaderForTest().getLinkedWith().joinIntoString(","), juce::String())
        << "the chip names the other strip";

    ASSERT_TRUE(r.undo().undo());
    EXPECT_FALSE(r.panel->getViewDoc().isLinked(a)) << "one Cmd+Z takes the whole link back";
    EXPECT_FALSE(r.chip(0));
    ASSERT_TRUE(r.undo().redo());
    EXPECT_TRUE(r.panel->getViewDoc().isLinked(a));
    EXPECT_TRUE(r.chip(1)) << "redo brings the chips back";
}

TEST(MixerChannelLinkPanel, TheLinkKeyWithOneStripSelectedSaysWhatToDoAndLinksNothing) {
    LinkRig r;
    r.press(0);
    const int toastsBefore = r.mc.getToastHostForTest().shownCount();
    EXPECT_TRUE(r.pressG()) << "the key is taken, never silent";
    EXPECT_EQ(r.mc.getToastHostForTest().shownCount(), toastsBefore + 1);
    EXPECT_TRUE(r.panel->getViewDoc().getLinkGroups().empty());
}

TEST(MixerChannelLinkPanel, TheLinkKeyOnALinkedStripUnlinksIt) {
    LinkRig r;
    r.linkWithKey(0, 1);
    ASSERT_TRUE(r.pressG());
    EXPECT_FALSE(r.panel->getViewDoc().isLinked(r.stripId(1)));
    EXPECT_FALSE(r.panel->getViewDoc().isLinked(r.stripId(0))) << "a link of one is gone";
    EXPECT_FALSE(r.chip(0));
    EXPECT_FALSE(r.chip(1));
}

TEST(MixerChannelLinkPanel, PressingTheChipUnlinksThatStrip) {
    LinkRig r;
    r.linkWithKey(0, 1);
    auto& chip = r.column(0).getHeaderForTest().getLinkChipForTest();
    ASSERT_TRUE(chip.isVisible());
    chip.onClick();
    EXPECT_FALSE(r.panel->getViewDoc().isLinked(r.stripId(0)));
}

TEST(MixerChannelLinkPanel, TheFaderNudgeKeysMoveTheWholeLinkByTheSameDbAndUnlinkedStripsStayPut) {
    LinkRig r;
    r.setDb(0, -6.0f);
    r.setDb(1, -12.0f);
    r.setDb(2, -3.0f);
    r.linkWithKey(0, 1); // focus is on strip 1
    ASSERT_TRUE(r.key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier));
    EXPECT_NEAR(r.db(1), -13.0f, 0.001f);
    EXPECT_NEAR(r.db(0), -7.0f, 0.001f);
    EXPECT_NEAR(r.db(2), -3.0f, 0.001f) << "the strip outside the link does not move";
    ASSERT_TRUE(r.undo().undo());
    EXPECT_NEAR(r.db(1), -12.0f, 0.05f);
    EXPECT_NEAR(r.db(0), -6.0f, 0.05f) << "one undo step puts both back";
}

TEST(MixerChannelLinkPanel, AfterUnlinkingOnlyTheMovedFaderMoves) {
    LinkRig r;
    r.setDb(0, -6.0f);
    r.setDb(1, -12.0f);
    r.linkWithKey(0, 1);
    ASSERT_TRUE(r.pressG());
    ASSERT_TRUE(r.column(1).nudgeFader(-2.0f));
    EXPECT_NEAR(r.db(1), -14.0f, 0.001f);
    EXPECT_NEAR(r.db(0), -6.0f, 0.001f);
}

TEST(MixerChannelLinkPanel, MuteFollowsInOneUndoStepAndTheOtherStripsButtonLightsToo) {
    LinkRig r;
    r.linkWithKey(0, 1);
    r.column(1).toggleMuted();
    EXPECT_TRUE(r.muted(1));
    EXPECT_TRUE(r.muted(0)) << "the linked strip is muted with it";
    EXPECT_FALSE(r.muted(2));
    EXPECT_TRUE(r.column(0).getMuteButtonForTest().getToggleState()) << "its M button shows it at once";
    ASSERT_TRUE(r.undo().undo());
    EXPECT_FALSE(r.muted(0));
    EXPECT_FALSE(r.muted(1));
    r.column(0).toggleMuted();
    r.column(0).toggleMuted();
    EXPECT_FALSE(r.muted(1)) << "unmuting follows too";
}

TEST(MixerChannelLinkPanel, AStripAlreadyMutedJoinsTheStateOfTheOneYouPress) {
    LinkRig r;
    dynamic_cast<ModuleBase*>(r.node(0)->getProcessor())->setMuted(true);
    r.linkWithKey(0, 1);
    r.column(1).toggleMuted(); // strip 1 was playing, so it mutes; strip 0 is already muted and stays so
    EXPECT_TRUE(r.muted(0));
    EXPECT_TRUE(r.muted(1));
}

TEST(MixerChannelLinkPanel, SoloFollowsThroughTheEngineAndUndoTakesBothBack) {
    LinkRig r;
    r.linkWithKey(0, 1);
    r.column(0).toggleSoloed();
    EXPECT_TRUE(r.soloed(0));
    EXPECT_TRUE(r.soloed(1));
    EXPECT_FALSE(r.soloed(2));
    EXPECT_EQ(r.mc.getAudioEngine().getSoloedStripCount(), 2) << "the engine counted both through its own gate";
    ASSERT_TRUE(r.undo().undo());
    EXPECT_FALSE(r.soloed(0));
    EXPECT_FALSE(r.soloed(1));
}

TEST(MixerChannelLinkPanel, ALinkedChannelThatIsHiddenStillFollows) {
    LinkRig r;
    r.setDb(0, -6.0f);
    r.setDb(1, -12.0f);
    r.linkWithKey(0, 1);
    const auto hiddenId = r.stripId(0);
    auto* hiddenGain = gainOf(*r.node(0));
    r.panel->setChannelHidden(hiddenId, true);
    ASSERT_EQ(r.panel->getColumnCount(), 4) << "strip 0 has no column now: 2 strips, Direct and Master";
    ASSERT_TRUE(r.column(0).nudgeFader(-3.0f)); // the first shown column is the old strip 1
    EXPECT_NEAR(hiddenGain->get(), -9.0f, 0.001f) << "the hidden strip moved with it";
}

TEST(MixerChannelLinkPanel, TheChannelMenuOffersLinkWhileTwoAreSelectedAndUnlinkOnALinkedStrip) {
    LinkRig r;
    // Reports the enabled state of the menu item named `text` (-1 when the menu has none) for strip `index`'s menu.
    auto stateOf = [&](const juce::String& text, int index) {
        int state = -1;
        r.panel->setShowZoneMenuHookForTest([&](juce::PopupMenu& menu) {
            juce::PopupMenu::MenuItemIterator it(menu);
            while (it.next())
                if (it.getItem().text == text)
                    state = it.getItem().isEnabled ? 1 : 0;
        });
        r.panel->showChannelMenuForTest(r.stripId(index));
        return state;
    };
    r.press(0);
    EXPECT_EQ(stateOf("Link Selected Channels", 0), 0) << "one strip selected: shown, not yet usable";
    r.press(1, juce::ModifierKeys::commandModifier);
    EXPECT_EQ(stateOf("Link Selected Channels", 1), 1);
    EXPECT_EQ(stateOf("Link Selected Channels", 2), 0) << "a strip outside the selection cannot join from its own menu";
    r.hookMenuToPick("Link Selected Channels");
    r.panel->showChannelMenuForTest(r.stripId(1));
    EXPECT_TRUE(r.panel->getViewDoc().isLinked(r.stripId(0)));
    EXPECT_EQ(stateOf("Unlink Channel", 0), 1);
    r.hookMenuToPick("Unlink Channel");
    r.panel->showChannelMenuForTest(r.stripId(0));
    EXPECT_FALSE(r.panel->getViewDoc().isLinked(r.stripId(1)));
}
