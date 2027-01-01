#pragma once

#include "../ModuleBase.h"
#include "Modules/ParameterText.h"
#include <algorithm>
#include <cmath>
#include <juce_dsp/juce_dsp.h>

// Diode-ring modulator after Parker, "A Simple Digital Model of the Diode-Based
// Ring Modulator" (DAFx-11). Clean four-quadrant multiply lives on Math's Mult
// output; this module is the nonlinear, oversampled, mixable audio effect.
//
// Drive sets how hard the diodes are pushed - it's a saturation/character control, not a level
// control: `diodeRing` is linear above the diode breakpoint `vl`, so scaling both inputs by drive
// and NOT normalising back out made drive an uncompensated gain of up to 8x (+18 dB) for any patch
// where the carrier and modulator carry comparable energy (e.g. a hot filter output fanned into
// both inputs drove the Master bus into hard clipping). The wet signal is divided back down by the
// same drive used for that sample, so drive changes the diode nonlinearity's shape without changing
// loudness; drive = 1 is bit-identical to the undivided form.
class RingModulatorModule
    : public ModuleBase
    , public juce::AudioProcessorParameter::Listener {
public:
    static constexpr int kLevelCvChannel = 5;
    static constexpr int kPanCvChannel = 6;
    static constexpr int kNumJacks = kPanCvChannel + 1;

    RingModulatorModule()
        : ModuleBase("Ring Modulator", kNumJacks, 2,
                     synth::WithSnapshots{}) // Carrier, Modulator, Mix, Drive, Character, Level and Pan CV
    {
        addParameter(driveParam =
                         new juce::AudioParameterFloat("drive", "Drive", juce::NormalisableRange<float>(0.5f, 8.0f),
                                                       1.0f, synth::rangePercentAttributes(0.5f, 8.0f)));
        addParameter(mixParam = new juce::AudioParameterFloat("mix", "Mix", juce::NormalisableRange<float>(0.0f, 1.0f),
                                                              1.0f, synth::fractionPercentAttributes()));
        addParameter(characterParam = new juce::AudioParameterFloat("character", "Character",
                                                                    juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f,
                                                                    synth::fractionPercentAttributes()));
        addParameter(oversamplingParam = new juce::AudioParameterChoice("oversampling", "Oversampling",
                                                                        juce::StringArray{"Off", "2x", "4x"}, 1));
        // NOTE: no Dual I/O registration here, on purpose. `ModuleBase(name, 5, 2)` matches
        // StereoAudio::Auto's shape (>= 2 in, exactly 2 out), so the base adds the toggle and the
        // collapsing output jack itself — this module is the regression test for that inheritance
        // (it shipped stereo with no toggle back when the opt-in was per-module).
        addOutputLevelParameter(1.0f, kLevelCvChannel);
        addMuteParameter();
        addPanParameter(kPanCvChannel); // shared output stage: this module keeps its own Mix
        addSnapshotParameters();
        oversamplingParam->addListener(this);
        enableVisualBuffer(true);
    }

    ~RingModulatorModule() override {
        if (oversamplingParam != nullptr)
            oversamplingParam->removeListener(this);
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        oversamplers[0] = std::make_unique<juce::dsp::Oversampling<float>>(
            2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true); // 2x
        oversamplers[1] = std::make_unique<juce::dsp::Oversampling<float>>(
            2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true); // 4x

        for (auto& os : oversamplers)
            os->initProcessing(static_cast<size_t>(samplesPerBlock));

        dryBuffer.setSize(2, samplesPerBlock);

        smoothedDrive.reset(sampleRate, 0.005);
        smoothedMix.reset(sampleRate, 0.005);
        smoothedCharacter.reset(sampleRate, 0.005);
        smoothedDrive.setCurrentAndTargetValue(*driveParam);
        smoothedMix.setCurrentAndTargetValue(*mixParam);
        smoothedCharacter.setCurrentAndTargetValue(*characterParam);

        juce::dsp::ProcessSpec spec;
        spec.sampleRate = sampleRate;
        spec.maximumBlockSize = static_cast<juce::uint32>(samplesPerBlock);
        spec.numChannels = 2;
        latencyDelay.prepare(spec);
        latencyDelay.setDelay(static_cast<float>(getLatencyInSamples()));
        latencyDelay.reset();

        if (oversamplers[0])
            oversamplers[0]->reset();
        if (oversamplers[1])
            oversamplers[1]->reset();

        setLatencySamples(juce::roundToInt(getLatencyInSamples()));

        prepareOutputLevel(sampleRate);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        juce::ignoreUnused(midiMessages);
        int numSamples = buffer.getNumSamples();
        int numChannels = buffer.getNumChannels();

        if (numSamples == 0 || numChannels == 0)
            return;

        if (isMuted()) {
            clearOutputs(buffer);
            return;
        }

        if (isBypassed()) {
            // Dry pass-through, and for THIS module dry means the CARRIER on both output legs -
            // exactly what mix = 0 produces below. ch1 is the Modulator INPUT, not a right-hand
            // audio input, so it must not survive as the right output leg: a bypassed Ring
            // Modulator with only its Modulator patched would otherwise emit that modulator hard
            // right and nothing left, which is how a disabled module ended up being the only thing
            // audible in a user's patch (and only on one side).
            if (numChannels > 1)
                buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);
            return;
        }

        if (numChannels < 2 || dryBuffer.getNumSamples() < numSamples) {
            return;
        }

        const float* cvMix = (numChannels > 2) ? buffer.getReadPointer(2) : nullptr;
        const float* cvDrive = (numChannels > 3) ? buffer.getReadPointer(3) : nullptr;
        const float* cvCharacter = (numChannels > 4) ? buffer.getReadPointer(4) : nullptr;

        bool cvMixActive = isChannelActive(cvMix, numSamples);
        bool cvDriveActive = isChannelActive(cvDrive, numSamples);
        bool cvCharacterActive = isChannelActive(cvCharacter, numSamples);

        smoothedDrive.setTargetValue(*driveParam);
        smoothedMix.setTargetValue(*mixParam);
        smoothedCharacter.setTargetValue(*characterParam);

        // Dry is the carrier, duplicated to both output channels so mix=0 is
        // a mono-to-stereo pass-through of the unprocessed carrier.
        dryBuffer.copyFrom(0, 0, buffer.getReadPointer(0), numSamples);
        dryBuffer.copyFrom(1, 0, buffer.getReadPointer(0), numSamples);

        juce::dsp::AudioBlock<float> fullDryBlock(dryBuffer);
        juce::dsp::AudioBlock<float> dryBlock = fullDryBlock.getSubBlock(0, (size_t)numSamples);
        juce::dsp::ProcessContextReplacing<float> dryContext(dryBlock);
        latencyDelay.process(dryContext);

        int oversamplingIndex = oversamplingParam ? oversamplingParam->getIndex() : 0;

        if (oversamplingIndex == 0) {
            float* carrier = buffer.getWritePointer(0);
            float* modulator = buffer.getWritePointer(1);
            for (int i = 0; i < numSamples; ++i) {
                float driveMod = cvDriveActive ? cvDrive[i] : 0.0f;
                float drive = juce::jlimit(0.5f, 8.0f, smoothedDrive.getNextValue() + driveMod * kDrivePerCv);
                float characterMod = cvCharacterActive ? cvCharacter[i] : 0.0f;
                float vb = 0.0f, vl = 0.0f;
                characterToBreakpoints(juce::jlimit(0.0f, 1.0f, smoothedCharacter.getNextValue() + characterMod), vb,
                                       vl);
                const float wet = diodeRing(carrier[i] * drive, modulator[i] * drive, vb, vl) / drive;
                carrier[i] = wet;
                modulator[i] = wet;
            }
        } else {
            auto* os = oversamplers[oversamplingIndex - 1].get();
            if (os) {
                int factor = static_cast<int>(os->getOversamplingFactor());

                juce::dsp::AudioBlock<float> fullBlock(buffer);
                juce::dsp::AudioBlock<float> audioBlock = fullBlock.getSubsetChannelBlock(0, 2);
                auto oversampledBlock = os->processSamplesUp(audioBlock);

                auto* carrier = oversampledBlock.getChannelPointer(0);
                auto* modulator = oversampledBlock.getChannelPointer(1);
                float currentDrive = 1.0f;
                float currentVb = 0.2f;
                float currentVl = 0.4f;
                for (size_t i = 0; i < oversampledBlock.getNumSamples(); ++i) {
                    int sampleIdx = static_cast<int>(i) / factor;
                    if (i % static_cast<size_t>(factor) == 0) {
                        const int src = std::min(sampleIdx, numSamples - 1);
                        float driveMod = cvDriveActive ? cvDrive[src] : 0.0f;
                        currentDrive = juce::jlimit(0.5f, 8.0f, smoothedDrive.getNextValue() + driveMod * kDrivePerCv);
                        float characterMod = cvCharacterActive ? cvCharacter[src] : 0.0f;
                        characterToBreakpoints(
                            juce::jlimit(0.0f, 1.0f, smoothedCharacter.getNextValue() + characterMod), currentVb,
                            currentVl);
                    }
                    const float wet =
                        diodeRing(carrier[i] * currentDrive, modulator[i] * currentDrive, currentVb, currentVl) /
                        currentDrive;
                    carrier[i] = wet;
                    modulator[i] = wet;
                }

                os->processSamplesDown(audioBlock);
            }
        }

        float* wetPtrs[2] = {buffer.getWritePointer(0), buffer.getWritePointer(1)};
        const float* dryPtrs[2] = {dryBuffer.getReadPointer(0), dryBuffer.getReadPointer(1)};

        for (int i = 0; i < numSamples; ++i) {
            float mixMod = cvMixActive ? cvMix[i] : 0.0f;
            float mix = juce::jlimit(0.0f, 1.0f, smoothedMix.getNextValue() + mixMod);
            if (mix < 0.001f)
                mix = 0.0f;

            for (int ch = 0; ch < 2; ++ch) {
                float wet = wetPtrs[ch][i];
                float dry = dryPtrs[ch][i];
                wetPtrs[ch][i] = dry + (wet - dry) * mix;
            }
        }

        applyOutputLevel(buffer, 2);

        if (auto* vb = getVisualBuffer()) {
            vb->pushLegs(buffer.getArrayOfReadPointers(), buffer.getNumChannels(),
                         isDualIO() ? rightAudioLegChannel() : 0, numSamples);
        }
    }

    juce::String getInputPortLabel(int i) const override {
        const juce::String labels[] = {"Carrier", "Modulator", "Mix", "Drive", "Character", "Level", "Pan"};
        if (const auto snap = snapInputLabel(i, kNumJacks))
            return *snap;
        return (i >= 0 && i < kNumJacks) ? labels[i] : ModuleBase::getInputPortLabel(i);
    }
    int getVisibleInputPortCount() const override { return kNumJacks + snapJackCount(); }
    LogicalPort mapInputChannel(int raw) const override {
        return snapInputPort(raw, kNumJacks).value_or(ModuleBase::mapInputChannel(raw));
    }
    // Output-only Dual I/O — and NOTHING here implements it. "Left"/"Right" when split, one "Audio"
    // jack owning raw ch0+ch1 when collapsed (both legs carry the same wet signal, so collapsing
    // loses nothing audible), all three inherited from ModuleBase::hasCollapsibleOutputPair().
    //
    // The INPUT side is deliberately NOT mapped through mapStereoPairInput: ch1 is the Modulator
    // jack, and calling it PortRole::Audio would make ModuleBase::rightAudioLegChannel()'s ch1 look
    // like an input right leg — GraphEditor's Dual I/O toggle would then wire a neighbour's Audio R
    // into this module's Modulator input. The inherited input map keeps those jacks one per
    // channel, which is exactly why the base infers the output pair only.

    float cvForModulatedValue(const juce::RangedAudioParameter& param, float base, float value) const override;

    std::vector<ModulationTarget> getModulationTargets() const override {
        return withSnapTargets({{"Mix", 2, "mix"},
                                {"Drive", 3, "drive"},
                                {"Character", 4, "character"},
                                {"Level", kLevelCvChannel, "outputLevel", true},
                                {"Pan", kPanCvChannel, "pan", true}});
    }

    // Pure audio FX — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::FX; }
    // Bypassed, both legs carry the carrier (ch0): ch1 is the Modulator input, not a right-hand dry leg.
    int bypassDryChannel(int /*outputChannel*/) const override { return 0; }
    ModuleType getModuleType() const override { return ModuleType::RingModulator; }

    double getLatencyInSamples() const {
        if (!oversamplingParam)
            return 0.0;
        int idx = oversamplingParam->getIndex();
        if (idx == 0)
            return 0.0;
        return oversamplers[idx - 1] ? oversamplers[idx - 1]->getLatencyInSamples() : 0.0;
    }

    void parameterValueChanged(int parameterIndex, float newValue) override {
        juce::ignoreUnused(newValue);
        if (oversamplingParam && parameterIndex == oversamplingParam->getParameterIndex()) {
            float lat = static_cast<float>(getLatencyInSamples());
            setLatencySamples(juce::roundToInt(lat));
            latencyDelay.setDelay(lat);
        }
    }

    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override {
        juce::ignoreUnused(parameterIndex, gestureIsStarting);
    }

