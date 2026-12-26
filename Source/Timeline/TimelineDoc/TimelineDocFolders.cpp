// Concern: track folders (docs/timeline/track-folders.md). A folder is a Track of kind Folder; what it holds names it
// in Track::folder and sits contiguously right below it, and a folder may itself be held. Where a move lands is worked
// out by the planners of TrackFolderNesting.h; this file turns a plan into one edit.
#include "Timeline/TrackFolderNesting.h"
#include "TimelineDoc.h"
#include <algorithm>

namespace synth {

// After a load or a removed row: every folder reference that does not fit the list is repaired (settleTrackRows).
void TimelineDoc::settleFolderMembership() {
    auto rows = trackRowsOf(tracks);
    settleTrackRows(rows);
    for (size_t i = 0; i < tracks.size(); ++i)
        tracks[i].folder = rows[i].folder;
}

void TimelineDoc::adoptLoadedTracks(std::vector<Track> loaded) {
    tracks = automationTracksLast(std::move(loaded)); // an older file may list it anywhere
    settleFolderMembership();                         // a dangling or non-contiguous folder reference loads top level
    mixPreview_.reset(); // a replaced doc ends any drag's preview: its clip ids may now name other clips
}

// `rows` holds every track once. A plan that changes nothing is accepted with no revision bump and no notification; one
// that only changes a folder, the order staying, is still an edit.
bool TimelineDoc::applyTrackRows(const std::vector<TrackRow>& rows) {
    const bool same =
        std::equal(rows.begin(), rows.end(), tracks.begin(), tracks.end(),
                   [](const TrackRow& r, const Track& t) { return r.id == t.id && r.folder == t.folder; });
    if (same)
        return true;
    return applyMutation([&] {
        arrangeTracks(rows);
        return true;
    });
}

// The list as a plan has it, inside a mutation.
void TimelineDoc::arrangeTracks(const std::vector<TrackRow>& rows) {
    std::vector<Track> next;
    next.reserve(rows.size());
    for (const auto& row : rows) {
        const auto at = std::find_if(tracks.begin(), tracks.end(), [&row](const Track& t) { return t.id == row.id; });
        next.push_back(std::move(*at));
        next.back().folder = row.folder;
        at->id = {}; // spent: ids are looked up in what is left
    }
    tracks = std::move(next);
}

bool TimelineDoc::setTrackOrder(const std::vector<TrackId>& order, const std::vector<TrackId>& moved) {
    const auto plan = planTrackOrder(trackRowsOf(tracks), order, moved);
    return plan && applyTrackRows(*plan);
}

bool TimelineDoc::placeTracks(const std::vector<TrackId>& moved, const TrackSpot& spot) {
    const auto plan = planTrackPlacement(trackRowsOf(tracks), moved, spot);
    return plan && applyTrackRows(*plan);
}

bool TimelineDoc::stepTracks(const std::vector<TrackId>& moved, int direction, bool pastTracks) {
    const auto plan = planTrackStep(trackRowsOf(tracks), moved, direction, pastTracks);
    return plan && applyTrackRows(*plan);
}

TrackId TimelineDoc::groupTracks(const std::vector<TrackId>& members, const juce::String& name,
                                 juce::uint32 colourArgb) {
    if (static_cast<int>(tracks.size()) >= kMaxTracks)
        return {};
    const TrackId folder{nextTrackId};
    const auto plan = planTrackGroup(trackRowsOf(tracks), members, folder);
    if (!plan)
        return {};
    return applyMutation([&] {
        ++nextTrackId;
        Track row;
        row.id = folder;
        row.kind = TrackKind::Folder;
        row.name = name;
        row.colourArgb = colourArgb;
        tracks.push_back(std::move(row));
        arrangeTracks(*plan);
        return folder;
    });
}

// What a folder holds goes to the folder that holds it, or to the top level. Shared by Ungroup and by a removed row, so
// neither can leave a reference to a row that is gone.
void TimelineDoc::handMembersToParent(TrackId folder) {
    const auto* row = findTrack(folder);
    const TrackId parent = row != nullptr ? row->folder : TrackId{};
    for (auto& t : tracks)
        if (folder.isValid() && t.folder == folder)
            t.folder = parent;
}

bool TimelineDoc::ungroupFolder(TrackId folder) {
    const auto* row = findTrack(folder);
    if (row == nullptr || row->kind != TrackKind::Folder)
        return false;
    return applyMutation([&] {
        handMembersToParent(folder);
        tracks.erase(tracks.begin() + rowIndexOf(tracks, folder));
        return true;
    });
}

bool TimelineDoc::setFolderCollapsed(TrackId folder, bool collapsed) {
    auto* row = findTrack(folder);
    if (row == nullptr || row->kind != TrackKind::Folder)
        return false;
    if (row->collapsed == collapsed)
        return true;
    return applyMutation([&] {
        row->collapsed = collapsed;
        return true;
    });
}

} // namespace synth
