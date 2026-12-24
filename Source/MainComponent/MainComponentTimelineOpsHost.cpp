// MainComponentTimelineOpsHost.cpp -- the app side of a timelineOps batch that builds graph-side
// tracks (docs/ai/timeline-ops.md#addinstrumenttrack). Installed on aiService in
// MainComponentSetup.cpp; TimelineOps::apply calls recordBatch around the whole batch and
// addInstrumentTrack from inside it.
#include "MainComponentTimelineOpsHost.h"
#include "LaneHomeModel.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "Mixer/ChannelGainStaging/ChannelGainStaging.h"
#include "Timeline/TimelineOpsClear.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/NewModulePlacement/NewModulePlacement.h"
#include <map>

// The same build "Add Track -> Instrument" runs (MainComponent::buildInstrumentTrackBody), with the
// exact name the op asked for and WITHOUT the user's default-preset lookup: the preview the user
// agreed to describes this chain, so a preset must not silently replace it. The model can bind
// nothing but the Track In this creates -- "Track In" itself stays non-authorable in patches.
std::optional<synth::InstrumentTrackBuildResult>
MainComponentTimelineOpsHost::addInstrumentTrack(const juce::String& name, const juce::String& instrumentType,
                                                 bool poly, const std::vector<synth::InstrumentTrackInsert>& inserts,
                                                 const juce::var& envelopeParams, const juce::var& instrumentParams) {
    auto instrument = synth::AIStateMapper::createModule(instrumentType);
    if (instrument == nullptr)
        return std::nullopt; // nothing created yet, so nothing to remove
    // Checked at validation against this instrument type; applied before the build wires anything.
    if (auto* paramsObj = instrumentParams.getDynamicObject())
        synth::AIStateMapper::applyUntrustedParams(instrument.get(), paramsObj);
    auto staged = std::make_shared<std::unique_ptr<juce::AudioProcessor>>(std::move(instrument));
    return owner_.buildInstrumentTrackBody(staged, name, poly, inserts, envelopeParams);
}

// ONE undo step over graph, timeline and macros -- the transaction addInstrumentTrack's own menu
// flow opens -- then the reconcile every graph-changing track flow runs afterwards. The tempo and song key are
// not part of those snapshots (they live on the transport), so a setTempo or setSongKey op records its own
// transport step; the group folds that step and the batch's into one Cmd+Z.
bool MainComponentTimelineOpsHost::recordBatch(const std::function<void()>& mutation) {
    transportRecorded_ = false;
    copiedStrips_.clear();
    bool pushed = false;
    auto stripsBefore = synth::gainstaging::channelStripIds(owner_.audioEngine.getGraph());
    {
        const AppUndoManager::ScopedUndoGroup group(owner_.undoManager);
        pushed = owner_.undoManager.recordGraphTimelineAndMacroChange(owner_.audioEngine.getGraph(), owner_.timelineDoc,
                                                                      owner_.graphEditor.getMacros(), mutation);
        owner_.reconcileTimelineAfterGraphChange();
        stripsBefore.insert(copiedStrips_.begin(), copiedStrips_.end()); // a copy keeps its source's level
        if (pushed)
            stageNewChannels(stripsBefore);
    }
    return pushed || transportRecorded_;
}

// After a batch that added channels: the fader of each new channel whose peak is over the target comes down to it
// (docs/ai/gain-staging.md), recorded into the batch's undo step. Nothing renders when no clip has notes.
void MainComponentTimelineOpsHost::stageNewChannels(const std::set<juce::AudioProcessorGraph::NodeID>& before) {
    auto& graph = owner_.audioEngine.getGraph();
    std::set<juce::AudioProcessorGraph::NodeID> added;
    for (const auto id : synth::gainstaging::channelStripIds(graph))
        if (before.count(id) == 0)
            added.insert(id);
    for (const auto& trim : synth::gainstaging::planChannelTrims(owner_.audioEngine, owner_.timelineDoc, added)) {
        auto* node = graph.getNodeForId(trim.strip);
        if (node == nullptr)
            continue;
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
                ranged != nullptr && ranged->paramID == "gain") {
                ranged->setValueNotifyingHost(ranged->convertTo0to1((float)trim.toDb));
                owner_.undoManager.recordParameterChange(graph, trim.strip, "gain", (float)trim.fromDb,
                                                         (float)trim.toDb);
            }
    }
}

