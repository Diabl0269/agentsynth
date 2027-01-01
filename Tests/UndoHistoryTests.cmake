# The Undo History: the step names, the jump on AppUndoManager, and the panel. Chained from CommandPaletteTests.cmake
# (it lists the shared picker rows) because Tests/CMakeLists.txt is at the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/UndoRedo/UndoRedoHistoryJumpTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/UndoRedo/UndoRedoMacroLabelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/UndoRedo/UndoRedoStepLabelTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Chrome/UndoHistoryPanelTests.cpp
)
include(${CMAKE_CURRENT_LIST_DIR}/ModuleSnapshotsTests.cmake)
