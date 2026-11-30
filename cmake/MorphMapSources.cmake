# The morph map (docs/layout/visualizers.md). Split out of AppUISources.cmake to keep that list under the file-size cap;
# appended to APPUI_SOURCES by it.
list(APPEND APPUI_SOURCES
    Source/UI/ModuleViews/MorphMap/MorphMap.cpp
    Source/UI/ModuleViews/MorphMap/MorphMap.h
    Source/UI/ModuleViews/MorphMap/MorphMapArrowGlide.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapDragReadout.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapGlide.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapGlide.h
    Source/UI/ModuleViews/MorphMap/MorphMapInternal.h
    Source/UI/ModuleViews/MorphMap/MorphMapKeyboard.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapPaint.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapPalette.h
)
