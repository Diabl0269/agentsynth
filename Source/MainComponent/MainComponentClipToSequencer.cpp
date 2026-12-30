// MainComponentClipToSequencer.cpp -- Copy to sequencer: a clip replaces the picked pattern of a sequencer card (one
// that is there, or a new one) and is muted, in one undo step. From the clip's menu, or a clip dragged onto a card. The
// other way is in MainComponentSequencerClips.cpp. docs/modules/drum-sequencer.md#put-in-the-song.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentSequencerClips.h"
#include "Mixer/ChannelFlows/ChannelFlows.h" // findMidiNodesReachedFrom
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "SequencerCardValues.h"
#include "Timeline/PatternCopy/ClipToStepPattern.h"
#include "Timeline/PatternCopy/DrumPatternCopy.h"
#include "Timeline/TimelineDoc/ClipVar.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <memory>
#include <set>

namespace {

using sequencer_card::pickedPattern;

void setValue(juce::AudioProcessor& module, const char* id, float value) {
    if (auto* param = findParameterByID(&module, id))
        param->setValueNotifyingHost(param->convertTo0to1(value));
}

bool isSequencer(juce::AudioProcessor* module) {
    return dynamic_cast<synth::DrumSequencerModule*>(module) != nullptr ||
           dynamic_cast<synth::SequencerModuleBase*>(module) != nullptr;
}

// Every drum of the pattern before and after gets its amounts, so none keeps the old pattern's. A new card has no
// Variation of its own to protect, so it takes the clip's.
synth::PatternCopyReport writeDrums(synth::DrumSequencerModule& module, const synth::Clip& clip, double beatsPerBar,
                                    bool newCard) {
    namespace ids = synth::drum_sequencer_ids;
    auto draft = synth::drumPatternFromClip(clip, beatsPerBar, sequencer_card::drumKnobs(module));
    const int index = pickedPattern(module);
    std::set<int> pitches;
    for (const auto& drum : module.getPattern(index).drums)
        pitches.insert(drum.first);
    for (const auto& drum : draft.pattern.drums)
        pitches.insert(drum.first);
    if (!module.setPatternClip(index, draft.pattern.clip))
        return draft.report;
    for (const int pitch : pitches)
        module.setDrumAmounts(index, pitch, draft.pattern.amountsFor(pitch));
    if (newCard) {
        setValue(module, ids::kVariation, (float)clip.variation);
        draft.report.ownVariation = false;
    }
    return draft.report;
}

// The notes hold everything these knobs would add, so the knobs go back to where they add nothing.
synth::PatternCopyReport writeSteps(synth::SequencerModuleBase& module, const synth::Clip& clip, double beatsPerBar,
                                    const std::optional<synth::MusicalScale>& songKey) {
    namespace ids = synth::sequencer_ids;
    const auto* rate = dynamic_cast<const juce::AudioParameterChoice*>(findParameterByID(&module, ids::kRate));
    synth::StepPatternTarget target;
    target.poly = module.isPoly();
    target.rateIndex = rate != nullptr ? rate->getIndex() : 0;
    target.current = module.getPattern();
    target.scale = module.resolvedScale(songKey);
    const auto draft = synth::stepPatternFromClip(clip, beatsPerBar, target);
    module.setPattern(draft.pattern);
    setValue(module, ids::kRate, (float)draft.rateIndex);
    setValue(module, ids::kSteps, (float)draft.steps);
    setValue(module, ids::kTranspose, 0.0f);
    for (const char* id : {ids::kGate, ids::kVelocity, ids::kChance})
        setValue(module, id, 1.0f);
    return draft.report;
}

ModuleComponent* cardOf(GraphEditor& editor, juce::AudioProcessorGraph::NodeID id) {
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getNodeId() == id)
            return card;
    return nullptr;
}

} // namespace

