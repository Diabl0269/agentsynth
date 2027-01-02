# Hardware MIDI out (docs/control/hardware-midi-out.md): the shared output ports and their sender thread, which port
# and input names mean, and the Hardware modules' note slots.
target_sources(Core PRIVATE
    Source/AudioEngine/HardwareMidiOut.cpp
    Source/AudioEngine/HardwareMidiOut.h
    Source/AudioEngine/HardwareNoteSlot.h
    Source/AudioEngine/MidiOutPorts.cpp
    Source/AudioEngine/MidiOutPorts.h
    Source/AudioEngine/MidiOutPortsInternal.h
    Source/AudioEngine/MidiOutPortsOpen.cpp
    Source/AudioEngine/MidiPortNames.cpp
    Source/AudioEngine/MidiPortNames.h
    Source/AudioEngine/RecentMidi.h
    Source/Modules/HardwareModule.cpp
    Source/Modules/HardwareModule.h
    Source/Transport/BlockContinuity.h
)
