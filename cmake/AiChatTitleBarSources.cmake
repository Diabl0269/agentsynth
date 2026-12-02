# The AI panel's title bar (New chat, History, Export chat) and its wiring to the panel, appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Assistant/AIChatComponent/AIChatComponentTitleBar.cpp
    Source/UI/Assistant/AIChatComponent/AIChatTitleBar.h
    Source/UI/Assistant/AIChatComponent/AIChatTitleBar.cpp
)
