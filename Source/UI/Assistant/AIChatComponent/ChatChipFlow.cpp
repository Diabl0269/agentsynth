#include "ChatChipFlow.h"
#include <algorithm>

namespace synth::chipflow {

namespace {

struct Sizes {
    const std::vector<int>& preferred;
    int rowWidth, gap, moreWidth;
    int own(size_t i) const { return std::min(preferred[i], rowWidth); }
};

// The first `shown` chips, none wider than `cap`, placed left to right; "+n" follows them when some are left out.
Plan place(const Sizes& sizes, int shown, int cap) {
    Plan out;
    out.slots.resize(sizes.preferred.size());
    out.hidden = (int)sizes.preferred.size() - shown;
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
    for (int i = 0; i < shown; ++i) {
        const int width = std::min(sizes.own((size_t)i), cap);
        const int at = next(width);
        out.slots[(size_t)i] = {true, row, at, width};
    }
    if (out.hidden > 0) {
        out.moreX = next(sizes.moreWidth);
        out.moreRow = row;
    }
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
        int x = 0;
        for (const auto i : onRow) {
            plan.slots[i].x = x;
            x += plan.slots[i].width + sizes.gap;
        }
        if (plan.hidden > 0 && plan.moreRow == row)
            plan.moreX = x;
    }
}

} // namespace

Plan plan(const std::vector<int>& preferred, int rowWidth, int gap, int minWidth, int moreWidth) {
    const Sizes sizes{preferred, std::max(1, rowWidth), gap, moreWidth};
    const int count = (int)preferred.size();
    const int narrowest = std::min(minWidth, sizes.rowWidth);
    const auto fits = [&](int shown, int cap) { return place(sizes, shown, cap).rows <= kMaxRows; };

    if (fits(count, sizes.rowWidth))
        return place(sizes, count, sizes.rowWidth);

    int shown = count;
    while (shown > 1 && !fits(shown, narrowest))
        --shown;
    // The widest cap that still fits: a narrower chip never needs more rows.
    int low = narrowest, high = sizes.rowWidth;
    while (low < high) {
        const int mid = (low + high + 1) / 2;
        if (fits(shown, mid))
            low = mid;
        else
            high = mid - 1;
    }
    auto out = place(sizes, shown, low);
    growCutChips(out, sizes);
    return out;
}

} // namespace synth::chipflow
