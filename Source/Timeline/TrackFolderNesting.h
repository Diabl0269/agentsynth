#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"

#include <cstddef>
#include <optional>
#include <vector>

// TrackFolderNesting.h (docs/timeline/track-folders.md): the tree a flat track list holds, and what a move does to it.
//
// A row names the folder that holds it (Track::folder), a folder row may itself be held, and a folder's whole block
// (its members, theirs, and so on) sits contiguously right below its row. Everything that asks "which folders is this
// row inside" goes through findAncestor, the one walk up the tree; it is iterative and bounded, so a damaged file that
// names folders in a circle ends it instead of hanging.
//
// The questions are templates, so they read the doc's own tracks (std::vector<Track>) and the light TrackRow copies
// the planners below work on. The planners are pure: the drag asks one for its preview and the drop applies the same
// answer (TimelineDocFolders.cpp).

namespace synth {

/** What placing a row needs to know about a track. */
struct TrackRow {
    TrackId id;
    TrackKind kind = TrackKind::Midi;
    TrackId folder;
    bool collapsed = false;
};

template <class Row>
int rowIndexOf(const std::vector<Row>& rows, TrackId id) {
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == id)
            return static_cast<int>(i);
    return -1;
}

/** The nearest folder row holding `row`, directly or further out, that `matches`; null when none does. */
template <class Row, class Matches>
const Row* findAncestor(const std::vector<Row>& rows, const Row& row, Matches&& matches) {
    TrackId next = row.folder;
    for (std::size_t steps = 0; next.isValid() && steps < rows.size(); ++steps) {
        const int at = rowIndexOf(rows, next);
        if (at < 0 || rows[static_cast<std::size_t>(at)].kind != TrackKind::Folder)
            return nullptr;
        const Row& folder = rows[static_cast<std::size_t>(at)];
        if (matches(folder))
            return &folder;
        next = folder.folder;
    }
    return nullptr;
}

/** True when `folder` holds `row` at any depth. */
template <class Row>
bool isInsideFolder(const std::vector<Row>& rows, const Row& row, TrackId folder) {
    return findAncestor(rows, row, [folder](const Row& f) { return f.id == folder; }) != nullptr;
}

/** How many folders hold `row`: 0 at the top level. */
template <class Row>
int folderDepthOf(const std::vector<Row>& rows, const Row& row) {
    int depth = 0;
    findAncestor(rows, row, [&depth](const Row&) {
        ++depth;
        return false;
    });
    return depth;
}

/** One past the last row of the block that starts at `index`: a folder's whole subtree, or the one row of a track. */
template <class Row>
int blockEndOf(const std::vector<Row>& rows, int index) {
    const int count = static_cast<int>(rows.size());
    int end = index + 1;
    if (index >= 0 && index < count && rows[static_cast<std::size_t>(index)].kind == TrackKind::Folder)
        while (end < count &&
               isInsideFolder(rows, rows[static_cast<std::size_t>(end)], rows[static_cast<std::size_t>(index)].id))
            ++end;
    return end;
}

template <class Row>
std::vector<TrackRow> trackRowsOf(const std::vector<Row>& tracks) {
    std::vector<TrackRow> rows;
    rows.reserve(tracks.size());
    for (const auto& t : tracks)
        rows.push_back({t.id, t.kind, t.folder, t.collapsed});
    return rows;
}

/** A place in the tree: inside `parent` (invalid: the top level), ahead of its member `before` (invalid: at the end).
 */
struct TrackSpot {
    TrackId parent;
    TrackId before;
};

/** The spot right below `row`'s block, in the folder that holds it. */
TrackSpot spotBelow(const std::vector<TrackRow>& rows, TrackId row);

/** Repairs a list into a tree: a row keeps its folder only while that folder's block is open above it, one stray row
 *  strictly inside a block joins it, and any other bad reference (a circle, a missing folder, a member far from its
 *  folder) becomes top level. A list that is already a tree is left exactly as it is. */
void settleTrackRows(std::vector<TrackRow>& rows);

/** `moved` without the rows that travel inside another of them, in list order; what a move really picks up. */
std::vector<TrackId> movedRoots(const std::vector<TrackRow>& rows, const std::vector<TrackId>& moved);

/** Every row that goes along when `moved` moves: the rows themselves and all their folders hold, in list order. */
std::vector<TrackId> movedBlock(const std::vector<TrackRow>& rows, const std::vector<TrackId>& moved);

// The planners. Each gives the whole new list, or nothing when the move is not possible.

/** The rows in `order` (every row but the Automation ones, once each), the drop rule deciding where the `moved` rows
 *  belong: the deepest folder that holds both the row above and the row below them. At the end of a folder's block
 *  that is outside it. Refused when a moved folder's block does not follow it. */
std::optional<std::vector<TrackRow>>
planTrackOrder(const std::vector<TrackRow>& rows, const std::vector<TrackId>& order, const std::vector<TrackId>& moved);

/** `moved` as one block at `spot`. Refused when the spot is inside a folder that is itself moving. */
std::optional<std::vector<TrackRow>> planTrackPlacement(const std::vector<TrackRow>& rows,
                                                        const std::vector<TrackId>& moved, TrackSpot spot);

/** Each moved row one place up (-1) or down (+1): past its neighbour, into an open folder it meets, or out of its own
 *  folder by one level at the end of it. Up undoes Down. A row stopped by an end, or by another moving row that was,
 *  stays. With `pastTracks` every row goes on until it has passed a track, so a list that shows no folder rows (the
 *  mixer) moves with every press. Nothing when no row can move. */
std::optional<std::vector<TrackRow>> planTrackStep(const std::vector<TrackRow>& rows, const std::vector<TrackId>& moved,
                                                   int direction, bool pastTracks);

/** A new folder row `folder` around `members` (a folder brings its block). It goes where the first of them stood,
 *  inside the folder they share; members of different folders meet at the top level, below the outermost folder the
 *  first one came out of. Nothing when no member qualifies. */
std::optional<std::vector<TrackRow>> planTrackGroup(const std::vector<TrackRow>& rows,
                                                    const std::vector<TrackId>& members, TrackId folder);

} // namespace synth
