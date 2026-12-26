#pragma once

#include "Timeline/TrackFolderNesting.h"
#include <vector>

// TrackDropPlan.h (docs/timeline/track-folders.md#dragging): where a drag of track rows would land if it were let go
// now. The preview (TrackDropPreview.h) draws this answer and the drop commits the same one, so what the drag shows is
// what it does. Pure: rows in, a plan out.
namespace synth::ui {

/** The rows a drag picked up, as they stood at the press. */
struct TrackDrag {
    std::vector<synth::TrackRow> rows;   // every track
    std::vector<synth::TrackId> shown;   // the rows on screen that have a place of their own, top to bottom
    std::vector<synth::TrackId> carried; // what the drag moves; a folder among them stands for its whole block
    int dragged = -1;                    // the row under the pointer, an index into `shown`
};

struct TrackDrop {
    std::vector<synth::TrackId> order; // every track, for TimelineDoc::setTrackOrder; not used when `onto` is valid
    synth::TrackId onto;               // a folder row the drop was made on: TimelineDoc::placeTracks at its end
    synth::TrackId folder;             // the folder the rows end up in; invalid at the top level
    int depth = 0;                     // how many folders hold them there
    bool changes = false;              // false: letting go here leaves everything as it is
};

/** Letting go with the dragged row at place `insertion` among `drag.shown`, or on the folder row `onto` when valid. */
TrackDrop planTrackDrop(const TrackDrag& drag, int insertion, synth::TrackId onto);

} // namespace synth::ui
