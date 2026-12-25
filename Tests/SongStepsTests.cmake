# Hosted whole songs: the plan, the streamed build and the changes made while it builds (docs/ai/song-steps.md), kept
# in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongSteps/SongStepsProtocolTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongSteps/SongChangeTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongSteps/SongDetailsTextTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongSteps/SongStepsServiceTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/SongSteps/SongStepsLiveTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentSteerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/SongChangeOfferTests.cpp
)
