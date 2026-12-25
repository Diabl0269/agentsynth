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
    Source/UI/ModuleViews/EQCompare/EQClashLabel.h
    Source/UI/ModuleViews/EQCompare/EQClashLabel.cpp
    Source/UI/ModuleViews/EQCompare/EQCompare.h
    Source/UI/ModuleViews/EQCompare/EQCompare.cpp
    Source/UI/ModuleViews/EQCompare/EQCompareLabels.h
    Source/UI/ModuleViews/EQCompare/EQCompareLabels.cpp
    Source/UI/ModuleViews/EQCompare/EQCompareLayer.h
    Source/UI/ModuleViews/EQCompare/EQCompareLayer.cpp
    Source/UI/ModuleViews/EQCompare/EQCompareLook.h
    Source/UI/ModuleViews/EQCompare/EQCompareLook.cpp
    Source/UI/ModuleViews/EQCompare/EQCompareModel.h
    Source/UI/ModuleViews/EQCompare/EQCompareModel.cpp
    Source/UI/ModuleViews/EQCompare/EQComparePopover.h
    Source/UI/ModuleViews/EQCompare/EQComparePopover.cpp
    Source/UI/ModuleViews/EQCompare/EQCompareRow.h
    Source/UI/ModuleViews/EQCompare/EQCompareRow.cpp
    Source/UI/ModuleViews/EQCompare/EQCompareText.h
    Source/UI/ModuleViews/EQCompare/EQCompareText.cpp
    Source/UI/ModuleViews/EQCompare/EqCompareSource.h
    Source/UI/ModuleViews/EQCompare/EqCompareSource.cpp
)
