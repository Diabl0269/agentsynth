#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"

namespace synth {

class TimelineDoc;

/**
 * @brief Clears a punch take's range on its track so the new clip replaces what was there (docs/timeline/punch.md).
 *
 * One edit inside the caller's undo step. A clip that crosses an edge of the range is cut there (the part outside the
 * range stays exactly as it was, audio keeps playing the same samples), a clip wholly inside goes, and a take set whose
 * span the range touches is kept as plain clips first (`keepTakeComposite`): its comp would otherwise be rebuilt over
 * the punched clip by the next swipe and bring the old take back. Audio and MIDI tracks alike; a track with nothing
 * under the range is left untouched. `secondsPerBeat` is the song's tempo at the take (the doc has none of its own).
 * Returns true when anything changed.
 */
bool clearRangeForPunch(TimelineDoc& doc, TrackId track, double startBeat, double endBeat, double secondsPerBeat);

} // namespace synth
