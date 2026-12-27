// MixerRowSelectionTests.cpp (docs/mixer/row-selection.md): Shift+Up / Shift+Down select neighbouring
// insert or send rows, Alt+Up / Alt+Down move them as one block, and Delete, the bypass key and a row's own buttons act
// on all of them, each in one undo step.
#include "../../TestSettingsHelpers.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "MixerInsertListSplitFixture.h"
#include "MixerRowMoveTestRig.h"
#include "Modules/ChannelStripModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Mixer/MixerRowLookGlide.h"
#include "UI/Mixer/MixerRowsMotion.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace {

using synth::test::mixer::altDown;
using synth::test::mixer::altUp;
using synth::test::mixer::click;
using synth::test::mixer::key;
using synth::test::mixer::MoveRig;
using synth::test::mixer::NativeHost;
using synth::ui::MixerRowKind;
using synth::ui::MixerRowRef;
using NodeID = juce::AudioProcessorGraph::NodeID;
using Range = std::optional<std::pair<int, int>>;
using Order = std::vector<juce::String>;

juce::KeyPress shiftDown() { return key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier); }
juce::KeyPress shiftUp() { return key(juce::KeyPress::upKey, juce::ModifierKeys::shiftModifier); }
juce::KeyPress down() { return key(juce::KeyPress::downKey); }
juce::KeyPress up() { return key(juce::KeyPress::upKey); }

/** The first track's strip with at least four inserts and three sends. */
struct SelectRig : MoveRig {
    NodeID busC;
    SelectRig() {
        busC = panel().createBus();
        panel().rebuild();
        sends().addSendTo(busC);
        panel().rebuild();
        while (moduleRows() < 4) {
            inserts().addModule("Reverb");
            panel().rebuild();
        }
    }
    int moduleRows() { return inserts().getAddRowIndex(); }
    bool press(const juce::KeyPress& k) { return panel().keyPressed(k); }
    Range selected() { return panel().getSelectedRowRangeForTest(); }
    std::optional<MixerRowRef> focus() { return panel().getFocusedRowForTest(); }
    Order insertOrder() {
        Order out;
        for (int row = 0; row < moduleRows(); ++row)
            out.push_back(insertUuid(row));
        return out;
    }
    std::vector<NodeID> sendOrder() {
        std::vector<NodeID> out;
        for (int slot = 0; slot < sends().getRowCount(); ++slot)
            out.push_back(synth::findSendTarget(graph(), column().getNodeId(), slot));
        return out;
    }
    bool insertBypassed(int row) { return inserts().getBypassButtonForTest(row)->getToggleState(); }
    bool undo() { return mc.getUndoManager().undo(); }
    bool redo() { return mc.getUndoManager().redo(); }
};

/** The glides of `rig` run though it is not on screen. Made after the rig, whose window reads the stored mode. */
struct AnimationsOn {
    explicit AnimationsOn(SelectRig& rig) {
        rig.panel().forceColumnMotionForTest(true);
        synth::ui::MixerRowsMotion::setLookGlideForcedForTest(true);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    }
    ~AnimationsOn() {
        synth::ui::MixerRowsMotion::setLookGlideForcedForTest(false);
        synth::ui::setAnimationMode(was);
    }
    const synth::ui::AnimationMode was = synth::ui::animationMode();
};

} // namespace

// ---- Selecting ----

TEST(MixerRowSelectionTest, ShiftArrowsGrowShrinkAndCrossTheAnchor) {
    SelectRig rig;
    rig.enterRows();
    rig.press(down());
    ASSERT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 1}));

    EXPECT_TRUE(rig.press(shiftDown()));
    EXPECT_EQ(rig.selected(), Range({1, 2}));
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 2})) << "the keys follow the moving end";
    EXPECT_TRUE(rig.press(shiftDown()));
    EXPECT_EQ(rig.selected(), Range({1, 3}));
    EXPECT_TRUE(rig.press(shiftUp()));
    EXPECT_EQ(rig.selected(), Range({1, 2}));
    EXPECT_TRUE(rig.press(shiftUp()));
    EXPECT_EQ(rig.selected(), Range()) << "back on the anchor: one row";
    EXPECT_TRUE(rig.press(shiftUp()));
    EXPECT_EQ(rig.selected(), Range({0, 1})) << "and out the other side";
}

