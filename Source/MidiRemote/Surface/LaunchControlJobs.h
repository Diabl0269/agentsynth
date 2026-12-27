#pragma once

// What every control of a bound Launch Control XL 3 does right now
// (docs/control/midi-remote-launch-control-xl3.md#one-job-table): the one table the device's lights, its screen and
// the Controllers panel all read.

#include "MidiRemote/Surface/LaunchControlProtocol.h"
#include "MidiRemote/Surface/LaunchControlSurface.h"

#include <array>

namespace synth::midi {

/** The module settings one Control mode page holds: the two top knob rows. */
inline constexpr int kSettingsPerPage = 2 * lcxl::kStrips;

struct LaunchControlJob {
    enum class Kind {
        none,
        send,
        pan,
        volume,
        solo,
        arm,
        mute,
        select,
        play,
        record,
        page,
        track,
        topRow,
        bottomRow,
        setting, // one of the selected module's settings
        // Control mode's third knob row
        playhead,
        zoom,
        trackHeight,
        loopStart,
        loopEnd,
        loopOnOff,
        marker,
        tempo
    };

    Kind kind = Kind::none;
    /** One of the user's own assignments is on the control; the automatic job stands aside. */
    bool own = false;
    /** False: nothing to do (an empty channel, no send there, nowhere left to page to). */
    bool available = false;
    /** Buttons: the state it switches is on. */
    bool lit = false;
    /** Knobs and faders: 0..1 of the control's travel. */
    float value = 0.0f;
    juce::String label;     // the channel, or what a side button does
    juce::String setting;   // "Pan", "Send 1"
    juce::String valueText; // "-6.0 dB"
    juce::Colour colour;    // the channel's (or the button's own)
    juce::Colour litColour; // a button when lit; a knob or fader in the panel (a send: the channel it goes to)

    bool operator==(const LaunchControlJob&) const = default;
};

struct LaunchControlRow {
    juce::String name;  // "Pan"
    juce::String place; // "Send 1 of 2"

    bool operator==(const LaunchControlRow&) const = default;
};

struct LaunchControlJobs {
    LaunchControlMode mode = LaunchControlMode::mixer;
    std::array<LaunchControlJob, lcxl::kControlCount> controls;
    /** Three knob rows, the faders, the top and the bottom buttons. */
    std::array<LaunchControlRow, 6> rows;
    /** Control mode's screen at rest: the selected module, or what to do. Empty in Mixer mode. */
    juce::String title;
    /** Counts every change of a job's meaning (mode, page, channels, names, own), never of its value alone. */
    int layoutRevision = 0;
    /** Counts every change at all. */
    int revision = 0;
};

} // namespace synth::midi
