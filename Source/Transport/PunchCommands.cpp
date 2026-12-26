#include "Transport/PunchCommands.h"
#include "Transport/TempoMap.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr double kWholeBeat = 1.0e-6;

// "3" for the first beat of bar 3, "3.2" for the second.
juce::String barBeatText(double beat, const TempoMapData& map) {
    const auto bar = map.barAtBeat(beat);
    const double into = beat - map.beatOfBar(bar);
    juce::String text(bar + 1);
    if (into > kWholeBeat)
        text << "." << juce::String(1 + (int)std::floor(into + kWholeBeat));
    return text;
}

PunchEdit refused(const TransportDoc& doc, const juce::String& why) { return {doc, why, false}; }

PunchEdit setRange(const TransportDoc& doc, double start, double end, bool on, const juce::String& lead,
                   const TempoMapData& map) {
    PunchEdit edit{doc, {}, false};
    edit.after.punchStartBeat = start;
    edit.after.punchEndBeat = end;
    edit.after.punchEnabled = on;
    edit.changed = edit.after != doc;
    edit.message = lead + describePunchRange(start, end, map);
    return edit;
}
} // namespace

juce::String describePunchRange(double startBeat, double endBeat, const TempoMapData& map) {
    // The end is the first beat NOT recorded, so a range of whole bars reads as the bars it holds ("bars 3 to 4").
    const double lastBeat = std::max(startBeat, endBeat - kWholeBeat);
    const auto first = barBeatText(startBeat, map);
    const auto last = barBeatText(lastBeat, map);
    const bool wholeBars = std::abs(startBeat - map.beatOfBar(map.barAtBeat(startBeat))) < kWholeBeat &&
                           std::abs(endBeat - map.beatOfBar(map.barAtBeat(endBeat))) < kWholeBeat;
    if (wholeBars) {
        const auto lastBar = juce::String(map.barAtBeat(lastBeat) + 1);
        return first == lastBar ? "bar " + first : "bars " + first + " to " + lastBar;
    }
    return first + " to " + barBeatText(endBeat, map);
}

PunchEdit togglePunch(const TransportDoc& doc, const PunchSelection& selection, double playheadBeat,
                      const TempoMapData& map) {
    if (doc.punching()) {
        auto off = setRange(doc, doc.punchStartBeat, doc.punchEndBeat, false, "Punch off (was ", map);
        off.message += ")";
        return off;
    }
    if (doc.hasPunchRange())
        return setRange(doc, doc.punchStartBeat, doc.punchEndBeat, true, "Punch on: ", map);

    // No range yet: the loop (while looping), else what is selected, else the bar under the playhead.
    if (doc.loopEnabled && doc.loopEndBeat - doc.loopStartBeat >= kMinPunchLengthBeats)
        return setRange(doc, doc.loopStartBeat, doc.loopEndBeat, true, "Punch on, from the loop: ", map);
    if (selection && selection->second - selection->first >= kMinPunchLengthBeats)
        return setRange(doc, selection->first, selection->second, true, "Punch on, from the selection: ", map);
    const auto bar = map.barAtBeat(std::max(0.0, playheadBeat));
    return setRange(doc, map.beatOfBar(bar), map.beatOfBar(bar + 1), true,
                    "Punch on, from the bar at the playhead: ", map);
}

PunchEdit punchToLoop(const TransportDoc& doc, const TempoMapData& map) {
    if (!(doc.loopEndBeat - doc.loopStartBeat >= kMinPunchLengthBeats))
        return refused(doc, "Set a loop first, then the punch range can follow it");
    return setRange(doc, doc.loopStartBeat, doc.loopEndBeat, true, "Punch range set to the loop: ", map);
}

PunchEdit punchToSelection(const TransportDoc& doc, const PunchSelection& selection, const TempoMapData& map) {
    if (!selection || !(selection->second - selection->first >= kMinPunchLengthBeats))
        return refused(doc, "Select a range or some clips first, then the punch range can follow them");
    return setRange(doc, selection->first, selection->second, true, "Punch range set to the selection: ", map);
}

PunchEdit clearPunch(const TransportDoc& doc) {
    if (!doc.hasPunchRange())
        return refused(doc, "There is no punch range to clear");
    PunchEdit edit{doc, "Punch range cleared", true};
    edit.after.punchStartBeat = 0.0;
    edit.after.punchEndBeat = 0.0;
    edit.after.punchEnabled = false;
    return edit;
}

} // namespace synth
