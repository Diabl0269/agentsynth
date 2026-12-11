#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <vector>

// TrackFolders.h (docs/timeline/track-folders.md): read-only questions about folder rows, shared by the snapshot
// (what plays), the mixer and the timeline panel (what shows). Pure: they read the doc and change nothing.
//
// The model: a Folder row is a Track of kind Folder. Its members name it in Track::folder and sit contiguously right
// below it (TimelineDoc::settleFolderMembership keeps that true after every reorder). One level only: a folder is
// never a member. A Folder row's own muted/soloed are the folder's mute and solo.

namespace synth {

/** The folder row `track` belongs to, or null for a top-level track or a folder row itself. */
inline const Track* folderOf(const TimelineDoc& doc, const Track& track) {
    return track.folder.isValid() ? doc.getTrack(track.folder) : nullptr;
}

/** True when `track` is a member of a collapsed folder: its rows are out of the list. */
inline bool isHiddenByFolder(const TimelineDoc& doc, const Track& track) {
    const auto* folder = folderOf(doc, track);
    return folder != nullptr && folder->kind == TrackKind::Folder && folder->collapsed;
}

/** Muted by its own button or by its folder. */
inline bool isMutedWithFolder(const TimelineDoc& doc, const Track& track) {
    const auto* folder = folderOf(doc, track);
    return track.muted || (folder != nullptr && folder->muted);
}

/** Muted only because its folder is (its own button is off): what a member row and a mixer strip mark as "by folder".
 */
inline bool isMutedByFolderOnly(const TimelineDoc& doc, const Track& track) {
    const auto* folder = folderOf(doc, track);
    return !track.muted && folder != nullptr && folder->muted;
}

/** Soloed by its own button or by its folder. */
inline bool isSoloedWithFolder(const TimelineDoc& doc, const Track& track) {
    const auto* folder = folderOf(doc, track);
    return track.soloed || (folder != nullptr && folder->soloed);
}

/** The ids of `folder`'s members in track order (empty for a non-folder). */
inline std::vector<TrackId> membersOf(const TimelineDoc& doc, TrackId folder) {
    std::vector<TrackId> ids;
    for (const auto& track : doc.getTracks())
        if (track.folder == folder && folder.isValid())
            ids.push_back(track.id);
    return ids;
}

} // namespace synth
