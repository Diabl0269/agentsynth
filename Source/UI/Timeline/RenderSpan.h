#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <optional>

namespace synth::ui {

/** One track's stretch of time to render to an audio track: [startBeat, endBeat) on `track`. */
struct RenderSpan {
    synth::TrackId track;
    double startBeat = 0.0;
    double endBeat = 0.0;
    /** An existing Audio track to take the render, at `dropStartBeat`; unset adds a new track under the source. */
    std::optional<synth::TrackId> dropTrack;
    double dropStartBeat = 0.0;
};

} // namespace synth::ui
