#include "Transport/PunchRoll.h"

#include "Transport/TempoMap.h"
#include <algorithm>

namespace synth {

// The loop only folds a playhead that is still before its end: one started past it plays on as if the loop were off.
// A take is one pass, so a range that runs past the loop's end is cut there.
std::optional<PunchRoll> punchRollFrom(double beat, const PunchLoop& loop, double inBeat, double outBeat,
                                       bool mayStartInside) {
    if (!(outBeat > inBeat))
        return std::nullopt;
    const bool folds = loop.on && loop.endBeat > loop.startBeat && beat < loop.endBeat;
    const double out = folds ? std::min(outBeat, loop.endBeat) : outBeat;
    if (beat < inBeat)
        return out > inBeat ? std::optional<PunchRoll>({inBeat, out, false}) : std::nullopt;
    if (beat < out && mayStartInside)
        return PunchRoll{beat, out, false};
    const double entry = std::max(inBeat, loop.startBeat);
    return folds && entry < out ? std::optional<PunchRoll>({entry, out, true}) : std::nullopt;
}

double secondsToPunchEntry(const PunchRoll& roll, double beat, const PunchLoop& loop, const TempoMapData& map) {
    const auto between = [&map](double from, double to) { return map.secondsFromBeat(to) - map.secondsFromBeat(from); };
    if (!roll.afterWrap)
        return between(beat, roll.entryBeat);
    return between(beat, loop.endBeat) + between(loop.startBeat, roll.entryBeat);
}

} // namespace synth
