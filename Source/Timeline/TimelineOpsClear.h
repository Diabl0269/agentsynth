#pragma once

// Reads, describes and applies the timelineOps `clearRange` op: removes the clips of a span so a "replace this
// section" answer can clear the old music before placing the new. Split out of TimelineOps.cpp by concern (that
// file is at its size cap). It needs no host, so it runs inside the batch's one undo step. Errors carry no
// "timelineOps[i] (op): " prefix; the caller adds it.

#include "TimelineDoc/TimelineTypes.h"
#include <juce_core/juce_core.h>

namespace synth {

class TempoMapData;
class TimelineDoc;

/** Reads a `clearRange` op ("startBeat" and "endBeat" in 0..kMaxPpqUntrusted with end after start, and an optional
 *  "tracks" array of exact MIDI track names; no "tracks" means every MIDI track), then removes what those tracks hold
 *  in [startBeat, endBeat) with `TimelineDoc::deleteRange` (no ripple): a clip crossing an edge is cut and its part
 *  outside the span stays. A span with nothing in it is fine. A name that matches no track, several tracks or a
 *  non-MIDI track is refused, and so is an unknown field. Sets `preview` to the phrase for the plan text, e.g.
 *  `clears bars 9-16 on 3 tracks (Bass, Pad, Lead), removing 5 clips`. Returns empty on success, else the failure
 *  text. */
juce::String runClearRangeOp(juce::DynamicObject& op, TimelineDoc& doc, juce::String& preview,
                             const TempoMapData* meter = nullptr);

/** Makes a copied track ready for new notes: its clips go and it is not muted; its automation stays. False when `track`
 *  is not in `doc`. */
bool emptyCopiedTrack(TimelineDoc& doc, TrackId track);

} // namespace synth
