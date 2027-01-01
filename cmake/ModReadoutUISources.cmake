# What a modulation source moves (docs/layout/visualizers.md): the card buttons, their panel and the values behind it.
# Appended to APPUI_SOURCES because CMakeLists.txt is at the file-size cap.
list(APPEND APPUI_SOURCES
    Source/UI/ModuleViews/ModReadout/ModReadoutModel.h
    Source/UI/ModuleViews/ModReadout/ModReadoutModel.cpp
    Source/UI/ModuleViews/ModReadout/ModReadoutPanel.h
    Source/UI/ModuleViews/ModReadout/ModReadoutPanel.cpp
    Source/UI/ModuleViews/ModReadout/ModReadoutTrigger.h
    Source/UI/ModuleViews/ModReadout/ModReadoutTrigger.cpp
    Source/UI/ModuleViews/ModReadout/ModReadoutCard.h
    Source/UI/ModuleViews/ModReadout/ModReadoutCard.cpp
)
