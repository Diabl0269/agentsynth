// Concern: repairing a saved device-state XML before JUCE opens it: an input name that was never opted into, and
// a Bluetooth microphone nobody picked.

#include "DeviceStateInputs.h"

#include "DeviceInputEnable.h"

namespace synth {

bool deviceStateEnablesInput(const juce::XmlElement& deviceSetup) {
    return deviceSetup.getStringAttribute("audioDeviceInChans").containsChar('1');
}

// juce::AudioDeviceManager::updateXml() (juce_AudioDeviceManager.cpp) always writes
// audioInputDeviceName = currentSetup.inputDeviceName, and JUCE's own device-selection logic
// (insertDefaultDeviceNames) can fill inputDeviceName with a default input device on paths that
// never asked for one -- picking the system default mic purely because SOME name has to go in
// that field. deviceManager.initialise(0, 2, savedState, true) then opens whatever device that
// name points at, which is how an output-only user ends up with a live microphone (and the macOS
// TCC prompt/indicator) on their next launch. Since every caller in this codebase always requests
// 0 input channels (Source/CLAUDE.md), an input device name only matters when the state's own
// channel mask says input is actually on -- so an output-only state can simply never carry one.
//
// The legacy "audioDeviceName" attribute (predating separate in/out names -- initialiseFromXML
// still reads it as BOTH the input and output device name when present) gets the same treatment:
// its value is exactly as likely to be a stale input-capable interface name, so it is folded into
// audioOutputDeviceName (only if that is not already set to something) and then dropped, rather
// than left behind to feed the legacy branch on the next load.
void stripUnusedInputDevice(juce::XmlElement& deviceSetup) {
    if (deviceStateEnablesInput(deviceSetup))
        return;

    deviceSetup.removeAttribute("audioInputDeviceName");

    if (deviceSetup.hasAttribute("audioDeviceName")) {
        if (deviceSetup.getStringAttribute("audioOutputDeviceName").isEmpty())
            deviceSetup.setAttribute("audioOutputDeviceName", deviceSetup.getStringAttribute("audioDeviceName"));
        deviceSetup.removeAttribute("audioDeviceName");
    }
}

// The legacy "audioDeviceName" attribute names both directions, so it is split before the input half changes.
void replaceUnpickedBluetoothInput(juce::XmlElement& deviceSetup, const juce::StringArray& inputDeviceNames,
                                   const juce::String& defaultInput, const juce::String& pickedInput,
                                   const audio::Transports& transports,
                                   const std::function<int(const juce::String& deviceName)>& inputCount) {
    if (!deviceStateEnablesInput(deviceSetup))
        return;
    const auto legacy = deviceSetup.getStringAttribute("audioDeviceName");
    const auto named = legacy.isNotEmpty() ? legacy : deviceSetup.getStringAttribute("audioInputDeviceName");
    const auto opened = named.isNotEmpty() ? named : defaultInput;
    if (opened.isEmpty() || opened == pickedInput || !transports.isBluetooth(opened))
        return;
    const auto output = legacy.isNotEmpty() ? legacy : deviceSetup.getStringAttribute("audioOutputDeviceName");
    const auto chosen =
        chooseInputDeviceToEnable(opened, output, inputDeviceNames, defaultInput, pickedInput, transports);
    if (chosen.isEmpty() || transports.isBluetooth(chosen))
        return;
    if (legacy.isNotEmpty()) {
        deviceSetup.removeAttribute("audioDeviceName");
        deviceSetup.setAttribute("audioOutputDeviceName", legacy);
    }
    deviceSetup.setAttribute("audioInputDeviceName", chosen);
    // Bit strings, input 0 last ("01" is input 0 only).
    juce::BigInteger mask;
    mask.parseString(deviceSetup.getStringAttribute("audioDeviceInChans"), 2);
    const int jacks = inputCount ? inputCount(chosen) : 0;
    if (jacks <= 0)
        return;
    mask.setRange(jacks, juce::jmax(0, mask.getHighestBit() + 1 - jacks), false);
    if (mask.isZero())
        mask.setBit(0);
    deviceSetup.setAttribute("audioDeviceInChans", mask.toString(2));
}

} // namespace synth
