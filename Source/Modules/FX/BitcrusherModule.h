#pragma once

#include "../ModuleBase.h"
#include "Modules/ParameterText.h"

class BitcrusherModule : public ModuleBase {
public:
    static constexpr int kLevelCvChannel = 6;
    static constexpr int kPanCvChannel = 7;

    BitcrusherModule()
        : ModuleBase("Bitcrusher", 8, 2,
                     synth::WithSnapshots{}) // 2 Audio + 6 CV (Rate, Depth, Mix, Dither, Level, Pan)
    {
        addParameter(rateParam = new juce::AudioParameterFloat("rate", "Rate Reduction",
                                                               juce::NormalisableRange<float>(1.0f, 50.0f), 1.0f,
                                                               synth::ratioAttributes()));
        addParameter(depthParam = new juce::AudioParameterFloat("depth", "Bit Depth",
                                                                juce::NormalisableRange<float>(1.0f, 24.0f), 24.0f,
                                                                synth::bitsAttributes()));
        addParameter(mixParam = new juce::AudioParameterFloat("mix", "Mix", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                              1.0f, synth::fractionPercentAttributes()));
        addParameter(ditherParam =
                         new juce::AudioParameterFloat("dither", "Dither", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                       0.0f, synth::fractionPercentAttributes()));
        addOutputLevelParameter(1.0f, kLevelCvChannel);
        addMuteParameter();
        addPanParameter(kPanCvChannel); // shared output stage: this module keeps its own Mix
        addSnapshotParameters();
        enableVisualBuffer(true);
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        currentSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;

        dryBuffer.setSize(2, samplesPerBlock);

        smoothedRate.reset(currentSampleRate, 0.005);
        smoothedDepth.reset(currentSampleRate, 0.005);
        smoothedMix.reset(currentSampleRate, 0.005);
        smoothedDither.reset(currentSampleRate, 0.005);

        smoothedRate.setCurrentAndTargetValue(*rateParam);
        smoothedDepth.setCurrentAndTargetValue(*depthParam);
        smoothedMix.setCurrentAndTargetValue(*mixParam);
        smoothedDither.setCurrentAndTargetValue(*ditherParam);

        phase = 0.0f;
        lastSample[0] = 0.0f;
        lastSample[1] = 0.0f;

        prepareOutputLevel(currentSampleRate);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        // Borrow Left into Right's raw channel, sample-exact, while Dual I/O is
        // split and only Left is patched. Must run before the bypass/mute branches below so
        // both see a filled Right leg exactly as if the user had cabled it.
        applyLeftRightNormalling(buffer);

        juce::ignoreUnused(midiMessages);
        int numSamples = buffer.getNumSamples();
        int numChannels = buffer.getNumChannels();

        if (numSamples == 0 || numChannels == 0)
            return;

        if (isMuted()) {
            clearOutputs(buffer);
            if (auto* vb = getVisualBuffer())
                vb->pushConstant(0.0f, buffer.getNumSamples());
            return;
        }

        if (isBypassed()) { // dry audio passes through untouched
            if (auto* vb = getVisualBuffer())
                vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                             isDualIO() ? rightAudioLegChannel() : 0, buffer.getNumSamples());
            return;
        }

        if (numChannels < 2 || dryBuffer.getNumSamples() < numSamples) {
            return;
        }

        const float* cvRate = (numChannels > 2) ? buffer.getReadPointer(2) : nullptr;
        const float* cvDepth = (numChannels > 3) ? buffer.getReadPointer(3) : nullptr;
        const float* cvMix = (numChannels > 4) ? buffer.getReadPointer(4) : nullptr;
        const float* cvDither = (numChannels > 5) ? buffer.getReadPointer(5) : nullptr;

        bool cvRateActive = isChannelActive(cvRate, numSamples);
        bool cvDepthActive = isChannelActive(cvDepth, numSamples);
        bool cvMixActive = isChannelActive(cvMix, numSamples);
        bool cvDitherActive = isChannelActive(cvDither, numSamples);

        smoothedRate.setTargetValue(*rateParam);
        smoothedDepth.setTargetValue(*depthParam);
        smoothedMix.setTargetValue(*mixParam);
        smoothedDither.setTargetValue(*ditherParam);

        for (int ch = 0; ch < 2; ++ch)
            dryBuffer.copyFrom(ch, 0, buffer.getReadPointer(ch), numSamples);

        float* outL = buffer.getWritePointer(0);
        float* outR = buffer.getWritePointer(1);

