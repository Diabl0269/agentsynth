# MIDI clock out (docs/control/midi-clock.md): the generator, the output's ports and hand-off, the saved ports.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/MidiClockGeneratorTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/MidiClockOutTests.cpp
)
