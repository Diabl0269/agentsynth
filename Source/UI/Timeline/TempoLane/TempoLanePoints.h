#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportDoc.h"
#include <optional>
#include <utility>
#include <vector>

// The tempo lane's points and the song's tempo, each made from the other: a point per tempo (bar 1's and every
// change that sets a bpm) at the beat it takes effect, and the curve of the segment into a change says how it arrives
// (Linear: a ramp, Hold: a jump there). See docs/timeline/tempo-lane.md.
namespace synth {
class TempoMapData;
}

namespace synth::ui {

/** True when two beats are the same place for a tempo change: less than half a tick apart. */
bool sameTempoBeat(double a, double b) noexcept;

/** The lane's points for `doc`, laid out by `map` (the map of `doc`). */
std::vector<synth::AutomationLane::Breakpoint> tempoLanePoints(const synth::TransportDoc& doc,
                                                               const synth::TempoMapData& map);

/** `current` with its tempo replaced by what `points` draw, each where it is to a tick (a later point on the same tick
 *  wins). The first point's tempo is bar 1's: moved in time it goes back to beat 0, deleted it hands bar 1 to the next
 *  point. Meter changes are kept. Nothing when the song has no room for them all. */
std::optional<synth::TransportDoc> tempoFromLanePoints(const std::vector<synth::AutomationLane::Breakpoint>& points,
                                                       const synth::TransportDoc& current,
                                                       const synth::TempoMapData& map);

/** The bpm range the lane shows for `doc`: 40 to 200, widened in steps of 20 to hold every tempo with room. */
std::pair<double, double> tempoLaneRange(const synth::TransportDoc& doc);

} // namespace synth::ui
