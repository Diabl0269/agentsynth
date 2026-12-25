#pragma once

#include "AudioClipEditorComponent.h"
#include "UI/Layout/FadeVisibility.h"

namespace synth::ui {

// The audio clip editor with the fade that cross-fades it against the clip lanes, held by TimelinePanelComponent behind
// one pointer so the panel's header includes neither.
struct AudioClipEditorHost {
    AudioClipEditorHost(TimelineClipLaneArea& lane, const TimelineViewState& timelineView)
        : editor(lane, timelineView) {}
    AudioClipEditorComponent editor;
    FadeVisibility fade{&editor};
};

} // namespace synth::ui