private:
    static constexpr float kDrivePerCv = 4.0f;
    // Parker piecewise-quadratic diode: zero below vb, quadratic to vl, linear above.
    static float diode(float v, float vb, float vl, float h) {
        if (v <= vb)
            return 0.0f;
        const float denom = 2.0f * (vl - vb);
        if (denom <= 1.0e-8f)
            return v > vb ? h * (v - vb) : 0.0f;
        if (v <= vl)
            return h * (v - vb) * (v - vb) / denom;
        return h * v - h * vl + h * (vl - vb) * (vl - vb) / denom;
    }

    static float diodeRing(float carrier, float modulator, float vb, float vl) {
        constexpr float h = 1.0f;
        const float c2 = 0.5f * carrier;
        const float m = modulator;
        return diode(m + c2, vb, vl, h) + diode(-m + c2, vb, vl, h) - diode(m - c2, vb, vl, h) -
               diode(-m - c2, vb, vl, h);
    }

    // Character 0 ≈ near-ideal diodes (close to a multiply); 1 ≈ large forward-bias
    // dead-zone (gated, dissonant). Midpoint is Parker's typical vb≈0.2 / vl≈0.4.
    static void characterToBreakpoints(float character, float& vb, float& vl) {
        character = juce::jlimit(0.0f, 1.0f, character);
        vb = juce::jmap(character, 0.02f, 0.5f);
        vl = juce::jmap(character, 0.05f, 1.0f);
    }

    static bool isChannelActive(const float* cv, int numSamples) { return hasAnyNonZero(cv, numSamples); }

    std::unique_ptr<juce::dsp::Oversampling<float>> oversamplers[2]; // [0]=2x, [1]=4x
    juce::AudioBuffer<float> dryBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedDrive;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedMix;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> smoothedCharacter;
    juce::dsp::DelayLine<float> latencyDelay{4096};

    juce::AudioParameterFloat* driveParam = nullptr;
    juce::AudioParameterFloat* mixParam = nullptr;
    juce::AudioParameterFloat* characterParam = nullptr;
    juce::AudioParameterChoice* oversamplingParam = nullptr;
};
