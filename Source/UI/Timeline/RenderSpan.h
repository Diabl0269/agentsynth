#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <memory>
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
    /** Kept by the host until the render has landed, failed or been cancelled; letting go of it says so. */
    std::shared_ptr<void> hold;
};

} // namespace synth::ui
