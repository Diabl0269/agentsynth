// MultibandCompressorProcess.cpp -- the Multiband Compressor's render: split, per-band detector and gain law, sum.
// docs/modules/fx-modules.md#multiband-compressor-module.
#include "Modules/FX/MultibandCompressorModule.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr float kDbToNeper = 0.115129255f; // ln(10) / 20
constexpr float kSilentEnvelope = 1.0e-12f;
// The crossover coefficients follow the gliding split frequencies every this many samples (a tan per update).
constexpr int kCoefficientStride = 16;
// A band whose detector has sat this far under Threshold for kRestMs is at rest; when its input then rises, its attack
// runs kWakeAttackSpeedup times faster for kWakeMs (a quarter cycle of 40 Hz and more), so the onset is not left uncut.
constexpr float kRestBelowThresholdDb = 24.0f;
constexpr double kWakeMs = 8.0;
constexpr double kRestMs = 100.0; // long enough that a dip inside a sounding note never counts as rest
constexpr float kWakeAttackSpeedup = 8.0f;

float ballisticCoefficient(float ms, double sampleRate) {
    return (float)std::exp(-1.0 / (0.001 * (double)ms * sampleRate));
}

} // namespace

/** The block's held CV-resolved settings that are not smoothed per sample. */
struct MultibandCompressorModule::Controls {
    float depthCv = 0.0f, thresholdCv = 0.0f, upwardCv = 0.0f, downwardCv = 0.0f;
    std::array<float, kNumBands> gainCv{};
};

void MultibandCompressorModule::prepareToPlay(double sampleRate, int samplesPerBlock) {
    juce::ignoreUnused(samplesPerBlock);
    sampleRate_ = sampleRate;
    smoothedDepth.reset(sampleRate, 0.01);
    smoothedThreshold.reset(sampleRate, 0.01);
    smoothedUpward.reset(sampleRate, 0.01);
    smoothedDownward.reset(sampleRate, 0.01);
    smoothedDepth.setCurrentAndTargetValue(*depthParam);
    smoothedThreshold.setCurrentAndTargetValue(*thresholdParam);
    smoothedUpward.setCurrentAndTargetValue(*upwardParam);
    smoothedDownward.setCurrentAndTargetValue(*downwardParam);
    for (int b = 0; b < kNumBands; ++b) {
        smoothedBandGain[(size_t)b].reset(sampleRate, 0.01);
        smoothedBandGain[(size_t)b].setCurrentAndTargetValue(*bandGainParams[(size_t)b]);
    }
    // The split frequencies glide in log terms over 20 ms, like an EQ band's frequency.
    smoothedLowSplit.reset(sampleRate, 0.02);
    smoothedHighSplit.reset(sampleRate, 0.02);
    smoothedLowSplit.setCurrentAndTargetValue(*lowSplitParam);
    smoothedHighSplit.setCurrentAndTargetValue(*highSplitParam);
    updateCrossover(*lowSplitParam, *highSplitParam);
    setBandTimes(*timeParam);
    resetDsp();
    meters.clear();
    prepareOutputLevel(sampleRate);
}

void MultibandCompressorModule::resetDsp() noexcept {
    for (auto& leg : legs)
        leg.reset();
    envelope.fill(0.0f);
    wakeSamplesLeft.fill(0);
    restSamples.fill((int)(0.001 * kRestMs * sampleRate_));
}

void MultibandCompressorModule::updateCrossover(float lowHz, float highHz) noexcept {
    lowSplitCoefficients.set(lowHz, sampleRate_);
    highSplitCoefficients.set(std::max(highHz, lowHz), sampleRate_);
}

// Detector times are not smoothed: a step changes how fast the band's follower tracks, never the gain it applies now.
void MultibandCompressorModule::setBandTimes(float time) noexcept {
    for (int b = 0; b < kNumBands; ++b) {
        attackCoefficient[(size_t)b] = ballisticCoefficient(attackMs(b, time), sampleRate_);
        wakeAttackCoefficient[(size_t)b] = ballisticCoefficient(attackMs(b, time) / kWakeAttackSpeedup, sampleRate_);
        releaseCoefficient[(size_t)b] = ballisticCoefficient(releaseMs(b, time), sampleRate_);
    }
}

MultibandCompressorModule::Controls
MultibandCompressorModule::readBlockControls(const juce::AudioBuffer<float>& buffer) {
    Controls c;
    c.depthCv = blockCV(buffer, 2);
    c.thresholdCv = blockCV(buffer, 4);
    c.upwardCv = blockCV(buffer, kUpwardCvChannel);
    c.downwardCv = blockCV(buffer, kDownwardCvChannel);
    for (int b = 0; b < kNumBands; ++b)
        c.gainCv[(size_t)b] = blockCV(buffer, kLowGainCvChannel + b);
    smoothedDepth.setTargetValue(*depthParam);
    smoothedThreshold.setTargetValue(*thresholdParam);
    smoothedUpward.setTargetValue(*upwardParam);
    smoothedDownward.setTargetValue(*downwardParam);
    for (int b = 0; b < kNumBands; ++b)
        smoothedBandGain[(size_t)b].setTargetValue(*bandGainParams[(size_t)b]);
    smoothedLowSplit.setTargetValue(
        modulateNormalised(*lowSplitParam, *lowSplitParam, blockCV(buffer, kLowSplitCvChannel)));
    smoothedHighSplit.setTargetValue(
        modulateNormalised(*highSplitParam, *highSplitParam, blockCV(buffer, kHighSplitCvChannel)));
    setBandTimes(modulateNormalised(*timeParam, *timeParam, blockCV(buffer, 3)));
    return c;
}

