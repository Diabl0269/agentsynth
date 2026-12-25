#pragma once

#include "Transport/TransportService.h"
#include <algorithm>

namespace synth::ui {

// The length of a bar in quarter-note beats under the song's own time signature (the one bar 1 starts with), 4 with no
// transport. The one place the timeline's snap and "one bar" widths read it from. Where a later change moves the bar
// lines, TimelineViewState::meter carries them.
inline double beatsPerBarFor(const synth::TransportService* transport) {
    if (transport == nullptr)
        return 4.0;
    const auto& state = transport->getDocumentState();
    const double beats = (double)state.timeSigNumerator * 4.0 / (double)std::max(1, state.timeSigDenominator);
    return beats > 0.0 ? beats : 4.0;
}

} // namespace synth::ui
