// MixerInsertListAddTests.cpp (docs/mixer/mixer.md#adding-an-insert): adding an effect from the mixer -- the
// "+ Insert" row, the "+" on the line between two rows, "Add after" and a split's "Add to path", the effect picker with
// recent picks first, and the module landing cabled in, on the canvas, as one undo step; and a bus's list, whose
// sends land on its chain head so removing the first insert and adding into an emptied bus both work.
#include "../Graph/ModMatrixPickerFirstRow.h"
#include "MixerInsertListSplitFixture.h"

#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

using namespace mixer_split_test;

namespace {

// Captures the picker showAddPicker() would open, for the life of a test.
struct PickerCapture {
    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    PickerCapture() {
        synth::ui::MixerInsertList::pickerHookForTest() = [this](auto p) { picker = std::move(p); };
    }
    ~PickerCapture() { synth::ui::MixerInsertList::pickerHookForTest() = nullptr; }

    void pick(const juce::String& text) {
        ASSERT_NE(picker, nullptr);
        const auto items = picker->getVisibleItemTextsForTest();
        const auto it = std::find(items.begin(), items.end(), text);
        ASSERT_NE(it, items.end()) << text;
        picker->chooseVisibleItemForTest((int)(it - items.begin()));
    }
};

NodeID newNode(SplitListRig& r, const std::set<juce::uint32>& before) {
    for (auto* n : r.graph.getNodes())
        if (before.count(n->nodeID.uid) == 0)
            return n->nodeID;
    return {};
}

std::set<juce::uint32> nodeIds(SplitListRig& r) {
    std::set<juce::uint32> ids;
    for (auto* n : r.graph.getNodes())
        ids.insert(n->nodeID.uid);
    return ids;
}

} // namespace

TEST(MixerInsertListAddTests, PlusInsertOpensTheEffectPickerAndThePickLandsBeforeTheStripAsOneUndoStep) {
    SplitListRig r;
    const auto eq = r.add("Parametric EQ", 300, 400);
    r.wire(r.source, eq);
    r.wire(eq, r.strip);
    r.refresh();
    ASSERT_EQ(r.list.getAddRowIndex(), 1);
    EXPECT_EQ(r.list.describeRow(1), "Add an insert");

    PickerCapture capture;
    r.list.activateAddRow();
    ASSERT_NE(capture.picker, nullptr);
    const auto items = capture.picker->getVisibleItemTextsForTest();
    EXPECT_NE(std::find(items.begin(), items.end(), "Reverb"), items.end());
    EXPECT_EQ(std::find(items.begin(), items.end(), "Oscillator"), items.end()) << "effects only";

    const auto before = nodeIds(r);
    capture.pick("Reverb");
    const auto reverb = newNode(r, before);
    ASSERT_NE(reverb.uid, 0u);
    EXPECT_EQ(r.mutations, 1);
    EXPECT_TRUE(r.wired(eq, reverb));
    EXPECT_TRUE(r.wired(reverb, r.strip));
    EXPECT_FALSE(r.wired(eq, r.strip));
    EXPECT_EQ(r.rows()[1], "Insert 2, Reverb");
    auto* card = r.editor.getModuleComponents().isEmpty() ? nullptr : [&]() -> ModuleComponent* {
        for (auto* c : r.editor.getModuleComponents())
            if (c->getNodeId() == reverb)
                return c;
        return nullptr;
    }();
    ASSERT_NE(card, nullptr) << "the module is on the canvas too";

    ASSERT_TRUE(r.undo.undo());
    EXPECT_EQ(r.graph.getNodeForId(reverb), nullptr) << "one undo removes it";
    EXPECT_TRUE(r.wired(eq, r.strip)) << "and puts the cable back";
    EXPECT_FALSE(r.undo.canUndo());

    // The pick is remembered on top of the next picker.
    r.refresh();
    r.list.activateAddRow();
    ASSERT_NE(capture.picker, nullptr);
    EXPECT_EQ(capture.picker->getVisibleRowNamesForTest().front(), "Recent");
    EXPECT_EQ(capture.picker->getVisibleItemTextsForTest().front(), "Reverb");
}

