#pragma once

#include "../ModuleBase.h"
#include "ChorusCentreGlide.h"
#include "Modules/ParameterText.h"
#include <juce_dsp/juce_dsp.h>

// Feedback (-1..1) drives juce::dsp::Chorus's internal comb-filter loop; near its extremes a
// steady tone can build up well past unity before this module's own wet/dry mix and Level stage.
// ModuleGainAudit (Tests/Engine/GainStaging/ModuleGainAuditTests.cpp) measures a worst case of
// +18.90 dB (feedback at max); allow-listed there as expected feedback/resonance behaviour, not
// a gain-control bug. See docs/modules/fx-modules.md#chorus-module.
class ChorusModule : public ModuleBase {
public:
    static constexpr int kLevelCvChannel = 7;
    static constexpr int kPanCvChannel = 8;

    ChorusModule()
        : ModuleBase("Chorus", 9, 2,
                     synth::WithSnapshots{}) { // 2 audio + 7 CV (Rate, Depth, Centre Delay, Feedback, Mix, Level, Pan)
        addParameter(rateParam =
                         new juce::AudioParameterFloat("rate", "Rate", juce::NormalisableRange<float>(0.1f, 10.0f),
                                                       0.5f, synth::frequencyAttributes()));
        addParameter(depthParam =
                         new juce::AudioParameterFloat("depth", "Depth", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.5f, synth::fractionPercentAttributes()));
        addParameter(centreDelayParam = new juce::AudioParameterFloat("centreDelay", "Centre Delay",
                                                                      juce::NormalisableRange<float>(1.0f, 30.0f), 7.0f,
                                                                      synth::millisecondsAttributes()));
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
        chorus.prepare(spec);
        lineStale_ = false;
        chorus.reset();

        smoothedRate.reset(sampleRate, 0.05);
        smoothedDepth.reset(sampleRate, 0.005);
        // Centre Delay is added straight onto the modulated delay-line read position inside
        // juce::dsp::Chorus, so a per-block step jumps the read head by (delta_ms * fs / 1000)
        // samples — an audible discontinuity. 50 ms, matching Rate.
        smoothedCentreDelay.reset(sampleRate, 0.05);
        smoothedRate.setCurrentAndTargetValue(*rateParam);
        smoothedDepth.setCurrentAndTargetValue(*depthParam);
        smoothedCentreDelay.setCurrentAndTargetValue(*centreDelayParam);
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
            lineStale_ = true; // the delay line is not run while bypassed
            return;
        }
        if (isMuted()) {
            clearOutputs(buffer);
            lineStale_ = true;
            return;
        }

        juce::ignoreUnused(midiMessages);
        if (lineStale_) {
            // Resume from silence: the line still holds what it heard before the bypass or mute. Mix
            // restarts from 0 and ramps up (juce::dsp::Chorus ramps it), so the first echoes fade in.
            chorus.setMix(0.0f);
            chorus.reset();
            lineStale_ = false;
        }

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
        smoothedCentreDelay.setTargetValue(*centreDelayParam);

        float rate = juce::jlimit(0.1f, 10.0f, smoothedRate.getCurrentValue() + cvRateVal * kRateHzPerCv);
        float depth = juce::jlimit(0.0f, 1.0f, smoothedDepth.getCurrentValue() + cvDepthVal);

        chorus.setRate(rate);
        chorus.setDepth(depth);
        // Centre Delay / Feedback / Mix CV (ch4-6) follows the normalised convention
        // (docs/modules/modulation.md#cv-in-normalised-units): +1.0 sweeps the knob to its maximum.
        // Read once per block like Rate/Depth above — all three land in juce::dsp::Chorus setters
        // (Centre Delay then glides per sample while its smoother runs, below).
        const float centreCv = blockCV(buffer, 4);
        chorus.setCentreDelay(modulateNormalised(*centreDelayParam, smoothedCentreDelay.getCurrentValue(), centreCv));
        // Feedback and Mix are already ramped inside juce::dsp::Chorus (a per-channel
        // SmoothedValue and a DryWetMixer), so smoothing them again here would only add lag.
        chorus.setFeedback(modulateNormalised(*feedbackParam, *feedbackParam, blockCV(buffer, 5)));
        chorus.setMix(modulateNormalised(*mixParam, *mixParam, blockCV(buffer, 6)));

        juce::dsp::AudioBlock<float> fullBlock(buffer);
        juce::dsp::AudioBlock<float> audioBlock = fullBlock.getSubsetChannelBlock(0, 2);
        // A gliding Centre Delay is applied a couple of samples at a time (see processWithCentreGlide).
        synth::processWithCentreGlide(chorus, audioBlock, smoothedCentreDelay, [&](float centre) {
            chorus.setCentreDelay(modulateNormalised(*centreDelayParam, centre, centreCv));
        });

        applyOutputLevel(buffer, 2);

        // Clear CV channels to prevent leaking to downstream modules
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
            buffer.clear(ch, 0, numSamples);

        smoothedRate.skip(numSamples);
        smoothedDepth.skip(numSamples);
    }

    juce::String getInputPortLabel(int i) const override {
        if (const auto snap = snapInputLabel(i, stereoVisibleInputCount(7)))
            return *snap;
        const juce::String cv[] = {"Rate", "Depth", "Centre Delay", "Feedback", "Mix", "Level", "Pan"};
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
                                {"Centre Delay", 4, "centreDelay"},
                                {"Feedback", 5, "feedback"},
                                {"Mix", 6, "mix"},
                                {"Level", kLevelCvChannel, "outputLevel", true},
                                {"Pan", kPanCvChannel, "pan", true}});
    }
    // Pure audio FX — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::Chorus; }

private:
    static constexpr float kRateHzPerCv = 5.0f;
    juce::dsp::Chorus<float> chorus;
    bool lineStale_ = false; // bypassed or muted since the delay line last ran

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedRate;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedDepth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedCentreDelay;

    juce::AudioParameterFloat* rateParam;
    juce::AudioParameterFloat* depthParam;
    juce::AudioParameterFloat* centreDelayParam;
    juce::AudioParameterFloat* feedbackParam;
    juce::AudioParameterFloat* mixParam;
};
