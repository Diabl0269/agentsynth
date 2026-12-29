#pragma once
// The scene the tests of AutomationLaneHomeTests.cpp share.

#include "../../../TestSettingsHelpers.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../TimelinePanel/TimelinePanelTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace lane_home_test {

using NodePtr = juce::AudioProcessorGraph::Node::Ptr;

// A MIDI track whose channel strip is fed by nothing else, and a Sequencer voice no track plays, automated.
struct VoiceScene {
    // Automating opens the bottom dock, which saves this key; declared first so it restores after mc is gone.
    synth::test::PersistedKeysGuard dockKey{{"bottomDockVisible"}};
    MainComponent mc{std::make_unique<MockProviderTL>()};
    synth::TrackId track;
    NodePtr strip, sequencer, filter, voiceOscillator;
    synth::LaneId lane;

    VoiceScene() {
        mc.setSize(1600, 1000);
        mc.getAudioEngine().getDeviceManager().closeAudioDevice();
        mc.simulateAddMidiTrackClick();
        track = doc().getTracks().front().id;
        strip = add("Channel Strip");
        auto oscillator = add("Oscillator");
        sequencer = add("Sequencer");
        filter = add("Filter");
        auto& graph = mc.getAudioEngine().getGraph();
        const auto trackIn = nodeFor(doc().getTracks().front().bindingUuid);
        EXPECT_NE(trackIn, nullptr);
        voiceOscillator = add("Oscillator");
        const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
        EXPECT_TRUE(graph.addConnection({{trackIn->nodeID, midi}, {oscillator->nodeID, midi}}));
        EXPECT_TRUE(graph.addConnection({{oscillator->nodeID, 0}, {strip->nodeID, 0}}));
        EXPECT_TRUE(graph.addConnection({{sequencer->nodeID, midi}, {voiceOscillator->nodeID, midi}}));
        EXPECT_TRUE(graph.addConnection({{voiceOscillator->nodeID, 0}, {filter->nodeID, 0}}));
        mc.getGraphEditor().updateComponents();
        mc.automateParameter(filter->nodeID, "cutoff");
        lane = laneOfFilter();
    }

    NodePtr nodeFor(const juce::String& uuid) {
        for (auto* node : mc.getAudioEngine().getGraph().getNodes())
            if (node->properties["uuid"].toString() == uuid)
                return node;
        return nullptr;
    }
    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    void hearEdit() { mc.getUndoManager().getUndoManager().dispatchPendingMessages(); }
    NodePtr add(const juce::String& type) {
        auto node = mc.getAudioEngine().getGraph().addNode(synth::AIStateMapper::createModule(type));
        const auto uuid = juce::Uuid().toDashedString();
        node->properties.set("uuid", uuid);
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->setNodeUuid(uuid);
        return node;
    }
    static juce::String uuidOf(const NodePtr& node) { return node->properties["uuid"].toString(); }
    synth::LaneId laneOfFilter() {
        const auto* found = doc().getLaneForParam(uuidOf(filter), "cutoff");
        return found != nullptr ? found->id : synth::LaneId{};
    }
    synth::TrackKind kindHoldingLane() { return doc().getTrackForLane(laneOfFilter())->kind; }
    int automationTracks() {
        int n = 0;
        for (const auto& t : doc().getTracks())
            n += t.kind == synth::TrackKind::Automation ? 1 : 0;
        return n;
    }
    juce::String group(std::initializer_list<NodePtr> nodes) {
        std::vector<juce::AudioProcessorGraph::NodeID> ids;
        for (const auto& node : nodes)
            ids.push_back(node->nodeID);
        mc.getGraphEditor().setSelectedNodes(ids);
        return mc.getGraphEditor().getMacroController().groupSelectionIntoMacro();
    }
};

inline juce::Component* findTitled(juce::Component& root, const juce::String& title) {
    if (root.getTitle() == title)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findTitled(*child, title))
            return found;
    return nullptr;
}

} // namespace lane_home_test
