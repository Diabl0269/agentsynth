#include "UI/Timeline/TimelineRowLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace synth::ui {

TimelineRowLayout::TimelineRowLayout(int trackCount, int clipRowHeight, const std::vector<int>& extraBelow,
                                     const std::vector<int>& rowHeightOverride,
                                     const std::vector<std::vector<LaneSlot>>& laneHeights)
    : trackCount_(std::max(0, trackCount))
    , rowHeight_(std::max(0, clipRowHeight)) {
    extras_.assign((size_t)trackCount_, 0);
    for (size_t i = 0; i < extras_.size() && i < extraBelow.size(); ++i)
        extras_[i] = std::max(0, extraBelow[i]);
    heights_.assign((size_t)trackCount_, rowHeight_);
    for (size_t i = 0; i < heights_.size() && i < rowHeightOverride.size(); ++i)
        if (rowHeightOverride[i] != 0) // positive: its own height; negative: hidden in a folded folder (no height)
            heights_[i] = std::max(0, rowHeightOverride[i]);
    tops_.reserve((size_t)trackCount_ + 1);
    int top = 0;
    for (int i = 0; i < trackCount_; ++i) {
        tops_.push_back(top);
        top += heights_[(size_t)i] + extras_[(size_t)i];
    }
    tops_.push_back(top);
    laneHeights_ = laneHeights;
    laneHeights_.resize((size_t)trackCount_);
    for (int i = 0; i < trackCount_; ++i)
        for (int lane = -1; lane < laneCount(i); ++lane)
            rows_.push_back({i, lane});
}

int TimelineRowLayout::laneCount(int trackIndex) const noexcept {
    return juce::isPositiveAndBelow(trackIndex, trackCount_) ? (int)laneHeights_[(size_t)trackIndex].size() : 0;
}

int TimelineRowLayout::rowTop(RowRef row) const noexcept {
    int top = trackTop(row.track);
    if (!row.isLane())
        return top;
    top += trackRowHeight(row.track);
    const int count = laneCount(row.track);
    for (int i = 0; i < std::min(row.lane, count); ++i)
        top += laneHeights_[(size_t)row.track][(size_t)i].total();
    if (row.lane < count) {
        const auto& slot = laneHeights_[(size_t)row.track][(size_t)row.lane];
        top += slot.gapAbove + slot.offset;
    }
    return top;
}

int TimelineRowLayout::rowHeight(RowRef row) const noexcept {
    if (!row.isLane())
        return trackRowHeight(row.track);
    return row.lane < laneCount(row.track) ? laneHeights_[(size_t)row.track][(size_t)row.lane].height : 0;
}

int TimelineRowLayout::indexOfRow(RowRef row) const noexcept {
    const auto it = std::find(rows_.begin(), rows_.end(), row);
    return it == rows_.end() ? -1 : (int)(it - rows_.begin());
}

int TimelineRowLayout::trackRowHeight(int trackIndex) const noexcept {
    return juce::isPositiveAndBelow(trackIndex, trackCount_) ? heights_[(size_t)trackIndex] : rowHeight_;
}

int TimelineRowLayout::trackTop(int trackIndex) const noexcept {
    if (trackIndex < 0)
        return trackIndex * rowHeight_;
    if (trackIndex < trackCount_)
        return tops_[(size_t)trackIndex];
    return totalHeight() + (trackIndex - trackCount_) * rowHeight_;
}

int TimelineRowLayout::trackExtraHeight(int trackIndex) const noexcept {
    return juce::isPositiveAndBelow(trackIndex, trackCount_) ? extras_[(size_t)trackIndex] : 0;
}

juce::Range<int> TimelineRowLayout::trackSpan(int trackIndex) const noexcept {
    const int top = trackTop(trackIndex);
    return {top, top + trackRowHeight(trackIndex) + trackExtraHeight(trackIndex)};
}

TimelineRowLayout::Hit TimelineRowLayout::hitAtY(int y) const noexcept {
    if (y < 0 || y >= totalHeight() || rowHeight_ <= 0)
        return {};
    // First top strictly greater than y, minus one, is the track whose span holds y.
    const auto it = std::upper_bound(tops_.begin(), tops_.begin() + trackCount_, y);
    const int index = (int)(it - tops_.begin()) - 1;
    int into = y - tops_[(size_t)index] - heights_[(size_t)index];
    Hit hit{index, into < 0};
    for (int lane = 0; into >= 0 && lane < laneCount(index); ++lane) {
        into -= laneHeights_[(size_t)index][(size_t)lane].total();
        if (into < 0)
            hit.lane = lane;
    }
    return hit;
}

int TimelineRowLayout::rowIndexNearestTop(int fromIndex, int dy) const noexcept {
    const int count = (int)rows_.size();
    if (!juce::isPositiveAndBelow(fromIndex, count))
        return -1;
    if (dy == 0)
        return fromIndex;
    const long target = (long)rowTop(rows_[(size_t)fromIndex]) + dy;
    const auto topOf = [&](int index) {
        return (long)(juce::isPositiveAndBelow(index, count) ? rowTop(rows_[(size_t)index])
                                                             : trackTop(index < 0 ? -1 : trackCount_));
    };
    // Candidates include the virtual rows just outside the list so a drag nearer to "off the end"
    // than to the last row reports "none" rather than clamping onto an edge row.
    int best = -1;
    long bestDistance = std::labs(topOf(-1) - target);
    for (int i = 0; i <= count; ++i) {
        const long distance = std::labs(topOf(i) - target);
        // A tie goes further along the drag direction: later rows when dragging down, earlier up.
        if (distance < bestDistance || (distance == bestDistance && dy > 0)) {
            best = i;
            bestDistance = distance;
        }
    }
    return best < count ? best : -1;
}

// A zoom rescales clip rows and lane rows by the same factor but leaves fixed-height rows (the
// Automation section row) alone, so a single ratio applied to the whole content would let the
// anchor drift by the fixed rows above it. Mapping per track, per part, keeps it exact.
double TimelineRowLayout::mapContentY(const TimelineRowLayout& from, const TimelineRowLayout& to, double y) noexcept {
    if (y < 0.0)
        return y;
    const auto hit = from.hitAtY((int)std::floor(y));
    if (hit.trackIndex < 0 || hit.trackIndex >= to.trackCount())
        return (double)to.totalHeight() + (y - (double)from.totalHeight());
    const int i = hit.trackIndex;
    const double offset = y - (double)from.trackTop(i);
    const double fromRow = (double)from.trackRowHeight(i);
    const double toRow = (double)to.trackRowHeight(i);
    if (hit.inClipRow)
        return (double)to.trackTop(i) + (fromRow > 0.0 ? offset * toRow / fromRow : 0.0);
    const double fromExtra = (double)from.trackExtraHeight(i);
    const double toExtra = (double)to.trackExtraHeight(i);
    const double intoExtra = offset - fromRow;
    return (double)to.trackTop(i) + toRow + (fromExtra > 0.0 ? intoExtra * toExtra / fromExtra : 0.0);
}

} // namespace synth::ui
