// A macro's snapshots in the whole app, through the canvas's own commands. Nothing here publishes to the engine or
// links the map by hand: a test that did would pass with the app never doing so.
#include "../../Layout/BottomDockActiveTabResetGuard.h"
#include "../../MidiRemote/MidiRemoteMockProvider.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "Transport/OfflineTransportDriver.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include <gtest/gtest.h>
#include <set>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

struct MacroApp {
    BottomDockActiveTabResetGuardMDT dockGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    juce::String macro;

    MacroApp() {
        mc.setSize(1400, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        mc.newPatchForTest();
        const auto filter = add("Filter"), dist = add("Distortion");
        editor().setSelectedNodes({filter, dist});
        macro = editor().getMacroController().groupSelectionIntoMacro();
        hearTheGraph();
        driver = std::make_unique<synth::OfflineTransportDriver>(mc.getAudioEngine(), 48000.0, 512, 2);
    }

    GraphEditor& editor() { return mc.getGraphEditor(); }
    juce::AudioProcessorGraph& graph() { return mc.getAudioEngine().getGraph(); }
    synth::MacroSet& macros() { return editor().getMacros(); }
    // Delivers the change message the graph itself has pending, if any, as the message loop does a moment later.
    void hearTheGraph() { graph().dispatchPendingMessages(); }

    NodeID add(const juce::String& type) {
        std::set<NodeID> before;
        for (const auto* node : graph().getNodes())
            before.insert(node->nodeID);
        editor().addModuleAtCanvasPosition(type, {3000 + 400 * (int)before.size(), 3000}, nullptr);
        for (const auto* node : graph().getNodes())
            if (before.count(node->nodeID) == 0 && node->getProcessor()->getName() == type)
                return node->nodeID;
        ADD_FAILURE() << "no " << type;
        return {};
    }
    juce::AudioProcessorGraph::Node* member(const juce::String& macroId, const juce::String& type) {
        const auto uuids = macros().descendantMembers(macroId);
        for (auto* node : graph().getNodes())
            if (uuids.count(node->properties["uuid"].toString()) != 0 &&
                node->getProcessor()->getName().startsWith(type)) // a copy is "Filter 2"
                return node;
        return nullptr;
    }
    juce::RangedAudioParameter& knob(const juce::String& macroId, const juce::String& type, const char* id) {
        return *findParameterByID(member(macroId, type)->getProcessor(), id);
    }
    void save(const juce::String& name, float x) {
        EXPECT_TRUE(mc.getUndoManager().recordGraphTimelineAndMacroChange(graph(), mc.getTimelineDoc(), macros(), [&] {
            auto& map = *synth::snapshotsOf(synth::addMacroSnapshotsNode(graph(), macros(), macro)->getProcessor());
            auto list = map.list();
            list.push_back(map.capture(name));
            list.back().position = {x, 0.5f, 0.5f};
            map.setList(std::move(list));
        }));
        hearTheGraph();
    }
    void saveTwo() {
        knob(macro, "Filter", "cutoff").setValueNotifyingHost(0.2f);
        knob(macro, "Distortion", "mix").setValueNotifyingHost(0.0f);
        save("Closed", 0.0f);
        knob(macro, "Filter", "cutoff").setValueNotifyingHost(0.9f);
        knob(macro, "Distortion", "mix").setValueNotifyingHost(1.0f);
        save("Open", 1.0f);
    }
    void selectMacro(const juce::String& id) {
        editor().setSelectedNodes({member(id, "Filter")->nodeID, member(id, "Distortion")->nodeID});
    }
    juce::String paste() {
        std::set<juce::String> before;
        for (const auto& m : macros().getAll())
            before.insert(m.id);
        selectMacro(macro);
        EXPECT_TRUE(editor().copySelection());
        EXPECT_TRUE(editor().pasteClipboard());
        hearTheGraph();
        for (const auto& m : macros().getAll())
            if (before.count(m.id) == 0)
                return m.id;
        return {};
    }
    // The ring of one macro to one end, then what both of its modules do: 0 at "Closed", 1 at "Open".
    void expectRingMoves(const juce::String& id, float x) {
        auto* node = synth::macroSnapshotsNode(graph(), macros(), id);
        ASSERT_NE(node, nullptr);
        findParameterByID(node->getProcessor(), "snapX")->setValueNotifyingHost(x);
        driver->renderBlocks(200);
        expectAt(id, x);
    }
    void expectAt(const juce::String& id, float x) {
        EXPECT_NEAR(knob(id, "Filter", "cutoff").getValue(), x > 0.5f ? 0.9f : 0.2f, 1e-3f);
        EXPECT_NEAR(knob(id, "Distortion", "mix").getValue(), x, 1e-3f);
    }
};

} // namespace

TEST(MacroSnapshotAppTest, ACopiedMacroMovesItsOwnModulesAndSoAfterUndoAndRedo) {
    MacroApp app;
    app.saveTwo();
    app.expectRingMoves(app.macro, 0.0f);
    app.expectRingMoves(app.macro, 1.0f);

    const auto copy = app.paste();
    ASSERT_TRUE(copy.isNotEmpty());
    app.expectRingMoves(copy, 0.0f);
    app.expectAt(app.macro, 1.0f);
    app.expectRingMoves(app.macro, 0.0f);
    app.expectRingMoves(copy, 1.0f);
    app.expectAt(app.macro, 0.0f);

    ASSERT_TRUE(app.mc.getUndoManager().undo());
    app.hearTheGraph();
    ASSERT_EQ(app.macros().find(copy), nullptr);
    app.expectRingMoves(app.macro, 1.0f);
    ASSERT_TRUE(app.mc.getUndoManager().redo());
    app.hearTheGraph();
    app.expectRingMoves(copy, 0.0f);
    app.expectAt(app.macro, 1.0f);
}

TEST(MacroSnapshotAppTest, AMacroAroundAMacroIsPlayedFromTheOutside) {
    MacroApp app;
    app.saveTwo();
    const auto inner = app.macro;
    const auto delay = app.add("Delay"); // the app groups two things or more
    app.editor().setSelectedNodes(
        {app.member(inner, "Filter")->nodeID, app.member(inner, "Distortion")->nodeID, delay});
    app.macro = app.editor().getMacroController().groupSelectionIntoMacro();
    app.hearTheGraph();
    ASSERT_TRUE(app.macro.isNotEmpty());
    ASSERT_NE(app.macro, inner);
    auto* ring =
        findParameterByID(synth::macroSnapshotsNode(app.graph(), app.macros(), inner)->getProcessor(), "snapX");
    ring->setValueNotifyingHost(0.0f);
    app.save("Left", 0.0f);
    ring->setValueNotifyingHost(1.0f);
    app.save("Right", 1.0f);
    for (const float x : {0.0f, 1.0f}) {
        auto* outer = synth::macroSnapshotsNode(app.graph(), app.macros(), app.macro);
        findParameterByID(outer->getProcessor(), "snapX")->setValueNotifyingHost(x);
        app.driver->renderBlocks(200);
        app.expectAt(inner, x);
    }
}
