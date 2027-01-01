// ADSRModuleIdle.cpp -- the envelope's fast path for a block in which nothing plays. The class: ADSRModule.h.

#include "Modules/ADSRModule.h"
#include "Modules/RenderShortcuts.h"

bool ADSRModule::renderIdleBlock(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midiMessages, bool poly,
                                 float baseThreshold, const float* thresholdCV) {
    if (!synth::RenderShortcuts::enabled())
        return false;
    // Every condition below makes the slow loop a no-op: no events (empty MIDI, no held note), nothing for a
    // Schmitt trigger to do (a zero gate cannot rise, and a low trigger cannot fall), no smoother stepping, and
    // an idle envelope returns +0 and changes nothing. The output is then +0 times a finite, non-negative scale
    // that velocityScaleFor would leave exactly where it is, i.e. +0.
    if (!midiMessages.isEmpty() || smoothedSustain.isSmoothing() || smoothedVelocity.isSmoothing())
        return false;
    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    const int voices = poly ? std::min(MAX_VOICES, numChannels) : 1;
    if (!poly && (heldNotes.any() || previousActive[0]))
        return false;
    const float amount = smoothedVelocity.getTargetValue();
    for (int v = 0; v < voices; ++v) {
        const auto& env = envelopes[v];
        const float level = env.getLevel();
        if (gateTriggers[v].high || riseSamplesLeft[v] != 0 || env.getStage() != synth::EnvelopeStage::Idle ||
            !(level == 0.0f) || std::signbit(level))
            return false;
        const float scale = velocityScale[v];
        const float target = 1.0f - amount + amount * voiceVelocity[v];
        const float next = scale + juce::jlimit(-velocitySlewStep, velocitySlewStep, target - scale);
        if (!(scale >= 0.0f && scale <= std::numeric_limits<float>::max()) ||
            std::memcmp(&next, &scale, sizeof(float)) != 0)
            return false;
        const float* gate = buffer.getReadPointer(v);
        for (int smp = 0; smp < numSamples; ++smp)
            if (gate[smp] != 0.0f)
                return false;
    }

    float lastThreshold = baseThreshold;
    if (thresholdCV != nullptr)
        lastThreshold = juce::jlimit(0.0f, 1.0f, lastThreshold + thresholdCV[numSamples - 1]);
    lastThreshold = std::max(lastThreshold, kMinGateThreshold);

    clearOutputs(buffer);
    if (auto* vb = getVisualBuffer())
        vb->pushBlock(buffer.getReadPointer(0), numSamples);
    meterLevel.store(0.0f, std::memory_order_relaxed);
    effectiveThreshold.store(lastThreshold, std::memory_order_relaxed);
    overThreshold.store(false, std::memory_order_relaxed);
    publishPlayhead(numSamples);
    restedLastBlock_.store(true, std::memory_order_relaxed);
    return true;
}
