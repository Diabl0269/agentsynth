# Edit Layout drags (the drop target and its chip) and, on a lane card, dragging a control to a lane slot, placing it freely and its keys (docs/layout/module-card-layout.md),
# and the card's width edge handle in Edit Layout (docs/layout/card-width-steps.md), appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardBody/CardBodyRaise.h
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutDropChip.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutDropChip.h
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorDropTarget.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorLaneDrag.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorLaneKeyboard.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorLaneNudge.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorWidth.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorWidthGlide.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditorFlowDrag.cpp
)
