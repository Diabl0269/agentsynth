#pragma once

#include "../ModuleBase.h"
#include "Modules/ParameterText.h"
#include <juce_dsp/juce_dsp.h>

// Feedback (-1..1) drives juce::dsp::Phaser's internal allpass loop; either polarity can
// resonate, and near the extremes a steady tone builds up well past unity before this module's
// own wet/dry mix and Level stage. ModuleGainAudit (Tests/Engine/GainStaging/
// ModuleGainAuditTests.cpp) measures a worst case of +13.56 dB at feedback's MINIMUM (-1), not
// the maximum; allow-listed there as expected feedback/resonance behaviour. See
// docs/modules/fx-modules.md#phaser-module.
class PhaserModule : public ModuleBase {
public:
    static constexpr int kLevelCvChannel = 7;
    static constexpr int kPanCvChannel = 8;

    PhaserModule()
        : ModuleBase("Phaser", 9, 2,
                     synth::WithSnapshots{}) { // 2 audio + 7 CV (Rate, Depth, Centre Freq, Feedback, Mix, Level, Pan)
        addParameter(rateParam =
                         new juce::AudioParameterFloat("rate", "Rate", juce::NormalisableRange<float>(0.1f, 20.0f),
                                                       1.0f, synth::frequencyAttributes()));
        addParameter(depthParam =
                         new juce::AudioParameterFloat("depth", "Depth", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.5f, synth::fractionPercentAttributes()));
        addParameter(centreFreqParam = new juce::AudioParameterFloat("centreFreq", "Centre Freq",
                                                                     synth::logFrequencyRange(200.0f, 10000.0f),
                                                                     1300.0f, synth::frequencyAttributes()));
        addParameter(feedbackParam = new juce::AudioParameterFloat("feedback", "Feedback",
                                                                   juce::NormalisableRange<float>(-1.0f, 1.0f), 0.0f,
                                                                   synth::fractionPercentAttributes()));
        addParameter(mixParam = new juce::AudioParameterFloat("mix", "Mix", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                              0.5f, synth::fractionPercentAttributes()));
        addOutputLevelParameter(1.0f, kLevelCvChannel);
        addMuteParameter();
        addPanParameter(kPanCvChannel); // shared output stage: this module keeps its own Mix
        addSnapshotParameters();
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        juce::dsp::ProcessSpec spec;
        spec.sampleRate = sampleRate;
        spec.maximumBlockSize = (juce::uint32)samplesPerBlock;
        spec.numChannels = 2;
        phaser.prepare(spec);
        phaser.reset();

        smoothedRate.reset(sampleRate, 0.05);
        smoothedDepth.reset(sampleRate, 0.005);
        // Centre Freq is the allpass bank's cutoff: stepping it swaps every stage's coefficients
        // at once, which lands as a step in the notched output. Multiplicative so the ramp is
        // even in pitch, 50 ms to match Rate.
        smoothedCentreFreq.reset(sampleRate, 0.05);
        smoothedRate.setCurrentAndTargetValue(*rateParam);
        smoothedDepth.setCurrentAndTargetValue(*depthParam);
        smoothedCentreFreq.setCurrentAndTargetValue(*centreFreqParam);
        prepareOutputLevel(sampleRate);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Borrow Left into Right's raw channel, sample-exact, while Dual I/O is
        // split and only Left is patched. Must run before the bypass/mute branches below so
        // both see a filled Right leg exactly as if the user had cabled it.
        applyLeftRightNormalling(buffer);

        if (isBypassed()) {
            // Pass dry audio through; clear CV channels so mod signals don't leak downstream
            for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
                buffer.clear(ch, 0, buffer.getNumSamples());
            return;
        }
        if (isMuted()) {
            clearOutputs(buffer);
            return;
        }

        juce::ignoreUnused(midiMessages);

        const int numSamples = buffer.getNumSamples();
        if (numSamples == 0 || buffer.getNumChannels() < 2)
            return;

        const float* cvRate = (buffer.getNumChannels() > 2) ? buffer.getReadPointer(2) : nullptr;
        const float* cvDepth = (buffer.getNumChannels() > 3) ? buffer.getReadPointer(3) : nullptr;

        float cvRateVal = 0.0f;
        float cvDepthVal = 0.0f;

        if (cvRate) {
            float rms = 0.0f;
            for (int i = 0; i < numSamples; ++i)
                rms += cvRate[i] * cvRate[i];
            if ((rms / numSamples) > 1e-4f)
                cvRateVal = cvRate[0];
        }
        if (cvDepth) {
            float rms = 0.0f;
            for (int i = 0; i < numSamples; ++i)
                rms += cvDepth[i] * cvDepth[i];
            if ((rms / numSamples) > 1e-4f)
                cvDepthVal = cvDepth[0];
        }

        smoothedRate.setTargetValue(*rateParam);
        smoothedDepth.setTargetValue(*depthParam);
        smoothedCentreFreq.setTargetValue(*centreFreqParam);

        float rate = juce::jlimit(0.1f, 20.0f, smoothedRate.getCurrentValue() + cvRateVal * kRateHzPerCv);
        float depth = juce::jlimit(0.0f, 1.0f, smoothedDepth.getCurrentValue() + cvDepthVal);

        phaser.setRate(rate);
        phaser.setDepth(depth);
        // Centre Freq / Feedback / Mix CV (ch4-6) follows the normalised convention
        // (docs/modules/modulation.md#cv-in-normalised-units): +1.0 sweeps the knob to its maximum.
        // Read once per block like Rate/Depth above — all three land in juce::dsp::Phaser setters.
        phaser.setCentreFrequency(
            modulateNormalised(*centreFreqParam, smoothedCentreFreq.getCurrentValue(), blockCV(buffer, 4)));
        // Feedback and Mix are already ramped inside juce::dsp::Phaser (a per-channel
        // SmoothedValue and a DryWetMixer), so smoothing them again here would only add lag.
        phaser.setFeedback(modulateNormalised(*feedbackParam, *feedbackParam, blockCV(buffer, 5)));
        phaser.setMix(modulateNormalised(*mixParam, *mixParam, blockCV(buffer, 6)));

        juce::dsp::AudioBlock<float> fullBlock(buffer);
        juce::dsp::AudioBlock<float> audioBlock = fullBlock.getSubsetChannelBlock(0, 2);
        juce::dsp::ProcessContextReplacing<float> context(audioBlock);
        phaser.process(context);

        applyOutputLevel(buffer, 2);

        // Clear CV channels to prevent leaking to downstream modules
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
            buffer.clear(ch, 0, numSamples);

        smoothedRate.skip(numSamples);
        smoothedDepth.skip(numSamples);
        smoothedCentreFreq.skip(numSamples);
    }

