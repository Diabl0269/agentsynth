#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TrackFolderNesting.h"

#include <vector>

// TrackFolders.h (docs/timeline/track-folders.md): read-only questions about folder rows, shared by the snapshot
// (what plays), the mixer and the timeline panel (what shows). Pure: they read the doc and change nothing.
//
// A row can sit several folders deep, and every folder around it counts: any one of them mutes, solos or hides it. The
// walk up the folders is TrackFolderNesting.h's. A Folder row's own muted/soloed are the folder's mute and solo; for a
// folder row the questions below are about the folders around it.

namespace synth {

/** The folder row that directly holds `track`, or null at the top level. */
inline const Track* folderOf(const TimelineDoc& doc, const Track& track) {
    return findAncestor(doc.getTracks(), track, [](const Track&) { return true; });
}

/** True when any folder around `track` is collapsed: its rows are out of the list. */
inline bool isHiddenByFolder(const TimelineDoc& doc, const Track& track) {
    return findAncestor(doc.getTracks(), track, [](const Track& f) { return f.collapsed; }) != nullptr;
}

/** The nearest folder around `track` whose M is on (the one to name as the reason), or null. */
inline const Track* mutingFolderOf(const TimelineDoc& doc, const Track& track) {
    return findAncestor(doc.getTracks(), track, [](const Track& f) { return f.muted; });
}

/** Muted by its own button or by a folder around it. */
inline bool isMutedWithFolder(const TimelineDoc& doc, const Track& track) {
    return track.muted || mutingFolderOf(doc, track) != nullptr;
}

/** Muted only because a folder is (its own button is off): what a row and a mixer strip mark as "by folder". */
inline bool isMutedByFolderOnly(const TimelineDoc& doc, const Track& track) {
    return !track.muted && mutingFolderOf(doc, track) != nullptr;
}

/** Soloed by its own button or by a folder around it. */
inline bool isSoloedWithFolder(const TimelineDoc& doc, const Track& track) {
    return track.soloed || findAncestor(doc.getTracks(), track, [](const Track& f) { return f.soloed; }) != nullptr;
}

/** The rows `folder` directly holds, in track order (empty for a non-folder). A folder among them holds its own. */
inline std::vector<TrackId> membersOf(const TimelineDoc& doc, TrackId folder) {
    std::vector<TrackId> ids;
    for (const auto& track : doc.getTracks())
        if (track.folder == folder && folder.isValid())
            ids.push_back(track.id);
    return ids;
}

} // namespace synth
