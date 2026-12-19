#pragma once

// MotionFramePump.h
//
// Display-rate frames for a view that follows a moving value (the morph map's cursor, the filter response curve): a
// slower gated tick notices the motion and calls start(); the pump then runs one frame per display refresh (a
// juce::VBlankAttachment on the host) while onFrame reports motion, and stops by itself after kQuietFrames frames that
// moved nothing. An idle view runs no frames. See docs/layout/animation.md "The time-bounded animation rule".

#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class MotionFramePump {
public:
    /** Quiet frames (about half a second at 60 Hz) before the frames stop. */
    static constexpr int kQuietFrames = 30;

    /** Frames come from the display `host` is on; `host` must outlive the pump. */
    explicit MotionFramePump(juce::Component& host);
    ~MotionFramePump();

    /** One frame: follow the value and return whether anything on screen moved. */
    std::function<bool()> onFrame;

    /** Starts the frames, or restarts the quiet count while they run. */
    void start();
    /** Stops the frames; safe from inside onFrame. */
    void stop();
    bool isRunning() const noexcept { return running_; }

    /** Frames run since construction, for tests and test mode. */
    int framesRun() const noexcept { return framesRun_; }
    /** Frames in the last second whose onFrame reported motion (test mode: about the display rate while it moves). */
    int movedFramesPerSecond() const;

    /** Test seam: one frame, as if the display had run it (a no-op while stopped). */
    void frameForTest();

private:
    void runFrame();

    juce::Component& host_;
    std::unique_ptr<juce::VBlankAttachment> frames_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    bool running_ = false;
    bool inFrame_ = false;
    int quiet_ = 0;
    int framesRun_ = 0;
    std::array<double, 256> movedAtMs_{};
    int movedCount_ = 0;
};

} // namespace synth::ui
