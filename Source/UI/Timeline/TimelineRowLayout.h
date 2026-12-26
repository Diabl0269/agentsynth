#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace synth::ui {

/**
 * @brief One clip row on screen: a track's own row, or one of its open take lanes.
 *
 * Converts from a track index, so code that only knows tracks reads as before. A lane index equal
 * to the track's lane count is the empty row under the last lane.
 */
struct RowRef {
    RowRef() = default;
    RowRef(int trackIndex, int laneIndex = -1) noexcept // NOLINT(google-explicit-constructor)
        : track(trackIndex)
        , lane(laneIndex) {}

    int track = -1;
    int lane = -1;

    bool isValid() const noexcept { return track >= 0; }
    bool isLane() const noexcept { return lane >= 0; }
    bool operator==(const RowRef& other) const noexcept { return track == other.track && lane == other.lane; }
    bool operator!=(const RowRef& other) const noexcept { return !(*this == other); }
};

/** The place of one take lane row: its height, the room above it that a lane shrinking away still takes, and how far
 *  from its place it is drawn while the lanes are being reordered. */
struct LaneSlot {
    LaneSlot() = default;
    LaneSlot(int rowHeight, int gap = 0, int drawnOffset = 0) noexcept // NOLINT(google-explicit-constructor)
        : height(rowHeight)
        , gapAbove(gap)
        , offset(drawnOffset) {}

    int height = 0;
    int gapAbove = 0;
    int offset = 0;

    int total() const noexcept { return height + gapAbove; }
    LaneSlot scaledBy(float factor) const noexcept {
        const auto scaled = [factor](int px) { return (int)((float)px * factor); };
        return {scaled(height), scaled(gapAbove), scaled(offset)};
    }
    bool operator==(const LaneSlot& other) const noexcept {
        return height == other.height && gapAbove == other.gapAbove && offset == other.offset;
    }
};

/**
 * @brief The ONE place the timeline's vertical row geometry comes from.
 *
 * Every track owns a clip row of `trackRowHeight(i)` pixels (the shared zoom-scaled height unless
 * that track overrides it -- the Automation track's short section row), followed by an optional
 * "extra" area whose height is per track: its open take lanes first, then its automation lanes. The clip lane
 * (painting, hit tests, edit tools, range selection), the track-header column, the track reorder
 * drag, the scroll limit and the playhead overlay all read tops and spans from here, so none of them
 * can assume `index * rowHeight` and drift from another.
 *
 * Pure value type: built from numbers only (no LookAndFeel, no doc), cheap to rebuild, and every
 * y is in CONTENT coordinates (before the vertical scroll offset, which callers still apply).
 */
class TimelineRowLayout {
public:
    TimelineRowLayout() = default;

    /** @param trackCount number of tracks
     *  @param clipRowHeight the (already zoom-scaled) default height of a track's clip row
     *  @param extraBelow per-track extra height under the clip row; missing/negative entries are 0
     *  @param rowHeightOverride per-track clip-row height, px; missing/zero = clipRowHeight, negative = hidden (height
     * 0)
     *  @param laneHeights per-track heights of its take lane rows, top first; they are part of extraBelow, not added
     *         to it */
    TimelineRowLayout(int trackCount, int clipRowHeight, const std::vector<int>& extraBelow = {},
                      const std::vector<int>& rowHeightOverride = {},
                      const std::vector<std::vector<LaneSlot>>& laneHeights = {});

    struct Hit {
        int trackIndex = -1;    ///< -1 when y lies outside every track
        bool inClipRow = false; ///< false when y is in the track's extra area
        int lane = -1;          ///< the take lane row that holds y, or -1

        /** The clip row at y; invalid over automation lanes and outside every track. */
        RowRef row() const noexcept { return inClipRow || lane >= 0 ? RowRef(trackIndex, lane) : RowRef(); }
    };

    int trackCount() const noexcept { return trackCount_; }

    /** The default clip-row height (what a track without an override gets). */
    int trackRowHeight() const noexcept { return rowHeight_; }
    /** The clip-row height of one track (the default for an out-of-range index). */
    int trackRowHeight(int trackIndex) const noexcept;

    /** Top of the track's clip row. Indices past the last track continue at the uniform pitch, so a
     *  header list that briefly outnumbers the doc still lays out sanely. */
    int trackTop(int trackIndex) const noexcept;

    /** Height of the track's extra area (0 for none or an out-of-range index). */
    int trackExtraHeight(int trackIndex) const noexcept;

    /** Clip row plus extra area: the track's whole vertical slot. */
    juce::Range<int> trackSpan(int trackIndex) const noexcept;

    /** How many take lane rows are open under a track, the empty one included. */
    int laneCount(int trackIndex) const noexcept;
    /** Top and height of any clip row; a lane that is not open gives the bottom of its track's lanes, 0 high. */
    int rowTop(RowRef row) const noexcept;
    int rowHeight(RowRef row) const noexcept;

    /** Every clip row from top to bottom: each track, then its open lanes. With every lane shut the
     *  place of a row in this list is its track index. */
    const std::vector<RowRef>& rows() const noexcept { return rows_; }
    /** A row's place in `rows()`, or -1. */
    int indexOfRow(RowRef row) const noexcept;

    /** The track whose span contains `y`, and whether `y` is in its clip row. */
    Hit hitAtY(int y) const noexcept;
    int trackIndexAtY(int y) const noexcept { return hitAtY(y).trackIndex; }
    bool isInTrackRow(int y) const noexcept { return hitAtY(y).inClipRow; }

    /** Sum of every track's span. */
    int totalHeight() const noexcept { return tops_.empty() ? 0 : tops_.back(); }

    /** The place in `rows()` whose top is nearest `rowTop(rows()[fromIndex]) + dy`: what "dragged dy
     *  pixels down from this row" lands on. Exact ties go to the row further in the drag's direction.
     *  -1 when the pointer is nearer the virtual row above the first or below the last row. */
    int rowIndexNearestTop(int fromIndex, int dy) const noexcept;

    /** Where content y `y` of `from` lands in `to` (same tracks, rows resized): the same track at
     *  the same fraction of its clip row or extra area. What keeps a zoom anchor still. */
    static double mapContentY(const TimelineRowLayout& from, const TimelineRowLayout& to, double y) noexcept;

private:
    int trackCount_ = 0;
    int rowHeight_ = 0;
    std::vector<int> tops_; // trackCount_ + 1 prefix sums of the spans: tops_[i] = top of track i
    std::vector<int> extras_;
    std::vector<int> heights_;                       // per-track clip-row height
    std::vector<std::vector<LaneSlot>> laneHeights_; // per track, top lane first
    std::vector<RowRef> rows_;
};

/** One dragged clip's geometry before the drag. Every preview and commit reads this, never the running
 *  pointer position, so rounding never adds up from frame to frame; the row is kept for the same reason:
 *  one row step applies to every dragged clip. */
struct ClipDragOrigin {
    synth::ClipId id;
    double originalStart = 0.0;
    double lengthBeats = 0.0;
    RowRef row;
};

/** Where a clip rested at the last sync, so a restore can glide the clips it moved. */
struct ClipPlace {
    double start = 0.0;
    double length = 0.0;
    RowRef row;
    bool operator==(const ClipPlace&) const = default;
};

} // namespace synth::ui
