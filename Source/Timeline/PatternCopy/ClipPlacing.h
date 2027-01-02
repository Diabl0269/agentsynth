// Puts a drawn clip into a timeline: where it fits on a track, and every field through the document's own setters.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <vector>

namespace synth {

/** The first beat at or after `from` where `length` beats are free: `from` itself, or the end of a clip in the way. */
double freeStartAfter(const std::vector<Clip>& clips, double from, double length);

/** Adds `drawn` (its id and startBeat are ignored) to `row` at `startBeat`. Invalid when the document refuses it.
 *  Call inside the caller's undo step. */
ClipId addDrawnClip(TimelineDoc& doc, ClipRow row, double startBeat, const Clip& drawn);

} // namespace synth