    juce::String getInputPortLabel(int i) const override {
        if (const auto snap = snapInputLabel(i, stereoVisibleInputCount(7)))
            return *snap;
        const juce::String cv[] = {"Rate", "Depth", "Centre Freq", "Feedback", "Mix", "Level", "Pan"};
        return stereoInputLabel(i, 7, cv);
    }
    juce::String getOutputPortLabel(int i) const override { return stereoOutputLabel(i); }
    int getVisibleInputPortCount() const override { return stereoVisibleInputCount(7) + snapJackCount(); }
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    LogicalPort mapInputChannel(int raw) const override {
        return snapInputPort(raw, stereoVisibleInputCount(7)).value_or(mapStereoPairInput(raw, 7));
    }
    // This module reads its audio input through mapStereoPairInput/mapStereoKeyInput
    // above -- a genuine stereo pair, eligible for render-time L->R normalling.
    bool hasStereoAudioInputPair() const override { return true; }
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }

    // Level and Pan are appended last and reached through their knobs; paramId binds each jack to its knob ("Rate" is
    // the jack label, "Rate" the knob) so the card rings it and accepts a cable dropped on it.
    float cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const override;

    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"Rate", 2, "rate"},
                                {"Depth", 3, "depth"},
                                {"Centre Freq", 4, "centreFreq"},
                                {"Feedback", 5, "feedback"},
                                {"Mix", 6, "mix"},
                                {"Level", kLevelCvChannel, "outputLevel", true},
                                {"Pan", kPanCvChannel, "pan", true}});
    }
    // Pure audio FX — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::Phaser; }

private:
    static constexpr float kRateHzPerCv = 10.0f;
    juce::dsp::Phaser<float> phaser;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedRate;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedDepth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothedCentreFreq{1300.0f};

    juce::AudioParameterFloat* rateParam;
    juce::AudioParameterFloat* depthParam;
    juce::AudioParameterFloat* centreFreqParam;
    juce::AudioParameterFloat* feedbackParam;
    juce::AudioParameterFloat* mixParam;
};
