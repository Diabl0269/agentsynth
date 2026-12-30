#pragma once

#include <vector>

namespace synth::chipflow {

// Where the chips above the request field go: they wrap like words, each as wide as its own words (never wider than a
// row), over at most kMaxRows rows. When they do not fit, the longest give way down to `minWidth`; when even that is
// not enough, the last ones are left out and counted by one "+n" (at the end, or before chip
// `moreBefore`); the chips marked `early` are left out before any other. A chip that must always
// show (a point: its number is drawn on the project) is never left out: the rows grow past kMaxRows for those.

constexpr int kMaxRows = 2;

/** One chip's place; not shown when it is counted in "+n" instead. */
struct Slot {
    bool shown = false;
    int row = 0, x = 0, width = 0;
};

struct Plan {
    std::vector<Slot> slots; // one per chip, in order
    int rows = 0;            // rows used, 0 with no chip
    int hidden = 0;          // chips counted in "+n"
    int moreRow = 0, moreX = 0;
};

/** Lays out chips of the given own widths in rows `rowWidth` wide, `gap` apart; `always` marks the chips never left out
 *  (a missing entry: may be). */
Plan plan(const std::vector<int>& preferred, int rowWidth, int gap, int minWidth, int moreWidth,
          const std::vector<bool>& always = {}, int moreBefore = -1, const std::vector<bool>& early = {});

} // namespace synth::chipflow
