# What the clip note editors share (included from Tests/SongKeyTests.cmake: Tests/CMakeLists.txt is at the cap).
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/PianoRoll/PianoRollClipPreviewTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/NoteEditing/HearNotesTests.cpp
)