void MainComponentSequencerClips::wireClipToSequencer(MainComponent& mc) {
    auto& link = mc.timelinePanel.getClipLaneArea().sequencerLink();
    link.targets = [&mc](synth::ClipId clip) { return targetsFor(mc, clip); };
    link.copyTo = [&mc](synth::ClipId clip, const Target& target) { copyToSequencer(mc, clip, target, true); };
    link.clipDropped = [&mc](synth::ClipId clip, juce::Point<int> screen) { dropOnCard(mc, clip, screen); };
    auto lit = std::make_shared<juce::Component::SafePointer<ModuleComponent>>();
    link.clipOver = [&mc, lit](synth::ClipId clip, std::optional<juce::Point<int>> screen) {
        auto* card = screen.has_value() ? sequencerCardAt(mc, *screen) : nullptr;
        if (card == lit->getComponent() && card != nullptr)
            return true;
        if (*lit != nullptr)
            (*lit)->setClipDropOver(false);
        *lit = nullptr;
        if (card == nullptr)
            return false;
        const auto fitting = targetsFor(mc, clip).cards;
        if (std::any_of(fitting.begin(), fitting.end(),
                        [&](const Target& target) { return target.node == card->getNodeId().uid; })) {
            card->setClipDropOver(true);
            *lit = card;
        }
        return true;
    };
}

MainComponentSequencerClips::NodeID MainComponentSequencerClips::playedBy(MainComponent& mc, synth::TrackId trackId) {
    const auto* track = mc.timelineDoc.getTrack(trackId);
    const auto* trackIn = track != nullptr && !track->orphaned ? mc.findNodeByUuid(track->bindingUuid) : nullptr;
    if (trackIn == nullptr)
        return {};
    if (const auto* instrument = mc.trackModuleNode(trackId); instrument != nullptr && instrument != trackIn)
        return instrument->nodeID;
    const auto legs = synth::findMidiNodesReachedFrom(mc.audioEngine.getGraph(), trackIn->nodeID);
    return legs.empty() ? NodeID{} : legs.front().node;
}

synth::ui::ClipSequencerLink::Targets MainComponentSequencerClips::targetsFor(MainComponent& mc, synth::ClipId clipId) {
    synth::ui::ClipSequencerLink::Targets found;
    const auto* clip = mc.timelineDoc.getClip(clipId);
    const auto* track = mc.timelineDoc.getTrackForClip(clipId);
    if (clip == nullptr || track == nullptr)
        return found;
    if (track->kind != synth::TrackKind::Midi || clip->assetRef.isNotEmpty()) {
        found.whyNone = "audio has no notes";
        return found;
    }
    if (std::all_of(clip->notes.begin(), clip->notes.end(), [](const synth::MidiNote& note) { return note.muted; })) {
        found.whyNone = "no notes";
        return found;
    }
    const bool drums = mc.drumKitRows(track->id, nullptr);
    for (auto* node : mc.audioEngine.getGraph().getNodes()) {
        auto* module = node->getProcessor();
        if (drums ? dynamic_cast<synth::DrumSequencerModule*>(module) == nullptr
                  : dynamic_cast<synth::SequencerModuleBase*>(module) == nullptr)
            continue;
        found.cards.push_back({node->nodeID.uid, {}, mc.graphEditor.getModuleTitle(node->nodeID, module)});
    }
    if (drums)
        found.cards.push_back({0, "Drum Sequencer", "New Drum Sequencer"});
    else if (playedBy(mc, track->id) != NodeID{})
        for (const char* type : {"Sequencer", "Poly Sequencer"})
            found.cards.push_back({0, type, "New " + juce::String(type)});
    if (found.cards.empty())
        found.whyNone = "its track plays no instrument";
    return found;
}

