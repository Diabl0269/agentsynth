#pragma once

#include "ModuleBase.h"
#include "Timeline/MidiControllers.h"
#include <array>
#include <cmath>

/**
    MIDI CC: turns one MIDI controller (the mod wheel, expression, ...) into a CV, so a curve drawn under a clip's
    notes, or a hardware wheel, can move any modulation input. Patch a MIDI source into it and its output into a CV
   jack.

    Channel layout: no audio inputs; output 0 = CV, 0..1 for controller values 0..127. Every MIDI channel counts.

    Bypass and mute both clear: there is no dry audio path. The controller is still followed while silent, so it comes
    back at the right value.
*/
class MidiCcModule : public ModuleBase {
public:
    static constexpr float kSmoothingSeconds = 0.005f;

    MidiCcModule()
        : ModuleBase("MIDI CC", 0, 1, StereoAudio::None) {
        // A choice, so the card shows the controllers by name in a dropdown; the index is the controller number.
        addParameter(controllerParam_ =
                         new juce::AudioParameterChoice(juce::ParameterID("controller", 1), "Controller",
                                                        controllerChoices(), synth::kModWheelController));
        addMuteParameter();
        enableVisualBuffer(true);
        resetValues();
    }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override {
        juce::ignoreUnused(samplesPerBlock);
        smoothing_ = 1.0f - std::exp(-1.0f / (kSmoothingSeconds * static_cast<float>(juce::jmax(1.0, sampleRate))));
        resetValues();
        current_ = target();
    }

    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override {
        const int numSamples = buffer.getNumSamples();
        if (numSamples == 0 || buffer.getNumChannels() == 0)
            return;

        float* out = buffer.getWritePointer(0);
        auto event = midiMessages.cbegin();
        for (int s = 0; s < numSamples; ++s) {
            for (; event != midiMessages.cend() && (*event).samplePosition <= s; ++event)
                handle((*event).getMessage());
            current_ += smoothing_ * (target() - current_);
            out[s] = current_;
        }
        for (int ch = 1; ch < buffer.getNumChannels(); ++ch)
            buffer.clear(ch, 0, numSamples);

        if (isBypassed()) {
            buffer.clear();
            return;
        }
        if (isMuted()) {
            buffer.clear();
            return;
        }
        if (auto* vb = getVisualBuffer())
            vb->pushBlock(out, numSamples);
    }

    juce::String getOutputPortLabel(int i) const override { return i == 0 ? "CV" : ModuleBase::getOutputPortLabel(i); }
    int getVisibleInputPortCount() const override { return 0; }
    int getVisibleOutputPortCount() const override { return 1; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }

    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    ModuleType getModuleType() const override { return ModuleType::MidiCc; }

    LogicalPort mapOutputChannel(int raw) const override {
        if (raw == 0) {
            LogicalPort p;
            p.visibleJackIndex = 0;
            p.role = PortRole::ModCV;
            p.isPolyGroupHead = true;
            p.polyVoiceSpan = 1;
            return p;
        }
        return ModuleBase::mapOutputChannel(raw);
    }

private:
    static juce::StringArray controllerChoices() {
        juce::StringArray names;
        for (int c = 0; c <= synth::kMaxClipController; ++c)
            names.add(synth::controllerTitle(c));
        return names;
    }

    void handle(const juce::MidiMessage& message) noexcept {
        if (!message.isController())
            return;
        const int number = message.getControllerNumber();
        if (number == 121) // reset all controllers
            resetValues();
        else if (synth::isClipController(number))
            values_[static_cast<std::size_t>(number)] = message.getControllerValue();
    }

    void resetValues() noexcept {
        for (int c = 0; c <= synth::kMaxClipController; ++c)
            values_[static_cast<std::size_t>(c)] = synth::controllerDefaultValue(c);
    }

    float target() const noexcept {
        return static_cast<float>(values_[static_cast<std::size_t>(controllerParam_->getIndex())]) / 127.0f;
    }

    juce::AudioParameterChoice* controllerParam_ = nullptr;
    std::array<int, synth::kMaxClipController + 1> values_{}; // the last value received per controller
    float current_ = 0.0f;
    float smoothing_ = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiCcModule)
};
