#include "Timeline/PunchReplace.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace synth {

bool clearRangeForPunch(TimelineDoc& doc, TrackId track, double startBeat, double endBeat, double secondsPerBeat) {
    const auto* owner = doc.getTrack(track);
    if (owner == nullptr)
        return false;

    // The take lanes are left alone: a take is still there to pick again after the punch replaced what played.
    return doc.deleteRange({track}, startBeat, endBeat, false, secondsPerBeat);
}

} // namespace synth
