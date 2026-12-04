# Edit Layout drags (the drop target and its chip) and, on a lane card, dragging a control to a lane slot, nudging it and its keys (docs/layout/module-card-layout.md),
# appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutDropChip.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutDropChip.h
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorDropTarget.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorLaneDrag.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorLaneKeyboard.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorLaneNudge.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutNudgeBadge.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutNudgeBadge.h
)
