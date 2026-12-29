// AllEqsListProjectTests.cpp -- the EQ list in the whole app (docs/layout/visualizers.md#the-track-list): the edits it
// makes, what it does when the project changes under it, and its place in the window.

#include "AllEqsAppRig.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"

namespace {
using synth::test::AllEqsAppRig;
using synth::ui::AllEqsShell;
using synth::ui::AllEqsTrackList;

AllEqsShell& shellOf(AllEqsAppRig& rig) { return rig.host().getWindow()->getShell(); }
AllEqsTrackList& listOf(AllEqsAppRig& rig) { return shellOf(rig).getList(); }

synth::ui::EqTrackListRow* rowNamed(AllEqsTrackList& list, const juce::String& name) {
    for (const auto& key : list.listedKeys())
        if (auto* row = list.findRow(key); row->getLook().row.name == name)
            return row;
    return nullptr;
}

void click(juce::Button& button) {
    button.triggerClick();
    synth::test::flushMessageQueue();
}

/** Types a new name into track `i`'s header in the timeline, and commits it. */
void renameInTrackHeader(AllEqsAppRig& rig, int i, const juce::String& name) {
    auto* header = rig.app->getTimelinePanel().getTrackHeaderAt(i);
    ASSERT_NE(header, nullptr);
    auto* label = dynamic_cast<juce::Label*>(header->findChildWithID("trackNameLabel"));
    ASSERT_NE(label, nullptr);
    label->showEditor();
    ASSERT_NE(label->getCurrentTextEditor(), nullptr);
    label->getCurrentTextEditor()->setText(name);
    label->hideEditor(false);
    synth::test::flushMessageQueue();
}

/** Takes track `i`'s EQ out of its channel the way the Mixer does, so the chain closes up behind it. */
void removeEqFromMixer(AllEqsAppRig& rig, int i) {
    auto& editor = rig.app->getGraphEditor();
    auto& graph = rig.app->getAudioEngine().getGraph();
    const auto name = rig.trackName(i);
    const auto snapshot = synth::buildMixerSnapshot(graph, rig.app->getTimelineDoc(), editor.getMacros());
    for (const auto& column : snapshot.columns)
        for (const auto& entry : column.inserts)
            if (const auto* node = graph.getNodeForId(entry.nodeId);
                column.name == name && node != nullptr && AllEqsAppRig::isEq(*node)) {
                ASSERT_TRUE(synth::spliceOutInsert(graph, entry.nodeId, column.nodeId));
                editor.requestDeleteModule(entry.nodeId);
                return;
            }
    FAIL() << "no EQ on " << name;
}
} // namespace

TEST(AllEqsListInTheApp, APressOnAnotherTracksRowEditsItsEq) {
    AllEqsAppRig rig;
    rig.open(0);
    auto* other = rowNamed(listOf(rig), rig.trackName(1));
    ASSERT_NE(other, nullptr);
    const auto wanted = other->getLook().row.eq();
    ASSERT_NE(wanted, rig.host().getEditedEq());
    click(other->getNameButton());
    EXPECT_EQ(rig.host().getEditedEq(), wanted);
    EXPECT_TRUE(rowNamed(listOf(rig), rig.trackName(1))->getLook().edited);
    EXPECT_FALSE(rowNamed(listOf(rig), rig.trackName(0))->getLook().edited);
}

TEST(AllEqsListInTheApp, ThePowerOfARowIsOneUndoStep) {
    AllEqsAppRig rig;
    rig.open(0);
    const auto other = rig.uuid(1);
    auto* row = rowNamed(listOf(rig), rig.trackName(1));
    ASSERT_NE(row, nullptr);
    ASSERT_TRUE(row->isEqOff()) << "a new channel's EQ starts switched off";
    click(row->getPowerButton());
    EXPECT_FALSE(rowNamed(listOf(rig), rig.trackName(1))->isEqOff());
    rig.app->simulateUndoClick();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(rowNamed(listOf(rig), rig.trackName(1))->isEqOff());
    EXPECT_EQ(rig.uuid(1), other);
}

TEST(AllEqsListInTheApp, AddEqPutsOneOnTheTrackEditsItAndUndoesInOneStep) {
    AllEqsAppRig rig;
    removeEqFromMixer(rig, 1);
    rig.open(0);
    const auto first = rig.host().getEditedEq();
    auto* row = rowNamed(listOf(rig), rig.trackName(1));
    ASSERT_NE(row, nullptr);
    ASSERT_TRUE(row->getAddButton().isVisible());
    ASSERT_TRUE(row->getAddButton().isEnabled());
    click(row->getAddButton());
    synth::test::flushMessageQueue();
    ASSERT_NE(rig.eq(1), nullptr);
    EXPECT_NE(rig.host().getEditedEq(), first);
    row = rowNamed(listOf(rig), rig.trackName(1));
    EXPECT_EQ(row->getLook().row.eq(), rig.host().getEditedEq()) << "it is on that track's channel";
    rig.app->simulateUndoClick();
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.eq(1), nullptr);
    EXPECT_EQ(rig.host().getEditedEq(), first);
    EXPECT_TRUE(rowNamed(listOf(rig), rig.trackName(1))->getAddButton().isVisible());
}

TEST(AllEqsListInTheApp, WithTheLastEqGoneTheWindowStaysAndOffersToAddOne) {
    AllEqsAppRig rig;
    rig.open(0);
    rig.app->getGraphEditor().requestDeleteModule(rig.eq(1)->nodeID);
    rig.app->getGraphEditor().requestDeleteModule(rig.eq(0)->nodeID);
    synth::test::flushMessageQueue();
    ASSERT_NE(rig.host().getWindow(), nullptr);
    EXPECT_EQ(rig.host().getBody(), nullptr);
    EXPECT_TRUE(shellOf(rig).getEmptyText().contains("Add EQ"));
    shellOf(rig).getListPane().setOpen(false);
    EXPECT_TRUE(shellOf(rig).getEmptyText().contains("Show the track list"));
    rig.app->simulateUndoClick();
    synth::test::flushMessageQueue();
    EXPECT_NE(rig.host().getBody(), nullptr) << "back with the EQ";
}

