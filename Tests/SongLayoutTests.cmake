# The hosted-answer song layout tests, in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongLayoutTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIPlanLeftOutTrackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongBarRepairTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongBassRepairTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServiceLocalSongRepairTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/LocalProjectPromptTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/ParamNameRepairTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServiceLaneTargetTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServiceSweepRangeTests.cpp
)
