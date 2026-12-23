# Controller curves under a clip's notes (docs/timeline/controller-lanes.md): the model, the clip operations, Track
# In playback and the MIDI CC module. Kept in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/ControllerLanes/ControllerLanesDocTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Timeline/ControllerLanes/ControllerLanesPlaybackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/PianoRoll/PianoRollControllerLaneTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/PianoRoll/PianoRollControllerLaneStackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/PianoRoll/ControllerLaneSetTests.cpp
)
