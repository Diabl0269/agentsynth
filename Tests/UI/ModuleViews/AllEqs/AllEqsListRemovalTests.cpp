// AllEqsListRemovalTests.cpp -- every row of the EQ list listens to its module, so every row lets go before any module
// is taken out, whichever way it goes (docs/layout/visualizers.md#the-track-list). A removal that skipped the list
// would unbind the removed EQ's row alone, afterwards: a row whose EQ stayed is never bound anew by a refresh.

#include "../../../TestWait.h"
#include "../../Graph/CardBody/CardCanvas.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include "UI/Mixer/MixerInsertList/MixerInsertList.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/ModuleViews/AllEqs/AllEqsWindow.h"

namespace {
using synth::ui::AllEqsHost;
using synth::ui::MixerEqThumbnail;
using NodeID = juce::AudioProcessorGraph::NodeID;

class AllEqsListRemoval : public ::testing::Test {
protected:
    AllEqsListRemoval() {
        AllEqsHost::setCreatesNativeWindowsForTest(false);
        for (int i = 0; i < 3; ++i)
            eqs.push_back(addEq(i * 700));
        canvas->editor.updateComponents();
        canvas->card(eqs[0])->openEqWindow();
        synth::test::flushMessageQueue();
    }
    ~AllEqsListRemoval() override {
        canvas.reset();
        AllEqsHost::setCreatesNativeWindowsForTest(true);
    }

    NodeID addEq(int x) { return canvas->add(synth::AIStateMapper::createModule("Parametric EQ"), x, 0); }
    AllEqsHost& host() { return canvas->editor.getCardKeyboard().getAllEqs(); }
    synth::ui::AllEqsTrackList& list() { return host().getWindow()->getShell().getList(); }
    int boundRows() {
        if (host().getWindow() == nullptr)
            return 0;
        int bound = 0;
        for (const auto& key : list().listedKeys())
            bound += list().findRow(key)->getEqNode() != nullptr ? 1 : 0;
        return bound;
    }

    /** Runs `removal` of one EQ: each of the rows must have let go of its EQ, the others' too. */
    template <typename Removal>
    void expectEveryRowLetsGo(Removal&& removal) {
        const int bound = boundRows();
        ASSERT_GE(bound, 3);
        const auto* kept = canvas->processor(eqs[0]);
        const int before = MixerEqThumbnail::getLiveUnbindCallCountForTest();
        removal();
        synth::test::flushMessageQueue();
        EXPECT_GE(MixerEqThumbnail::getLiveUnbindCallCountForTest() - before, bound);
        EXPECT_EQ(canvas->processor(eqs[0]), kept) << "else a new module would explain the unbinding";
        EXPECT_EQ(boundRows(), bound - 1) << "the others are bound again";
    }

    std::unique_ptr<cardbody_test::CardCanvas> canvas = std::make_unique<cardbody_test::CardCanvas>();
    std::vector<NodeID> eqs;
};
} // namespace

TEST_F(AllEqsListRemoval, ACardDeletedOnTheCanvas) {
    expectEveryRowLetsGo([&] { canvas->editor.requestDeleteModule(eqs[1]); });
}

TEST_F(AllEqsListRemoval, ASelectionDeletedOnTheCanvas) {
    canvas->editor.selectModule(eqs[1], false);
    expectEveryRowLetsGo([&] { canvas->editor.deleteSelection(); });
}

TEST_F(AllEqsListRemoval, ARowDeletedInTheMixer) {
    auto& graph = canvas->engine.getGraph();
    synth::ui::MixerInsertList inserts;
    inserts.configure(graph, canvas->undo, canvas->editor.getMacros(), canvas->editor);
    synth::MixerInsertEntry entry;
    entry.nodeId = eqs[1];
    entry.uuid = graph.getNodeForId(eqs[1])->properties["uuid"].toString();
    entry.name = "EQ";
    ASSERT_TRUE(graph.addConnection({{eqs[0], 0}, {eqs[1], 0}}));
    ASSERT_TRUE(graph.addConnection({{eqs[1], 0}, {eqs[2], 0}}));
    inserts.setEntries({entry}, /*linear*/ true, eqs[0], eqs[2]);
    expectEveryRowLetsGo([&] { inserts.removeRow(0); });
}

TEST_F(AllEqsListRemoval, AnUndoOfItsAdd) {
    canvas->undo.recordStructuralChange(canvas->engine.getGraph(), [&] {
        eqs.push_back(addEq(2100));
        canvas->editor.updateComponents();
    });
    ASSERT_EQ(boundRows(), 4);
    expectEveryRowLetsGo([&] { ASSERT_TRUE(canvas->undo.undo()); });
}

TEST_F(AllEqsListRemoval, AReplacedCard) {
    expectEveryRowLetsGo([&] { canvas->editor.replaceModule(canvas->card(eqs[1]), "Filter"); });
}

TEST_F(AllEqsListRemoval, ALoadThatClearsTheGraph) {
    const auto window = juce::Component::SafePointer<juce::Component>(host().getWindow());
    const int before = MixerEqThumbnail::getLiveUnbindCallCountForTest();
    canvas->editor.newPatch();
    EXPECT_EQ(window.getComponent(), nullptr) << "a load closes the window, and its rows with it";
    EXPECT_GE(MixerEqThumbnail::getLiveUnbindCallCountForTest() - before, 3);
}
