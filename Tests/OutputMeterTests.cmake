# What the master output measures (docs/mixer/meters.md, docs/mixer/loudness.md), kept in its own list so
# Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Mixer/PeakMeterLatchTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Mixer/LoudnessMeterTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/OutputMeterTapTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/MasterLoudnessTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Mixer/MixerLoudnessReadoutsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Mixer/MixerLoudnessKeyboardTests.cpp
)
