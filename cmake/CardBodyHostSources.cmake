# What a card body asks of its component (CardBodyHost) and the module card's answer (docs/layout/module-card-layout.md#rendering).
# Appended to APPUI_SOURCES by CardXYPadSources.cmake. Also the folded macro's face card (docs/layout/macro-cards.md).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardBody/CardBodyHost.h
    Source/UI/Graph/CardBody/ModuleCardBodyHost.h
    Source/UI/Graph/CardBody/ModuleCardBodyHost.cpp
    Source/UI/Macros/MacroCardComponent/MacroFaceGeometry.h
    Source/UI/Macros/MacroCardComponent/MacroFaceBodyHost.h
    Source/UI/Macros/MacroCardComponent/MacroFaceBodyHost.cpp
    Source/UI/Macros/MacroCardComponent/MacroCardFace.cpp
    Source/UI/Macros/MacroCardComponent/MacroFaceMeasure.h
)
