// Concern: how an audio device is connected (Bluetooth, built-in), for the input chooser and the Bluetooth notes.
#include "AudioEngine/AudioBluetooth.h"
#include <memory>

#if JUCE_MAC
#include <CoreAudio/CoreAudio.h>
#include <vector>
#endif

namespace synth::audio {

#if JUCE_MAC
namespace {
juce::String deviceName(AudioObjectID device) {
    AudioObjectPropertyAddress address{kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    CFStringRef cf = nullptr;
    UInt32 size = sizeof(cf);
    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &cf) != noErr || cf == nullptr)
        return {};
    const auto result = juce::String::fromCFString(cf);
    CFRelease(cf);
    return result;
}

UInt32 transportType(AudioObjectID device) {
    AudioObjectPropertyAddress address{kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    UInt32 transport = 0;
    UInt32 size = sizeof(transport);
    if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &transport) != noErr)
        return kAudioDeviceTransportTypeUnknown;
    return transport;
}

// Whether any device of this name has a transport `matches` accepts: AirPods are two CoreAudio devices of one name.
bool anyDeviceNamed(const juce::String& name, bool (*matches)(UInt32 transport)) {
    if (name.isEmpty())
        return false;
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                       kAudioObjectPropertyElementMain};
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &size) != noErr || size == 0)
        return false;
    std::vector<AudioObjectID> devices(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, devices.data()) != noErr)
        return false;
    for (const auto device : devices)
        if (deviceName(device) == name && matches(transportType(device)))
            return true;
    return false;
}
} // namespace

bool isBluetoothDevice(const juce::String& name) {
    return anyDeviceNamed(name, [](UInt32 transport) {
        return transport == kAudioDeviceTransportTypeBluetooth || transport == kAudioDeviceTransportTypeBluetoothLE;
    });
}

bool isBuiltInDevice(const juce::String& name) {
    return anyDeviceNamed(name, [](UInt32 transport) { return transport == kAudioDeviceTransportTypeBuiltIn; });
}
#else
bool isBluetoothDevice(const juce::String&) { return false; }
bool isBuiltInDevice(const juce::String&) { return false; }
#endif

std::shared_ptr<Transports> makeTransports() { return std::make_shared<Transports>(); }

} // namespace synth::audio