void MultibandCompressorModule::processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    // Borrow Left into Right's raw channel while Dual I/O is split and only Left is patched; before both branches.
    applyLeftRightNormalling(buffer);
    if (isBypassed()) {
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
            buffer.clear(ch, 0, buffer.getNumSamples());
        meters.clear();
        return;
    }
    if (isMuted()) {
        buffer.clear();
        meters.clear();
        return;
    }
    juce::ignoreUnused(midiMessages);
    const int numSamples = buffer.getNumSamples();
    if (numSamples == 0 || buffer.getNumChannels() < 2)
        return;

    juce::ScopedNoDenormals noDenormals;
    const Controls controls = readBlockControls(buffer);
    renderBands(buffer, controls, numSamples);
    for (auto& leg : legs)
        leg.flushTiny();
    for (auto& e : envelope)
        if (e < kSilentEnvelope)
            e = 0.0f;

    applyOutputLevel(buffer, 2);
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear(ch, 0, numSamples);
}

// Per sample: split both legs, follow each band with one linked peak detector (the louder leg), turn the band's level
// into a gain through bandGainDb, add the band gain, scale both by Depth, and sum the bands back. Depth 0 leaves every
// band at unity, so the output is the crossover's flat band sum.
void MultibandCompressorModule::renderBands(juce::AudioBuffer<float>& buffer, const Controls& c,
                                            int numSamples) noexcept {
    float* left = buffer.getWritePointer(0);
    float* right = buffer.getWritePointer(1);
    std::array<float, kNumBands> deepestCut{}, highestLift{};
    const float restLevel = juce::Decibels::decibelsToGain(
        modulateNormalised(*thresholdParam, smoothedThreshold.getCurrentValue(), c.thresholdCv) - kRestBelowThresholdDb,
        -200.0f);
    const int wakeSamples = (int)(0.001 * kWakeMs * sampleRate_);
    const int samplesToRest = (int)(0.001 * kRestMs * sampleRate_);
    for (int i = 0; i < numSamples; ++i) {
        if (i % kCoefficientStride == 0 && (smoothedLowSplit.isSmoothing() || smoothedHighSplit.isSmoothing()))
            updateCrossover(smoothedLowSplit.getCurrentValue(), smoothedHighSplit.getCurrentValue());
        smoothedLowSplit.getNextValue();
        smoothedHighSplit.getNextValue();
        const float depth = modulateNormalised(*depthParam, smoothedDepth.getNextValue(), c.depthCv);
        const float thresholdDb = modulateNormalised(*thresholdParam, smoothedThreshold.getNextValue(), c.thresholdCv);
        const float upward = modulateNormalised(*upwardParam, smoothedUpward.getNextValue(), c.upwardCv);
        const float downward = modulateNormalised(*downwardParam, smoothedDownward.getNextValue(), c.downwardCv);

        const auto l = synth::multiband::splitThreeWay(left[i], lowSplitCoefficients, highSplitCoefficients, legs[0]);
        const auto r = synth::multiband::splitThreeWay(right[i], lowSplitCoefficients, highSplitCoefficients, legs[1]);
        const float bandL[kNumBands] = {l.low, l.mid, l.high};
        const float bandR[kNumBands] = {r.low, r.mid, r.high};
        float outL = 0.0f, outR = 0.0f;
        for (int b = 0; b < kNumBands; ++b) {
            const auto bi = (size_t)b;
            const float in = std::max(std::abs(bandL[b]), std::abs(bandR[b]));
            if (envelope[bi] >= restLevel) {
                restSamples[bi] = 0;
            } else if (in >= restLevel && restSamples[bi] >= samplesToRest) {
                wakeSamplesLeft[bi] = wakeSamples;
                restSamples[bi] = 0;
            } else if (restSamples[bi] < samplesToRest) {
                ++restSamples[bi];
            }
            float coefficient = in > envelope[bi] ? attackCoefficient[bi] : releaseCoefficient[bi];
            if (wakeSamplesLeft[bi] > 0) {
                --wakeSamplesLeft[bi];
                if (in > envelope[bi])
                    coefficient = wakeAttackCoefficient[bi];
            }
            envelope[bi] = in + coefficient * (envelope[bi] - in);
            const float levelDb = juce::Decibels::gainToDecibels(envelope[bi], -200.0f);
            float lawDb = bandGainDb(levelDb, thresholdDb, upward, downward);
            // The lift never waits for the attack: a note after silence would otherwise get the whole lift (up to
            // kMaxLiftDb) on its first cycle, a pop on every note start. So the lift follows the band's peak at once,
            // while the cut keeps the attack time (a transient in a sounding band still passes before it is pulled
            // down; only a band waking from rest, above, is caught faster).
            if (lawDb > 0.0f && in > envelope[bi])
                lawDb = std::min(lawDb, std::max(0.0f, bandGainDb(juce::Decibels::gainToDecibels(in, -200.0f),
                                                                  thresholdDb, upward, downward)));
            const float gainDb =
                modulateNormalised(*bandGainParams[bi], smoothedBandGain[bi].getNextValue(), c.gainCv[bi]);
            const float appliedDb = depth * (lawDb + gainDb);
            deepestCut[bi] = std::min(deepestCut[bi], depth * lawDb);
            highestLift[bi] = std::max(highestLift[bi], depth * lawDb);
            const float gain = std::exp(appliedDb * kDbToNeper);
            outL += gain * bandL[b];
            outR += gain * bandR[b];
        }
        left[i] = outL;
        right[i] = outR;
    }
    for (int b = 0; b < kNumBands; ++b)
        meters.push(b, -deepestCut[(size_t)b], highestLift[(size_t)b], numSamples, sampleRate_);
}
