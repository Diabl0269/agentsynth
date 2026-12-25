#pragma once

#include "Timeline/MidiControllers.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

// A MIDI clip's controller curves (mod wheel, expression, ...) and the pure edits every clip operation shares.
// Beats are clip-relative; a point's curve and tension describe the segment to the next one, exactly as an
// automation breakpoint's do, and a lane is flat before its first point and after its last.
namespace synth {

/** The lane for `controller`, or nullptr. `lanes` is sorted by controller. */
const CcLane* findCcLane(const std::vector<CcLane>& lanes, int controller) noexcept;

/** The value the curve has at `beat`; `points` non-empty. */
double evaluateCc(const std::vector<CcPoint>& points, double beat);

/** Sorted by beat with later duplicates winning, values clamped to 0..127; nullopt for a non-finite or negative beat,
 *  a non-finite value or tension, or an unknown curve. */
std::optional<std::vector<CcPoint>> normalisedCcPoints(std::vector<CcPoint> points);

/** Keeps [0, at): the part cut off leaves a point at `at` holding the curve's value there. */
std::vector<CcLane> ccBefore(const std::vector<CcLane>& lanes, double at);
/** Keeps what follows `at`, re-based to 0, with a point at 0 holding the curve's value there. */
std::vector<CcLane> ccAfter(const std::vector<CcLane>& lanes, double at);
/** Every beat moved by `delta` (>= 0). */
std::vector<CcLane> ccShifted(const std::vector<CcLane>& lanes, double delta);
/** Every beat scaled by `factor` (> 0). */
std::vector<CcLane> ccStretched(const std::vector<CcLane>& lanes, double factor);
/** `b` glued after `a`, `rebase` beats in, where `a` is `lengthA` long: each half keeps sounding as it did. */
std::vector<CcLane> ccJoined(const std::vector<CcLane>& a, const std::vector<CcLane>& b, double lengthA, double rebase);

} // namespace synth