void MainComponentSequencerClips::copyToSequencer(MainComponent& mc, synth::ClipId clipId, const Target& target,
                                                  bool reveal) {
    auto& doc = mc.timelineDoc;
    auto& graph = mc.audioEngine.getGraph();
    const auto* source = doc.getClip(clipId);
    const auto* track = doc.getTrackForClip(clipId);
    if (source == nullptr || track == nullptr ||
        synth::ui::TrackFreezeUi::refuseEdit(&mc.timelinePanel.freezeUi(), doc, track->id))
        return;
    const auto clip = *source; // the step below changes the document it is in
    const auto& transport = mc.audioEngine.getTransport();
    const double beatsPerBar = synth::ui::beatsPerBarFor(&transport);
    const juce::Component::SafePointer<juce::Component> focused(juce::Component::getCurrentlyFocusedComponent());

    const AppUndoManager::ScopedUndoGroup oneStep(mc.undoManager);
    NodeID sequencer(target.node);
    const bool newCard = target.node == 0;
    if (newCard) {
        // Beside the instrument and cabled to it, growing out of the clip.
        const auto instrument = playedBy(mc, track->id);
        auto& lanes = mc.timelinePanel.getClipLaneArea();
        juce::Rectangle<int> from;
        if (auto* card = cardOf(mc.graphEditor, instrument); card != nullptr && card->getParentComponent() != nullptr)
            from = card->getParentComponent()->getLocalArea(&lanes, lanes.sequencerLink().restingRect(clipId));
        sequencer = synth::ui::PortConnector::addModuleAndConnect(
            mc.graphEditor,
            {instrument, juce::AudioProcessorGraph::midiChannelIndex, /*isInput=*/true, /*isMidi=*/true},
            target.newType, std::nullopt, from);
    }
    auto* node = graph.getNodeForId(sequencer);
    if (node == nullptr || !isSequencer(node->getProcessor())) {
        mc.statusBar.showMessage("Could not copy the clip: the sequencer is gone");
        return;
    }

    synth::PatternCopyReport report;
    mc.undoManager.recordCombinedChange(graph, doc, [&] {
        if (auto* drums = dynamic_cast<synth::DrumSequencerModule*>(node->getProcessor())) {
            const int index = pickedPattern(*drums);
            const auto before = synth::clipToVar(drums->getPattern(index).clip);
            report = writeDrums(*drums, clip, beatsPerBar, newCard);
            auto* card = cardOf(mc.graphEditor, sequencer);
            if (auto* view = card != nullptr && !newCard ? synth::ui::drumSequencerViewOf(*card) : nullptr)
                view->noteReplaced(before, synth::clipToVar(drums->getPattern(index).clip));
        } else if (auto* steps = dynamic_cast<synth::SequencerModuleBase*>(node->getProcessor())) {
            report = writeSteps(*steps, clip, beatsPerBar, transport.getDocumentState().songKey);
        }
        doc.setClipMuted(clipId, true);
    });
    mc.reconcileTimelineAfterGraphChange();

    if (reveal)
        mc.showNodeOnCanvas(node->properties["uuid"].toString());
    if (focused != nullptr && focused->isShowing() && !focused->hasKeyboardFocus(false))
        focused->grabKeyboardFocus();
    if (const auto text = synth::patternCopyText(report); text.isNotEmpty())
        mc.showTimelineMessage(text);
}

// The sequencer card drawn at `screen`. The press was on the timeline's window, so with the canvas in a window of its
// own whatever of it lies behind that window is not what the pointer is on.
ModuleComponent* MainComponentSequencerClips::sequencerCardAt(MainComponent& mc, juce::Point<int> screen) {
    auto* window = mc.graphEditor.getTopLevelComponent();
    auto* timelineWindow = mc.timelinePanel.getTopLevelComponent();
    if (window == nullptr || (window != timelineWindow && timelineWindow->getScreenBounds().contains(screen)))
        return nullptr;
    for (auto* hit = window->getComponentAt(window->getLocalPoint(nullptr, screen)); hit != nullptr;
         hit = hit->getParentComponent())
        if (auto* card = dynamic_cast<ModuleComponent*>(hit))
            return isSequencer(card->getModule()) ? card : nullptr;
    return nullptr;
}

void MainComponentSequencerClips::dropOnCard(MainComponent& mc, synth::ClipId clipId, juce::Point<int> screen) {
    auto* card = sequencerCardAt(mc, screen);
    if (card == nullptr)
        return;
    const auto found = targetsFor(mc, clipId);
    for (const auto& target : found.cards)
        if (target.node == card->getNodeId().uid)
            return copyToSequencer(mc, clipId, target, /*reveal=*/false);
    if (found.whyNone.isNotEmpty())
        return mc.showTimelineMessage("Nothing was copied: " + found.whyNone);
    mc.showTimelineMessage(dynamic_cast<synth::DrumSequencerModule*>(card->getModule()) != nullptr
                               ? "Nothing was copied: a Drum Sequencer takes clips from a Drum Kit's track"
                               : "Nothing was copied: a Drum Kit's clip goes to a Drum Sequencer");
}
