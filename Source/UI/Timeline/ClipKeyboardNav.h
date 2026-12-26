#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <vector>

// Pure clip-to-clip navigation for the timeline's keyboard mode. No components and no view state:
// every function reads clips and answers with a ClipId, invalid when there is nowhere to go. A row's
// clips are a track's own or one take lane's.
namespace synth::ui::clipnav {

using Clips = std::vector<synth::Clip>;

/** The first clip starting at or after `beat`, else the row's first clip, else invalid. */
synth::ClipId firstClipFrom(const Clips& row, double beat);

/** The clip before (direction < 0) or after (direction > 0) `id` in its own row, in start order.
 *  Invalid at either end or when `id` is not in the row. */
synth::ClipId adjacentInRow(const Clips& row, synth::ClipId id, int direction);

/** The clip nearest in start time to `id` in the closest of `rows` (top to bottom) above (direction < 0)
 *  or below (direction > 0) its own that has any clips; ties go to the earlier clip. Rows without
 *  clips are skipped. Invalid when no such row exists. */
synth::ClipId nearestInAdjacentRow(const std::vector<const Clips*>& rows, synth::ClipId id, int direction);

} // namespace synth::ui::clipnav
