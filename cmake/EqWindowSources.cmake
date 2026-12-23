# The Parametric EQ window's own units (docs/layout/visualizers.md#eq-window-sizes-and-hints), appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/ModuleViews/EQDotMetrics.h
    Source/UI/ModuleViews/EQDotMetrics.cpp
    Source/UI/ModuleViews/EQHints.h
    Source/UI/ModuleViews/EQHints.cpp
    Source/UI/ModuleViews/EQHintLine.h
    Source/UI/ModuleViews/EQHintLine.cpp
    Source/UI/ModuleViews/EQKeyCap.h
    Source/UI/ModuleViews/EQKeyList.h
    Source/UI/ModuleViews/EQKeyList.cpp
)
