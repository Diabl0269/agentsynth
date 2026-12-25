// DrumFocusStepIn.h -- eases a hit (or its velocity bar) in from the keyboard focus ring and back out. The ring moves
// at once; how far each hit has stepped in (0..1, drumcell::focusInset) follows over kFocusStepMs. It lands at once off
// screen and under Reduce Motion or Animations Off. Message thread only.
#pragma once

#include "DrumCellBorder.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <cstdint>
#include <optional>

namespace synth::ui::drumcell {

constexpr double kFocusStepMs = 80.0;

class FocusStepIn {
public:
    explicit FocusStepIn(juce::Component& owner)
        : tween_(owner) {}

    /** Call before painting the hits: the key of the hit that has the ring now, or none. */
    void follow(std::optional<std::int64_t> key) {
        if (key == focused_)
            return;
        const auto was = focused_;
        const float leaving = was ? amount(*was) : 0.0f;
        const float arriving = key ? amount(*key) : 0.0f;
        focused_ = key;
        if (was)
            tween_.retarget(*was, {leaving, 0.0f}, {0.0f, 0.0f}, false, kFocusStepMs);
        if (key)
            tween_.retarget(*key, {arriving, 0.0f}, {1.0f, 0.0f}, false, kFocusStepMs);
    }

    /** How far the hit under `key` has stepped in, 0..1. */
    float amount(std::int64_t key) const { return tween_.drawnAt(key, {focused_ == key ? 1.0f : 0.0f, 0.0f}).x; }

    /** Forgets every hit: their keys are about to mean something else. */
    void reset() {
        focused_.reset();
        tween_.clear();
    }

    /** Tests: animate as if on screen, step the clock, or land. */
    void forceAnimateForTest(bool force) noexcept { tween_.forceAnimateForTest(force); }
    void stepForTest(double ms) { tween_.stepForTest(ms); }
    void completeForTest() { tween_.completeForTest(); }

private:
    std::optional<std::int64_t> focused_;
    KeyedPointTween tween_;
};

} // namespace synth::ui::drumcell