TEST(MixerRowSelectionTest, ItStopsAtTheEndsOfItsListAndNeverTakesTheAddRow) {
    SelectRig rig;
    rig.enterRows();
    EXPECT_TRUE(rig.press(shiftUp())) << "swallowed at the top";
    EXPECT_EQ(rig.selected(), Range());
    for (int i = 0; i < rig.moduleRows() + 3; ++i)
        EXPECT_TRUE(rig.press(shiftDown()));
    EXPECT_EQ(rig.selected(), Range({0, rig.moduleRows() - 1}));

    rig.press(down()); // a bare arrow steps on from the end, alone: here onto "+ Insert"
    EXPECT_EQ(rig.selected(), Range());
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, rig.moduleRows()}));
    EXPECT_TRUE(rig.press(shiftUp())) << "an action row starts no selection";
    EXPECT_EQ(rig.selected(), Range());
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, rig.moduleRows()}));

    rig.press(down());
    ASSERT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Send, 0}));
    EXPECT_TRUE(rig.press(shiftUp())) << "never from the sends into the inserts";
    EXPECT_EQ(rig.selected(), Range());
    for (int i = 0; i < 5; ++i)
        rig.press(shiftDown());
    EXPECT_EQ(rig.selected(), Range({0, 2}));
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Send, 2}));
}

TEST(MixerRowSelectionTest, EscapeEndsItAndTheStateReportsIt) {
    SelectRig rig;
    rig.enterRows();
    rig.press(shiftDown());
    const auto state = [&](const char* name) {
        juce::DynamicObject into;
        for (auto* child : rig.panel().getChildren())
            if (child->getComponentID() == "mixerFocusedColumn")
                dynamic_cast<synth::testmode::StateSource*>(child)->addTestModeState(into);
        return (int)into.getProperty(name);
    };
    EXPECT_EQ(state("selectedRowCount"), 2);
    EXPECT_EQ(state("selectedRowFirst"), 0);
    EXPECT_TRUE(rig.press(key(juce::KeyPress::escapeKey)));
    EXPECT_EQ(rig.selected(), Range());
    EXPECT_EQ(state("selectedRowCount"), 0);
    EXPECT_FALSE(rig.focus().has_value());
}

// ---- Moving ----

TEST(MixerRowSelectionTest, AltArrowsMoveTheInsertBlockAsOneUndoStep) {
    SelectRig rig;
    rig.enterRows();
    const auto was = rig.insertOrder();
    rig.press(shiftDown());

    EXPECT_TRUE(rig.press(altDown()));
    auto moved = was;
    std::rotate(moved.begin(), moved.begin() + 2, moved.begin() + 3);
    EXPECT_EQ(rig.insertOrder(), moved);
    EXPECT_EQ(rig.selected(), Range({1, 2}));
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 2}));

    ASSERT_TRUE(rig.undo());
    EXPECT_EQ(rig.insertOrder(), was) << "one step back";
    EXPECT_EQ(rig.selected(), Range({0, 1})) << "the same two rows stay selected";
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 1}));
    ASSERT_TRUE(rig.redo());
    EXPECT_EQ(rig.insertOrder(), moved);
    EXPECT_EQ(rig.selected(), Range({1, 2}));

    EXPECT_TRUE(rig.press(altUp()));
    EXPECT_EQ(rig.insertOrder(), was);
    EXPECT_TRUE(rig.press(altUp())) << "at the top: swallowed";
    EXPECT_EQ(rig.insertOrder(), was);
    EXPECT_EQ(rig.selected(), Range({0, 1}));
}

TEST(MixerRowSelectionTest, TheBlockStopsAtTheBottomOfTheChain) {
    SelectRig rig;
    rig.enterRows();
    rig.press(shiftDown());
    for (int i = 0; i < rig.moduleRows() + 2; ++i)
        EXPECT_TRUE(rig.press(altDown()));
    EXPECT_EQ(rig.selected(), Range({rig.moduleRows() - 2, rig.moduleRows() - 1}));
}

