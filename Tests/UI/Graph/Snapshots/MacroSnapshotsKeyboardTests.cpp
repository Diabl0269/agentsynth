// A macro's snapshots by keyboard alone, with real keyboard focus in a real window.
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "MacroSnapshotsCardRig.h"
#include <algorithm>

using macro_snapshot_test::FoldedMacro;
using synth::test::real_keys::deliver;
using synth::test::real_keys::takeFocus;

namespace {
juce::Component* focusedNow() { return juce::Component::getCurrentlyFocusedComponent(); }

class MacroSnapshotsKeys : public NeedsDisplayTest {
protected:
    static void show(FoldedMacro& rig) {
        rig.mc.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        rig.mc.setVisible(true);
        rig.tick();
    }
    static void press(FoldedMacro& rig, const juce::KeyPress& key) {
        ASSERT_NE(focusedNow(), nullptr);
        deliver(*focusedNow(), key);
        rig.tick();
    }
};
} // namespace

#define NEEDS_FOCUS(component)                                                                                         \
    if (!takeFocus(component))                                                                                         \
    GTEST_SKIP() << "this display hands no keyboard focus"

TEST_F(MacroSnapshotsKeys, ReturnOpensTwoReturnsSaveTwiceTabWalksEveryStopAndEscComesBack) {
    FoldedMacro rig;
    show(rig);
    auto& button = rig.feature().button();
    NEEDS_FOCUS(button);
    press(rig, juce::KeyPress(juce::KeyPress::returnKey));
    ASSERT_TRUE(rig.feature().isOpen());
    ASSERT_EQ(focusedNow(), &rig.panel().addButton()) << "nothing else is there to reach";
    press(rig, juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_EQ(rig.saved(), 1);
    EXPECT_EQ(focusedNow(), &rig.panel().addButton()) << "the first save dropped the keys";
    press(rig, juce::KeyPress(juce::KeyPress::returnKey));
    EXPECT_EQ(rig.saved(), 2);
    const auto stops = rig.panel().tabStops();
    ASSERT_TRUE(takeFocus(*stops.front()));
    for (size_t i = 1; i <= stops.size(); ++i) {
        press(rig, juce::KeyPress(juce::KeyPress::tabKey));
        EXPECT_EQ(focusedNow(), stops[i % stops.size()]) << "stop " << i;
        EXPECT_TRUE(focusedNow() != nullptr && focusedNow()->getTitle().isNotEmpty()) << "stop " << i;
    }
    press(rig, juce::KeyPress(juce::KeyPress::escapeKey));
    EXPECT_FALSE(rig.feature().isOpen());
    EXPECT_EQ(focusedNow(), &button);
}

TEST_F(MacroSnapshotsKeys, AnUndoOfTheFirstSaveLeavesTheKeysInThePanel) {
    FoldedMacro rig;
    show(rig);
    NEEDS_FOCUS(rig.feature().button());
    press(rig, juce::KeyPress(juce::KeyPress::returnKey));
    press(rig, juce::KeyPress(juce::KeyPress::returnKey));
    ASSERT_EQ(rig.saved(), 1);
    for (const bool undo : {true, false}) {
        ASSERT_TRUE(undo ? rig.undo().undo() : rig.undo().redo());
        rig.tick();
        EXPECT_EQ(rig.saved(), undo ? 0 : 1);
        ASSERT_TRUE(rig.feature().isOpen());
        const auto stops = rig.panel().tabStops();
        EXPECT_NE(std::find(stops.begin(), stops.end(), focusedNow()), stops.end()) << (undo ? "undo" : "redo");
    }
}

TEST_F(MacroSnapshotsKeys, TheButtonIsAStopOnTheCardsOwnWalk) {
    FoldedMacro rig;
    show(rig);
    auto& button = rig.feature().button();
    NEEDS_FOCUS(button);
    press(rig, juce::KeyPress(juce::KeyPress::tabKey));
    ASSERT_NE(focusedNow(), &button);
    EXPECT_TRUE(rig.card().isParentOf(focusedNow())) << "the next chip of the same header";
    press(rig, juce::KeyPress(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0));
    EXPECT_EQ(focusedNow(), &button);
}
