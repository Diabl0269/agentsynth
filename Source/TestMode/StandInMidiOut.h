#pragma once

// The MIDI outputs of an automation launch (docs/development/test-mode.md): made-up ports that stand in for hardware,
// so the Hardware module can be driven and checked with nothing plugged in. No real port is ever opened. Whatever
// would have gone to "Test synth" is written to a text file instead, one message a line: the milliseconds since the
// stand-in was made, then the bytes in hex ("1234.567 92 3C 64").

#include "AudioEngine/MidiOutPorts.h"

namespace synth::testmode {

/** The log's file name, under the launch's settings directory. */
inline constexpr const char* kStandInMidiLogName = "midi-out.log";

/** "Test synth", which opens, and "Test synth VST", an editor's port, which never does. */
std::vector<MidiPortRef> standInMidiPorts();

/** A backend of just those ports. The log is started empty, and is complete once the backend has been destroyed. */
MidiOutPorts::Backend standInMidiBackend(const juce::File& log);

} // namespace synth::testmode
