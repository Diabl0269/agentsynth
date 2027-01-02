# MIDI recording: the recorder that turns a take into clips, and the per-device lanes that let a take record one MIDI
# input, plus the MIDI source modules' render units and ModuleBase's render entry (kept out of their headers so the
# lock-free hand-off and sanitizer headers are not reached widely). Split out of the root list to keep CMakeLists.txt under the file-size cap.
target_sources(Core PRIVATE
    Source/AudioEngine/CanvasMidiSources.cpp
    Source/AudioEngine/CanvasMidiSources.h
    Source/AudioEngine/MidiInputChoices.cpp
    Source/AudioEngine/MidiInputSources.cpp
    Source/AudioEngine/MidiInputSources.h
    Source/Timeline/MidiRecorder.cpp
    Source/Timeline/MidiRecorder.h
    Source/Timeline/MidiTakeLog.cpp
    Source/Timeline/MidiTakeLog.h
    Source/Modules/ModuleBase.cpp
    Source/Modules/ModulationLaws.h
    Source/Modules/ModuleCvLaws.cpp
    Source/Modules/Envelope/ADSRModuleIdle.cpp
    Source/Modules/Envelope/ADSRModuleNotes.cpp
    Source/Modules/VCAModuleNotes.cpp
    Source/Modules/VCAModuleSleep.cpp
    Source/Modules/ExternalMidiModule.cpp
    Source/Modules/MidiKeyboardModule.cpp
    # MIDI clock out (docs/control/midi-clock.md): the generator that turns transport blocks into clock, Start,
    # Continue, Song Position and Stop, and the output that sends them to the hardware ports the user switched on.
    Source/Transport/MidiClockGenerator.cpp
    Source/Transport/MidiClockGenerator.h
    Source/AudioEngine/MidiClockOut.cpp
    Source/AudioEngine/MidiClockOut.h
    Source/AudioEngine/MidiClockPorts.cpp
    Source/AudioEngine/MidiClockPorts.h
)
