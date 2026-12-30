// MainComponentSequencerClips.cpp -- Put in the song: a sequencer card's picked pattern becomes a clip on the timeline,
// on the track its instrument belongs to, in one undo step that also turns the card's Run off. The other way is in
// MainComponentClipToSequencer.cpp. docs/modules/drum-sequencer.md#put-in-the-song.
#include "MainComponentSequencerClips.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentMidiImport.h"
#include "Mixer/ChannelFlows/ChannelFlows.h" // findMidiNodesReachedFrom
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "SequencerCardValues.h"
#include "Timeline/PatternCopy/ClipPlacing.h"
#include "Timeline/PatternCopy/DrumPatternCopy.h"
#include "Timeline/PatternCopy/StepPatternToClip.h"
#include "Timeline/UniqueTrackName.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Timeline/SectionCapMessages.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {

using sequencer_card::valueOf;

// Whether the card runs at a tempo that is not the song's, which its clip then follows.
bool hasOwnTempo(juce::AudioProcessor& module, const char* syncId, const char* bpmId, double songBpm) {
    return valueOf(module, syncId) < 0.5f && std::abs((double)valueOf(module, bpmId) - songBpm) > 0.01;
}

synth::DrawnClip drawnFromDrums(synth::DrumSequencerModule& module, double songBpm) {
    namespace ids = synth::drum_sequencer_ids;
    const int picked = sequencer_card::pickedPattern(module);
    auto drawn = synth::clipFromDrumPattern(module.getPattern(picked), sequencer_card::drumKnobs(module));
    for (int i = 0; i < synth::kDrumSequencerPatterns; ++i)
        if (i != picked && !module.getPattern(i).clip.notes.empty())
            drawn.report.otherPatterns = true;
    drawn.report.ownTempo = hasOwnTempo(module, ids::kSync, ids::kBpm, songBpm);
    return drawn;
}

synth::DrawnClip drawnFromSteps(synth::SequencerModuleBase& module, const synth::TransportDoc& song) {
    namespace ids = synth::sequencer_ids;
    auto drawn =
        synth::clipFromStepPattern(module.getPattern(), module.readSettings(), module.resolvedScale(song.songKey));
    drawn.report.ownTempo = hasOwnTempo(module, ids::kSync, ids::kBpm, song.bpm);
    return drawn;
}

synth::DrawnClip drawnClipOf(juce::AudioProcessor* module, const synth::TransportDoc& song) {
    if (auto* drums = dynamic_cast<synth::DrumSequencerModule*>(module))
        return drawnFromDrums(*drums, song.bpm);
    if (auto* steps = dynamic_cast<synth::SequencerModuleBase*>(module))
        return drawnFromSteps(*steps, song);
    return {};
}

void turnRunOff(juce::AudioProcessor& module) {
    // Both kinds of card name the switch alike.
    if (auto* run = findParameterByID(&module, synth::drum_sequencer_ids::kRun))
        run->setValueNotifyingHost(0.0f);
}

} // namespace

void MainComponentSequencerClips::wire(MainComponent& mc) {
    mc.graphEditor.drumKit.putPatternInSong = [&mc](NodeID sequencer, juce::Component& button) {
        putInSong(mc, sequencer, std::nullopt, &button);
    };
    mc.timelinePanel.getClipLaneArea().sequencerLink().patternDroppedAt =
        [&mc](juce::uint32 sequencer, std::optional<synth::TrackId> track, double startBeat) {
            putInSong(mc, NodeID(sequencer), Place{track, startBeat}, nullptr);
        };
    wireClipToSequencer(mc);
}

// The first track whose notes land on a module the card's notes land on too, in the order of the card's own cables. A
// MIDI effect counts: a track and a card feeding the same Arpeggiator belong together.
std::optional<synth::TrackId> MainComponentSequencerClips::trackPlayingWith(MainComponent& mc, NodeID sequencer) {
    auto& graph = mc.audioEngine.getGraph();
    for (const auto& mine : synth::findMidiNodesReachedFrom(graph, sequencer))
        for (const auto& track : mc.timelineDoc.getTracks()) {
            const auto* trackIn = track.kind == synth::TrackKind::Midi && !track.orphaned
                                      ? mc.findNodeByUuid(track.bindingUuid)
                                      : nullptr;
            if (trackIn == nullptr)
                continue;
            const auto theirs = synth::findMidiNodesReachedFrom(graph, trackIn->nodeID);
            if (std::any_of(theirs.begin(), theirs.end(), [&](const auto& leg) { return leg.node == mine.node; }))
                return track.id;
        }
    return std::nullopt;
}

