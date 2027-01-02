#pragma once

#include <optional>

namespace synth {

class TempoMapData;

/** The loop as it runs now; off when `on` is false. */
struct PunchLoop {
    bool on = false;
    double startBeat = 0.0;
    double endBeat = 0.0;
};

/** The stretch playback records next while punch is on (docs/timeline/punch.md#recording-by-playing): where the take
 *  begins, where it ends, and whether the loop wraps before it begins. */
struct PunchRoll {
    double entryBeat = 0.0;
    double outBeat = 0.0;
    bool afterWrap = false;
};

/** What a song playing from `beat` records of the punch range [inBeat, outBeat), in one pass of the loop; none when
 *  the playhead never gets there. From inside the range it begins at once only with `mayStartInside` (Play was pressed
 *  there); otherwise it waits for the next time the range comes round. */
std::optional<PunchRoll> punchRollFrom(double beat, const PunchLoop& loop, double inBeat, double outBeat,
                                       bool mayStartInside);

/** Seconds of playing from `beat` to the roll's entry; 0 or less once there. */
double secondsToPunchEntry(const PunchRoll& roll, double beat, const PunchLoop& loop, const TempoMapData& map);

} // namespace synth
