// Concern: track folders (docs/timeline/track-folders.md). A folder is a Track of kind Folder; its members name it in
// Track::folder and sit contiguously right below it. One level only.
#include "TimelineDoc.h"
#include <algorithm>

namespace synth {

namespace {
// True when some folder row sits strictly inside another folder's block: a later track still names the folder that
// was open when the row was reached. Such an order would split that folder, so it is refused, never repaired.
bool foldersNest(const std::vector<Track>& list) {
    TrackId open;
    for (size_t i = 0; i < list.size(); ++i) {
        const auto& t = list[i];
        if (t.kind != TrackKind::Folder)
            continue;
        if (open.isValid()) {
            const bool continues = std::any_of(list.begin() + static_cast<std::ptrdiff_t>(i) + 1, list.end(),
                                               [open](const Track& later) { return later.folder == open; });
            if (continues)
                return true;
        }
        open = t.id;
    }
    return false;
}
} // namespace

// After any reorder or load. Walks top to bottom with the folder whose block is open: a track keeps (or gets) that
// folder when it already named it, or when it sits strictly inside the block (the track below it is a member); any
// other track closes the block and is top level. A folder row is always top level.
void TimelineDoc::settleFolderMembership() {
    TrackId open;
    const size_t count = tracks.size();
    for (size_t i = 0; i < count; ++i) {
        auto& t = tracks[i];
        if (t.kind == TrackKind::Folder) {
            t.folder = {};
            open = t.id;
            continue;
        }
        if (t.kind == TrackKind::Automation) {
            t.folder = {};
            open = {};
            continue;
        }
        const bool insideBlock =
            open.isValid() && i + 1 < count && tracks[i + 1].kind != TrackKind::Folder && tracks[i + 1].folder == open;
        if (open.isValid() && (t.folder == open || insideBlock)) {
            t.folder = open;
        } else {
            t.folder = {};
            open = {};
        }
    }
}

void TimelineDoc::adoptLoadedTracks(std::vector<Track> loaded) {
    tracks = automationTracksLast(std::move(loaded)); // an older file may list it anywhere
    settleFolderMembership();                         // a dangling or non-contiguous folder reference loads top level
    mixPreview_.reset(); // a replaced doc ends any drag's preview: its clip ids may now name other clips
}

bool TimelineDoc::moveFolderBlock(TrackId folder, int newIndex) {
    const auto at = std::find_if(tracks.begin(), tracks.end(), [folder](const Track& t) { return t.id == folder; });
    if (at == tracks.end())
        return false;
    std::vector<Track> block, rest;
    for (auto& t : tracks)
        (t.id == folder || t.folder == folder ? block : rest).push_back(t);
    const int movable =
        (int)std::count_if(rest.begin(), rest.end(), [](const Track& t) { return t.kind != TrackKind::Automation; });
    const int index = juce::jlimit(0, movable, newIndex);
    if (index == (int)(at - tracks.begin()))
        return true; // already there: no revision bump, no notification
    std::vector<Track> next = rest;
    next.insert(next.begin() + index, block.begin(), block.end());
    if (foldersNest(next))
        return false; // dropped inside another folder: refused, the row stays where it was
    return applyMutation([&] {
        tracks = std::move(next);
        settleFolderMembership();
        return true;
    });
}

bool TimelineDoc::setTrackOrder(const std::vector<TrackId>& order, const std::vector<TrackId>& moved) {
    std::vector<Track> next;
    next.reserve(tracks.size());
    std::set<std::int64_t> seen;
    for (const auto id : order) {
        const auto* t = findTrack(id);
        if (t == nullptr || t->kind == TrackKind::Automation || !seen.insert(id.value).second)
            return false;
        next.push_back(*t);
    }
    const int movable = (int)std::count_if(tracks.begin(), tracks.end(),
                                           [](const Track& t) { return t.kind != TrackKind::Automation; });
    if ((int)next.size() != movable)
        return false;
    for (const auto& t : tracks)
        if (t.kind == TrackKind::Automation)
            next.push_back(t);
    const auto isMoved = [&moved](TrackId id) { return std::find(moved.begin(), moved.end(), id) != moved.end(); };
    for (auto& t : next) // a dragged track forgets its folder unless the folder row travels with it
        if (t.kind != TrackKind::Folder && isMoved(t.id) && !(t.folder.isValid() && isMoved(t.folder)))
            t.folder = {};
    if (foldersNest(next))
        return false;
    const bool same = std::equal(next.begin(), next.end(), tracks.begin(), tracks.end(),
                                 [](const Track& a, const Track& b) { return a.id == b.id; });
    if (same)
        return true; // already in this order
    return applyMutation([&] {
        tracks = std::move(next);
        settleFolderMembership();
        return true;
    });
}

TrackId TimelineDoc::groupTracks(const std::vector<TrackId>& members, const juce::String& name,
                                 juce::uint32 colourArgb) {
    if (static_cast<int>(tracks.size()) >= kMaxTracks)
        return {};
    // Document order, each once; folders, the Automation row and tracks already in a folder are left out.
    std::set<std::int64_t> wanted;
    for (const auto id : members)
        if (const auto* t = findTrack(id);
            t != nullptr && (t->kind == TrackKind::Midi || t->kind == TrackKind::Audio) && !t->folder.isValid())
            wanted.insert(id.value);
    if (wanted.empty())
        return {};

    return applyMutation([&] {
        Track row;
        row.id = TrackId{nextTrackId++};
        row.kind = TrackKind::Folder;
        row.name = name;
        row.colourArgb = colourArgb;
        const TrackId rowId = row.id;

        std::vector<Track> next;
        next.reserve(tracks.size() + 1);
        std::vector<Track> picked;
        bool placed = false;
        for (auto& t : tracks) {
            if (wanted.count(t.id.value) == 0) {
                next.push_back(std::move(t));
                continue;
            }
            t.folder = rowId;
            if (!placed) { // the row goes where the first member stood; the members follow it in document order
                placed = true;
                next.push_back(row);
            }
            picked.push_back(std::move(t));
            // The rest of the members are appended right after the row, below.
            if (picked.size() == wanted.size()) {
                const auto rowAt =
                    std::find_if(next.begin(), next.end(), [rowId](const Track& r) { return r.id == rowId; });
                next.insert(rowAt + 1, std::make_move_iterator(picked.begin()), std::make_move_iterator(picked.end()));
            }
        }
        tracks = std::move(next);
        return rowId;
    });
}

bool TimelineDoc::ungroupFolder(TrackId folder) {
    const auto* row = findTrack(folder);
    if (row == nullptr || row->kind != TrackKind::Folder)
        return false;
    return applyMutation([&] {
        for (auto& t : tracks)
            if (t.folder == folder)
                t.folder = {};
        tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [folder](const Track& t) { return t.id == folder; }),
                     tracks.end());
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
