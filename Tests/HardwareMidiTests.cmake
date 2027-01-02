# Hardware MIDI out: the shared output ports, the Hardware module and its engine side (docs/control/hardware-midi-out.md).
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/Engine/HardwareMidi/HardwareEngineTests.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Engine/HardwareMidi/HardwareModuleTests.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Engine/HardwareMidi/HardwarePortsEngineTests.cpp
    ${CMAKE_CURRENT_LIST_DIR}/UI/ModuleViews/HardwarePort/HardwarePortViewTests.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Engine/HardwareMidi/HardwareVirtualPortTests.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Engine/HardwareMidi/MidiOutPortsTests.cpp
)
