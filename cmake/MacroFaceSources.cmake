# Edit Layout on a folded macro (docs/macros/custom-module-design.md): the face as the on-card editor's source,
# appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroBankSnapshot.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroBankSnapshot.h
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceArrangement.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceArrangement.h
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceEditor.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceEditor.h
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceLayoutSource.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceLayoutSource.h
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceSuggestion.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceSuggestion.h
    Source/UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutSource.h
    Source/UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutSource.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/OnCardSurface.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/OnCardSurface.h
    Source/UI/Graph/CardBody/CardItemKey.h
)
