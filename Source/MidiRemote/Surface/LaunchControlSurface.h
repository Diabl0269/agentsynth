#pragma once

// Decodes a Launch Control XL 3's DAW port into SurfaceEvents
// (docs/control/midi-remote-launch-control-xl3.md#one-port-shared-with-the-users-assignments).

#include "MidiRemote/Surface/ProtocolSurface.h"

namespace synth::midi {

enum class LaunchControlMode : std::uint8_t { mixer, control, custom };

class LaunchControlSurface final : public ProtocolSurface {
public:
    void decode(const juce::MidiMessage& message) noexcept override;
    bool sharesPort() const noexcept override { return true; }
    bool isDeviceMessage(const juce::MidiMessage& message) const noexcept override;
    bool jobsActive() const noexcept override {
        return mode_.load(std::memory_order_relaxed) != LaunchControlMode::custom;
    }

    /** Message thread: the mode the app chose, before the device reports it. */
    void setMode(LaunchControlMode mode) noexcept { mode_.store(mode, std::memory_order_relaxed); }

    /** Any mode that is not Mixer or Control is one of the device's Custom modes. */
    static LaunchControlMode modeFromDevice(int value) noexcept;

private:
    std::atomic<LaunchControlMode> mode_{LaunchControlMode::mixer};
};

} // namespace synth::midi
