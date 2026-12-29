// DrumSequencerLink.cpp -- the kit button's Drum Sequencer: found through the same cable walk that finds a track's
// instrument, or added through the port panel's one-step "new module cabled to a jack".
#include "DrumSequencerLink.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/CardBody/CardBodyQueries.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"

namespace synth::ui {

using NodeID = juce::AudioProcessorGraph::NodeID;

NodeID kitPlayedBy(juce::AudioProcessorGraph& graph, NodeID sequencer) {
    for (const auto& leg : findMidiNodesReachedFrom(graph, sequencer))
        if (const auto* node = graph.getNodeForId(leg.node))
            if (const auto* module = dynamic_cast<const ModuleBase*>(node->getProcessor());
                module != nullptr && module->getModuleType() == ModuleType::DrumKit)
                return leg.node;
    return {};
}

NodeID drumSequencerPlaying(juce::AudioProcessorGraph& graph, NodeID kit) {
    for (const auto* node : graph.getNodes())
        if (dynamic_cast<DrumSequencerModule*>(node->getProcessor()) != nullptr)
            for (const auto& leg : findMidiNodesReachedFrom(graph, node->nodeID))
                if (leg.node == kit)
                    return node->nodeID;
    return {};
}

DrumSequencerCardView* drumSequencerViewOf(const ModuleComponent& card) {
    auto* body = card.getCardBody();
    return body != nullptr ? dynamic_cast<DrumSequencerCardView*>(cardBodyViewOf(*body, CardView::DrumGrid)) : nullptr;
}

void detachDrumSequencerView(const ModuleComponent& card) {
    if (auto* view = drumSequencerViewOf(card))
        view->detach();
}

// Without a record the cable is part of a larger edit that also makes the card (the port panel's new module), so its
// rows are there from its first frame; a cable drawn between two cards that stand there folds them in.
void takeKitsNowPlayed(GraphEditor& editor, bool recordUndo) {
    auto& graph = editor.getAudioEngine().getGraph();
    std::vector<DrumSequencerCardView*> views;
    for (auto* card : editor.getModuleComponents())
        if (auto* view = card != nullptr ? drumSequencerViewOf(*card) : nullptr;
            view != nullptr && view->getGrid().kitRows() == nullptr &&
            kitPlayedBy(graph, card->getNodeId()) != NodeID{})
            views.push_back(view);
    if (views.empty())
        return;
    const auto take = [&views, recordUndo] {
        for (auto* view : views)
            view->takeKitNow(recordUndo);
    };
    if (auto* undo = editor.getUndoManager(); undo != nullptr && recordUndo)
        undo->recordGraphAndMacroChange(graph, editor.getMacros(), take);
    else
        take();
}

// The move takes the focus to the card first (its frame shows what was found), then the keys land on the first step,
// so the next Return draws a hit.
NodeID openDrumSequencerForKit(GraphEditor& editor, NodeID kit, juce::Rectangle<int> button) {
    auto& graph = editor.getAudioEngine().getGraph();
    auto sequencer = drumSequencerPlaying(graph, kit);
    if (sequencer == NodeID{}) {
        const PortRef midiIn{kit, juce::AudioProcessorGraph::midiChannelIndex, /*isInput*/ true, /*isMidi*/ true};
        sequencer = PortConnector::addModuleAndConnect(editor, midiIn, "Drum Sequencer", std::nullopt, button);
    }
    if (sequencer == NodeID{})
        return {};
    ModuleComponent::showModuleOnCanvas(editor, sequencer);
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getNodeId() == sequencer && card->isVisible())
            if (auto* view = drumSequencerViewOf(*card))
                view->focusFirstStep();
    return sequencer;
}

} // namespace synth::ui
