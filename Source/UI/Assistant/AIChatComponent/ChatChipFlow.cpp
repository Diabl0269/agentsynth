#include "ChatChipFlow.h"
#include <algorithm>

namespace synth::chipflow {

namespace {

struct Sizes {
    const std::vector<int>& preferred;
    int rowWidth, gap, moreWidth;
    int moreBefore = -1; // the chip "+n" goes in front of; -1: after them all
    int own(size_t i) const { return std::min(preferred[i], rowWidth); }
};

// The chips marked in `shown`, none wider than `cap`, placed left to right; "+n" follows them when some are left out.
Plan place(const Sizes& sizes, const std::vector<bool>& shown, int cap) {
    Plan out;
    out.slots.resize(sizes.preferred.size());
    out.hidden = (int)std::count(shown.begin(), shown.end(), false);
    int row = 0, x = 0;
    const auto next = [&](int width) {
        if (x > 0 && x + width > sizes.rowWidth) {
            ++row;
            x = 0;
        }
        const int at = x;
        x += width + sizes.gap;
        return at;
    };
    const auto placeMore = [&] {
        if (out.hidden > 0) {
            out.moreX = next(sizes.moreWidth);
            out.moreRow = row;
        }
    };
    for (size_t i = 0; i < shown.size(); ++i) {
        if ((int)i == sizes.moreBefore)
            placeMore();
        if (!shown[i])
            continue;
        const int width = std::min(sizes.own(i), cap);
        const int at = next(width);
        out.slots[i] = {true, row, at, width};
    }
    if (sizes.moreBefore < 0 || sizes.moreBefore >= (int)shown.size())
        placeMore();
    out.rows = sizes.preferred.empty() ? 0 : row + 1;
    return out;
}

// Gives each row's spare width back to its cut chips, the narrowest first.
void growCutChips(Plan& plan, const Sizes& sizes) {
    for (int row = 0; row < plan.rows; ++row) {
        std::vector<size_t> onRow;
        int used = plan.hidden > 0 && plan.moreRow == row ? sizes.moreWidth + sizes.gap : 0;
        for (size_t i = 0; i < plan.slots.size(); ++i)
            if (plan.slots[i].shown && plan.slots[i].row == row) {
                onRow.push_back(i);
                used += plan.slots[i].width + sizes.gap;
            }
        for (int spare = sizes.rowWidth - (used - sizes.gap); spare > 0; --spare) {
            size_t best = plan.slots.size();
            for (const auto i : onRow)
                if (plan.slots[i].width < sizes.own(i) &&
                    (best == plan.slots.size() || plan.slots[i].width < plan.slots[best].width))
                    best = i;
            if (best == plan.slots.size())
                break;
            ++plan.slots[best].width;
        }
        bool morePlaced = !(plan.hidden > 0 && plan.moreRow == row);
        int x = 0;
        const auto placeMore = [&] {
            plan.moreX = x;
            x += sizes.moreWidth + sizes.gap;
            morePlaced = true;
        };
        for (const auto i : onRow) {
            if (!morePlaced && sizes.moreBefore >= 0 && (int)i >= sizes.moreBefore)
                placeMore();
            plan.slots[i].x = x;
            x += plan.slots[i].width + sizes.gap;
        }
        if (!morePlaced)
            placeMore();
    }
}

// Which chips are drawn once every one is cut to `narrowest`, and in how many rows. The last chips give way first; one
// that must always show never does, and gets as many rows as those chips need.
struct Choice {
    std::vector<bool> shown;
    int rows = kMaxRows;
};
Choice choose(const Sizes& sizes, int narrowest, const std::vector<bool>& always, const std::vector<bool>& early) {
    const size_t count = sizes.preferred.size();
    const auto isAlways = [&](size_t i) { return i < always.size() && always[i]; };
    std::vector<bool> kept(count);
    int keptCount = 0;
    for (size_t i = 0; i < count; ++i) {
        kept[i] = isAlways(i);
        keptCount += kept[i] ? 1 : 0;
    }
    const auto rowsOf = [&](const std::vector<bool>& shown) { return place(sizes, shown, narrowest).rows; };

    std::vector<int> keptWidths;
    for (size_t i = 0; i < count; ++i)
        if (kept[i])
            keptWidths.push_back(sizes.preferred[i]);
    const Sizes keptSizes{keptWidths, sizes.rowWidth, sizes.gap, sizes.moreWidth};
    const int keptRows = place(keptSizes, std::vector<bool>(keptWidths.size(), true), narrowest).rows;

    Choice out{std::vector<bool>(count, true), std::max(kMaxRows, keptRows)};
    int left = (int)count;
    const auto isEarly = [&](size_t i) { return i < early.size() && early[i]; };
    for (const bool pass : {true, false})
        for (size_t i = count; i-- > 0 && left > std::max(1, keptCount) && rowsOf(out.shown) > out.rows;)
            if (!isAlways(i) && out.shown[i] && isEarly(i) == pass) {
                out.shown[i] = false;
                --left;
            }
    out.rows = std::max(out.rows, rowsOf(out.shown)); // the "+n" itself can need the next row
    return out;
}

} // namespace

Plan plan(const std::vector<int>& preferred, int rowWidth, int gap, int minWidth, int moreWidth,
          const std::vector<bool>& always, int moreBefore, const std::vector<bool>& early) {
    const Sizes sizes{preferred, std::max(1, rowWidth), gap, moreWidth, moreBefore};
    const int narrowest = std::min(minWidth, sizes.rowWidth);
    const std::vector<bool> all(preferred.size(), true);
    if (auto whole = place(sizes, all, sizes.rowWidth); whole.rows <= kMaxRows)
        return whole;

    const auto choice = choose(sizes, narrowest, always, early);
    // The widest cap that still fits: a narrower chip never needs more rows.
    int low = narrowest, high = sizes.rowWidth;
    while (low < high) {
        const int mid = (low + high + 1) / 2;
        if (place(sizes, choice.shown, mid).rows <= choice.rows)
            low = mid;
        else
            high = mid - 1;
    }
    auto out = place(sizes, choice.shown, low);
    growCutChips(out, sizes);
    return out;
}

} // namespace synth::chipflow
