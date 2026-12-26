// Concern: the CV laws of the modules declared in headers alone (ModuleBase::cvForModulatedValue): each override is the
// inverse of the law its module renders with. Kept out of the headers so ModulationLaws.h stays narrowly included.
// docs/modules/modulation-cv-laws.md
#include "Modules/ComparatorModule.h"
#include "Modules/FX/BitcrusherModule.h"
#include "Modules/FX/ChorusModule.h"
#include "Modules/FX/DistortionModule.h"
#include "Modules/FX/PhaserModule.h"
#include "Modules/FX/RingModulatorModule.h"
#include "Modules/FilterModule.h"
#include "Modules/ModulationLaws.h"
#include "Modules/NoiseModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/SampleHoldModule.h"

float ComparatorModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == thresholdParam)
        return synth::modlaw::offsetCv(base, value, 1.0f);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float BitcrusherModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == rateParam)
        return synth::modlaw::offsetCv(base, value, kRatePerCv);
    if (&param == depthParam)
        return synth::modlaw::offsetCv(base, value, kDepthPerCv);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float ChorusModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == rateParam)
        return synth::modlaw::offsetCv(base, value, kRateHzPerCv);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float DistortionModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == driveParam)
        return synth::modlaw::offsetCv(base, value, kDrivePerCv);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float PhaserModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == rateParam)
        return synth::modlaw::offsetCv(base, value, kRateHzPerCv);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float RingModulatorModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == driveParam)
        return synth::modlaw::offsetCv(base, value, kDrivePerCv);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float FilterModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param != cutoffParam)
        return ModuleBase::cvForModulatedValue(param, base, value);
    const auto hz = [](float v) { return juce::jlimit(20.0f, 20000.0f, v); };
    return synth::modlaw::exponentialSweepCv(hz(base), hz(value), 20.0f, 20000.0f);
}

float NoiseModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == colorParam)
        return synth::modlaw::offsetCv(base, value, 1.0f);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float OscillatorModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == octaveParam)
        return synth::modlaw::offsetCv(base, value, synth::modlaw::kOctavesPerCv);
    if (&param == coarseParam)
        return synth::modlaw::offsetCv(base, value, synth::modlaw::kSemitonesPerCv);
    if (&param == fineParam || &param == detuneParam)
        return synth::modlaw::offsetCv(base, value, synth::modlaw::kCentsPerCv);
    if (&param == panParam)
        return synth::modlaw::offsetCv(base, value, 1.0f);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float SampleHoldModule::cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const {
    if (&param == thresholdParam || &param == offsetParam)
        return synth::modlaw::offsetCv(base, value, 1.0f);
    if (&param == rateParam)
        return synth::modlaw::octaveCv(base, value, kRateCvOctaves);
    return ModuleBase::cvForModulatedValue(param, base, value);
}

float FilterModule::sweepCutoff(float base, float cv) noexcept {
    return synth::modlaw::exponentialSweep(juce::jlimit(20.0f, 20000.0f, base), cv, 20.0f, 20000.0f);
}
