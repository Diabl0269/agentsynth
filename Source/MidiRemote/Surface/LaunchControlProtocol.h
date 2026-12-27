#pragma once

// The Launch Control XL 3's DAW-mode messages (docs/control/midi-remote-launch-control-xl3.md#the-device): which
// message is which control, and the bytes that light it and fill its screen.

#include "MidiRemote/RemoteModel.h"

#include <cstdint>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace synth::midi::lcxl {

inline constexpr int kStrips = 8;
inline constexpr int kKnobRows = 3;

inline constexpr int kButtonChannel = 1;
inline constexpr int kDeviceChannel = 7; // mode, Shift and the feature switches
inline constexpr int kTouchChannel = 15;
inline constexpr int kPositionChannel = 16; // knobs and faders

inline constexpr int kFirstFaderCc = 5;
inline constexpr int kFirstKnobCc = 13;
inline constexpr int kTopButtonCc = 37;
inline constexpr int kBottomButtonCc = 45;
inline constexpr int kModeCc = 30;
inline constexpr int kShiftCc = 63;
inline constexpr int kFaderPickupCc = 70;

inline constexpr int kModeMixer = 1;
inline constexpr int kModeControl = 2;

inline constexpr int kStationaryTarget = 0x35;
inline constexpr int kTemporaryTarget = 0x36;
inline constexpr int kScreenFields = 3;
inline constexpr int kScreenTextLength = 20;

/** The controls in panel order: three knob rows, the faders, two button rows, then the side buttons. */
enum ControlIndex {
    kKnob = 0,
    kFader = 24,
    kTopButton = 32,
    kBottomButton = 40,
    kPlay = 48,
    kRecord,
    kPageUp,
    kPageDown,
    kTrackLeft,
    kTrackRight,
    kSoloArm,
    kMuteSelect,
    kControlCount
};

/** The message control `index` sends (and is lit or positioned by). */
MessageSpec specOf(int index);
/** -1 when `spec` is none of the device's DAW-mode controls. */
int indexOf(const MessageSpec& spec) noexcept;

/** A real controller whose device handshake is the Launch Control XL 3's DAW-mode switch. */
bool isLaunchControl(const ControllerProfile& profile);

juce::MidiMessage selectMode(int mode);
/** Stops the device from holding a fader back itself: the app does the takeover. */
juce::MidiMessage faderPickupOff();
juce::MidiMessage light(int index, juce::Colour colour);
juce::MidiMessage knobPosition(int index, int value7);
/** `arrangement`: 1 = name and value, 2 = title, name and value; 0 takes the display away. */
juce::MidiMessage configureDisplay(int target, int arrangement, bool showsOnChange);
juce::MidiMessage showDisplay(int target);
juce::MidiMessage displayText(int target, int field, const juce::String& text);

/** `text` in the ASCII the screen can draw: accents dropped, anything else left out, cut to the line. */
juce::String toScreenText(const juce::String& text);

} // namespace synth::midi::lcxl
