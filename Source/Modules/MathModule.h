#pragma once

#include "ModuleBase.h"
#include <algorithm>
#include <cmath>

// Channel map:
//   Input  ch0 = A, ch1 = B, ch2-4 unused (they share the outputs' channels, so the Snap inputs start above them)
//   Output ch0 = Sum (A+B), ch1 = Difference (A-B), ch2 = Minimum, ch3 = Maximum, ch4 = Product (A*B)
class MathModule : public ModuleBase {
public:
    static constexpr int kNumInputs = 2;
    static constexpr int kNumOutputs = 5;

    MathModule()
        : ModuleBase("Math", kNumOutputs, kNumOutputs,
                     synth::WithSnapshots{}) // 2 inputs (A, B), 5 outputs (Sum, Diff, Min, Max, Mult)
    {
        addParameter(clipParam =
                         new juce::AudioParameterChoice("clip", "Clip", juce::StringArray{"Off", "Hard", "Soft"}, 0));
        addMuteParameter();
        addSnapshotParameters();
        enableVisualBuffer(true);
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        prepareSnapshots(sampleRate);
        juce::ignoreUnused(sampleRate, samplesPerBlock);
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        juce::ignoreUnused(midiMessages);

        int numSamples = buffer.getNumSamples();
        int numChannels = buffer.getNumChannels();

        if (numSamples == 0 || numChannels == 0)
            return;

        // Bypass: dry pass-through. Input A (ch0) is this module's dry signal and is left
        // untouched. Every other channel is a *derived* output, so it is cleared — that also
        // stops input B (which aliases the Difference output) from leaking downstream.
        if (isBypassed()) {
            clearOutputsFrom(1, buffer);
            if (auto* vb = getVisualBuffer())
                vb->pushBlock(buffer.getReadPointer(0), buffer.getNumSamples());
            return;
        }

        if (isMuted()) {
            clearOutputs(buffer);
            if (auto* vb = getVisualBuffer())
                vb->pushConstant(0.0f, buffer.getNumSamples());
            return;
        }

        // In the JUCE graph the output channels ALIAS the input channels of the same buffer,
        // so ch0 is both input A and the Sum output (and ch1 is both input B and the
        // Difference output). Read `a` and `b` for the current sample FIRST, then write all
        // five outputs for that sample — never clear or overwrite ch0/ch1 before reading them.
        float* ch[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
        for (int i = 0; i < 5; ++i)
            if (i < numChannels)
                ch[i] = buffer.getWritePointer(i);

        const int clipMode = clipParam->getIndex();

        for (int s = 0; s < numSamples; ++s) {
            // Read both inputs before writing: ch[0]/ch[1] are also the Sum/Difference outputs.
            const float a = ch[0] != nullptr ? ch[0][s] : 0.0f;
            const float b = ch[1] != nullptr ? ch[1][s] : 0.0f;

            if (ch[0] != nullptr)
                ch[0][s] = applyClip(a + b, clipMode);
            if (ch[1] != nullptr)
                ch[1][s] = applyClip(a - b, clipMode);
            if (ch[2] != nullptr)
                ch[2][s] = applyClip(std::min(a, b), clipMode);
            if (ch[3] != nullptr)
                ch[3][s] = applyClip(std::max(a, b), clipMode);
            if (ch[4] != nullptr)
                ch[4][s] = applyClip(a * b, clipMode);
        }

        // Push the Sum output into the visual buffer.
        if (auto* vb = getVisualBuffer()) {
            if (ch[0] != nullptr)
                vb->pushBlock(ch[0], numSamples);
        }
    }

    juce::String getInputPortLabel(int i) const override {
        if (const auto snap = snapInputLabel(i, kNumInputs))
            return *snap;
        return i == 0 ? "A" : i == 1 ? "B" : ModuleBase::getInputPortLabel(i);
    }
    int getVisibleInputPortCount() const override { return kNumInputs + snapJackCount(); }
    LogicalPort mapInputChannel(int raw) const override {
        if (isUnusedInput(raw))
            return {};
        return snapInputPort(raw, kNumInputs).value_or(ModuleBase::mapInputChannel(raw));
    }
    bool isReservedInputChannel(int raw) const override {
        return isUnusedInput(raw) || ModuleBase::isReservedInputChannel(raw);
    }

    juce::String getOutputPortLabel(int i) const override {
        const juce::String labels[] = {"Sum", "Diff", "Min", "Max", "Mult"};
        return (i >= 0 && i < 5) ? labels[i] : ModuleBase::getOutputPortLabel(i);
    }

    // Pure audio/CV utility — processBlock never touches the MIDI buffer.
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    ModuleType getModuleType() const override { return ModuleType::Math; }

    // A and B are signal inputs, not parameter-CV mod targets, so only the Snap jacks are listed. (Convention in this
    // repo: getModulationTargets() lists only parameter-CV channels. Leaving it empty keeps AI-authored connections
    // into A/B as raw DirectCV instead of auto-wrapping them in a 0-amount Attenuverter, which would silence them.)
    std::vector<ModulationTarget> getModulationTargets() const override { return withSnapTargets({}); }

private:
    static constexpr bool isUnusedInput(int raw) { return raw >= kNumInputs && raw < kNumOutputs; }

    // Clip modes: 0 = Off (transparent), 1 = Hard (jlimit to +/-1), 2 = Soft (tanh saturation).
    static float applyClip(float v, int mode) {
        switch (mode) {
        case 1:
            return juce::jlimit(-1.0f, 1.0f, v);
        case 2:
            return std::tanh(v);
        default:
            return v;
        }
    }

    juce::AudioParameterChoice* clipParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MathModule)
};