TEST(AllEqsListInTheApp, ARenamedTrackIsRenamedInTheList) {
    AllEqsAppRig rig;
    rig.open(0);
    const auto before = rig.trackName(1);
    renameInTrackHeader(rig, 1, "Lead");
    EXPECT_NE(rowNamed(listOf(rig), "Lead"), nullptr);
    EXPECT_EQ(rowNamed(listOf(rig), before), nullptr);
    rig.app->simulateUndoClick();
    synth::test::flushMessageQueue();
    EXPECT_NE(rowNamed(listOf(rig), before), nullptr);
    EXPECT_EQ(rowNamed(listOf(rig), "Lead"), nullptr);
}

TEST(AllEqsListInTheApp, AnotherProjectLetsEveryRowGoWhileItsEqIsStillThere) {
    AllEqsAppRig rig;
    rig.open(0);
    ASSERT_NE(rowNamed(listOf(rig), rig.trackName(1)), nullptr);
    const int before = synth::ui::MixerEqThumbnail::getLiveUnbindCallCountForTest();
    rig.host().close(); // what the load does first
    EXPECT_GE(synth::ui::MixerEqThumbnail::getLiveUnbindCallCountForTest() - before, 2);
    rig.open(0);
    const auto window = rig.window();
    rig.app->newPatchForTest();
    EXPECT_EQ(window.getComponent(), nullptr);
}

TEST(AllEqsListInTheApp, ANarrowWindowHidesTheListWithoutForgettingItWasOpen) {
    AllEqsAppRig rig;
    rig.open(0);
    auto& window = *rig.host().getWindow();
    auto& pane = shellOf(rig).getListPane();
    pane.setOpen(true);
    ASSERT_TRUE(pane.isShown());
    window.setSize(700, 600);
    EXPECT_FALSE(pane.isShown());
    EXPECT_TRUE(pane.isOpen()) << "the choice is kept";
    window.setSize(1100, 600);
    EXPECT_TRUE(pane.isShown());
    window.setSize(700, 600);
    click(shellOf(rig).getToolbar().getListButton());
    EXPECT_TRUE(pane.isShown()) << "asked for, so the window makes room";
    EXPECT_GE(shellOf(rig).getWidth(), 700 + AllEqsTrackList::kWidth);
    click(shellOf(rig).getToolbar().getListButton());
    EXPECT_FALSE(pane.isOpen());
}

class AllEqsListFocus : public NeedsDisplayTest {};

TEST_F(AllEqsListFocus, ReturnOnARowSwitchesAndTheListKeepsTheKeys) {
    AllEqsAppRig rig(/*native*/ true);
    rig.open(0);
    ASSERT_NE(rig.window().getComponent(), nullptr);
    auto& list = listOf(rig);
    list.focusRows();
    if (!synth::test::waitUntil([&] { return list.rowsHaveFocus(); }, 3000))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    const auto wanted = rowNamed(list, rig.trackName(1))->getLook().row.eq();
    list.getRowsArea().keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    list.getRowsArea().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.host().getEditedEq(), wanted);
    EXPECT_TRUE(list.rowsHaveFocus());
}

namespace {
/** A native window left with no EQ, the keys in its list; false when the session gives none. */
bool emptyWindowWithListFocus(AllEqsAppRig& rig) {
    rig.open(0);
    rig.app->getGraphEditor().requestDeleteModule(rig.eq(1)->nodeID);
    rig.app->getGraphEditor().requestDeleteModule(rig.eq(0)->nodeID);
    synth::test::flushMessageQueue();
    listOf(rig).focusRows();
    return synth::test::waitUntil([&] { return listOf(rig).rowsHaveFocus(); }, 3000);
}
} // namespace

TEST_F(AllEqsListFocus, AddEqInTheEmptyWindowShowsTheNewEqAndTheListKeepsTheKeys) {
    AllEqsAppRig rig(/*native*/ true);
    if (!emptyWindowWithListFocus(rig))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    ASSERT_EQ(rig.host().getBody(), nullptr);
    click(rowNamed(listOf(rig), rig.trackName(1))->getAddButton());
    synth::test::flushMessageQueue();
    ASSERT_NE(rig.eq(0), nullptr);
    EXPECT_NE(rig.host().getBody(), nullptr);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(0));
    EXPECT_TRUE(shellOf(rig).hasKeyboardFocus(true));
    EXPECT_FALSE(rig.host().getBody()->hasKeyboardFocus(true));
    rig.app->simulateUndoClick();
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.host().getBody(), nullptr) << "back to the empty window";
}

// The switch that waits can find the window with no body at all.
TEST_F(AllEqsListFocus, ASwitchFromTheEmptyWindowLeavesTheKeysInTheList) {
    AllEqsAppRig rig(/*native*/ true);
    if (!emptyWindowWithListFocus(rig))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    auto node = rig.app->getAudioEngine().getGraph().addNode(std::make_unique<ParametricEQModule>());
    rig.host().showEq(synth::AIStateMapper::ensureNodeUuid(node.get()));
    synth::test::flushMessageQueue();
    ASSERT_NE(rig.host().getBody(), nullptr);
    EXPECT_TRUE(shellOf(rig).hasKeyboardFocus(true));
    EXPECT_FALSE(rig.host().getBody()->hasKeyboardFocus(true));
}
