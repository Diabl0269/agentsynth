// Concern: the silent audio device's test input -- a handed-over recording played into an input channel.

#include "AudioEngine/SilentAudioTestInput.h"
#include <algorithm>

namespace synth {

SilentAudioTestInput::SilentAudioTestInput() = default;
SilentAudioTestInput::~SilentAudioTestInput() = default;

void SilentAudioTestInput::set(std::vector<float> samples, int channel, bool loop) {
    auto clip = std::make_unique<Clip>();
    clip->samples = std::move(samples);
    clip->channel = juce::jlimit(0, kChannels - 1, channel);
    clip->loop = loop;
    publish(std::move(clip));
}

void SilentAudioTestInput::stop() { publish(std::make_unique<Clip>()); }

void SilentAudioTestInput::publish(std::unique_ptr<Clip> clip) {
    const juce::ScopedLock lock(ownedLock_);
    clip->seq = ++nextSeq_;
    Clip* const raw = clip.get();
    owned_.push_back(std::move(clip));
    // A clip the audio thread never took is returned here and can go at once; one it took is freed once a newer one
    // has been adopted (every clip older than the adopted one is out of the audio thread's hands).
    Clip* const displaced = pending_.exchange(raw, std::memory_order_acq_rel);
    const auto adopted = adoptedSeq_.load(std::memory_order_acquire);
    owned_.erase(
        std::remove_if(owned_.begin(), owned_.end(),
                       [&](const std::unique_ptr<Clip>& c) { return c.get() == displaced || c->seq < adopted; }),
        owned_.end());
}

SilentAudioTestInput::State SilentAudioTestInput::state() const noexcept {
    const Clip* const waiting = pending_.load(std::memory_order_acquire);
    if (waiting != nullptr)
        return {!waiting->samples.empty(), 0};
    return {playing_.load(std::memory_order_relaxed), position_.load(std::memory_order_relaxed)};
}

void SilentAudioTestInput::render(float* const* inputs, int numSamples) noexcept {
    if (const Clip* next = pending_.exchange(nullptr, std::memory_order_acq_rel)) {
        current_ = next;
        cursor_ = 0;
        position_.store(0, std::memory_order_relaxed);
        playing_.store(!next->samples.empty(), std::memory_order_relaxed);
        adoptedSeq_.store(next->seq, std::memory_order_release);
    }
    if (current_ == nullptr || !playing_.load(std::memory_order_relaxed))
        return;

    const auto& samples = current_->samples;
    const auto length = (std::int64_t)samples.size();
    float* const out = inputs[current_->channel];
    for (int i = 0; i < numSamples; ++i) {
        if (cursor_ >= length) {
            if (!current_->loop)
                break;
            cursor_ = 0;
        }
        out[i] += samples[(std::size_t)cursor_++];
    }
    position_.store(cursor_, std::memory_order_relaxed);
    if (!current_->loop && cursor_ >= length)
        playing_.store(false, std::memory_order_relaxed);
}

} // namespace synth