TEST(MixerInsertListAddTests, TheEffectPickerOpensAtItsFirstHeading) {
    SplitListRig r;
    const auto eq = r.add("Parametric EQ", 300, 400);
    r.wire(r.source, eq);
    r.wire(eq, r.strip);
    r.refresh();
    PickerCapture capture;
    r.list.activateAddRow();
    ASSERT_NE(capture.picker, nullptr);
    first_row_test::expectOpensAtFirstRow(*capture.picker, "mixer insert");
}

TEST(MixerInsertListAddTests, ThePlusOnTheLineBetweenTwoRowsAddsRightThere) {
    SplitListRig r;
    const auto eq = r.add("Parametric EQ", 300, 400);
    const auto comp = r.add("Compressor", 600, 400);
    r.wire(r.source, eq);
    r.wire(eq, comp);
    r.wire(comp, r.strip);
    r.refresh();

    const int boundary = r.list.getRowBounds(1).getY();
    const auto target = r.list.gapTargetAt({40, boundary});
    ASSERT_TRUE(target.has_value());
    EXPECT_EQ(target->predecessor, eq);
    EXPECT_EQ(target->successor, comp);
    EXPECT_EQ(r.list.tooltipAt({40, boundary}), "Add an effect here");
    EXPECT_FALSE(r.list.gapTargetAt({40, boundary + 9}).has_value()) << "mid-row is the row, not the line";

    const auto top = r.list.gapTargetAt({40, 0});
    ASSERT_TRUE(top.has_value()) << "above the first row: between the source and it";
    EXPECT_EQ(top->predecessor, r.source);

    const auto before = nodeIds(r);
    r.list.addModuleAt("Chorus", *target);
    const auto chorus = newNode(r, before);
    ASSERT_NE(chorus.uid, 0u);
    EXPECT_TRUE(r.wired(eq, chorus));
    EXPECT_TRUE(r.wired(chorus, comp));
    EXPECT_EQ(r.rows()[1], "Insert 2, Chorus");
}

TEST(MixerInsertListAddTests, AddToPathGoesAtTheEndOfThatPathAndADryPathGetsItsFirstModule) {
    TicketPatch p;
    auto pathTarget = p.list.pathAddTarget(1, 1);
    ASSERT_TRUE(pathTarget.has_value());
    EXPECT_EQ(pathTarget->predecessor, p.reverb);

    auto before = nodeIds(p);
    p.list.addModuleAt("Chorus", *pathTarget);
    const auto chorus = newNode(p, before);
    ASSERT_NE(chorus.uid, 0u);
    EXPECT_TRUE(p.wired(p.reverb, chorus));
    EXPECT_TRUE(p.wired(chorus, p.vca));
    p.list.setSplitOpen(1, true);
    EXPECT_EQ(p.rows()[4], "Insert 5, Chorus, path 2");

    // Make path 1 dry, then add to it: the fork's own cable to the merge takes the module.
    p.list.removeRow(2); // Delay
    ASSERT_FALSE(p.wired(p.filter, p.delay));
    const int split = 1;
    ASSERT_TRUE(p.list.isSplitRow(split));
    std::optional<synth::ui::MixerInsertList::AddTarget> dry;
    for (int path = 0; path < 2 && !dry; ++path)
        if (auto t = p.list.pathAddTarget(split, path); t && t->predecessor == p.filter)
            dry = t;
    ASSERT_TRUE(dry.has_value());
    EXPECT_EQ(dry->successor, p.vca);
    before = nodeIds(p);
    p.list.addModuleAt("Phaser", *dry);
    const auto phaser = newNode(p, before);
    ASSERT_NE(phaser.uid, 0u);
    EXPECT_TRUE(p.wired(p.filter, phaser));
    EXPECT_TRUE(p.wired(phaser, p.vca));
    EXPECT_FALSE(p.wired(p.filter, p.vca));
}

