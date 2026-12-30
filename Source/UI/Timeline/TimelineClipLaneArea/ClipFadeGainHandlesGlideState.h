// ClipFadeGainHandlesGlideState.h -- the private parts of ClipFadeGainHandles: what it keeps for the undo and redo
// glide (see ClipFadeGainHandlesGlide.cpp), the hover (ClipFadeGainHandlesHover.cpp) and the trailing timer of its live
// preview (ClipFadeGainHandlesPreview.cpp); a private header of the units that build or drop them.
#pragma once

#include "ClipFadeGainHandles.h"
#include "UI/Layout/KeyGlide/KeyedLevelsTween.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include <set>

namespace synth::ui {

struct ClipFadeGainHandles::GlideState {
    explicit GlideState(juce::Component& owner)
        : tween(owner) {}
    KeyedLevelsTween tween;
    RestoreWatch watch;
    AppUndoManager* undo = nullptr;
    std::map<std::int64_t, Values> seen; // each audio clip's stored values at the last sync
};

struct ClipFadeGainHandles::HoverState {
    enum class DotMode { resting, tracking, held };
    struct Dot {
        double t = 0.5; // the share of the way along its fade the dot belongs at
        DotMode mode = DotMode::resting;
    };
    explicit HoverState(juce::Component& owner)
        : tween(owner)
        , dotTween(owner) {}
    KeyedPointTween dotTween;                           // eases a curve dot's share (x) between resting and the pointer
    std::map<std::int64_t, Dot> dots;                   // per clip and fade
    KeyedPointTween tween;                              // eases each clip's amounts to `resting`
    std::map<std::int64_t, juce::Point<float>> resting; // x: its handles shown, y: its wide band shown; 0 or 1
    std::set<std::int64_t> moving;                      // the clips the running tween moves
    std::optional<juce::Point<int>> pointer;            // where the pointer rests on the surface
    synth::ClipId hovered;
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
