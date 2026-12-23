# Edit Layout: moving a whole group by its title and renaming it (docs/layout/module-card-layout.md), appended to
# APPUI_SOURCES (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorGroupMove.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorGroupRename.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutGroupHandle.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutGroupHandle.h
    Source/UI/Graph/CardLayoutEditor/OnCard/OnCardGroupMove.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/OnCardGroupMove.h
)
include(cmake/CardXYPadSources.cmake) # appends the XY pad and the morph map's shared plot to APPUI_SOURCES
include(cmake/CardButtonSources.cmake) # appends the Macros button to APPUI_SOURCES
include(cmake/FilterPictureSources.cmake) # appends the Filter picture and its icon toggles to APPUI_SOURCES
include(cmake/NoteLengthFaderSources.cmake) # appends the note-division fader to APPUI_SOURCES
include(cmake/MacroFaceSources.cmake) # the same editor over a folded macro's face
