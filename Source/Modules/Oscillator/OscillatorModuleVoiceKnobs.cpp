// OscillatorModuleVoiceKnobs.cpp -- a poly voice's own knobs while notes move the snapshot ring: its unison mix, pan
// and pulse width glide by themselves, apart from the shared ones. The class: OscillatorModule.h; the voice loop:
// OscillatorModulePoly.cpp; the values: docs/modules/snapshots.md.

#include "Modules/OscillatorModule.h"

// Every voice's knobs with this block's cables, read before the output is written over the cables' channels. In the
// first such block the voices take over the shared smoothers as they stand, so the sound carries on without a step.
void OscillatorModule::readOwnKnobs(const juce::AudioBuffer<float>& buffer, int numSamples) {
    for (int v = 0; v < MAX_VOICES; ++v) {
        auto& own = ownKnobs_[(size_t)v];
        if (!ownKnobsLive_) {
            own.mix = unisonMix;
            own.pan = smoothedPan;
            own.pulseWidth = smoothedPulseWidth;
        }
        selectKnobVoice(v);
        own.global = readGlobalParamCV(buffer, numSamples);
    }
    selectKnobVoice(-1);
}

// The voice's mix and ramps replace the shared ones until the voice is rendered and placed. A voice that starts from
// silence has nothing to glide from.
void OscillatorModule::playOwnKnobs(int voice, int numSamples, PolyVoiceSettings& settings) {
    auto& own = ownKnobs_[(size_t)voice];
    selectKnobVoice(voice);
    settings.unisonCount = own.global.unisonCount;
    settings.detuneCents = own.global.detuneCents;
    settings.glideSeconds = own.global.glideSeconds;

    const float pan = knob(*panParam);
    const float pulseWidth = own.global.pulseWidthPercent * 0.01f;
    if (!voices[voice].active) {
        own.mix.primed = false;
        own.pan.setCurrentAndTargetValue(pan);
        own.pulseWidth.setCurrentAndTargetValue(pulseWidth);
    }
    own.pan.setTargetValue(pan);
    own.pulseWidth.setTargetValue(pulseWidth);
    const int length = std::min(numSamples, (int)panRamp.size());
    for (int i = 0; i < length; ++i) {
        panRamp[(size_t)i] = own.pan.getNextValue();
        pulseWidthRamp[(size_t)i] = own.pulseWidth.getNextValue();
    }
    unisonMix = own.mix;
    prepareUnisonMix(own.global.unisonCount, numSamples, own.global.blend, own.global.width);
}

float OscillatorModule::voiceFixedRateHz() const {
    const float semitones = (knob(*octaveParam) * 12.0f) + (float)knob(*coarseParam) + (knob(*fineParam) / 100.0f);
    return modulateNormalised(*fixedRateParam, knob(*fixedRateParam), fixedRateCv_) * std::pow(2.0f, semitones / 12.0f);
}
