// ReturnedIds.h -- which items an undo or redo brought back: the ids a surface holds now that it did not hold at the
// last sync. A surface that selects what an undo returns (a piano-roll note, a drum step, a clip, a track) diffs its
// last-seen ids against the restored ones with this, only when its RestoreWatch says the sync is a restore, so a paste,
// a duplicate or another view's edit never takes the selection. Message thread only.
#pragma once

#include <algorithm>
#include <vector>

namespace synth::ui {

/** The ids of `now` that `before` does not hold, in `now`'s order. */
template <class Id>
std::vector<Id> returnedIds(const std::vector<Id>& before, const std::vector<Id>& now) {
    std::vector<Id> returned;
    for (const auto& id : now)
        if (std::find(before.begin(), before.end(), id) == before.end())
            returned.push_back(id);
    return returned;
}

} // namespace synth::ui