// Inside the caller's undo step. A new track cables itself to a song's only instrument; here the card says what the
// track plays, so that guess goes and the track gets the card's own destinations, with the rules of a hand-drawn cable.
synth::TrackId MainComponentSequencerClips::newTrackFor(MainComponent& mc, NodeID sequencer, const juce::String& name) {
    auto& doc = mc.timelineDoc;
    auto& graph = mc.audioEngine.getGraph();
    std::vector<NodeID> played;
    for (const auto& leg : synth::findMidiNodesReachedFrom(graph, sequencer))
        if (std::find(played.begin(), played.end(), leg.node) == played.end())
            played.push_back(leg.node);

    std::vector<juce::String> names;
    for (const auto& track : doc.getTracks())
        names.push_back(track.name);
    const auto id =
        MainComponentMidiImport::buildMidiTrack(mc, (int)doc.getTracks().size(), synth::uniqueNameAmong(name, names));
    const auto* track = doc.getTrack(id);
    const auto* trackIn = track != nullptr ? mc.findNodeByUuid(track->bindingUuid) : nullptr;
    if (trackIn == nullptr || played.empty())
        return id;
    for (const auto& cable : graph.getConnections())
        if (cable.source.nodeID == trackIn->nodeID && cable.source.isMIDI())
            graph.removeConnection(cable);
    const auto source = trackIn->nodeID;
    constexpr int midi = juce::AudioProcessorGraph::midiChannelIndex;
    for (const auto destination : played)
        synth::ui::PortConnector::connectJacks(mc.graphEditor, source, midi, destination, midi, /*isMidi=*/true,
                                               /*recordUndo=*/false);
    return id;
}

// Everything that can refuse is asked before anything changes, so a refusal leaves no half of the step behind.
void MainComponentSequencerClips::putInSong(MainComponent& mc, NodeID sequencer, const std::optional<Place>& place,
                                            juce::Component* button) {
    auto& doc = mc.timelineDoc;
    auto& graph = mc.audioEngine.getGraph();
    auto* node = graph.getNodeForId(sequencer);
    if (node == nullptr)
        return;
    const auto refuse = [&mc](const juce::String& why) {
        mc.statusBar.showMessage("Could not put the pattern in the song: " + why);
    };
    const auto& transport = mc.audioEngine.getTransport();
    auto drawn = drawnClipOf(node->getProcessor(), transport.getDocumentState());
    if (drawn.clip.notes.empty())
        return refuse("it has no notes");
    const auto title = mc.graphEditor.getModuleTitle(sequencer, node->getProcessor());
    drawn.clip.name = title;

    const auto trackId = place.has_value() ? place->track : trackPlayingWith(mc, sequencer);
    if (trackId.has_value() && synth::ui::TrackFreezeUi::refuseEdit(&mc.timelinePanel.freezeUi(), doc, *trackId))
        return;
    const auto* track = trackId.has_value() ? doc.getTrack(*trackId) : nullptr;
    if (track != nullptr && track->clips.size() >= (std::size_t)synth::TimelineDoc::kMaxClipsPerTrack)
        return refuse(track->name + " has no room for another clip");
    if (track == nullptr && doc.getTracks().size() >= (std::size_t)synth::TimelineDoc::kMaxTracks)
        return refuse("the song has no room for another track");
    const double wanted = place.has_value()
                              ? place->startBeat
                              : mc.timelinePanel.getViewState().snapBeat(transport.getPositionSnapshot().ppq,
                                                                         synth::ui::beatsPerBarFor(&transport));
    const double startBeat = synth::freeStartAfter(track != nullptr ? track->clips : std::vector<synth::Clip>{},
                                                   std::max(0.0, wanted), drawn.clip.lengthBeats);

    synth::ClipId added;
    bool trimmed = false;
    {
        const MainComponent::TrackGrowInScope growIn(mc);
        mc.undoManager.recordGraphTimelineAndMacroChange(graph, doc, mc.graphEditor.getMacros(), [&] {
            const auto landing = track != nullptr ? *trackId : newTrackFor(mc, sequencer, title);
            if (!landing.isValid())
                return;
            added = synth::addDrawnClip(doc, landing, startBeat, drawn.clip);
            if (!added.isValid())
                return;
            trimmed = doc.capClipToPlacement(added);
            turnRunOff(*node->getProcessor());
        });
    }
    const bool newTrack = !trackId.has_value() || track == nullptr;
    mc.reconcileTimelineAfterGraphChange();
    if (!added.isValid())
        return refuse("no clip could be added");

    // The Timeline is laid out before the clip starts to grow, so it grows to where it will rest. The keyboard stays on
    // the button.
    const juce::Component::SafePointer<juce::Component> focused(juce::Component::getCurrentlyFocusedComponent());
    mc.showBottomDockTab(synth::ui::BottomDockComponent::Tab::Timeline);
    auto& lanes = mc.timelinePanel.getClipLaneArea();
    if (!lanes.getLocalBounds().intersects(lanes.sequencerLink().restingRect(added)))
        mc.timelinePanel.revealClip(added);
    lanes.showArrivedClips({added}, newTrack ? std::vector<synth::ClipId>{} : std::vector<synth::ClipId>{added});
    if (button != nullptr && !newTrack)
        lanes.sequencerLink().growFrom(added, *button);
    if (focused != nullptr && focused->isShowing() && !focused->hasKeyboardFocus(false))
        focused->grabKeyboardFocus();

    auto text = synth::patternCopyText(drawn.report);
    if (trimmed)
        text = (text + " " + synth::ui::kClipEndTrimmedBySectionToast).trim();
    if (text.isNotEmpty())
        mc.showTimelineMessage(text);
}
