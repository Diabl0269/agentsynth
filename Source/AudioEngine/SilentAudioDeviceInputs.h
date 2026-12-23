#pragma once

#include "AudioEngine/AudioBluetooth.h"
#include "AudioEngine/SilentAudioDevice.h"
#include <memory>

// Fake microphones for the silent test device, so an automation launch can show what a Bluetooth input does with no
// hardware. The Silent DEVICESETUP's `silentInputs` attribute lists them as "name|transport;..." (transport:
// bluetooth, builtin or wired); the first is the system default. They record silence. Its `silentOutputs` attribute
// is how many outputs the device has (default 2).
namespace synth {

/** The silent device type for `state` (may be null): output only, or with the listed inputs. Always answers
 *  `transports` from that list, so such a launch never asks CoreAudio how a device is connected. */
std::unique_ptr<SilentAudioDeviceType> makeSilentDeviceType(const juce::XmlElement* state,
                                                            audio::Transports& transports);

} // namespace synth