        float rateScale = static_cast<float>(currentSampleRate / 44100.0);

        for (int i = 0; i < numSamples; ++i) {
            float rateMod = cvRateActive ? cvRate[i] * kRatePerCv : 0.0f;
            float depthMod = cvDepthActive ? cvDepth[i] * kDepthPerCv : 0.0f;
            float mixMod = cvMixActive ? cvMix[i] : 0.0f;
            float ditherMod = cvDitherActive ? cvDither[i] : 0.0f;

            float currentRate = juce::jlimit(1.0f, 50.0f, smoothedRate.getNextValue() + rateMod) * rateScale;
            float currentDepth = juce::jlimit(1.0f, 24.0f, smoothedDepth.getNextValue() + depthMod);
            float currentMix = juce::jlimit(0.0f, 1.0f, smoothedMix.getNextValue() + mixMod);
            float currentDither = juce::jlimit(0.0f, 1.0f, smoothedDither.getNextValue() + ditherMod);

            float steps = std::pow(2.0f, currentDepth);

            phase += 1.0f;
            if (phase >= currentRate) {
                while (phase >= currentRate) {
                    phase -= currentRate;
                }

                for (int ch = 0; ch < 2; ++ch) {
                    float input = dryBuffer.getSample(ch, i);

                    if (currentDither > 0.0f) {
                        float noise = random.nextFloat() * 2.0f - 1.0f;
                        input += noise * currentDither * 0.1f;
                    }

                    float quantized = juce::jlimit(-1.0f, 1.0f, std::round(input * steps) / steps);
                    lastSample[ch] = quantized;
                }
            }

            outL[i] = dryBuffer.getSample(0, i) * (1.0f - currentMix) + lastSample[0] * currentMix;
            outR[i] = dryBuffer.getSample(1, i) * (1.0f - currentMix) + lastSample[1] * currentMix;
        }

        // Applied before the scope push so the visualiser shows the actual module output.
        applyOutputLevel(buffer, 2);

        if (auto* vb = getVisualBuffer()) {
            vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                         isDualIO() ? rightAudioLegChannel() : 0, numSamples);
        }
    }

    juce::String getInputPortLabel(int i) const override {
        if (const auto snap = snapInputLabel(i, stereoVisibleInputCount(6)))
            return *snap;
        const juce::String cv[] = {"Rate", "Depth", "Mix", "Dither", "Level", "Pan"};
        return stereoInputLabel(i, 6, cv);
    }
    juce::String getOutputPortLabel(int i) const override { return stereoOutputLabel(i); }
    int getVisibleInputPortCount() const override { return stereoVisibleInputCount(6) + snapJackCount(); }
    int getVisibleOutputPortCount() const override { return stereoVisibleOutputCount(); }
    LogicalPort mapInputChannel(int raw) const override {
        return snapInputPort(raw, stereoVisibleInputCount(6)).value_or(mapStereoPairInput(raw, 6));
    }
    // This module reads its audio input through mapStereoPairInput/mapStereoKeyInput
    // above -- a genuine stereo pair, eligible for render-time L->R normalling.
    bool hasStereoAudioInputPair() const override { return true; }
    LogicalPort mapOutputChannel(int raw) const override { return mapStereoPairOutput(raw); }

    float cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const override;

    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"Rate", 2, "rate"},
                                {"Depth", 3, "depth"},
                                {"Mix", 4, "mix"},
                                {"Dither", 5, "dither"},
                                {"Level", kLevelCvChannel, "outputLevel", true},
                                {"Pan", kPanCvChannel, "pan", true}});
    }

    // Pure audio FX — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    ModuleType getModuleType() const override { return ModuleType::Bitcrusher; }

private:
    static constexpr float kRatePerCv = 25.0f;
    static constexpr float kDepthPerCv = 12.0f;
    static bool isChannelActive(const float* channel, int numSamples) { return hasAnyNonZero(channel, numSamples); }

    double currentSampleRate = 44100.0;
    juce::AudioBuffer<float> dryBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedRate;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedDepth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedMix;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedDither;

    juce::AudioParameterFloat* rateParam = nullptr;
    juce::AudioParameterFloat* depthParam = nullptr;
    juce::AudioParameterFloat* mixParam = nullptr;
    juce::AudioParameterFloat* ditherParam = nullptr;

    float phase = 0.0f;
    float lastSample[2] = {0.0f, 0.0f};
    juce::Random random;
};
