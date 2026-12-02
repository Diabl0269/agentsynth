# The AI chat request field's wrap and growing input row and the History naming unit (docs/ai/chat-component.md,
# docs/ai/history.md), appended to APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Assistant/AIChatComponent/AIChatComponentInputRow.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentHistoryEdit.cpp
)
