#pragma once

#include "Transport/TransportDoc.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <utility>

namespace synth {

class TempoMapData;

/**
 * @brief The four punch commands (Toggle Punch, Set Punch Range to Loop / Selection, Clear Punch Range) as pure
 * functions of the transport document, so the key, the command palette and the menu share one rule and a test needs no
 * window (docs/timeline/punch.md).
 *
 * Each returns the document to apply (`after`), what to tell the user (`message`: the status-bar and toast line, which
 * also names why nothing happened) and whether anything changed. The caller applies `after` with
 * `TransportService::setPunch` and the existing transport undo poll records it as one step.
 */
struct PunchEdit {
    TransportDoc after;
    juce::String message;
    bool changed = false;
};

/** What Set Punch Range to Selection reads: the live range, else the selected clips' span (absolute beats). */
using PunchSelection = std::optional<std::pair<double, double>>;

/** Toggle: switches punch off, or on. Switching on with no range seeds one: the loop while looping is on, else the
 *  selection, else the bar under `playheadBeat`, and says which. */
PunchEdit togglePunch(const TransportDoc& doc, const PunchSelection& selection, double playheadBeat,
                      const TempoMapData& map);
/** Sets the range to the loop locators and switches punch on; refuses (and says so) with no loop range. */
PunchEdit punchToLoop(const TransportDoc& doc, const TempoMapData& map);
/** Sets the range to the selection and switches punch on; refuses (and says so) with nothing selected. */
PunchEdit punchToSelection(const TransportDoc& doc, const PunchSelection& selection, const TempoMapData& map);
/** Forgets the range (and so switches punch off); says so when there was none. */
PunchEdit clearPunch(const TransportDoc& doc);

/** "bars 3 to 5" for a range: the bar.beat of its start and of its end, whole bars shown as just the bar. */
juce::String describePunchRange(double startBeat, double endBeat, const TempoMapData& map);

} // namespace synth
