// LaunchControlSurface: only what the user's own assignments left reaches decode() (RemoteSinkRouter asks the engine
// first), except the device's own messages, which come straight here.
#include "LaunchControlSurface.h"

#include "LaunchControlProtocol.h"

namespace synth::midi {

LaunchControlMode LaunchControlSurface::modeFromDevice(int value) noexcept {
    if (value == lcxl::kModeMixer)
        return LaunchControlMode::mixer;
    return value == lcxl::kModeControl ? LaunchControlMode::control : LaunchControlMode::custom;
}

// Mode, Shift and touch reports. A learn that heard the mode report would bind the mode switch itself.
bool LaunchControlSurface::isDeviceMessage(const juce::MidiMessage& message) const noexcept {
    return message.isController() &&
           (message.getChannel() == lcxl::kDeviceChannel || message.getChannel() == lcxl::kTouchChannel);
}

// MIDI THREAD. The mode is stored here, not on the drain, so the very next message already obeys it.
void LaunchControlSurface::decode(const juce::MidiMessage& message) noexcept {
    if (!message.isController())
        return;
    const int channel = message.getChannel();
    const int number = message.getControllerNumber();
    const int value = message.getControllerValue();
    SurfaceEvent event;

    if (channel == lcxl::kDeviceChannel) {
        if (number == lcxl::kModeCc) {
            setMode(modeFromDevice(value));
            event.kind = SurfaceEventKind::mode;
            event.value = value;
            push(event);
        } else if (number == lcxl::kShiftCc) {
            event.kind = SurfaceEventKind::button;
            event.index = lcxl::kShiftCc;
            event.value = value >= 64 ? 1 : 0;
            push(event);
        }
        return;
    }
    if (!jobsActive())
        return;

    MessageSpec spec;
    spec.channel = channel;
    spec.number = number;
    const int index = lcxl::indexOf(spec);
    if (index < 0)
        return;
    if (index >= lcxl::kTopButton) {
        event.kind = SurfaceEventKind::button;
        event.index = static_cast<std::int16_t>(number);
        event.value = value >= 64 ? 1 : 0;
    } else {
        event.kind = index >= lcxl::kFader ? SurfaceEventKind::fader : SurfaceEventKind::knob;
        event.index = static_cast<std::int16_t>(index >= lcxl::kFader ? index - lcxl::kFader : index);
        event.value = value;
    }
    push(event);
}

} // namespace synth::midi