// Inside recordBatch, before a plan runs: the app's own Duplicate Track, then the copy gives up its clips. The cards
// are detached while the batch runs (aiPatchAboutToApply), so the copies are collected and never shown from here.
bool MainComponentTimelineOpsHost::duplicateTrackSound(synth::TrackId source, const juce::String& name) {
    auto& graph = owner_.audioEngine.getGraph();
    if (static_cast<int>(owner_.timelineDoc.getTracks().size()) >= synth::TimelineDoc::kMaxTracks)
        return false; // before any module is copied: a full timeline would leave them without a track
    const auto before = synth::gainstaging::channelStripIds(graph);
    std::map<int, juce::AudioProcessorGraph::NodeID> copies;
    const auto copy = owner_.duplicateTrackBody(source, name, &copies);
    if (!copy.isValid())
        return false;
    for (const auto id : synth::gainstaging::channelStripIds(graph))
        if (before.count(id) == 0)
            copiedStrips_.insert(id);
    return synth::emptyCopiedTrack(owner_.timelineDoc, copy);
}

// Inside recordBatch: applies the tempo and records it as a transport undo step (joined to the batch's by the
// group above), so the debounced transport poll never sees it as a separate, later edit.
bool MainComponentTimelineOpsHost::setTempo(double bpm) {
    bool changed = false;
    if (!owner_.setTempoAsUndoStep(bpm, changed))
        return false;
    transportRecorded_ = transportRecorded_ || changed;
    return true;
}

// Same for the song key.
bool MainComponentTimelineOpsHost::setSongKey(const synth::MusicalScale& key) { return restoreSongKey(key); }

// A card's Undo puts back "no key" as well as a key, so this takes the optional.
bool MainComponentTimelineOpsHost::restoreSongKey(const std::optional<synth::MusicalScale>& key) {
    bool changed = false;
    if (!owner_.setSongKeyAsUndoStep(key, changed))
        return false;
    transportRecorded_ = transportRecorded_ || changed;
    return true;
}

// The macro set is part of the batch's snapshots; a card's Undo reads it before and after an apply and writes it back.
juce::var MainComponentTimelineOpsHost::macroSnapshot() const { return owner_.graphEditor.getMacros().toVar(); }

bool MainComponentTimelineOpsHost::restoreMacros(const juce::var& snapshot) {
    return owner_.graphEditor.getMacros().fromVar(snapshot);
}

// The doc an AIIntegrationService edit plan writes to from inside recordBatch: the app's one live
// timeline, the same one recordBatch snapshots.
synth::TimelineDoc* MainComponentTimelineOpsHost::editableTimelineDoc() { return &owner_.timelineDoc; }

// Inside recordBatch, after the plan's patch: the nodes it added without a "position" land beside what they connect
// to (docs/ai/timeline-ops.md#where-things-land), so their spots and any make-room are part of the one undo step.
void MainComponentTimelineOpsHost::placeNewModules(const std::vector<juce::AudioProcessorGraph::NodeID>& created) {
    synth::placeNewModulesBesideConnections(owner_.graphEditor, created);
}

// Inside recordBatch: lanes a writeLane op created on the shared Automation track move to where their module
// sits, the same rule project load applies (docs/timeline/automation.md#which-track-a-lane-lands-on), so the
// move is part of the batch's one undo step.
void MainComponentTimelineOpsHost::assignLanesToOwners() { owner_.laneHomes_->moveUnassignedLanesHome(); }

// Inside recordBatch, after placeNewModules: the plan's custom module, grouped and folded with its face by the
// canvas' own grouping (docs/ai/patch-format.md#the-module-request), so it is part of the batch's one undo step.
bool MainComponentTimelineOpsHost::buildCustomModule(const juce::String& name,
                                                     const std::vector<juce::String>& memberUuids,
                                                     const synth::MacroFace& face) {
    return owner_.graphEditor.getMacroController().addCustomModule(name, memberUuids, face).isNotEmpty();
}