TEST(MixerInsertListAddTests, AChainThatEndsInASplitHasAPlusInsertBehindThePathsAndEachPathCanTakeOne) {
    SplitListRig r;
    const auto delay = r.add("Delay", 300, 250);
    const auto reverb = r.add("Reverb", 300, 550);
    r.wire(r.source, delay);
    r.wire(r.source, reverb);
    r.wire(delay, r.strip);
    r.wire(reverb, r.strip);
    r.refresh();
    EXPECT_TRUE(r.list.hasAddRow()) << "the paths meet at the strip itself: the add goes across all their cables";
    EXPECT_TRUE(r.list.pathAddTarget(0, 0).has_value());
    EXPECT_TRUE(r.list.pathAddTarget(0, 1).has_value());
}

TEST(MixerInsertListAddTests, EveryEffectThePickerOffersResolvesThroughTheFactory) {
    const auto& types = synth::ui::MixerInsertList::getAddableModuleTypes();
    for (const auto* expected : {"Parametric EQ", "Compressor", "Limiter", "Gate", "Delay", "Reverb", "Chorus"})
        EXPECT_TRUE(types.contains(expected)) << expected;
    for (const auto& name : types)
        EXPECT_NE(synth::AIStateMapper::createModule(name), nullptr) << name;
}

// ---- A mixer bus's list ----

namespace bus_list_test {

// The list of a fresh "Add bus" bus (Gate -> EQ -> Compressor -> strip), with a second strip that can send into it.
struct BusListRig : SplitListRig {
    NodeID sender;

    BusListRig(bool withSend) {
        const auto channel = synth::buildBusChannel(graph, {{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}});
        strip = channel.strip->nodeID;
        sender = add("Channel Strip", 0, 800);
        if (withSend)
            EXPECT_EQ(synth::addSend(graph, sender, strip), 0);
        refresh();
    }

    int inserts() { return (int)column().inserts.size(); }

    // The node and channel the sender's send 0 left leg lands on.
    juce::AudioProcessorGraph::NodeAndChannel sendLanding() const {
        for (const auto& c : graph.getConnections())
            if (c.source.nodeID == sender && c.source.channelIndex == ChannelStripModule::sendLeftChannel(0))
                return c.destination;
        return {};
    }

    bool rightLegLandsOn(NodeID node, int channel) const {
        return graph.isConnected({{sender, ChannelStripModule::sendRightChannel(0)}, {node, channel}});
    }
};

} // namespace bus_list_test

using namespace bus_list_test;

// Regression test for FRO2859: a bus's first insert had no signal predecessor, so its Remove did nothing, and an
// emptied bus lost its "+ Insert" row.
TEST(MixerInsertListBusTests, EveryBusInsertCanBeRemovedFromTheFirstAndTheAddRowStays) {
    BusListRig r(/*withSend=*/false);
    ASSERT_EQ(r.inserts(), 3);
    for (int removed = 1; removed <= 3; ++removed) {
        EXPECT_TRUE(r.list.hasAddRow());
        r.list.removeRow(0);
        EXPECT_EQ(r.mutations, removed) << "Remove on the first insert takes effect";
        EXPECT_EQ(r.inserts(), 3 - removed);
    }
    EXPECT_TRUE(r.list.hasAddRow()) << "an emptied bus keeps its + Insert row";
    EXPECT_EQ(r.list.getAddRowIndex(), 0);
}

TEST(MixerInsertListBusTests, RemovingEveryInsertWhileASendIsActiveKeepsItWiredToTheStrip) {
    BusListRig r(/*withSend=*/true);
    ASSERT_EQ(r.sendLanding().channelIndex, 0);
    for (int removed = 1; removed <= 3; ++removed) {
        r.list.removeRow(0);
        EXPECT_EQ(r.inserts(), 3 - removed);
        EXPECT_EQ(synth::findSendTarget(r.graph, r.sender, 0), r.strip) << "the send still reaches the bus strip";
    }
    EXPECT_EQ(r.sendLanding().nodeID, r.strip);
    EXPECT_EQ(r.sendLanding().channelIndex, 0);
    EXPECT_TRUE(r.rightLegLandsOn(r.strip, ChannelStripModule::kRightBase));
    EXPECT_TRUE(r.list.hasAddRow());
}

