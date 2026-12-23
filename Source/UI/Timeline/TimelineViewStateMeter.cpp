// TimelineViewState's snapping when the time signature changes along the song.

#include "TimelineViewState.h"

#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

bool TimelineViewState::barsVary() const noexcept { return meter != nullptr && meter->hasMeterChanges(); }

double TimelineViewState::onBarGrid(double beat, double offset) const noexcept {
    const auto bar = meter->barAtBeat(beat);
    const double start = meter->beatOfBar(bar);
    const double length = meter->segmentAtBar(bar).beatsPerBar();
    long long num = 0;
    long long den = 1;
    const double step = exactStep(snap, num, den) ? (double)num / (double)den : length;
    return start + std::min(length, std::floor((beat - start) / step + offset) * step);
}

} // namespace synth::ui
