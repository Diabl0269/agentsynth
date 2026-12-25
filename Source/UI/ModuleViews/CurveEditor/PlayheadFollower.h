#pragma once

#include "Modules/VisualBuffer.h"

// PlayheadFollower: turns a marker position published once per audio block into one that moves evenly on every
// display frame. It runs the published rate forward from the last publish, eases any error out without ever stepping
// backwards, and jumps only when the position did (a retrigger, a new stage, a song locate, a knob turned far).

namespace synth::ui {

class PlayheadFollower {
public:
    enum class Wrap { cycle, clamp };

    static constexpr double kStaleMs = 250.0;    // no publish for this long: hold still (bypass, mute, no audio)
    static constexpr double kMaxLeadMs = 200.0;  // never run further ahead of a publish than a very long block
    static constexpr float kSnapDistance = 0.2f; // an error past this is a jump, not drift

    explicit PlayheadFollower(Wrap wrap)
        : wrap_(wrap) {}

    /** The position to draw at `nowMs` (any monotonic millisecond clock). */
    float advance(const synth::PlayheadSnapshot& sample, double nowMs);
    /** Forgets what was drawn; the next advance lands on the published position. */
    void reset() noexcept { valid_ = false; }
    /** Whether the last advance saw a marker still being published and moving. */
    bool isMoving() const noexcept { return moving_; }

private:
    Wrap wrap_;
    bool valid_ = false;
    bool moving_ = false;
    float shown_ = 0.0f;
    float published_ = 0.0f;
    double publishedAtMs_ = 0.0;
    double lastMs_ = 0.0;
    int publish_ = 0;
    int restart_ = 0;
    int stage_ = 0;
};

} // namespace synth::ui