TEST(MixerRowSelectionTest, AltArrowsMoveTheSendBlockAsOneUndoStep) {
    SelectRig rig;
    rig.enterRows();
    rig.stepToFirstSend();
    ASSERT_EQ(rig.sendOrder(), (std::vector<NodeID>{rig.busA, rig.busB, rig.busC}));
    rig.press(shiftDown());

    EXPECT_TRUE(rig.press(altDown()));
    EXPECT_EQ(rig.sendOrder(), (std::vector<NodeID>{rig.busC, rig.busA, rig.busB}));
    EXPECT_EQ(rig.selected(), Range({1, 2}));
    EXPECT_TRUE(rig.press(altDown())) << "at the bottom: swallowed";
    EXPECT_EQ(rig.sendOrder(), (std::vector<NodeID>{rig.busC, rig.busA, rig.busB}));

    ASSERT_TRUE(rig.undo());
    EXPECT_EQ(rig.sendOrder(), (std::vector<NodeID>{rig.busA, rig.busB, rig.busC}));
    EXPECT_EQ(rig.selected(), Range({0, 1}));
    ASSERT_TRUE(rig.redo());
    EXPECT_EQ(rig.selected(), Range({1, 2}));
}

TEST(MixerRowSelectionTest, TheBlockNeverPassesASoundSource) {
    SelectRig rig;
    rig.mc.simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
    rig.panel().rebuild();
    auto& list = rig.panel().getStripColumnForTest(2)->getInsertList();
    while (list.getAddRowIndex() < 4) {
        list.addModule("Reverb");
        rig.panel().rebuild();
    }
    auto& rows = rig.panel().getStripColumnForTest(2)->getInsertList();
    rows.setSelectedRows(1, 2);
    EXPECT_FALSE(rows.canMoveRowForTest(1, -1)) << "nothing moves above the sound source";
    EXPECT_TRUE(rows.canMoveRowForTest(1, 1));
    rows.setSelectedRows(0, 1);
    EXPECT_FALSE(rows.canMoveRowForTest(0, 1)) << "and a block that holds it stays";
}

// Nothing feeds a bus's first insert but the sends, so its place is fixed, for a block as for one row. Master has no
// such row.
TEST(MixerRowSelectionTest, ABlockStaysOffTheFrontOfABusAndMovesOnMaster) {
    SelectRig rig;
    synth::ui::MixerColumnComponent* bus = nullptr;
    const auto findBus = [&] {
        for (int i = 0; auto* column = rig.panel().getStripColumnForTest(i); ++i)
            if (column->getNodeId() == rig.busA)
                bus = column;
        return bus;
    };
    using List = std::function<synth::ui::MixerInsertList&()>;
    const auto fill = [&](const List& list) {
        while (list().getAddRowIndex() < 4) {
            list().addModule("Reverb");
            rig.panel().rebuild();
        }
    };
    const auto check = [&](const List& list, int first, const char* where) {
        Order was;
        for (int row = 0; row < 3; ++row)
            was.push_back(list().getRowUuid(first + row));
        list().setSelectedRows(first, first + 1);
        EXPECT_TRUE(list().moveRow(first, 1)) << where;
        EXPECT_EQ(list().getRowUuid(first), was[2]) << where;
        EXPECT_EQ(list().getRowUuid(first + 1), was[0]) << where;
        EXPECT_EQ(list().getRowUuid(first + 2), was[1]) << where;
        list().setSelectedRows(first + 1, first + 2);
        EXPECT_TRUE(list().moveRow(first + 1, -1)) << where;
        EXPECT_EQ(list().getRowUuid(first), was[0]) << where;
        EXPECT_EQ(list().getRowUuid(first + 2), was[2]) << where;
    };
    ASSERT_NE(findBus(), nullptr);
    const List busList = [&]() -> synth::ui::MixerInsertList& { return findBus()->getInsertList(); };
    fill(busList);
    busList().setSelectedRows(0, 1);
    EXPECT_FALSE(busList().canMoveRowForTest(0, 1));
    busList().setSelectedRows(1, 2);
    EXPECT_FALSE(busList().canMoveRowForTest(1, -1));
    check(busList, 1, "bus");

    const List master = [&]() -> synth::ui::MixerInsertList& {
        return rig.panel().getMasterColumnForTest()->getInsertList();
    };
    fill(master);
    check(master, 0, "master");
}

