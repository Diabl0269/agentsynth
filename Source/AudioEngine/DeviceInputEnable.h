#pragma once

#include "AudioEngine/AudioBluetooth.h"
#include <cstdint>
#include <juce_audio_devices/juce_audio_devices.h>

// The pure half of AudioEngine::enableDeviceInputs(): which device's inputs to turn on and the device setup that
// does it, kept free of a live juce::AudioDeviceManager so a test can pin both.

namespace synth {

// Most input channels "turn on inputs" enables (the audio-input model's channel range).
inline constexpr int kMaxEnabledDeviceInputs = 8;

// Which input to turn on. A Bluetooth microphone is chosen only when it is `pickedInput` (the user's own pick) and
// already `currentInput`, or when every input is Bluetooth: a non-empty `currentInput` alone may be a JUCE default.
juce::String chooseInputDeviceToEnable(const juce::String& currentInput, const juce::String& outputDevice,
                                       const juce::StringArray& inputDeviceNames,
                                       const juce::String& defaultInputDevice, const juce::String& pickedInput,
                                       const audio::Transports& transports);

// The same choice among `type`'s own inputs. The one place that reads a type's default input.
juce::String chooseInputDeviceOf(juce::AudioIODeviceType& type, const juce::String& currentInput,
                                 const juce::String& outputDevice, const juce::String& pickedInput,
                                 const audio::Transports& transports);

// The microphone to offer instead of a Bluetooth one: the built-in one, else the first wired one, else empty.
juce::String wiredInputDevice(const juce::StringArray& inputDeviceNames, const audio::Transports& transports);

// True when there is at least one input and every one is Bluetooth.
bool onlyBluetoothInputs(const juce::StringArray& inputDeviceNames, const audio::Transports& transports);

// Call before manager.initialise() with the saved state: replaceUnpickedBluetoothInput() with the inputs of the
// state's own device type, so a Bluetooth microphone nobody picked is never opened. Opens no device.
void preferWiredInput(juce::AudioDeviceManager& manager, juce::XmlElement& deviceSetup, const juce::String& pickedInput,
                      const audio::Transports& transports);

// `current` with `inputDevice` selected and its first min(deviceInputs, kMaxEnabledDeviceInputs) inputs on.
juce::AudioDeviceManager::AudioDeviceSetup makeInputEnabledSetup(juce::AudioDeviceManager::AudioDeviceSetup current,
                                                                 const juce::String& inputDevice, int deviceInputs);

// `current` with `inputDevice` selected and exactly the inputs of `activeMask` (bit c = 0-based input c) on, except
// the `numJacks` jacks from `firstJack`, which are set to `on`. For turning a jack (or a stereo pair) on or off while
// leaving the others as they are.
juce::AudioDeviceManager::AudioDeviceSetup
makeInputJacksToggledSetup(juce::AudioDeviceManager::AudioDeviceSetup current, const juce::String& inputDevice,
                           std::uint32_t activeMask, int firstJack, int numJacks, bool on);

} // namespace synth
