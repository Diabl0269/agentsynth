// TimelinePanelFollowMode.cpp
//
// Follow playhead's mode (Page or Smooth) and Smooth's pin point: the setters that persist and forward them, and the
// view move itself. The on/off flag and its persistence live in TimelinePanelLayout.cpp.

#include "TimelinePanelComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorViewport.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelineClipLaneArea/LiveMidiTakeLayer.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"

namespace synth::ui {

// The mode menu's choice and the playhead's frames both land here.
void TimelinePanelComponent::wireFollowPlayheadModes() {
    followPlayheadButton_.onModeChosen = [this](FollowMode mode) { setFollowMode(mode); };
    // Smooth follow rides the playhead's own display-rate frames; Page follow rides the 10 Hz poll in
    // updateFromTransport. A recording MIDI take's notes ride the same frames, after the view moved, so a held note
    // grows with the line (LiveMidiTakeLayer); the roll draws them too while its clip's track records.
    clipLaneArea_.getLiveMidiTakes().attachPianoRoll(&pianoRoll_);
    playhead_.onDrawnBeat = [this](double beat) {
        if (follow_.enabled && follow_.mode == FollowMode::Smooth && playhead_.isPlayheadFrameRunning())
            followViewToBeat(beat);
        clipLaneArea_.getLiveMidiTakes().refresh();
        automationLanes_.tickHands(); // after a stop too: the poll draws the line once more
    };
}

// Smooth moves the view on every frame so the cursor stays at its pin; Page defers to the cursor glide's page flip.
void TimelinePanelComponent::followViewToBeat(double beat) {
    if (clipEditorOpen() || clipLaneArea_.isDragInProgress() || viewState_.pixelsPerBeat <= 0.0)
        return;
    if (follow_.mode == FollowMode::Page) {
        pageViewToShowBeat(beat);
        return;
    }
    const double visibleBeats = (double)gridLanesBounds_.getWidth() / viewState_.pixelsPerBeat;
    // The origin lands on a whole pixel, so every grid line and clip edge steps by the same whole number of pixels per
    // frame instead of rounding separately off a fractional origin (which made them shake while the view scrolled).
    const double origin = snapOriginToWholePixels(
        followViewOrigin(FollowMode::Smooth, follow_.pointPercent, beat, viewState_.firstVisibleBeat, visibleBeats),
        viewState_.pixelsPerBeat);
    // Landing on the pixel the view already sits on is no visible move: an unmoved view repaints nothing.
    if (std::abs(origin - viewState_.firstVisibleBeat) * viewState_.pixelsPerBeat < 0.5)
        return;
    viewState_.firstVisibleBeat = origin;
    ruler_.viewChanged();
    sectionStrip_->repaint();
    tempoLane_->viewChanged();
    repaint();
}

void TimelinePanelComponent::setFollowMode(FollowMode mode) {
    follow_.mode = mode;
    followPlayheadButton_.mode = mode;
    pianoRoll_.setFollowStyle(follow_.mode, follow_.pointPercent);
    if (audioEditor_ != nullptr)
        audioEditor_->editor.viewport().setFollow(follow_.enabled, follow_.mode, follow_.pointPercent);
    persistFollowPlayheadChoice();
    refreshShortcutTooltips();
}

// Settings writes the same key, so a value the panel already holds is a no-op and the settings broadcast cannot loop.
void TimelinePanelComponent::setFollowPointPercent(int percent) {
    percent = clampFollowPointPercent(percent);
    if (percent == follow_.pointPercent)
        return;
    follow_.pointPercent = percent;
    pianoRoll_.setFollowStyle(follow_.mode, follow_.pointPercent);
    if (audioEditor_ != nullptr)
        audioEditor_->editor.viewport().setFollow(follow_.enabled, follow_.mode, follow_.pointPercent);
    persistFollowPlayheadChoice();
}

} // namespace synth::ui
