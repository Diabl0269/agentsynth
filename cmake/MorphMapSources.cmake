# The morph map (docs/layout/visualizers.md) and the display-rate pump its cursor and the filter response follow a
# moving value on (docs/layout/animation.md#the-time-bounded-animation-rule). Split out of AppUISources.cmake to keep that list under the file-size cap;
# appended to APPUI_SOURCES by it.
list(APPEND APPUI_SOURCES
    Source/UI/ModuleViews/MorphMap/MorphMap.cpp
    Source/UI/ModuleViews/MorphMap/MorphMap.h
    Source/UI/ModuleViews/MorphMap/MorphMapArrowGlide.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapDepth.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapDirections.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapDragReadout.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapGlide.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapGlide.h
    Source/UI/ModuleViews/MorphMap/MorphMapInternal.h
    Source/UI/ModuleViews/MorphMap/MorphMapKeyboard.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapNotes.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapNotes.h
    Source/UI/ModuleViews/MorphMap/MorphMapPaint.cpp
    Source/UI/ModuleViews/MorphMap/MorphMapPalette.h
    Source/UI/ModuleViews/WavetableDisplayFrames.cpp
    Source/UI/Layout/MotionFramePump.h
    Source/UI/Layout/MotionFramePump.cpp
)
