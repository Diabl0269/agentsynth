// Concern: a Channel Strip's output pair -- the saved choice, and the audio-thread divert of the main legs into the
// engine's direct out (docs/mixer/output-pairs.md).
#include "Mixer/OutputPair.h"
#include "Modules/ChannelStripModule.h"
#include <algorithm>

namespace {
std::atomic<juce::uint32> routingSerial{0};
constexpr double kDivertGlideSeconds = 0.01;
} // namespace

// One packed int, so the audio thread and the engine never read a first channel from one write and a width from
// another.
void ChannelStripModule::setOutputPair(const synth::OutputPair& pair) noexcept {
    const int packed = pair.isMain() ? 0 : pair.first * 4 + std::clamp(pair.width, 1, 2);
    if (outputPair_.exchange(packed, std::memory_order_relaxed) != packed)
        routingSerial.fetch_add(1, std::memory_order_relaxed);
}

synth::OutputPair ChannelStripModule::getOutputPair() const noexcept {
    const int packed = outputPair_.load(std::memory_order_relaxed);
    return packed == 0 ? synth::OutputPair{} : synth::OutputPair{packed / 4, packed % 4};
}

void ChannelStripModule::writeOutputPairState(juce::DynamicObject& state) const {
    state.setProperty("output", synth::outputPairStateText(getOutputPair()));
}

// A full strip state without "output" (an old project, or an undo of a state saved before the key existed) is Main;
// a partial state that names neither the output nor the shape leaves the pair alone.
void ChannelStripModule::readOutputPairState(const juce::DynamicObject& state) {
    if (state.hasProperty("output") || state.hasProperty("shape"))
        setOutputPair(synth::parseOutputPair(state.getProperty("output").toString()));
}

juce::uint32 ChannelStripModule::outputRoutingSerial() noexcept {
    return routingSerial.load(std::memory_order_relaxed);
}

// Runs last in every exit path, after the meter and the stem tap, so both still see the strip's sound: the strip's
// meter keeps moving and a stem export keeps the track. The main legs then go to the direct out instead of Master,
// gliding over 10 ms each way so the switch never clicks on either output. Solo and mute are already applied.
void ChannelStripModule::divertToDirectOut(juce::AudioBuffer<float>& buffer, int numSamples) noexcept {
    auto* out = directOut_.load(std::memory_order_acquire);
    const float target = out != nullptr && diverted_.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
    if (out == nullptr || out->getNumChannels() < 2) {
        directGain_ = 0.0f;
        return;
    }
    if (target == 0.0f && directGain_ == 0.0f)
        return;
    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    const float step = (float)(1.0 / (kDivertGlideSeconds * rate));
    const int frames = std::min(numSamples, out->getNumSamples());
    float* left = buffer.getWritePointer(0);
    float* right = buffer.getWritePointer(kRightBase);
    float* directLeft = out->getWritePointer(0);
    float* directRight = out->getWritePointer(1);
    for (int i = 0; i < frames; ++i) {
        directGain_ =
            target > directGain_ ? std::min(target, directGain_ + step) : std::max(target, directGain_ - step);
        directLeft[i] = left[i] * directGain_;
        directRight[i] = right[i] * directGain_;
        left[i] *= 1.0f - directGain_;
        right[i] *= 1.0f - directGain_;
    }
    // Past the direct out's capacity (a block wider than any the engine prepared for) nothing is lost to silence:
    // the tail keeps going to Master at the gain the glide reached.
    for (int i = frames; i < numSamples; ++i) {
        left[i] *= 1.0f - directGain_;
        right[i] *= 1.0f - directGain_;
    }
}
