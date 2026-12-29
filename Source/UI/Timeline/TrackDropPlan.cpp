// TrackDropPlan.cpp: the order a track-row drag gives the list, and the folder it lands in (TrackDropPlan.h).
#include "TrackDropPlan.h"
#include <algorithm>

namespace synth::ui {

namespace {
using Ids = std::vector<synth::TrackId>;

bool holdsId(const Ids& ids, synth::TrackId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// The rows on screen after dropping everything carried as one block (in its current order) where the dragged row lands:
// among the rows that stay, the block sits where the dragged row would sit with them alone.
Ids shownAfterDrop(const TrackDrag& drag, int insertion) {
    Ids rest; // without the dragged row, where `insertion` is an index
    for (int i = 0; i < static_cast<int>(drag.shown.size()); ++i)
        if (i != drag.dragged)
            rest.push_back(drag.shown[static_cast<size_t>(i)]);
    Ids result, block, after;
    for (int i = 0; i < static_cast<int>(rest.size()); ++i)
        if (!holdsId(drag.carried, rest[static_cast<size_t>(i)]))
            (i < insertion ? result : after).push_back(rest[static_cast<size_t>(i)]);
    for (const auto id : drag.shown)
        if (holdsId(drag.carried, id))
            block.push_back(id);
    result.insert(result.end(), block.begin(), block.end());
    result.insert(result.end(), after.begin(), after.end());
    return result;
}

// Every track, in the order of the rows on screen: a folder row is followed by the tracks inside it that have no place
// of their own there (folded away, or carried along with it), in their old order.
Ids widenToAllTracks(const std::vector<synth::TrackRow>& rows, const Ids& shown) {
    Ids all;
    for (const auto id : shown) {
        all.push_back(id);
        for (const auto& row : rows) {
            if (holdsId(shown, row.id))
                continue;
            const auto* nearest = synth::findAncestor(
                rows, row, [&shown](const synth::TrackRow& folder) { return holdsId(shown, folder.id); });
            if (nearest != nullptr && nearest->id == id)
                all.push_back(row.id);
        }
    }
    return all;
}
} // namespace

TrackDrop planTrackDrop(const TrackDrag& drag, int insertion, synth::TrackId onto) {
    TrackDrop drop;
    const auto describe = [&](const std::vector<synth::TrackRow>& rows) {
        const int at = synth::rowIndexOf(rows, drag.shown[static_cast<size_t>(drag.dragged)]);
        if (at < 0)
            return;
        drop.folder = rows[static_cast<size_t>(at)].folder;
        drop.depth = synth::folderDepthOf(rows, rows[static_cast<size_t>(at)]);
    };
    if (drag.dragged < 0 || drag.dragged >= static_cast<int>(drag.shown.size()))
        return drop;
    describe(drag.rows);

    std::optional<std::vector<synth::TrackRow>> plan;
    if (onto.isValid()) {
        plan = synth::planTrackPlacement(drag.rows, drag.carried, {onto, {}});
    } else if (const auto shown = shownAfterDrop(drag, insertion); shown != drag.shown) { // else back in its own place
        drop.order = widenToAllTracks(drag.rows, shown);
        plan = synth::planTrackOrder(drag.rows, drop.order, drag.carried);
    }
    if (!plan)
        return drop;
    drop.onto = onto;
    drop.changes = !std::equal(plan->begin(), plan->end(), drag.rows.begin(), drag.rows.end(),
                               [](const auto& a, const auto& b) { return a.id == b.id && a.folder == b.folder; });
    describe(*plan);
    return drop;
}

} // namespace synth::ui
