// SamplerGrainFeed.cpp -- the writer's side of the grain picture feed and the reader's snapshot of a voice slot.
#include "Modules/Sampler/SamplerGrainFeed.h"

namespace synth::sampler {

GrainVoiceState GrainFeed::getVoice(int slot) const noexcept {
    const auto& v = voices_[(std::size_t)slot];
    return {v.centre.load(std::memory_order_relaxed), v.level.load(std::memory_order_relaxed),
            v.generation.load(std::memory_order_relaxed)};
}

void GrainFeed::beginBlock(double sampleRate, double rateRatio) noexcept {
    sampleRate_.store(sampleRate, std::memory_order_relaxed);
    rateRatio_ = rateRatio > 0.0 ? rateRatio : 1.0;
    frame_ = 0;
}

void GrainFeed::push(GrainBirth birth) noexcept {
    birth.time = blockStart_ + frame_;
    birth.generation = voices_[(std::size_t)birth.voice].generation.load(std::memory_order_relaxed);
    ring_.push(birth);
}

void GrainFeed::publishVoice(int slot, float centre, float level) noexcept {
    auto& v = voices_[(std::size_t)slot];
    v.centre.store(centre, std::memory_order_relaxed);
    v.level.store(level, std::memory_order_relaxed);
}

void GrainFeed::silenceVoice(int slot) noexcept {
    auto& v = voices_[(std::size_t)slot];
    v.level.store(0.0f, std::memory_order_relaxed);
    v.generation.fetch_add(1, std::memory_order_relaxed);
}

void GrainFeed::publishRegion(float regionEnd, float spray) noexcept {
    regionEnd_.store(regionEnd, std::memory_order_relaxed);
    spray_.store(spray, std::memory_order_relaxed);
}

void GrainFeed::endBlock(int numSamples) noexcept {
    blockStart_ += numSamples;
    frame_ = 0;
    blockSamples_.store(numSamples, std::memory_order_relaxed);
    clock_.store(blockStart_, std::memory_order_release);
}

void GrainFeed::idleBlock(int numSamples) noexcept {
    for (auto& v : voices_)
        v.level.store(0.0f, std::memory_order_relaxed);
    endBlock(numSamples);
}

} // namespace synth::sampler
