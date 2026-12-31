#pragma once

// MacroSnapshotAppRig.h -- a macro of a Filter and a Distortion in the whole app, through the canvas's own commands.
// Nothing here publishes to the engine or links the map by hand: a test that did would pass with the app never doing
// so.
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
#include <memory>
#include <set>

namespace macro_snapshot_test {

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

} // namespace macro_snapshot_test
