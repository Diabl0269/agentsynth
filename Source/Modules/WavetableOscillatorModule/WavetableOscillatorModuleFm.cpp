// WavetableOscillatorModuleFm.cpp -- the FM knob: a sine modulator per unison voice, at FM Ratio x that voice's pitch,
// phase-modulates the table read. The render loop applies it (WavetableOscillatorModuleRender.cpp); this unit holds
// the knob's curve, the anti-alias bounds and the knob's cable.
//
// The knob sets the PEAK FREQUENCY SWING, not the modulation index: at full FM the read swings +-1.5x the note's
// frequency whatever the Ratio, and the index is that swing / Ratio. So a higher Ratio moves the sidebands apart
// without widening the spread, and the full range stays a buzz rather than noise (a swing of 63-100 semitones
// read as noise; about 16 semitones, a 1.5x swing, is the growl). The curve is squared so the low end, where the
// growl lives, gets most of the knob's travel.

#include "WavetableOscillatorModule.h"

float WavetableOscillatorModule::fmDeviationFor(float amount) {
    const float a = juce::jlimit(0.0f, 1.0f, amount);
    return kFmMaxDeviation * a * a;
}

// A phase-modulated read of harmonic k runs at up to k * f * (1 + swing), and its sidebands spill about one Ratio x f
// past that. Picking the mip for (1 + swing) and leaving the spill's share of Nyquist free keeps the whole read below
// Nyquist. A ratio that eats most of Nyquist is faded out by fmDeviationAt, so the bound never divides by ~0.
float WavetableOscillatorModule::fmRateFactor(float deviation, int ratio, float dt) {
    if (deviation <= 0.0f)
        return 1.0f;
    const float spill = 2.0f * (float)ratio * dt; // the spill as a share of Nyquist (0.5 cycles per sample)
    return (1.0f + deviation) / std::max(0.2f, 1.0f - spill);
}

// The modulator itself has to stay well below Nyquist, or its sidebands fold whatever mip is read: full swing up to a
// quarter of the sample rate's cycle, none from 0.4 on.
float WavetableOscillatorModule::fmDeviationAt(float deviation, int ratio, float dt) {
    const float modDt = (float)ratio * dt;
    if (modDt <= 0.25f)
        return deviation;
    return deviation * juce::jlimit(0.0f, 1.0f, (0.4f - modDt) / 0.15f);
}

void WavetableOscillatorModule::cacheFmCable(const juce::AudioBuffer<float>& buffer, int cacheLen, int numSamples) {
    fmCableActive = isChannelActive(buffer, kFmCvChannel, numSamples);
    if (fmCableActive)
        std::copy_n(buffer.getReadPointer(kFmCvChannel), cacheLen, fmCable.data());
}

// The block's peak swing sets the mip for every sample of it, as the Warp's does, so a ramp that ends at full FM is
// band-limited for where it ends.
void WavetableOscillatorModule::fillFmRamp(int numSamples) {
    smoothedFm.setTargetValue(fmAmountParam->get());
    float peak = 0.0f;
    for (int s = 0; s < numSamples; ++s) {
        const float cable = fmCableActive ? fmCable[(size_t)s] : 0.0f;
        fmRamp[(size_t)s] = juce::jlimit(0.0f, 1.0f, smoothedFm.getNextValue() + cable);
        peak = std::max(peak, fmRamp[(size_t)s]);
    }
    blockPeakFmAmount = peak;
}
