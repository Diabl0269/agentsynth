// Concern: the rendered copy of a frozen track, played inside the channel strip it feeds (docs/timeline/freeze.md).
#include "FrozenPlayback.h"

#include "Modules/TimelineAudioSourceModule.h"

namespace synth {

class FrozenPlayback::Source final : public TimelineAudioSourceModule {
public:
    explicit Source(const char* stripUuid)
        : stripUuid_(stripUuid) {}
    const char* bindingId() const noexcept override { return stripUuid_; }

private:
    const char* stripUuid_;
};

FrozenPlayback::FrozenPlayback(const char* stripUuid)
    : source_(std::make_unique<Source>(stripUuid)) {
    scratch_.setSize(TimelineAudioSourceModule::kNumChannels, kMaxBlock);
    scratch_.clear();
}

FrozenPlayback::~FrozenPlayback() = default;

void FrozenPlayback::mixInto(juce::AudioPlayHead* playHead, float* left, float* right, int numSamples) noexcept {
    if (playHead == nullptr || numSamples <= 0 || numSamples > kMaxBlock)
        return;
    source_->setPlayHead(playHead);
    juce::AudioBuffer<float> block(scratch_.getArrayOfWritePointers(), TimelineAudioSourceModule::kNumChannels,
                                   numSamples);
    source_->processModuleBlock(block, midi_);
    const float* sourceLeft = block.getReadPointer(0);
    const float* sourceRight = block.getReadPointer(1);
    for (int i = 0; i < numSamples; ++i)
        left[i] += sourceLeft[i];
    if (right != nullptr)
        for (int i = 0; i < numSamples; ++i)
            right[i] += sourceRight[i];
}

} // namespace synth
