# Module snapshots: the blend, what is saved and undone, and the ports. Included from UndoHistoryTests.cmake because
# Tests/CMakeLists.txt is at the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine/TrackWorkerSnapshotTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/MacroSnapshotGateTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/MacroSnapshotCopyTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/MacroSnapshotMembersTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/MacroSnapshotPlaybackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/MacroSnapshotsAbsentTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotNotesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotNotesStorageTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotPlaybackTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotPortTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotRestingValueTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotStorageTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Modules/Snapshots/SnapshotListAdapterTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/MacroSnapshotAppTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/MacroSnapshotsCableTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/MacroSnapshotsCardTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/MacroSnapshotsKeyboardTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsPanelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsCableTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsControlKindTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsKeyboardTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsMotionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsNoteDotsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsNotesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Graph/Snapshots/SnapshotsNotesWiringTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/ModuleViews/MorphMapNotesTests.cpp
)
