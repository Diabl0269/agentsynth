#include "DeviceInputEnable.h"

#include "DeviceStateInputs.h"

namespace synth {

juce::String wiredInputDevice(const juce::StringArray& inputDeviceNames, const audio::Transports& transports) {
    for (const auto& name : inputDeviceNames)
        if (transports.isBuiltIn(name) && !transports.isBluetooth(name))
            return name;
    for (const auto& name : inputDeviceNames)
        if (!transports.isBluetooth(name))
            return name;
    return {};
}

bool onlyBluetoothInputs(const juce::StringArray& inputDeviceNames, const audio::Transports& transports) {
    return !inputDeviceNames.isEmpty() && wiredInputDevice(inputDeviceNames, transports).isEmpty();
}

// An interface that plays AND records (the usual case) keeps one device for both directions, which avoids
// JUCE's two-device combiner and its drift. Opening a Bluetooth microphone puts the headphones into their call
// profile, which ruins playback, so a Bluetooth one comes last unless the user asked for it.
juce::String chooseInputDeviceToEnable(const juce::String& currentInput, const juce::String& outputDevice,
                                       const juce::StringArray& inputDeviceNames,
                                       const juce::String& defaultInputDevice, const juce::String& pickedInput,
                                       const audio::Transports& transports) {
    const auto wired = [&](const juce::String& name) { return name.isNotEmpty() && !transports.isBluetooth(name); };
    if (currentInput.isNotEmpty() && (currentInput == pickedInput || wired(currentInput)))
        return currentInput;
    const bool outputRecords = outputDevice.isNotEmpty() && inputDeviceNames.contains(outputDevice);
    if (outputRecords && wired(outputDevice))
        return outputDevice;
    if (wired(defaultInputDevice))
        return defaultInputDevice;
    if (const auto fallback = wiredInputDevice(inputDeviceNames, transports); fallback.isNotEmpty())
        return fallback;
    // Only Bluetooth inputs are left.
    if (currentInput.isNotEmpty())
        return currentInput;
    if (outputRecords)
        return outputDevice;
    return defaultInputDevice.isNotEmpty() ? defaultInputDevice : inputDeviceNames[0];
}

juce::String chooseInputDeviceOf(juce::AudioIODeviceType& type, const juce::String& currentInput,
                                 const juce::String& outputDevice, const juce::String& pickedInput,
                                 const audio::Transports& transports) {
    const auto names = type.getDeviceNames(true);
    return chooseInputDeviceToEnable(currentInput, outputDevice, names, names[type.getDefaultDeviceIndex(true)],
                                     pickedInput, transports);
}

// getAvailableDeviceTypes() creates and scans the types without opening a device. A device is created (never
// opened) only to count the replacement's inputs.
void preferWiredInput(juce::AudioDeviceManager& manager, juce::XmlElement& deviceSetup, const juce::String& pickedInput,
                      const audio::Transports& transports) {
    if (!deviceStateEnablesInput(deviceSetup))
        return;
    const auto wanted = deviceSetup.getStringAttribute("deviceType");
    const auto& types = manager.getAvailableDeviceTypes();
    juce::AudioIODeviceType* type = types.getFirst();
    for (auto* each : types)
        if (each->getTypeName() == wanted)
            type = each;
    if (type == nullptr)
        return;
    const auto names = type->getDeviceNames(true);
    replaceUnpickedBluetoothInput(deviceSetup, names, names[type->getDefaultDeviceIndex(true)], pickedInput, transports,
                                  [type](const juce::String& name) {
                                      const std::unique_ptr<juce::AudioIODevice> probe(type->createDevice({}, name));
                                      return probe != nullptr ? probe->getInputChannelNames().size() : 0;
                                  });
}

// Explicit channels (useDefaultInputChannels false) are what JUCE persists as "audioDeviceInChans", so the
// choice survives a relaunch through the engine's ordinary device-state save.
juce::AudioDeviceManager::AudioDeviceSetup makeInputEnabledSetup(juce::AudioDeviceManager::AudioDeviceSetup current,
                                                                 const juce::String& inputDevice, int deviceInputs) {
    current.inputDeviceName = inputDevice;
    current.useDefaultInputChannels = false;
    current.inputChannels.clear();
    const int count = juce::jlimit(0, kMaxEnabledDeviceInputs, deviceInputs);
    if (count > 0)
        current.inputChannels.setRange(0, count, true);
    return current;
}

juce::AudioDeviceManager::AudioDeviceSetup
makeInputJacksToggledSetup(juce::AudioDeviceManager::AudioDeviceSetup current, const juce::String& inputDevice,
                           std::uint32_t activeMask, int firstJack, int numJacks, bool on) {
    current.inputDeviceName = inputDevice;
    current.useDefaultInputChannels = false;
    current.inputChannels.clear();
    for (int channel = 0; channel < kMaxEnabledDeviceInputs; ++channel)
        if (channel >= firstJack && channel < firstJack + numJacks ? on
                                                                   : (activeMask & (std::uint32_t{1} << channel)) != 0)
            current.inputChannels.setBit(channel);
    return current;
}

} // namespace synth
