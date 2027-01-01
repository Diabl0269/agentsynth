#pragma once

#include "../GainReductionMeterSource.h"
#include "../ModuleBase.h"
#include "Modules/ParameterText.h"
#include <algorithm>
#include <cmath>
#include <juce_dsp/juce_dsp.h>

// Stereo compressor with a Key (sidechain) input: while a cable reaches Key L/R the detector listens to
// the key instead of the module's own audio. See docs/modules/fx-modules.md#compressor-module.
class CompressorModule
    : public ModuleBase
    , public GainReductionMeterSource {
public:
    static constexpr int kNumCvInputs = 5;
    static constexpr int kKeyBase = sidechainKeyBase(kNumCvInputs); // Key L = 7, Key R = 8
    static constexpr int kKneeCvChannel = kKeyBase + 2;
    static constexpr int kMixCvChannel = kKneeCvChannel + 1;
    static constexpr int kPanCvChannel = kMixCvChannel + 1; // appended after the key pair

    CompressorModule()
        : ModuleBase("Compressor", 12, 2, synth::WithSnapshots{}) { // 2 audio + 5 CV (Threshold, Ratio, Attack,
                                                                    // Release, Makeup) + Key L/R + Knee, Mix, Pan
        addParameter(thresholdParam = new juce::AudioParameterFloat("threshold", "Threshold",
                                                                    juce::NormalisableRange<float>(-60.0f, 0.0f),
                                                                    -12.0f, synth::decibelsAttributes()));
        addParameter(ratioParam =
                         new juce::AudioParameterFloat("ratio", "Ratio", juce::NormalisableRange<float>(1.0f, 20.0f),
                                                       4.0f, synth::ratioAttributes()));
        addParameter(attackParam =
                         new juce::AudioParameterFloat("attack", "Attack", juce::NormalisableRange<float>(0.1f, 200.0f),
                                                       10.0f, synth::millisecondsAttributes()));
        addParameter(releaseParam = new juce::AudioParameterFloat("release", "Release",
                                                                  juce::NormalisableRange<float>(10.0f, 1000.0f),
                                                                  100.0f, synth::millisecondsAttributes()));
        addParameter(makeupGainParam = new juce::AudioParameterFloat("makeupGain", "Makeup Gain",
                                                                     juce::NormalisableRange<float>(-20.0f, 40.0f),
                                                                     0.0f, synth::decibelsAttributes()));
        // Width of the soft knee centred on the threshold; 0 is the hard knee every patch had before.
        addParameter(kneeParam =
                         new juce::AudioParameterFloat("knee", "Knee", juce::NormalisableRange<float>(0.0f, 24.0f),
                                                       0.0f, synth::decibelsAttributes()));
        addMuteParameter();
        addMixParameter(kMixCvChannel); // shared output stage: added after Mute so no existing index moves
        addPanParameter(kPanCvChannel);
        addSnapshotParameters();
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        prepareOutputStage(sampleRate, samplesPerBlock);
        juce::dsp::ProcessSpec spec;
        spec.sampleRate = sampleRate;
        spec.maximumBlockSize = (juce::uint32)samplesPerBlock;
        spec.numChannels = 2;
        // Own detector: one peak envelope per leg, the ballistics juce::dsp::Compressor used.
        envelope.prepare(spec);
        envelope.setLevelCalculationType(juce::dsp::BallisticsFilterLevelCalculationType::peak);
        envelope.reset();

        // The keyed detector: one linked envelope (see processKeyed), peak-rectified like the own
        // detector so a key behaves like the audio it replaces.
        spec.numChannels = 1;
        keyEnvelope.prepare(spec);
        keyEnvelope.setLevelCalculationType(juce::dsp::BallisticsFilterLevelCalculationType::peak);
        keyEnvelope.reset();
        wasKeyed = false;
        meter.clear();
        sampleRate_ = sampleRate;

        smoothedThreshold.reset(sampleRate, 0.01);
        smoothedMakeupGain.reset(sampleRate, 0.005);
        // Ratio sets the slope of the gain computer, so stepping it steps the applied gain
        // reduction exactly like Threshold does. Same 10 ms block-rate treatment.
        smoothedRatio.reset(sampleRate, 0.01);
        // The knee width shapes the same gain law, so a step in it steps the applied reduction too.
        smoothedKnee.reset(sampleRate, 0.01);
        smoothedKnee.setCurrentAndTargetValue(*kneeParam);
        // Attack and Release glide as times (evenly in log terms), so a jump of the knob re-tunes the
        // detector over 20 ms instead of switching its coefficient in one sample.
        smoothedAttack.reset(sampleRate, 0.02);
        smoothedRelease.reset(sampleRate, 0.02);
        smoothedAttack.setCurrentAndTargetValue(*attackParam);
        smoothedRelease.setCurrentAndTargetValue(*releaseParam);
        smoothedThreshold.setCurrentAndTargetValue(*thresholdParam);
        smoothedMakeupGain.setCurrentAndTargetValue(*makeupGainParam);
        smoothedRatio.setCurrentAndTargetValue(*ratioParam);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Borrow Left into Right's raw channel, sample-exact, while Dual I/O is
        // split and only Left is patched. Must run before the bypass/mute branches below so
        // both see a filled Right leg exactly as if the user had cabled it.
        applyLeftRightNormalling(buffer);

        if (isBypassed()) {
            // Dry audio passes through untouched.
            meter.clear();
            return;
        }
        if (isMuted()) {
            clearOutputs(buffer);
            meter.clear();
            return;
        }

        juce::ignoreUnused(midiMessages);

        const int numSamples = buffer.getNumSamples();
        if (numSamples == 0 || buffer.getNumChannels() < 2)
            return;

        smoothedThreshold.setTargetValue(*thresholdParam);
        smoothedMakeupGain.setTargetValue(*makeupGainParam);
        smoothedRatio.setTargetValue(*ratioParam);
        smoothedKnee.setTargetValue(*kneeParam);
        smoothedAttack.setTargetValue(*attackParam);
        smoothedRelease.setTargetValue(*releaseParam);

        // CV (ch2-6, Knee ch9) follows the normalised convention (docs/modules/modulation.md#cv-in-normalised-units)
        // and is held for the block. Threshold/Ratio/Knee/Attack/Release CV rides on top of the smoothed
        // base, so a knob move still ramps while the CV steps.
        motion_.thresholdCv = blockCV(buffer, 2);
        motion_.ratioCv = blockCV(buffer, 3);
        motion_.attackCv = blockCV(buffer, 4);
        motion_.releaseCv = blockCV(buffer, 5);
        motion_.kneeCv = blockCV(buffer, kKneeCvChannel);
        const float thresholdDb =
            modulateNormalised(*thresholdParam, smoothedThreshold.getCurrentValue(), motion_.thresholdCv);
        const float ratio = modulateNormalised(*ratioParam, smoothedRatio.getCurrentValue(), motion_.ratioCv);
        const float kneeDb = modulateNormalised(*kneeParam, smoothedKnee.getCurrentValue(), motion_.kneeCv);
        const float attackMs = modulateNormalised(*attackParam, smoothedAttack.getCurrentValue(), motion_.attackCv);
        const float releaseMs = modulateNormalised(*releaseParam, smoothedRelease.getCurrentValue(), motion_.releaseCv);
        setDetectorTimes(attackMs, releaseMs);
        gainLaw.set(thresholdDb, ratio, kneeDb);
        // While any of them glides, the gain law and detector times are re-evaluated every sample
        // (stepMotion); at rest nothing changes inside the loops.
        motion_.active = smoothedThreshold.isSmoothing() || smoothedRatio.isSmoothing() || smoothedKnee.isSmoothing() ||
                         smoothedAttack.isSmoothing() || smoothedRelease.isSmoothing();

        // Keyed only while a cable reaches a Key jack (published from the message thread — never
        // inferred from the key's level) and the buffer actually carries the key channels.
        const bool keyed = isSidechainConnected() && buffer.getNumChannels() >= kKeyBase + 2;
        if (keyed != wasKeyed) {
            // Each detector resumes from rest rather than from a stale envelope of another signal.
            envelope.reset();
            keyEnvelope.reset();
            wasKeyed = keyed;
        }

        const float deepestGain = keyed ? processKeyed(buffer) : processOwn(buffer);
        meter.push(-juce::Decibels::gainToDecibels(deepestGain, -100.0f), numSamples, sampleRate_);

        // Apply makeup gain per-sample (smoothed); the CV offset is a per-block dB shift on top.
        const float makeupCV = blockCV(buffer, 6);
        for (int i = 0; i < numSamples; ++i) {
            const float makeupDb = modulateNormalised(*makeupGainParam, smoothedMakeupGain.getNextValue(), makeupCV);
            const float linearGain = juce::Decibels::decibelsToGain(makeupDb);
            buffer.getWritePointer(0)[i] *= linearGain;
            buffer.getWritePointer(1)[i] *= linearGain;
        }
    }

    juce::String getInputPortLabel(int i) const override {
        if (const auto snap = snapInputLabel(i, kneeJack() + 3))
            return *snap;
        const juce::String cv[] = {"Threshold", "Ratio", "Attack", "Release", "Makeup"};
        const juce::String appended[] = {"Knee", "Mix", "Pan"};
        const int extra = i - kneeJack();
        if (extra >= 0 && extra < 3)
            return appended[extra];
        return stereoKeyInputLabel(i, kNumCvInputs, cv);
    }
    juce::String getOutputPortLabel(int i) const override { return stereoOutputLabel(i); }
    int getVisibleInputPortCount() const override { return kneeJack() + 3 + snapJackCount(); }
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    LogicalPort mapInputChannel(int raw) const override {
        if (const auto snap = snapInputPort(raw, kneeJack() + 3))
            return *snap;
        if (raw < kKneeCvChannel)
            return mapStereoKeyInput(raw, kNumCvInputs);
        LogicalPort p;
        p.visibleJackIndex = kneeJack() + raw - kKneeCvChannel;
        p.role = PortRole::ModCV;
        p.isPolyGroupHead = true;
        p.polyVoiceSpan = 1;
        return p;
    }
    // This module reads its audio input through mapStereoPairInput/mapStereoKeyInput
    // above -- a genuine stereo pair, eligible for render-time L->R normalling.
    bool hasStereoAudioInputPair() const override { return true; }
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }

    // Mix and Pan are appended last and reached through their knobs; paramId binds each jack to its knob ("Threshold"
    // is the jack label, "Threshold (dB)" the knob) so the card rings it and accepts a drop on it.
    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"Threshold", 2, "threshold"},
                                {"Ratio", 3, "ratio"},
                                {"Attack", 4, "attack"},
                                {"Release", 5, "release"},
                                {"Makeup", 6, "makeupGain"},
                                {"Knee", kKneeCvChannel, "knee"},
                                {"Mix", kMixCvChannel, "mix", true},
                                {"Pan", kPanCvChannel, "pan", true}});
    }

    float getGainReductionDb() const override { return meter.get(); }
    // Pure audio FX — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::Compressor; }