// On a split chain a block moves within its own path, whichever end of the path it meets.
TEST(MixerRowSelectionTest, ABlockMovesWithinItsPathOfASplitChain) {
    mixer_split_test::TicketPatch p;
    const auto chorus = p.add("Chorus", 700, 250);
    const auto phaser = p.add("Phaser", 800, 250);
    for (const auto& c : p.graph.getConnections())
        if (c.source.nodeID == p.delay && c.destination.nodeID == p.vca)
            p.graph.removeConnection(c);
    p.wire(p.delay, chorus);
    p.wire(chorus, phaser);
    p.wire(phaser, p.vca);
    p.refresh();
    p.list.setSplitOpen(1, true);
    ASSERT_EQ(p.rows()[4], "Insert 5, Phaser, path 1");

    p.list.setSelectedRows(2, 3); // Delay and Chorus
    EXPECT_FALSE(p.list.canMoveRowForTest(2, -1)) << "the split row is above them";
    ASSERT_TRUE(p.list.moveRow(2, 1));
    EXPECT_EQ(p.mutations, 1);
    EXPECT_TRUE(p.wired(p.filter, phaser));
    EXPECT_TRUE(p.wired(phaser, p.delay));
    EXPECT_TRUE(p.wired(p.delay, chorus));
    EXPECT_TRUE(p.wired(chorus, p.vca));

    p.list.setSelectedRows(3, 4);
    EXPECT_FALSE(p.list.canMoveRowForTest(3, 1)) << "the next row is on the other path";
    ASSERT_TRUE(p.list.moveRow(4, -1));
    EXPECT_TRUE(p.wired(p.filter, p.delay));
    EXPECT_TRUE(p.wired(p.delay, chorus));
    EXPECT_TRUE(p.wired(chorus, phaser));
    EXPECT_TRUE(p.wired(phaser, p.vca));
    ASSERT_TRUE(p.undo.undo());
    p.refresh();
    EXPECT_TRUE(p.wired(phaser, p.delay)) << "one step took the whole block back";

    p.list.setSelectedRows(4, 5);
    EXPECT_FALSE(p.list.canMoveRowForTest(4, -1)) << "a block across two paths stays";
}

// ---- Edits of the whole set ----

TEST(MixerRowSelectionTest, DeleteRemovesEverySelectedInsertInOneUndoStep) {
    SelectRig rig;
    rig.enterRows();
    const auto was = rig.insertOrder();
    rig.press(down());
    rig.press(shiftDown());
    EXPECT_TRUE(rig.press(key(juce::KeyPress::deleteKey)));
    auto left = was;
    left.erase(left.begin() + 1, left.begin() + 3);
    EXPECT_EQ(rig.insertOrder(), left);
    EXPECT_EQ(rig.selected(), Range());
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 1})) << "the keys land where the block began";
    ASSERT_TRUE(rig.undo());
    EXPECT_EQ(rig.insertOrder(), was);
}

TEST(MixerRowSelectionTest, DeleteRemovesEverySelectedSendInOneUndoStep) {
    SelectRig rig;
    rig.enterRows();
    rig.stepToFirstSend();
    rig.press(shiftDown());
    EXPECT_TRUE(rig.press(key(juce::KeyPress::deleteKey)));
    EXPECT_EQ(rig.sends().getRowCount(), 1);
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Send, 0}));
    ASSERT_TRUE(rig.undo());
    EXPECT_EQ(rig.sendOrder(), (std::vector<NodeID>{rig.busA, rig.busB, rig.busC}));
}

