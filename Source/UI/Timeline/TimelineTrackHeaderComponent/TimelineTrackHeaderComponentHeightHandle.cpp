// Concern: the strip along a track header row's bottom edge that resizes the track (docs/timeline/tracks.md): its
// callbacks, its name for a screen reader and the tooltip that carries the height keys. The strip is placed in
// TimelineTrackHeaderComponentPaint.cpp.
#include "TimelineTrackHeaderComponent.h"
#include "TimelineTrackHeaderInternal.h"

namespace synth::ui {

using detail::kDecreaseHeightKey;
using detail::kIncreaseHeightKey;
using detail::kResetHeightKey;

// The strip along the row's bottom edge resizes this track only. Mouse-only (the row itself is the
// Tab stop); the keyboard path is the three height actions on the focused row and the menu items.
void TimelineTrackHeaderComponent::initHeightHandle() {
    heightHandle_.setComponentID("trackHeightHandle");
    heightHandle_.onDragStarted = [this] {
        if (onHeightDragStarted)
            onHeightDragStarted(trackId_);
    };
    heightHandle_.onDragged = [this](int delta) {
        if (onHeightDragged)
            onHeightDragged(trackId_, delta);
    };
    heightHandle_.onDragEnded = [this] {
        if (onHeightDragEnded)
            onHeightDragEnded(trackId_);
    };
    heightHandle_.onResetRequested = [this] {
        if (onHeightStepRequested)
            onHeightStepRequested(trackId_, 0);
    };
    addAndMakeVisible(heightHandle_);
    refreshHeightHandleText();
}

void TimelineTrackHeaderComponent::refreshHeightHandleText() {
    const auto* t = track();
    const juce::String name = t != nullptr ? t->name : juce::String("track");
    heightHandle_.setTitle("Resize " + name);
    heightHandle_.setTooltip("Drag to resize " + name + "; double-click for the default height. Keys on the track: " +
                             bindingText("timelineIncreaseTrackHeight", kIncreaseHeightKey) + " taller, " +
                             bindingText("timelineDecreaseTrackHeight", kDecreaseHeightKey) + " shorter, " +
                             bindingText("timelineResetTrackHeight", kResetHeightKey) + " default.");
}

} // namespace synth::ui
