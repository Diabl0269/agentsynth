// Concern: the silent test device with fake microphones.
#include "AudioEngine/SilentAudioDeviceInputs.h"

namespace synth {

namespace {

// The silent device under a microphone's name: its two inputs carry silence until a test feeds them.
class FakeInputDevice : public SilentAudioIODevice {
public:
    FakeInputDevice(int outputLatency, int numOutputs, const juce::String& inputName)
        : SilentAudioIODevice(outputLatency, numOutputs)
        , inputName_(inputName) {}

    juce::StringArray getInputChannelNames() override { return {"Left", "Right"}; }
    const juce::String& inputName() const noexcept { return inputName_; }

private:
    const juce::String inputName_;
};

class FakeInputDeviceType : public SilentAudioDeviceType {
public:
    explicit FakeInputDeviceType(juce::StringArray inputs)
        : inputs_(std::move(inputs)) {}

    juce::StringArray getDeviceNames(bool wantInputNames) const override {
        return wantInputNames ? inputs_ : SilentAudioDeviceType::getDeviceNames(false);
    }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    int getIndexOfDevice(juce::AudioIODevice* device, bool asInput) const override {
        if (!asInput)
            return SilentAudioDeviceType::getIndexOfDevice(device, false);
        auto* fake = dynamic_cast<FakeInputDevice*>(device);
        return fake != nullptr ? inputs_.indexOf(fake->inputName()) : -1;
    }
    juce::AudioIODevice* createDevice(const juce::String& outputName, const juce::String& inputName) override {
        // The base type validates the output name and carries the latency.
        std::unique_ptr<juce::AudioIODevice> plain(SilentAudioDeviceType::createDevice(outputName, {}));
        if (plain == nullptr || inputName.isEmpty())
            return plain.release();
        if (!inputs_.contains(inputName))
            return nullptr;
        return new FakeInputDevice(plain->getOutputLatencyInSamples(), plain->getOutputChannelNames().size(),
                                   inputName);
    }

private:
    const juce::StringArray inputs_;
};

} // namespace

std::unique_ptr<SilentAudioDeviceType> makeSilentDeviceType(const juce::XmlElement* state,
                                                            audio::Transports& transports) {
    juce::StringArray names, bluetooth, builtIn;
    const auto listed = state != nullptr ? state->getStringAttribute("silentInputs") : juce::String();
    for (const auto& item : juce::StringArray::fromTokens(listed, ";", {})) {
        const auto name = item.upToFirstOccurrenceOf("|", false, false);
        const auto transport = item.fromFirstOccurrenceOf("|", false, false);
        if (name.isEmpty())
            continue;
        names.add(name);
        if (transport == "bluetooth")
            bluetooth.add(name);
        if (transport == "builtin")
            builtIn.add(name);
    }
    transports.isBluetooth = [bluetooth](const juce::String& name) { return bluetooth.contains(name); };
    transports.isBuiltIn = [builtIn](const juce::String& name) { return builtIn.contains(name); };
    std::unique_ptr<SilentAudioDeviceType> type = names.isEmpty()
                                                      ? std::make_unique<SilentAudioDeviceType>()
                                                      : std::make_unique<FakeInputDeviceType>(std::move(names));
    if (state != nullptr)
        type->setOutputCount(state->getIntAttribute("silentOutputs", 2));
    return type;
}

} // namespace synth