TEST(MixerRowSelectionTest, BypassTurnsEveryRowTheWayTheFocusedOneGoes) {
    SelectRig rig;
    rig.unbypassAll();
    rig.inserts().toggleBypassForRow(0);
    rig.panel().rebuild();
    ASSERT_TRUE(rig.insertBypassed(0));
    ASSERT_FALSE(rig.insertBypassed(1));
    rig.enterRows();
    rig.press(shiftDown());

    EXPECT_TRUE(rig.press(key('b')));
    EXPECT_TRUE(rig.insertBypassed(0)) << "the focused row turns off, so the other stays off";
    EXPECT_TRUE(rig.insertBypassed(1));
    EXPECT_FALSE(rig.insertBypassed(2));
    EXPECT_EQ(rig.selected(), Range({0, 1}));
    EXPECT_TRUE(rig.press(key('b')));
    EXPECT_FALSE(rig.insertBypassed(0));
    EXPECT_FALSE(rig.insertBypassed(1));
    ASSERT_TRUE(rig.undo());
    EXPECT_TRUE(rig.insertBypassed(0)) << "one step";
    EXPECT_TRUE(rig.insertBypassed(1));
}

TEST(MixerRowSelectionTest, ASendSwitchActsOnEverySelectedSend) {
    SelectRig rig;
    rig.enterRows();
    rig.stepToFirstSend();
    rig.press(shiftDown());
    const auto muted = [&](int slot) {
        auto* strip = rig.graph().getNodeForId(rig.column().getNodeId())->getProcessor();
        return dynamic_cast<ChannelStripModule&>(*strip).isSendMuted(slot);
    };
    rig.sends().toggleMuteForRow(0);
    EXPECT_TRUE(muted(0));
    EXPECT_TRUE(muted(1));
    EXPECT_FALSE(muted(2));
    ASSERT_TRUE(rig.undo());
    EXPECT_FALSE(muted(0));
    EXPECT_FALSE(muted(1));
    rig.sends().toggleMuteForRow(2);
    EXPECT_TRUE(muted(2)) << "a row outside the selection acts alone";
    EXPECT_FALSE(muted(0));
}

// ---- The pointer ----

TEST(MixerRowSelectionTest, ALeftPressStartsOverAndARightPressKeepsTheSelection) {
    if (synth::test::mixer::nativeWindowsUnavailable())
        GTEST_SKIP() << "no native windows here";
    SelectRig rig;
    NativeHost host(rig.panel());
    rig.showOn(host);
    rig.enterRows();
    rig.press(shiftDown());
    ASSERT_EQ(rig.selected(), Range({0, 1}));

    synth::ui::MixerInsertList::menuHookForTest() = [](juce::PopupMenu&, std::function<void(int)>) {};
    click(rig.inserts(), rig.insertPoint(0), synth::testmode::Button::right);
    EXPECT_EQ(rig.selected(), Range({0, 1}));
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 0})) << "the keys go to the pressed row";
    click(rig.inserts(), rig.insertPoint(2), synth::testmode::Button::right);
    synth::ui::MixerInsertList::menuHookForTest() = nullptr;
    EXPECT_EQ(rig.selected(), Range()) << "a press outside it starts over";

    rig.press(shiftUp());
    ASSERT_EQ(rig.selected(), Range({1, 2}));
    click(rig.inserts(), rig.insertPoint(1));
    EXPECT_EQ(rig.selected(), Range());
    EXPECT_EQ(rig.focus(), (MixerRowRef{MixerRowKind::Insert, 1}));
}

// ---- Motion ----

TEST(MixerRowSelectionTest, AKeyMoveGlidesTheRowsAndTheRingTravelsWithThem) {
    SelectRig rig;
    AnimationsOn animations(rig);
    rig.enterRows();
    rig.press(shiftDown());
    const auto ringWas = rig.panel().getRowRingBoundsForTest();
    ASSERT_TRUE(rig.press(altDown()));
    ASSERT_TRUE(rig.inserts().lookGlideForTest().isRunning());
    EXPECT_NEAR(rig.panel().getRowRingBoundsForTest().getY(), ringWas.getY(), 1.0f) << "starts where it was";
    rig.inserts().lookGlideForTest().stepForTest(70.0);
    const auto mid = rig.panel().getRowRingBoundsForTest();
    EXPECT_GT(mid.getY(), ringWas.getY() + 1.0f);

    // A second press mid-way carries on from the drawn place.
    if (rig.moduleRows() > 3) {
        ASSERT_TRUE(rig.press(altDown()));
        EXPECT_NEAR(rig.panel().getRowRingBoundsForTest().getY(), mid.getY(), 1.0f);
        EXPECT_EQ(rig.selected(), Range({2, 3}));
    }
    rig.inserts().lookGlideForTest().stepForTest(2000.0);
    EXPECT_FALSE(rig.inserts().lookGlideForTest().isRunning());
}

