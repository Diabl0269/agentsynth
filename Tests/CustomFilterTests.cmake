# The Filter's Custom type tests (and its response view's), kept in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/FilterResonanceFitTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/ResonantLadderTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/FilterSweepClickTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/FilterLadderDriveTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/FilterLadderOnsetTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/AllocationCounter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/PartitionedConvolverTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterEngineTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterBlendTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/FilterSpectrumRestTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterCutoffTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterResonanceLawTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterWholeShapeTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterVowelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterPeakMorphTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Morph3DTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/MorphDirectionsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/FilterCustomModuleTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/FilterPerNoteTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/FrequencyResponseModulationTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/MotionFollowTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/ShapeEditor/FilterSpectrumAnalyserTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/FilterPerNoteMonoRenderTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Mixer/ChannelFlow/ChannelFlowDefaultFilterTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Filter/CustomFilterDriveTests.cpp
)
