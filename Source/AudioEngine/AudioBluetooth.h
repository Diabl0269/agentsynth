#pragma once

#include <functional>
#include <juce_core/juce_core.h>

// How the audio device called `deviceName` is connected, by the transport type CoreAudio reports. Both are always
// false off macOS, where JUCE does not expose the transport.
namespace synth::audio {
bool isBluetoothDevice(const juce::String& deviceName); // AirPods, a Bluetooth speaker
bool isBuiltInDevice(const juce::String& deviceName);   // the computer's own speakers and microphone

/** The two questions as one value, so a test or an automation launch answers them without asking CoreAudio. */
struct Transports {
    std::function<bool(const juce::String& deviceName)> isBluetooth = isBluetoothDevice;
    std::function<bool(const juce::String& deviceName)> isBuiltIn = isBuiltInDevice;
};

/** What the app says wherever a Bluetooth microphone is, or would be, in use. */
inline constexpr const char* kBluetoothMicWarning = "Using this Bluetooth microphone switches your headphones to call "
                                                    "mode, so everything sounds low quality.";
} // namespace synth::audio