TEST(MixerRowSelectionTest, AKeyMoveOfSendsGlidesToo) {
    SelectRig rig;
    AnimationsOn animations(rig);
    rig.enterRows();
    rig.stepToFirstSend();
    ASSERT_TRUE(rig.press(altDown()));
    EXPECT_TRUE(rig.sends().lookGlideForTest().isRunning());
    EXPECT_LT(rig.sends().rowGlideYOffset(1), 0.0f) << "the moved row comes from above";
    EXPECT_GT(rig.sends().rowGlideYOffset(0), 0.0f) << "the row it passed comes from below";
}

// The edit replaces the column, whose selection wash used to go dark and fade in again.
TEST(MixerRowSelectionTest, ASelectedStripKeepsItsWashThroughAnEdit) {
    SelectRig rig;
    rig.panel().pressStripHeaderForTest(0, {});
    ASSERT_TRUE(rig.column().isTrackSelectedForTest());
    ASSERT_TRUE(rig.press(down())); // the press put the keys on the strip already
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    const bool moved = rig.press(altDown());
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    ASSERT_TRUE(moved);
    ASSERT_TRUE(rig.column().isTrackSelectedForTest());
    EXPECT_FLOAT_EQ(rig.column().getTrackWashForTest(), 1.0f);
}

// The "more below" fade ran into the plain surface: a dark band at the foot of a selected strip's list.
TEST(MixerRowSelectionTest, TheListsBottomFadeEndsInTheSelectedStripsColour) {
    SelectRig rig;
    rig.panel().pressStripHeaderForTest(0, {});
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    auto& column = rig.column();
    ASSERT_FLOAT_EQ(column.getTrackWashForTest(), 1.0f);
    auto& list = column.getSectionViewportForTest(synth::ui::MixerSection::Inserts);
    list.setSize(list.getWidth(), 40);
    ASSERT_TRUE(list.isScrollable());
    const auto foot = column.getLocalPoint(&list, juce::Point<int>{2, list.getHeight() - 1});
    const auto drawn = column.createComponentSnapshot(column.getLocalBounds(), false).getPixelAt(foot.x, foot.y);
    const auto strip = column.drawnBackdrop();
    EXPECT_NEAR(drawn.getRed(), strip.getRed(), 3);
    EXPECT_NEAR(drawn.getGreen(), strip.getGreen(), 3);
    EXPECT_NEAR(drawn.getBlue(), strip.getBlue(), 3);
}

// ---- What a row says ----

TEST(MixerRowSelectionTest, TheScreenReaderHearsHowManyAndTheTooltipNamesTheKeys) {
    SelectRig rig;
    rig.enterRows();
    rig.press(shiftDown());
    rig.press(shiftDown());
    EXPECT_TRUE(rig.panel().getDescription().contains("3 rows selected")) << rig.panel().getDescription();

    ShortcutManager shortcuts;
    rig.panel().setShortcutManager(&shortcuts);
    const auto tip = [&] { return rig.inserts().tooltipAt(rig.insertPoint(0)); };
    EXPECT_TRUE(tip().contains(ShortcutManager::keyPressToDisplayString(shiftDown()) + " select more rows")) << tip();
    shortcuts.setBinding("mixerMoveRowUp", juce::KeyPress('q', juce::ModifierKeys(), 0));
    EXPECT_TRUE(
        tip().contains(ShortcutManager::keyPressToDisplayString(shortcuts.getBinding("mixerMoveRowUp")) + " / "))
        << tip();
    rig.panel().setShortcutManager(nullptr);
}
