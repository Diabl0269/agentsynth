// Concern: TimelinePanelComponent's track folders (docs/timeline/track-folders.md) -- grouping the selected tracks,
// dissolving a folder, collapsing and expanding it (the rows animate), and the keys of a folder row. The folder
// model itself is TimelineDoc::groupTracks and friends; the header variant is TimelineTrackHeaderComponentFolder.cpp.
#include "AppUndoManager.h"
#include "Timeline/TrackFolders.h"
#include "TimelinePanelComponent.h"
#include "UI/Timeline/TrackFolderFold.h"
#include "UI/Timeline/TrackSelectionModel.h"
#include <algorithm>
#include <map>

namespace synth::ui {

TrackFolderFold& TimelinePanelComponent::foldState() {
    if (folderFold_ == nullptr)
        folderFold_ = std::make_unique<TrackFolderFold>(*this);
    return *folderFold_;
}

namespace {
const juce::KeyPress kGroupKey('g', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kUngroupKey('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
} // namespace

// The edit goes through the host so it is one undo step and every strip and row reconciles; with no host (a panel
// driven straight against a doc) it runs as it is.
static void runEdit(TrackHeaderHost* host, const std::function<void()>& mutation) {
    if (host != nullptr)
        host->performTrackEdit(mutation);
    else
        mutation();
}

// The folder row a member belongs to, or the row itself when `id` is a folder; invalid for any other track.
static synth::TrackId folderRowOf(const synth::TimelineDoc& doc, synth::TrackId id) {
    const auto* track = doc.getTrack(id);
    if (track == nullptr)
        return {};
    return track->kind == synth::TrackKind::Folder ? track->id : track->folder;
}

// "Folder", then "Folder 2" and so on: a name no other folder has, so a screen reader and the tooltips tell them apart.
static juce::String freshFolderName(const synth::TimelineDoc& doc) {
    for (int n = 1;; ++n) {
        const juce::String name = n == 1 ? juce::String("Folder") : "Folder " + juce::String(n);
        const bool taken = std::any_of(doc.getTracks().begin(), doc.getTracks().end(), [&name](const synth::Track& t) {
            return t.kind == synth::TrackKind::Folder && t.name == name;
        });
        if (!taken)
            return name;
    }
}

// The selected Midi and Audio tracks become the members of a new folder row, which takes the place of the first of
// them. The row grows out of that first track while the rows below make room (the add motion); undo shrinks it back.
void TimelinePanelComponent::groupSelectedTracks() {
    if (doc_ == nullptr)
        return;
    const auto picked = selectedTracks();
    if (picked.empty())
        return;
    const auto* first = doc_->getTrack(picked.front());
    const juce::uint32 colour = first != nullptr ? first->colourArgb : 0;
    const auto name = freshFolderName(*doc_);
    armTrackInsertMotion();
    synth::TrackId folder;
    runEdit(trackHeaderHost_, [&] { folder = doc_->groupTracks(picked, name, colour); });
    if (folder.isValid()) {
        const auto& tracks = doc_->getTracks();
        const auto at =
            std::find_if(tracks.begin(), tracks.end(), [folder](const synth::Track& t) { return t.id == folder; });
        if (at != tracks.end() && at + 1 != tracks.end())
            noteDuplicateOrigin(folder, (at + 1)->id); // the row comes out of the first member
    }
    finishTrackListChange();
    if (folder.isValid())
        focusTrackRow(folder);
}

// Any row of the folder will do (a member names its folder). The tracks stay where they are, now top level; the row
// shrinks away and the rows below close the gap.
void TimelinePanelComponent::ungroupFolder(synth::TrackId track) {
    if (doc_ == nullptr)
        return;
    const auto folder = folderRowOf(*doc_, track);
    if (!folder.isValid())
        return;
    noteTracksLeaving();
    runEdit(trackHeaderHost_, [&] { doc_->ungroupFolder(folder); });
    finishTrackListChange();
}

void TimelinePanelComponent::toggleFolderCollapsed(synth::TrackId track) {
    if (doc_ == nullptr)
        return;
    const auto folder = folderRowOf(*doc_, track);
    const auto* row = doc_->getTrack(folder);
    if (row == nullptr)
        return;
    const bool collapse = !row->collapsed;
    runEdit(trackHeaderHost_, [&] { doc_->setFolderCollapsed(folder, collapse); });
    if (!collapse)
        return;
    // The tracks that just folded away leave the selection and the keyboard cursor; the folder takes both over.
    std::vector<synth::TrackId> shown;
    for (const auto& t : doc_->getTracks())
        if (!synth::isHiddenByFolder(*doc_, t))
            shown.push_back(t.id);
    const bool cursorHidden = juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size()) &&
                              isRowHiddenInFolder(focusedTrackIndex_);
    trackSelection_->retainOnly(shown);
    if (cursorHidden)
        setFocusedTrack(folder);
    else
        applyTrackSelectionToHeaders();
}

// Does the fold tween follow the doc's collapsed flags. Called on every doc change: a folder that has not moved costs a
// map lookup, one that has starts (or reverses) the tween.
void TimelinePanelComponent::retargetFolders(bool animate) {
    if (!foldState().onFrame) { // first use: the tween reports back into the layout
        foldState().onFrame = [this] { applyFolderFold(); };
        foldState().onSettled = [this] { syncAutomationLanes(); }; // the lanes of folded-away tracks go with them now
        automationLanes_.isFoldedAway = [this](synth::TrackId id) {
            const auto* track = doc_ != nullptr ? doc_->getTrack(id) : nullptr;
            return track != nullptr && track->folder.isValid() && foldState().isFoldedAway(track->folder);
        };
    }
    std::map<std::int64_t, bool> collapsed;
    if (doc_ != nullptr)
        for (const auto& t : doc_->getTracks())
            if (t.kind == synth::TrackKind::Folder)
                collapsed[t.id.value] = t.collapsed;
    if (foldState().retarget(collapsed, animate))
        applyFolderFold(); // a folder that came back collapsed, or went: its members' rows change at once
}

// Row heights, the lanes' geometry and the header column follow the tween.
void TimelinePanelComponent::applyFolderFold() {
    std::vector<float> factors;
    if (doc_ != nullptr)
        for (const auto& t : doc_->getTracks())
            factors.push_back(t.folder.isValid() ? foldState().openness(t.folder) : 1.0f);
    clipLaneArea_.setTrackFoldFactors(std::move(factors));
    pushAutomationGeometry();
    layoutAutomationRows(); // places the header column too
    clipLaneArea_.repaint();
}

// True for a member of a folder that has folded away (or is collapsed, if the tween has not started): its row has no
// height, so keys step over it and a drag does not see it.
bool TimelinePanelComponent::isRowHiddenInFolder(int index) const {
    if (doc_ == nullptr || !juce::isPositiveAndBelow(index, (int)doc_->getTracks().size()))
        return false;
    return synth::isHiddenByFolder(*doc_, doc_->getTracks()[(size_t)index]);
}

int TimelinePanelComponent::stepVisibleRow(int from, int direction) const {
    const int count = trackHeaderList_.headers.size();
    for (int i = from + direction; i >= 0 && i < count; i += direction)
        if (!isRowHiddenInFolder(i))
            return i;
    return -1;
}

// The keys of a track row that are about folders, when keyboard focus is on a row: Group (default Cmd+G), Ungroup
// (Cmd+Shift+G), and Left / Right on a folder row to collapse and expand it as a tree row does; Left on a member
// goes to its folder. Both chords are rebindable actions (the row itself never claims them, so they reach here).
bool TimelinePanelComponent::handleFolderKey(const juce::KeyPress& key) {
    if (doc_ == nullptr)
        return false;
    if (isShowing()) { // the row that really holds the keys is the one to act on, whatever the stored index says
        for (int i = 0; i < trackHeaderList_.headers.size(); ++i)
            if (trackHeaderList_.headers.getUnchecked(i)->hasKeyboardFocus(true)) {
                focusedTrackIndex_ = i;
                break;
            }
    }
    if (!juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size()))
        return false;
    const auto* row = trackHeaderList_.headers.getUnchecked(focusedTrackIndex_);
    if (isShowing() && !row->hasKeyboardFocus(true))
        return false; // the key came from the clip lane or the piano roll: not a row's to claim
    const auto* track = doc_->getTrack(row->getTrackId());
    if (track == nullptr || track->kind == synth::TrackKind::Automation)
        return false;
    if (matchesAction(key, "timelineGroupTracks", kGroupKey)) {
        groupSelectedTracks();
        return true;
    }
    if (matchesAction(key, "timelineUngroupFolder", kUngroupKey)) {
        if (!folderRowOf(*doc_, track->id).isValid())
            return false;
        ungroupFolder(track->id);
        return true;
    }
    const bool plain = !key.getModifiers().testFlags(juce::ModifierKeys::allKeyboardModifiers);
    if (!plain)
        return false;
    if (track->kind == synth::TrackKind::Folder) {
        if (key.isKeyCode(juce::KeyPress::leftKey) && !track->collapsed)
            toggleFolderCollapsed(track->id);
        else if (key.isKeyCode(juce::KeyPress::rightKey) && track->collapsed)
            toggleFolderCollapsed(track->id);
        else
            return false;
        return true;
    }
    if (track->folder.isValid() && key.isKeyCode(juce::KeyPress::leftKey)) {
        focusTrackRow(track->folder);
        return true;
    }
    return false;
}

} // namespace synth::ui
