#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineRowLayout.h"

#include <optional>
#include <vector>

namespace synth::ui {

/** One clip row on screen with the clips it holds: a track's own row or an open take lane of it.
 *  Everything that walks "every clip on screen" walks these, so a take lane's clip is found, painted,
 *  dragged and selected by the code a track's clip is. Pointers are into the doc: never keep one. */
struct ClipRowView {
    RowRef ref;
    const synth::Track* track = nullptr;
    const synth::TakeLane* lane = nullptr; ///< null for a track's row and for the empty row under the last lane
    const std::vector<synth::Clip>* clips = nullptr;

    /** The row in the doc; the empty row under the last lane is `ClipRow::newLaneOf` until something lands on it. */
    synth::ClipRow docRow() const {
        if (!ref.isLane())
            return track->id;
        return lane != nullptr ? synth::ClipRow{track->id, lane->id} : synth::ClipRow::newLaneOf(track->id);
    }
};

/** Every clip row of `layout`, top to bottom, the hidden ones (height 0) included. */
std::vector<ClipRowView> clipRowsOf(const synth::TimelineDoc& doc, const TimelineRowLayout& layout);

/** Every row of the doc, open on screen or not: each track's, then its take lanes'. */
std::vector<ClipRowView> everyClipRowOf(const synth::TimelineDoc& doc);

/** The row at `ref`; nullopt when the doc no longer has it. */
std::optional<ClipRowView> clipRowAt(const synth::TimelineDoc& doc, RowRef ref);

/** The row `step` places further down `layout.rows()`; `from` itself when there is none. */
RowRef steppedRow(const TimelineRowLayout& layout, RowRef from, int step);

/** Where a doc row is on screen (a new lane: the empty row under the last one); an invalid ref when it does not exist.
 */
RowRef rowRefOf(const synth::TimelineDoc& doc, synth::ClipRow row);

/** Makes the lanes that `rows` only promised: one new lane per track, shared by every row that named it. */
void settleRows(synth::TimelineDoc& doc, std::vector<synth::ClipRow>& rows);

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
