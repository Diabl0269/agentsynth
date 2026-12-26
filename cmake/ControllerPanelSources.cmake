# A Macros controller's settings panel and the wiring it shares with Edit Layout, appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Graph/CardBody/MacroIndex.cpp
    Source/UI/Graph/CardBody/MacroIndex.h
    Source/UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroControllerPanel.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroControllerPanel.h
    Source/UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroPanelWiring.cpp
    Source/UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroPanelWiring.h
)
