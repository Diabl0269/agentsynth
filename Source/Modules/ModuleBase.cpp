#include "ModuleBase.h"

#include "AudioEngine/CableProbe.h"
#include "AudioEngine/RealtimeScope.h"
#include "RenderShortcuts.h"

namespace {
// Hands the finished output (after Mix, Pan and any fade) to whoever listens to this module, on every way out of
// processBlock. A joined jack carries one signal on both legs. A channel strip captures inside its own render instead,
// before the solo gate.
struct ListenAtReturn {
    ModuleBase& module;
    const juce::AudioBuffer<float>& output;
    ~ListenAtReturn() {
        const auto& point = module.listenPoint();
        if (point.hasTap() && !point.capturesInsideRender())
            point.capture(output, module.isDualIO() ? module.rightAudioLegChannel() : 0, module.getSampleRate());
    }
};
} // namespace

void ModuleBase::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // Defined here, not inline in the header, so the sanitizer header is not reached by every file that includes
    // ModuleBase.h.
    const synth::RealtimeModuleScope realtimeScope; // run-rtsan build only: this module's render is checked
    const synth::CableProbeTap probeTap(outputStage_.cableProbe(), instanceSerial_, buffer); // on every way out below
    const ListenAtReturn listenAtReturn{*this, buffer};
    if (outputStage_.frozen()) {
        // A frozen track's chain: no render, no output, nothing left over for the next module (a rendered copy plays
        // into the channel strip instead).
        buffer.clear();
        midiMessages.clear();
        return;
    }
    if (auto* inbox = noteInbox_.load(std::memory_order_acquire))
        inbox->drainInto(midiMessages, buffer.getNumSamples());
    applyInputDownMix(buffer);
    latchOutputStageCv(buffer);
    const bool paramBypass = bypassedParam->get();
    const bool paramMute = mutedParam != nullptr && mutedParam->get();
    if (outputStage_.isIdle(paramBypass, paramMute)) {
        if (synth::RenderShortcuts::enabled() && !paramBypass && !paramMute && midiMessages.isEmpty() &&
            renderSilentBlock(buffer))
            return;
        processModuleBlock(buffer, midiMessages);
    } else
        renderThroughOutputStage(buffer, midiMessages);
}

// Reads the output stage another module's render thread writes; safe only from a node that renders before this one in
// the same pass or in a job this one's job waits on (a cable's producer reading its consumer's state, say).
bool ModuleBase::rendersWetOnly() const noexcept {
    return !bypassedParam->get() && outputStage_.isIdle(false, mutedParam != nullptr && mutedParam->get());
}

bool ModuleBase::channelsSilent(const juce::AudioBuffer<float>& buffer, int firstChannel, int numChannels) noexcept {
    const int n = buffer.getNumSamples();
    const int end = juce::jmin(firstChannel + numChannels, buffer.getNumChannels());
    bool anyNonZero = false; // `!= 0` is true for NaN too, so a NaN block never reads as silent
    for (int ch = juce::jmax(0, firstChannel); ch < end; ++ch) {
        const float* data = buffer.getReadPointer(ch);
        for (int i = 0; i < n; ++i)
            anyNonZero |= data[i] != 0.0f;
        if (anyNonZero)
            return false;
    }
    return true;
}

bool ModuleBase::outputLevelSettled() noexcept {
    if (outputLevelParam == nullptr)
        return true;
    smoothedOutputLevel.setTargetValue(outputLevelTarget());
    return !smoothedOutputLevel.isSmoothing();
}
