// DrumMachineComponent: the hit flashes of a playing or looping clip, driven by the playhead's frames, so they need no
// timer of their own. Play clip itself is UI/Layout/ClipLoopPreview.

#include "DrumMachineComponent.h"

#include "UI/Layout/ClipLoopPreview.h"

#include <algorithm>

namespace synth::ui {

namespace {
constexpr int kMaxSkippedSteps = 8; // a playhead frame that jumped further is a seek, not a missed step
}

bool DrumMachineComponent::isClipPreviewing() const noexcept { return clipLoop_->isPlaying(); }
void DrumMachineComponent::startClipPreview() { clipLoop_->start(); }
void DrumMachineComponent::stopClipPreview() { clipLoop_->stop(); }
juce::Button& DrumMachineComponent::getPlayClipButton() noexcept { return clipLoop_->button(); }
void DrumMachineComponent::refreshClipLoopShortcut() { clipLoop_->setShortcutManager(shortcuts_); }

// Flashes the hits of `step`, and of the steps a display frame stepped over (a 64-step bar at speed moves faster than
// frames arrive); a loop that wrapped also covers the steps up to the clip end.
void DrumMachineComponent::flashSkippedSteps(int previous, int step) {
    const int count = getStepCount();
    int from = step;
    if (previous >= 0 && step > previous && step - previous <= kMaxSkippedSteps)
        from = previous + 1;
    else if (clipLoop_->isPlaying() && previous > step && count - previous + step <= kMaxSkippedSteps)
        from = (previous + 1) % std::max(1, count);
    for (int s = from;; s = (s + 1) % std::max(1, count)) {
        const bool swung = swing_ > synth::Clip::kStraightSwing && (s & 1) != 0;
        if (!swung)
            flashStepHits(s);
        else if (std::find(pendingSwung_.begin(), pendingSwung_.end(), s) == pendingSwung_.end())
            pendingSwung_.push_back(s); // flushSwungFlashes flashes it when its time comes
        if (s == step)
            break;
    }
}

} // namespace synth::ui
