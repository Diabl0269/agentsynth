// TrackFolderNesting.cpp: repairing the folder tree and planning moves in it (TrackFolderNesting.h).
#include "TrackFolderNesting.h"

#include <algorithm>
#include <cstdint>
#include <set>

namespace synth {

namespace {
using Rows = std::vector<TrackRow>;
using IdSet = std::set<std::int64_t>;

bool holds(const IdSet& set, TrackId id) { return set.count(id.value) > 0; }

IdSet idSetOf(const std::vector<TrackId>& ids) {
    IdSet set;
    for (const auto id : ids)
        set.insert(id.value);
    return set;
}

const TrackRow& rowAt(const Rows& rows, int index) { return rows[static_cast<std::size_t>(index)]; }

int countWithoutAutomation(const Rows& rows) {
    return static_cast<int>(
        std::count_if(rows.begin(), rows.end(), [](const TrackRow& r) { return r.kind != TrackKind::Automation; }));
}

// The deepest folder that holds both neighbours of a gap. A folder row right above the gap counts as holding itself:
// under its row is inside it, as long as the row below is inside it too.
TrackId sharedFolder(const Rows& rows, const TrackRow* above, const TrackRow* below) {
    if (above == nullptr || below == nullptr)
        return {};
    const auto holdsBelow = [&](const TrackRow& folder) { return isInsideFolder(rows, *below, folder.id); };
    if (above->kind == TrackKind::Folder && holdsBelow(*above))
        return above->id;
    const auto* shared = findAncestor(rows, *above, holdsBelow);
    return shared != nullptr ? shared->id : TrackId{};
}

// Takes `block` out of `rows` and puts it back as one run in front of row `at` of what is left.
Rows withBlockAt(const Rows& rows, const IdSet& block, const std::optional<TrackRow>& head, int at) {
    Rows rest, picked;
    if (head)
        picked.push_back(*head);
    for (const auto& r : rows)
        (holds(block, r.id) ? picked : rest).push_back(r);
    rest.insert(rest.begin() + std::clamp(at, 0, countWithoutAutomation(rest)), picked.begin(), picked.end());
    return rest;
}

bool isOpenFolder(const TrackRow& row) { return row.kind == TrackKind::Folder && !row.collapsed; }

// Where one place down or up takes `row`; nothing at an end, or when the neighbour is itself moving.
std::optional<TrackSpot> neighbouringSpot(const Rows& rows, TrackId id, const IdSet& moving, int direction) {
    const int index = rowIndexOf(rows, id);
    if (index < 0)
        return std::nullopt;
    const TrackId parent = rowAt(rows, index).folder;
    if (direction > 0) {
        const int end = blockEndOf(rows, index);
        if (end < countWithoutAutomation(rows) && rowAt(rows, end).folder == parent) {
            const auto& next = rowAt(rows, end);
            if (holds(moving, next.id))
                return std::nullopt;
            if (!isOpenFolder(next))
                return spotBelow(rows, next.id);
            const bool empty = blockEndOf(rows, end) == end + 1;
            return TrackSpot{next.id, empty ? TrackId{} : rowAt(rows, end + 1).id};
        }
        return parent.isValid() ? std::optional<TrackSpot>(spotBelow(rows, parent)) : std::nullopt;
    }
    if (index == 0)
        return std::nullopt;
    const auto& above = rowAt(rows, index - 1);
    if (above.id == parent)
        return TrackSpot{above.folder, above.id};
    const auto* previous = above.folder == parent
                               ? &above
                               : findAncestor(rows, above, [parent](const TrackRow& f) { return f.folder == parent; });
    if (previous == nullptr || holds(moving, previous->id))
        return std::nullopt;
    return isOpenFolder(*previous) ? TrackSpot{previous->id, {}} : TrackSpot{parent, previous->id};
}

// How many Midi and Audio tracks stand above `id`: what a list without folder rows shows as its place.
int tracksAbove(const Rows& rows, TrackId id) {
    int count = 0;
    for (const auto& r : rows) {
        if (r.id == id)
            break;
        count += r.kind == TrackKind::Midi || r.kind == TrackKind::Audio ? 1 : 0;
    }
    return count;
}
} // namespace

TrackSpot spotBelow(const std::vector<TrackRow>& rows, TrackId row) {
    const int index = rowIndexOf(rows, row);
    if (index < 0)
        return {};
    const TrackId parent = rowAt(rows, index).folder;
    const int end = blockEndOf(rows, index);
    const bool sibling = end < countWithoutAutomation(rows) && rowAt(rows, end).folder == parent;
    return {parent, sibling ? rowAt(rows, end).id : TrackId{}};
}

// One pass, top to bottom, with the folders whose blocks are open (outermost first). A parent has to be open to count,
// and a folder opens only once its row is reached, so a circle or a parent further down can never survive.
void settleTrackRows(std::vector<TrackRow>& rows) {
    std::vector<TrackId> open;
    const int count = static_cast<int>(rows.size());
    for (int i = 0; i < count; ++i) {
        auto& row = rows[static_cast<std::size_t>(i)];
        if (row.kind == TrackKind::Automation) {
            row.folder = {};
            open.clear();
            continue;
        }
        const auto openFolder = [&open](TrackId id) {
            return id.isValid() ? std::find(open.begin(), open.end(), id) : open.end();
        };
        auto holder = openFolder(row.folder);
        if (holder == open.end()) { // a stray: it joins the block that goes on right below it
            const int below = blockEndOf(rows, i);
            if (below < count && rowAt(rows, below).kind != TrackKind::Automation)
                holder = openFolder(rowAt(rows, below).folder);
        }
        if (holder == open.end()) {
            row.folder = {};
            open.clear();
        } else {
            row.folder = *holder;
            open.erase(holder + 1, open.end());
        }
        if (row.kind == TrackKind::Folder)
            open.push_back(row.id);
    }
}

std::vector<TrackId> movedRoots(const std::vector<TrackRow>& rows, const std::vector<TrackId>& moved) {
    const auto wanted = idSetOf(moved);
    std::vector<TrackId> roots;
    for (const auto& r : rows)
        if (r.kind != TrackKind::Automation && holds(wanted, r.id) &&
            findAncestor(rows, r, [&wanted](const TrackRow& f) { return holds(wanted, f.id); }) == nullptr)
            roots.push_back(r.id);
    return roots;
}

std::vector<TrackId> movedBlock(const std::vector<TrackRow>& rows, const std::vector<TrackId>& moved) {
    const auto wanted = idSetOf(moved);
    std::vector<TrackId> block;
    for (const auto& r : rows)
        if (r.kind != TrackKind::Automation &&
            (holds(wanted, r.id) ||
             findAncestor(rows, r, [&wanted](const TrackRow& f) { return holds(wanted, f.id); }) != nullptr))
            block.push_back(r.id);
    return block;
}

std::optional<std::vector<TrackRow>> planTrackOrder(const std::vector<TrackRow>& rows,
                                                    const std::vector<TrackId>& order,
                                                    const std::vector<TrackId>& moved) {
    Rows next;
    IdSet seen;
    for (const auto id : order) {
        const int at = rowIndexOf(rows, id);
        if (at < 0 || rowAt(rows, at).kind == TrackKind::Automation || !seen.insert(id.value).second)
            return std::nullopt;
        next.push_back(rowAt(rows, at));
    }
    if (static_cast<int>(next.size()) != countWithoutAutomation(rows))
        return std::nullopt;
    const int count = static_cast<int>(next.size());

    const auto travelling = idSetOf(movedBlock(rows, moved));
    const auto roots = movedRoots(rows, moved);
    std::vector<TrackId> parents; // worked out against the rows that stay, before any root changes
    for (const auto root : roots) {
        const int at = rowIndexOf(next, root);
        const auto held =
            std::count_if(rows.begin(), rows.end(), [&](const TrackRow& r) { return isInsideFolder(rows, r, root); });
        if (blockEndOf(next, at) != at + 1 + static_cast<int>(held))
            return std::nullopt;
        const TrackRow *above = nullptr, *below = nullptr;
        for (int i = at - 1; i >= 0 && above == nullptr; --i)
            if (!holds(travelling, rowAt(next, i).id))
                above = &rowAt(next, i);
        for (int i = at + 1; i < count && below == nullptr; ++i)
            if (!holds(travelling, rowAt(next, i).id))
                below = &rowAt(next, i);
        parents.push_back(sharedFolder(next, above, below));
    }
    for (std::size_t i = 0; i < roots.size(); ++i)
        next[static_cast<std::size_t>(rowIndexOf(next, roots[i]))].folder = parents[i];
    for (const auto& r : rows)
        if (r.kind == TrackKind::Automation)
            next.push_back(r);
    settleTrackRows(next);
    return next;
}

std::optional<std::vector<TrackRow>> planTrackPlacement(const std::vector<TrackRow>& rows,
                                                        const std::vector<TrackId>& moved, TrackSpot spot) {
    const auto roots = movedRoots(rows, moved);
    const auto block = idSetOf(movedBlock(rows, moved));
    const int parentAt = rowIndexOf(rows, spot.parent);
    const bool goodParent =
        !spot.parent.isValid() ||
        (parentAt >= 0 && rowAt(rows, parentAt).kind == TrackKind::Folder && !holds(block, spot.parent));
    if (roots.empty() || !goodParent)
        return std::nullopt;

    Rows rest;
    for (const auto& r : rows)
        if (!holds(block, r.id))
            rest.push_back(r);
    int at = rowIndexOf(rest, spot.before);
    if (at < 0 || rowAt(rest, at).folder != spot.parent)
        at = spot.parent.isValid() ? blockEndOf(rest, rowIndexOf(rest, spot.parent)) : countWithoutAutomation(rest);
    auto next = withBlockAt(rows, block, std::nullopt, at);
    for (const auto root : roots)
        next[static_cast<std::size_t>(rowIndexOf(next, root))].folder = spot.parent;
    return next;
}

std::optional<std::vector<TrackRow>> planTrackStep(const std::vector<TrackRow>& rows, const std::vector<TrackId>& moved,
                                                   int direction, bool pastTracks) {
    auto roots = movedRoots(rows, moved);
    const auto moving = idSetOf(roots);
    if (direction > 0) // the row in front goes first, so a run keeps its order
        std::reverse(roots.begin(), roots.end());
    Rows current = rows;
    bool changed = false;
    for (const auto root : roots) {
        Rows next = current;
        bool arrived = false;
        while (!arrived) {
            const auto spot = neighbouringSpot(next, root, moving, direction);
            auto stepped = spot ? planTrackPlacement(next, {root}, *spot) : std::nullopt;
            if (!stepped)
                break;
            next = std::move(*stepped);
            arrived = !pastTracks || tracksAbove(next, root) != tracksAbove(current, root);
        }
        if (arrived) {
            current = std::move(next);
            changed = true;
        }
    }
    return changed ? std::optional<Rows>(std::move(current)) : std::nullopt;
}

std::optional<std::vector<TrackRow>> planTrackGroup(const std::vector<TrackRow>& rows,
                                                    const std::vector<TrackId>& members, TrackId folder) {
    const auto roots = movedRoots(rows, members);
    if (roots.empty())
        return std::nullopt;
    const auto block = idSetOf(movedBlock(rows, members));
    const int first = rowIndexOf(rows, roots.front());
    const TrackId shared = rowAt(rows, first).folder;
    const bool sameFolder = std::all_of(roots.begin(), roots.end(),
                                        [&](TrackId id) { return rowAt(rows, rowIndexOf(rows, id)).folder == shared; });
    int slot = first;
    if (!sameFolder)
        if (const auto* outermost =
                findAncestor(rows, rowAt(rows, first), [](const TrackRow& f) { return !f.folder.isValid(); }))
            slot = blockEndOf(rows, rowIndexOf(rows, outermost->id));
    int at = 0;
    for (int i = 0; i < slot; ++i)
        at += holds(block, rowAt(rows, i).id) ? 0 : 1;
    const TrackRow head{folder, TrackKind::Folder, sameFolder ? shared : TrackId{}, false};
    auto next = withBlockAt(rows, block, head, at);
    for (const auto root : roots)
        next[static_cast<std::size_t>(rowIndexOf(next, root))].folder = folder;
    return next;
}

} // namespace synth