private:
    /** Visible jack of the Knee CV: the jack after the audio pair, the CV jacks and the key. */
    int kneeJack() const { return stereoKeyVisibleInputCount(kNumCvInputs); }

    /** The static gain law. With no knee it is exactly juce::dsp::Compressor's (a hard knee: unity
        under the threshold, env/threshold to the power 1/ratio - 1 above), so a patch saved before
        Knee existed renders sample for sample as it did. A knee blends the two over `knee` dB
        centred on the threshold (the standard quadratic soft knee). */
    struct GainLaw {
        float thresholdDb = 0.0f, threshold = 1.0f, thresholdInverse = 1.0f, ratioInverse = 1.0f;
        float kneeDb = 0.0f, kneeStart = 1.0f;

        void set(float newThresholdDb, float ratio, float newKneeDb) {
            thresholdDb = newThresholdDb;
            threshold = juce::Decibels::decibelsToGain(newThresholdDb, -200.0f);
            thresholdInverse = 1.0f / threshold;
            ratioInverse = 1.0f / ratio;
            kneeDb = newKneeDb > 1.0e-3f ? newKneeDb : 0.0f;
            kneeStart = juce::Decibels::decibelsToGain(newThresholdDb - 0.5f * kneeDb, -200.0f);
        }

        float gain(float env) const noexcept {
            if (kneeDb == 0.0f)
                return env < threshold ? 1.0f : std::pow(env * thresholdInverse, ratioInverse - 1.0f);
            if (env < kneeStart)
                return 1.0f;
            const float over = juce::Decibels::gainToDecibels(env, -200.0f) - thresholdDb;
            const float slope = ratioInverse - 1.0f;
            const float below = over + 0.5f * kneeDb; // distance into the knee
            const float reductionDb = over >= 0.5f * kneeDb ? slope * over : slope * below * below / (2.0f * kneeDb);
            return std::exp(reductionDb * 0.115129255f); // ln(10) / 20
        }
    };

    // Own detector: each leg listens to itself, as juce::dsp::Compressor did. Returns the lowest
    // gain applied (1 = untouched) for the gain-reduction meter.
    float processOwn(juce::AudioBuffer<float>& buffer) {
        if (motion_.active)
            return processOwnMoving(buffer);
        float deepest = 1.0f;
        for (int ch = 0; ch < 2; ++ch) {
            float* data = buffer.getWritePointer(ch);
            for (int i = 0, n = buffer.getNumSamples(); i < n; ++i) {
                const float gain = gainLaw.gain(envelope.processSample(ch, data[i]));
                data[i] = gain * data[i];
                deepest = std::min(deepest, gain);
            }
        }
        return deepest;
    }

    // processOwn while a setting glides: sample-major, so both legs share each sample's gain law.
    float processOwnMoving(juce::AudioBuffer<float>& buffer) {
        float deepest = 1.0f;
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        for (int i = 0, n = buffer.getNumSamples(); i < n; ++i) {
            stepMotion();
            const float gainL = gainLaw.gain(envelope.processSample(0, left[i]));
            const float gainR = gainLaw.gain(envelope.processSample(1, right[i]));
            left[i] = gainL * left[i];
            right[i] = gainR * right[i];
            deepest = std::min(deepest, std::min(gainL, gainR));
        }
        return deepest;
    }

    /** Advances every gliding setting by one sample and re-derives the gain law and detector times from it. */
    void stepMotion() noexcept {
        const bool timesMoving = smoothedAttack.isSmoothing() || smoothedRelease.isSmoothing();
        const bool lawMoving =
            smoothedThreshold.isSmoothing() || smoothedRatio.isSmoothing() || smoothedKnee.isSmoothing();
        const float thresholdDb =
            modulateNormalised(*thresholdParam, smoothedThreshold.getNextValue(), motion_.thresholdCv);
        const float ratio = modulateNormalised(*ratioParam, smoothedRatio.getNextValue(), motion_.ratioCv);
        const float kneeDb = modulateNormalised(*kneeParam, smoothedKnee.getNextValue(), motion_.kneeCv);
        const float attackMs = modulateNormalised(*attackParam, smoothedAttack.getNextValue(), motion_.attackCv);
        const float releaseMs = modulateNormalised(*releaseParam, smoothedRelease.getNextValue(), motion_.releaseCv);
        if (lawMoving)
            gainLaw.set(thresholdDb, ratio, kneeDb);
        if (timesMoving)
            setDetectorTimes(attackMs, releaseMs);
    }

    void setDetectorTimes(float attackMs, float releaseMs) noexcept {
        envelope.setAttackTime(attackMs);
        envelope.setReleaseTime(releaseMs);
        keyEnvelope.setAttackTime(attackMs);
        keyEnvelope.setReleaseTime(releaseMs);
    }

    // The keyed path: the same peak ballistics and gain law, but ONE envelope driven by
    // max(|Key L|, |Key R|) and applied to both legs, so a mono key patched into Key L alone still
    // ducks the whole stereo image. Returns the lowest gain applied, as processOwn does.
    float processKeyed(juce::AudioBuffer<float>& buffer) {
        float deepest = 1.0f;
        const float* keyL = buffer.getReadPointer(kKeyBase);
        const float* keyR = buffer.getReadPointer(kKeyBase + 1);
        float* left = buffer.getWritePointer(0);
        float* right = buffer.getWritePointer(1);
        for (int i = 0, n = buffer.getNumSamples(); i < n; ++i) {
            if (motion_.active)
                stepMotion();
            const float env = keyEnvelope.processSample(0, std::max(std::abs(keyL[i]), std::abs(keyR[i])));
            const float gain = gainLaw.gain(env);
            left[i] *= gain;
            right[i] *= gain;
            deepest = std::min(deepest, gain);
        }
        keyEnvelope.snapToZero();
        return deepest;
    }

    /** The block's held CV offsets, and whether any setting is gliding this block. */
    struct Motion {
        bool active = false;
        float thresholdCv = 0.0f, ratioCv = 0.0f, attackCv = 0.0f, releaseCv = 0.0f, kneeCv = 0.0f;
    };

    GainLaw gainLaw;
    Motion motion_;
    juce::dsp::BallisticsFilter<float> envelope;
    juce::dsp::BallisticsFilter<float> keyEnvelope;
    bool wasKeyed = false;
    double sampleRate_ = 44100.0;
    synth::GainReductionMeter meter;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedThreshold;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedMakeupGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedRatio;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedKnee;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothedAttack{10.0f};
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothedRelease{100.0f};

    juce::AudioParameterFloat* thresholdParam;
    juce::AudioParameterFloat* ratioParam;
    juce::AudioParameterFloat* attackParam;
    juce::AudioParameterFloat* releaseParam;
    juce::AudioParameterFloat* makeupGainParam;
    juce::AudioParameterFloat* kneeParam;
};