// Regression test for FRO2859: an add into an emptied bus (the "+ Insert row disappears after Reverb" report)
// lands as the chain head, takes over the sends, and the row stays for a second add.
TEST(MixerInsertListBusTests, AddingReverbToAnEmptiedBusTakesOverTheSendAndKeepsThePlusInsertRow) {
    BusListRig r(/*withSend=*/true);
    for (int i = 0; i < 3; ++i)
        r.list.removeRow(0);
    ASSERT_EQ(r.inserts(), 0);
    const int mutationsBefore = r.mutations;

    PickerCapture capture;
    ASSERT_TRUE(r.list.hasAddRow());
    r.list.activateAddRow();
    capture.pick("Reverb");
    EXPECT_EQ(r.mutations, mutationsBefore + 1);
    ASSERT_EQ(r.inserts(), 1);
    EXPECT_EQ(r.column().inserts[0].name, "Reverb");
    const auto head = synth::busChainHead(r.graph, r.strip);
    ASSERT_NE(head, r.strip);
    EXPECT_EQ(r.sendLanding().nodeID, head) << "the send now goes through the Reverb";
    EXPECT_EQ(synth::findSendTarget(r.graph, r.sender, 0), r.strip);
    EXPECT_TRUE(r.graph.isConnected({{head, 0}, {r.strip, 0}}));
    EXPECT_TRUE(r.list.hasAddRow()) << "the + Insert row stays after the add";

    r.list.activateAddRow();
    capture.pick("Compressor");
    EXPECT_EQ(r.inserts(), 2) << "a second add works";
    EXPECT_TRUE(r.list.hasAddRow());
    EXPECT_EQ(r.column().inserts[0].name, "Reverb");
    EXPECT_EQ(r.column().inserts[1].name, "Compressor");
    EXPECT_EQ(r.sendLanding().nodeID, head) << "the send still lands on the first insert";
}

TEST(MixerInsertListBusTests, UndoAndRedoOfTheAddKeepTheBusConsistent) {
    BusListRig r(/*withSend=*/true);
    for (int i = 0; i < 3; ++i)
        r.list.removeRow(0);
    PickerCapture capture;
    r.list.activateAddRow();
    capture.pick("Reverb");
    ASSERT_EQ(r.inserts(), 1);

    ASSERT_TRUE(r.undo.undo());
    r.refresh();
    EXPECT_EQ(r.inserts(), 0);
    EXPECT_EQ(synth::busChainHead(r.graph, r.strip), r.strip);
    EXPECT_EQ(r.sendLanding().nodeID, r.strip) << "the send is back on the strip";
    EXPECT_TRUE(r.list.hasAddRow());

    ASSERT_TRUE(r.undo.redo());
    r.refresh();
    ASSERT_EQ(r.inserts(), 1);
    EXPECT_EQ(r.sendLanding().nodeID, synth::busChainHead(r.graph, r.strip));
    EXPECT_NE(synth::busChainHead(r.graph, r.strip), r.strip);

    ASSERT_TRUE(r.undo.undo()); // the add
    ASSERT_TRUE(r.undo.undo()); // the last remove: the Compressor is back
    r.refresh();
    EXPECT_EQ(r.inserts(), 1);
    EXPECT_EQ(r.column().inserts[0].name, "Compressor");
    EXPECT_EQ(r.sendLanding().nodeID, synth::busChainHead(r.graph, r.strip));
}

TEST(MixerInsertListBusTests, ANonBusStripWithNoSourceShowsNoAddRow) {
    SplitListRig r; // the strip has a Track Audio source in the fixture; drop it to leave a plain, unfed strip
    r.list.setEntries({}, true, {}, r.strip, {});
    EXPECT_FALSE(r.list.hasAddRow()) << "only a bus adds into an empty chain with no source";
}
