// ClipFadeGainHandlesGlideState.h -- the private parts of ClipFadeGainHandles: what it keeps for the undo and redo
// glide (see ClipFadeGainHandlesGlide.cpp) and the trailing timer of its live preview (ClipFadeGainHandlesPreview.cpp);
// a private header of the units that build or drop them.
#pragma once

#include "ClipFadeGainHandles.h"
#include "UI/Layout/KeyGlide/KeyedLevelsTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"

namespace synth::ui {

struct ClipFadeGainHandles::GlideState {
    explicit GlideState(juce::Component& owner)
        : tween(owner) {}
    KeyedLevelsTween tween;
    RestoreWatch watch;
    AppUndoManager* undo = nullptr;
    std::map<std::int64_t, Values> seen; // each audio clip's stored values at the last sync
};

// Publishes a throttled drag preview once the interval has passed, so a pointer that stops is heard where it stopped.
class ClipFadeGainHandles::PreviewTimer final : public juce::Timer {
public:
    explicit PreviewTimer(ClipFadeGainHandles& owner)
        : owner_(owner) {}
    void timerCallback() override {
        stopTimer();
        owner_.flushPreview();
    }

private:
    ClipFadeGainHandles& owner_;
};

} // namespace synth::ui
