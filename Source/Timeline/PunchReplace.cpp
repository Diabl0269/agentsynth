#include "Timeline/PunchReplace.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

#include <vector>

namespace synth {

bool clearRangeForPunch(TimelineDoc& doc, TrackId track, double startBeat, double endBeat, double secondsPerBeat) {
    const auto* owner = doc.getTrack(track);
    if (owner == nullptr)
        return false;

    bool changed = false;
    std::vector<int> touched;
    for (const auto& set : owner->takeSets)
        if (set.startBeat() < endBeat && set.endBeat() > startBeat)
            touched.push_back(set.id);
    for (const int id : touched)
        changed |= keepTakeComposite(doc, track, id);

    changed |= doc.deleteRange({track}, startBeat, endBeat, false, secondsPerBeat);
    return changed;
}

} // namespace synth
