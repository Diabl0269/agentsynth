#include "MotionFramePump.h"
#include "UI/Layout/ScrolledOutOfView.h"

namespace synth::ui {

MotionFramePump::MotionFramePump(juce::Component& host)
    : host_(host) {}

MotionFramePump::~MotionFramePump() { *alive_ = false; }

// Frames come from the host's display (60 or 120 Hz), so a moving value is drawn once per refresh rather than in timer
// beats that beat against the display; a gated 15 or 30 Hz tick is what made a cursor step in a screen capture.
void MotionFramePump::start() {
    quiet_ = 0;
    if (running_)
        return;
    running_ = true;
    if (frames_ == nullptr)
        frames_ = std::make_unique<juce::VBlankAttachment>(&host_, [this] { runFrame(); });
}

// A VBlankAttachment must not be destroyed from inside its own callback, so a stop from a frame only marks the pump
// stopped and drops the attachment on the next message-loop turn (the EdgeScrollPump pattern).
void MotionFramePump::stop() {
    running_ = false;
    if (frames_ == nullptr)
        return;
    if (!inFrame_) {
        frames_.reset();
        return;
    }
    juce::MessageManager::callAsync([this, alive = std::weak_ptr<bool>(alive_)] {
        if (alive.expired() || running_)
            return;
        frames_.reset();
    });
}

void MotionFramePump::frameForTest() { runFrame(); }

// A host out of view draws nothing, so its frame reads nothing and counts as quiet; the owner's slower tick catches
// up once it is back.
void MotionFramePump::runFrame() {
    if (!running_)
        return;
    ++framesRun_;
    inFrame_ = true;
    const bool moved = !isScrolledOutOfView(host_) && onFrame && onFrame();
    inFrame_ = false;
    if (moved)
        movedAtMs_[(size_t)(movedCount_++ % (int)movedAtMs_.size())] = juce::Time::getMillisecondCounterHiRes();
    quiet_ = moved ? 0 : quiet_ + 1;
    if (quiet_ >= kQuietFrames)
        stop();
}

int MotionFramePump::movedFramesPerSecond() const {
    const double now = juce::Time::getMillisecondCounterHiRes();
    int count = 0;
    for (int i = 0; i < juce::jmin(movedCount_, (int)movedAtMs_.size()); ++i)
        count += now - movedAtMs_[(size_t)i] <= 1000.0 ? 1 : 0;
    return count;
}

} // namespace synth::ui
