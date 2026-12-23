#include "PlayheadFollower.h"

#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kMaxFrameSeconds = 0.1; // a frame after a long pause counts as this much
constexpr float kCorrectionPerSecond = 10.0f;
} // namespace

float PlayheadFollower::advance(const synth::PlayheadSnapshot& sample, double nowMs) {
    const bool jumped = !valid_ || sample.restart != restart_ || sample.stage != stage_;
    if (jumped) {
        valid_ = true;
        restart_ = sample.restart;
        stage_ = sample.stage;
        publish_ = sample.publish;
        shown_ = published_ = sample.position;
        publishedAtMs_ = lastMs_ = nowMs;
        moving_ = sample.ratePerSecond > 0.0f;
        return shown_;
    }

    const float dt = (float)std::clamp((nowMs - lastMs_) / 1000.0, 0.0, kMaxFrameSeconds);
    lastMs_ = nowMs;
    if (sample.publish != publish_) {
        publish_ = sample.publish;
        published_ = sample.position;
        publishedAtMs_ = nowMs;
    }
    const double age = nowMs - publishedAtMs_;
    if (age > kStaleMs) {
        moving_ = false;
        return shown_;
    }

    const float rate = std::max(0.0f, sample.ratePerSecond);
    float target = published_ + rate * (float)(std::min(age, kMaxLeadMs) / 1000.0);
    if (wrap_ == Wrap::clamp)
        target = std::min(target, 1.0f);
    const float step = rate * dt;
    float error = target - (shown_ + step);
    if (wrap_ == Wrap::cycle)
        error -= std::round(error);

    const float before = shown_;
    if (std::abs(error) > kSnapDistance)
        shown_ = target;
    else
        shown_ += std::max(0.0f, step + error * std::min(1.0f, dt * kCorrectionPerSecond));
    shown_ = wrap_ == Wrap::cycle ? shown_ - std::floor(shown_) : std::min(shown_, 1.0f);
    moving_ = rate > 0.0f || shown_ != before;
    return shown_;
}

} // namespace synth::ui
