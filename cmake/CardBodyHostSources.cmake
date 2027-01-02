# What a card body asks of its component (CardBodyHost) and the module card's answer (docs/layout/module-card-layout.md#rendering).
# Appended to APPUI_SOURCES by CardXYPadSources.cmake. Also the folded macro's face card (docs/layout/macro-cards.md).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardBody/CardBodyHost.h
    Source/UI/Graph/CardBody/ModuleCardBodyHost.h
    Source/UI/Graph/CardBody/ModuleCardBodyHost.cpp
    Source/UI/Macros/MacroCardComponent/MacroFaceGeometry.h
    Source/UI/Macros/MacroCardComponent/MacroFaceBodyHost.h
    Source/UI/Macros/MacroCardComponent/MacroFaceBodyHost.cpp
    Source/UI/Macros/MacroCardComponent/MacroCardHeader.h
    Source/UI/Macros/MacroCardComponent/MacroCardHeader.cpp
    Source/UI/Macros/MacroCardComponent/MacroCardSnapshots.cpp
    Source/UI/Macros/MacroCardComponent/MacroCardBetween.cpp
    Source/UI/Macros/MacroCardComponent/MacroCardFace.cpp
    Source/UI/Macros/MacroCardComponent/MacroCardFaceGrowth.cpp
    Source/UI/Macros/MacroCardComponent/MacroFaceControls.cpp
    Source/UI/Macros/MacroCardComponent/MacroFaceMarks.cpp
    Source/UI/Macros/MacroCardComponent/MacroFaceMenu.cpp
    Source/UI/Macros/MacroCardComponent/MacroFacePoly.cpp
    Source/UI/Macros/MacroCardComponent/MacroFacePoly.h
    Source/UI/Macros/MacroCardComponent/MacroFaceMeasure.h
    # Shared by the module card and the face: the learnable controls, their menu items and the ring painter.
    Source/UI/MidiRemote/MidiLearnableRegistry.cpp
    Source/UI/MidiRemote/MidiLearnableRegistry.h
    Source/UI/MidiRemote/NodeParamMenu.cpp
    Source/UI/MidiRemote/NodeParamMenu.h
    Source/UI/Graph/ModuleComponent/ModRingPaint.cpp
    Source/UI/Graph/ModuleComponent/ModRingPaint.h
)
