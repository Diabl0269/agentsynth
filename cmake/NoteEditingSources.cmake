# What the clip note editors share (Play clip), appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the
# file-size cap). Included from cmake/DrumMachineSources.cmake.
list(APPEND APPUI_SOURCES
    Source/UI/Layout/ClipLoopPreview.cpp
    Source/UI/Layout/ClipLoopPreview.h
    Source/UI/PianoRoll/PianoRollComponent/PianoRollClipPreview.cpp
    Source/UI/PianoRoll/PianoRollComponent/PianoRollNoteMenu.h
    Source/UI/PianoRoll/PianoRollComponent/PianoRollNoteMenu.cpp
    Source/UI/Layout/HearNotes.cpp
    Source/UI/Layout/HearNotes.h
)
