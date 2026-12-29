// EqTickSwapTests.cpp -- the ticks follow a switch of the edited channel made in the All EQs window, and only that.

#include "AllEqsAppRig.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/ModuleViews/AllEqs/EqTickSwap.h"
#include "UI/ModuleViews/AllEqs/EqTrackListRow.h"

using synth::test::AllEqsAppRig;
using synth::ui::swapTicksForSwitch;
using Ticks = std::vector<juce::String>;

TEST(EqTickSwap, ATickedChannelPassesItsPlaceToTheOneEditedBefore) {
    Ticks ticks{"a", "b", "c"};
    swapTicksForSwitch(ticks, "x", "b");
    EXPECT_EQ(ticks, (Ticks{"a", "x", "c"}));
}

TEST(EqTickSwap, NothingChangesWithinOneChannelOrForAChannelNotTicked) {
    Ticks ticks{"a", "b"};
    swapTicksForSwitch(ticks, "b", "b");
    swapTicksForSwitch(ticks, "x", "y");
    swapTicksForSwitch(ticks, "", "a");
    swapTicksForSwitch(ticks, "x", "");
    EXPECT_EQ(ticks, (Ticks{"a", "b"}));
}

TEST(EqTickSwap, AChannelAlreadyTickedIsNeverTickedTwice) {
    Ticks ticks{"a", "b"};
    swapTicksForSwitch(ticks, "a", "b");
    EXPECT_EQ(ticks, (Ticks{"a"}));
}

namespace {
synth::ui::EqTrackListRow* rowOfTrack(AllEqsAppRig& rig, int i) {
    auto& list = rig.window()->getShell().getList();
    for (const auto& key : list.listedKeys())
        if (auto* row = list.findRow(key); row != nullptr && row->getLook().row.name == rig.trackName(i))
            return row;
    return nullptr;
}

void press(juce::Button& button) {
    button.onClick();
    synth::test::flushMessageQueue();
}
} // namespace

TEST(EqTickSwapInTheApp, APressOnATickedRowSwapsTheTicks) {
    AllEqsAppRig rig;
    rig.open(0);
    const auto first = rowOfTrack(rig, 0)->getLook().row.strip;
    const auto second = rowOfTrack(rig, 1)->getLook().row.strip;
    press(rowOfTrack(rig, 1)->getTickBox());
    ASSERT_EQ(rig.host().getTicks(), (Ticks{second}));
    press(rowOfTrack(rig, 1)->getNameButton());
    EXPECT_EQ(rig.host().getTicks(), (Ticks{first}));
}

TEST(EqTickSwapInTheApp, ACardOpeningAnotherEqLeavesTheTicks) {
    AllEqsAppRig rig;
    rig.open(0);
    const auto second = rowOfTrack(rig, 1)->getLook().row.strip;
    press(rowOfTrack(rig, 1)->getTickBox());
    rig.open(1);
    EXPECT_EQ(rig.host().getTicks(), (Ticks{second}));
}

TEST(EqTickSwapInTheApp, ADeletedEqMovesTheWindowAndLeavesTheTicks) {
    AllEqsAppRig rig;
    rig.open(0);
    const auto second = rowOfTrack(rig, 1)->getLook().row.strip;
    press(rowOfTrack(rig, 1)->getTickBox());
    rig.app->getGraphEditor().requestDeleteModule(rig.eq(0)->nodeID);
    synth::test::flushMessageQueue();
    ASSERT_EQ(rig.host().getEditedEq(), rig.uuid(0)) << "the window moved to the other track's EQ";
    EXPECT_EQ(rig.host().getTicks(), (Ticks{second}));
}

TEST(EqTickSwapInTheApp, SwapEditsTheComparedTrackAndComparesTheOneBefore) {
    AllEqsAppRig rig;
    rig.open(0);
    const auto first = rowOfTrack(rig, 0)->getLook().row.strip;
    press(rowOfTrack(rig, 1)->getTickBox());
    auto& line = rig.window()->getShell().getEditLine();
    auto* swap = dynamic_cast<juce::Button*>(line.item("eqLineSwap"));
    ASSERT_NE(swap, nullptr);
    ASSERT_TRUE(swap->isVisible());
    press(*swap);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    EXPECT_EQ(rig.host().getTicks(), (Ticks{first}));
}
