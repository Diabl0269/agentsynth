# The Sampler's engine tests (instrument mode, regions, the granular cloud), kept in their own list so
# Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerRegionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerNoteNamesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerInstrumentTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SfzReaderTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerVoicePoolTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerInstrumentModeTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerMapEditTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SoundPackLibraryTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerGranularGoldenTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerGranularMotionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerGranularRegionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerGranularReleaseTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerGrainFeedTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/ModuleComponent/SamplerGrainPictureModelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/ModuleComponent/SamplerGrainPictureTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Sampler/SamplerUnisonTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/ModuleComponent/SamplerRegionHandleTests.cpp
)
