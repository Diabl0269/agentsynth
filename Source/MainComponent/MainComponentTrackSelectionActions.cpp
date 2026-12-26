// MainComponentTrackSelectionActions.cpp — the track-row commands that act on every selected track
// (docs/timeline/tracks.md#selecting-several-tracks): duplicate, copy and paste, delete, and the host seams the header
// uses for mute, solo and colour. Each reuses the single-track path per track (duplicateTrackBody, deleteTrack, the
// header's own toggles) inside ONE undo step, so a bulk gesture is one Cmd+Z and costs one audio-graph rebuild.
#include "AI/AIStateMapper/GraphRebuildBatch.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MainComponentInternal.h"
#include "Timeline/TrackFolderNesting.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TrackButtonsWords.h"
#include <algorithm>

// The whole selection (timeline order, tracks only) when `clicked` is one of two or more selected tracks, else just
// `clicked`: a track outside the selection is acted on alone, like Finder and Logic.
bool MainComponent::trackButtonsActOnClickedOnly() const {
    return synth::ui::trackButtonsChangeClickedOnly(
        const_cast<juce::ApplicationProperties&>(appProperties).getUserSettings());
}

std::vector<synth::TrackId> MainComponent::tracksActedOnBy(synth::TrackId clicked) const {
    if (!timelinePanel.isTrackSelected(clicked))
        return {clicked};
    std::vector<synth::TrackId> tracks;
    for (const auto id : timelinePanel.selectedTracks())
        if (const auto* t = timelineDoc.getTrack(id); t != nullptr && t->kind != synth::TrackKind::Automation)
            tracks.push_back(id);
    if (tracks.size() < 2 || std::find(tracks.begin(), tracks.end(), clicked) == tracks.end())
        return {clicked};
    return tracks;
}

// Every record*Change inside `edits` joins one undo transaction (AppUndoManager::ScopedUndoGroup).
void MainComponent::performTrackGroupEdit(const std::function<void()>& edits) {
    if (!edits)
        return;
    {
        const AppUndoManager::ScopedUndoGroup group(undoManager);
        edits();
    }
    // A linked track's M/S live on its channel strip, which no doc notification reports: every row re-reads it.
    for (int i = 0; i < timelinePanel.getTrackHeaderCount(); ++i)
        if (auto* header = timelinePanel.getTrackHeaderAt(i))
            header->refreshFromDoc();
}

void MainComponent::copyTracks(const std::vector<synth::TrackId>& tracks) {
    trackClipboard_ = tracks;
    statusBar.showMessage("Copied " + juce::String(static_cast<int>(tracks.size())) + " tracks");
}

bool MainComponent::canPasteTracks() const {
    return std::any_of(trackClipboard_.begin(), trackClipboard_.end(), [this](synth::TrackId id) {
        const auto* t = timelineDoc.getTrack(id);
        return t != nullptr && t->kind != synth::TrackKind::Automation;
    });
}

void MainComponent::pasteTracks(synth::TrackId after) {
    std::vector<synth::TrackId> sources;
    for (const auto id : trackClipboard_) // a copied track deleted since is skipped
        if (const auto* t = timelineDoc.getTrack(id); t != nullptr && t->kind != synth::TrackKind::Automation)
            sources.push_back(id);
    if (sources.empty()) {
        statusBar.showMessage("Nothing to paste - the copied tracks are gone");
        return;
    }
    duplicateTracksBelow(sources, after, "Pasted", false); // a paste grows from its slot, not its originals
}

void MainComponent::duplicateTracksBelow(const std::vector<synth::TrackId>& sources, synth::TrackId after,
                                         const juce::String& verb, bool growFromSources) {
    if (static_cast<int>(timelineDoc.getTracks().size() + sources.size()) > synth::TimelineDoc::kMaxTracks) {
        statusBar.showMessage("Could not duplicate the tracks - the timeline is full");
        return;
    }
    std::vector<synth::TrackId> copies;
    std::vector<std::pair<synth::TrackId, synth::TrackId>> origins; // {copy, source}
    const TrackGrowInScope growIn(*this);
    bool pushed = false;
    {
        const juce::ScopedValueSetter<int> reconcileFollows(fullReconcileFollowsDepth_, fullReconcileFollowsDepth_ + 1);
        CardGlideAnimator::Scope glide(graphEditor.getCardGlide()); // each copy's cards glide out of its original's
        // The modulator rows are derived once for the whole paste, not after each copied track and each reorder.
        const synth::ui::TimelineAutomationLanes::ModulatorHold hold(timelinePanel.getAutomationLanes());
        pushed = undoManager.recordGraphTimelineAndMacroChange(
            audioEngine.getGraph(), timelineDoc, graphEditor.getMacros(),
            [this, &sources, after, &copies, &origins, growFromSources] {
                synth::GraphRebuildBatch oneRebuild(audioEngine.getGraph()); // one render-sequence rebuild for all
                std::map<int, juce::AudioProcessorGraph::NodeID> newCards;   // built once, after the last track
                for (const auto source : sources)
                    if (const auto* t = timelineDoc.getTrack(source)) {
                        const auto copy = duplicateTrackBody(source, t->name + " copy", &newCards);
                        if (copy.isValid()) {
                            copies.push_back(copy);
                            origins.emplace_back(copy, source);
                        }
                    }
                showDuplicatedTrackCards(graphEditor, newCards);
                // Each copy landed right below its own source; gather them below `after`, in the folder that holds it
                // and in timeline order. Below a folder row is below its whole block, but a paste on an open one goes
                // inside it, at the top.
                const auto rows = synth::trackRowsOf(timelineDoc.getTracks());
                auto below = synth::spotBelow(rows, after);
                if (const int at = synth::rowIndexOf(rows, after); !growFromSources && at >= 0 &&
                                                                   rows[(size_t)at].kind == synth::TrackKind::Folder &&
                                                                   !rows[(size_t)at].collapsed)
                    below = {after, synth::blockEndOf(rows, at) > at + 1 ? rows[(size_t)at + 1].id : synth::TrackId{}};
                while (std::find(copies.begin(), copies.end(), below.before) != copies.end())
                    below = synth::spotBelow(rows, below.before); // one of the copies: gathered too, so look past it
                timelineDoc.placeTracks(copies, below);
            });
    }

    if (growFromSources) // without origins the timeline rows and mixer strips fall back to growing at the slot
        for (const auto& [copy, source] : origins)
            growIn.noteOrigin(copy, source);
    reconcileTimelineAfterGraphChange();
    if (pushed && !copies.empty()) {
        timelinePanel.selectTracks(copies, copies.back());
        statusBar.showMessage(verb + " " + juce::String(static_cast<int>(copies.size())) + " tracks");
    } else {
        statusBar.showMessage("Could not duplicate the tracks");
    }
}
