// CableProbe.cpp -- the probe behind a cable's live scope, and AudioEngine's two calls that aim it.
//
// The handshake. `armed_` names the one module allowed to write. Aiming at another cable stores 0, waits until every
// render pass that had started is over (drainAudioCallbacks), and only then touches the plain fields and the ring, so
// neither two render workers nor a worker and the message thread ever write them together. A module is named by its
// instance serial, never by pointer or node id: a deleted node leaves nothing dangling, and an undo that puts a new
// processor under the old id is aimed at again by the next watchCable().
#include "CableProbe.h"

#include "AudioEngine.h"

#include <array>
#include <cmath>

namespace synth {

void CableProbe::arm(std::uint64_t moduleSerial, const CableTap& tap, double sampleRate) noexcept {
    jassert(armed_.load() == 0);
    const double rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    tap_ = tap;
    samplesPerPoint_ = tap.slow ? juce::jmax(1, juce::roundToInt(rate * kSlowSeconds / ring_.getSize())) : 1;
    silentHold_ = juce::roundToInt(rate * kSilentHoldSeconds);
    shown_ = 0;
    silentFor_ = 0;
    pointFill_ = 0;
    pointExtreme_ = 0.0f;
    ring_.pushConstant(0.0f, ring_.getSize());
    armed_.store(moduleSerial, std::memory_order_seq_cst);
}

void CableProbe::capture(const juce::AudioBuffer<float>& output) noexcept {
    const int n = output.getNumSamples();
    if (n <= 0)
        return;
    const int channel = pickChannel(output);
    if (channel < 0 || channel >= output.getNumChannels()) {
        ring_.pushConstant(0.0f, n);
        return;
    }
    push(output.getReadPointer(channel), n);
}

// One cable that carries several channels shows one of them at a time, always a signal that is really there: a sum
// would mean nothing for pitches and could cancel a stereo pair. It stays on the one it shows until that one falls
// silent, then moves to the loudest, so a note on voice 5 or a sound panned hard right still draws.
int CableProbe::pickChannel(const juce::AudioBuffer<float>& output) noexcept {
    const auto raw = [this](int i) { return tap_.firstChannel + i * tap_.channelStride; };
    if (tap_.channelCount <= 1)
        return raw(0);
    const int n = output.getNumSamples();
    const auto peak = [&](int i) {
        const int ch = raw(i);
        return ch >= 0 && ch < output.getNumChannels() ? output.getMagnitude(ch, 0, n) : 0.0f;
    };
    if (peak(shown_) > kSilence) {
        silentFor_ = 0;
        return raw(shown_);
    }
    silentFor_ = juce::jmin(silentFor_ + n, silentHold_);
    if (silentFor_ >= silentHold_) {
        float best = kSilence;
        for (int i = 0; i < tap_.channelCount; ++i)
            if (const float p = peak(i); p > best) {
                best = p;
                shown_ = i;
                silentFor_ = 0;
            }
    }
    return raw(shown_);
}

// A slow tap keeps the sample furthest from zero of each stretch, so a short trigger is never skipped.
void CableProbe::push(const float* samples, int numSamples) noexcept {
    std::array<float, 256> points;
    int count = 0;
    for (int i = 0; i < numSamples; ++i) {
        const float x = std::isfinite(samples[i]) ? samples[i] : 0.0f;
        if (pointFill_ == 0 || std::abs(x) > std::abs(pointExtreme_))
            pointExtreme_ = x;
        if (++pointFill_ < samplesPerPoint_)
            continue;
        pointFill_ = 0;
        points[(size_t)count] = pointExtreme_;
        if (++count == (int)points.size()) {
            ring_.pushBlock(points.data(), count);
            count = 0;
        }
    }
    if (count > 0)
        ring_.pushBlock(points.data(), count);
}

} // namespace synth

bool AudioEngine::watchCable(const synth::CableTap& tap) {
    const auto node = mainProcessorGraph.getNodeForId(juce::AudioProcessorGraph::NodeID{tap.nodeUid});
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr) {
        unwatchCable();
        return false;
    }
    // A module that sleeps while nobody looks at it (ModuleBase::renderSilentBlock) renders for the probe as it does
    // for its own card's scope.
    if (auto* own = module->getVisualBuffer())
        own->markWatched();
    const double rate = mainProcessorGraph.getSampleRate();
    if (cableProbe_->isArmedFor(module->getInstanceSerial()) && *watchedTap_ == tap && watchedRate_ == rate)
        return true;
    cableProbe_->disarm();
    drainAudioCallbacks();
    *watchedTap_ = tap;
    watchedRate_ = rate;
    module->setCableProbe(cableProbe_.get());
    cableProbe_->arm(module->getInstanceSerial(), tap, rate);
    return true;
}

void AudioEngine::unwatchCable() noexcept { cableProbe_->disarm(); }
