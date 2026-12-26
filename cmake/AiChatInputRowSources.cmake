# The AI chat request field's wrap and growing input row and the History naming unit (docs/ai/chat-component.md,
# docs/ai/history.md), the chat a project can carry (docs/ai/history.md#a-chat-inside-a-project), appended to
# APPUI_SOURCES
# (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Assistant/AIChatComponent/AIChatComponentInputRow.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentHistoryEdit.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentSavedChat.cpp
    Source/MainComponent/MainComponentReviewChat.cpp
)

# The AI Knowledge notes UI (docs/ai/knowledge.md): the card, its chat and main-window wiring, and its Preferences
# category.
list(APPEND APPUI_SOURCES
    Source/MainComponent/MainComponentKnowledge.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentKnowledge.cpp
    Source/UI/Assistant/KnowledgeCard/KnowledgeCard.cpp
    Source/UI/Assistant/KnowledgeCard/KnowledgeCardRow.cpp
    Source/UI/Assistant/KnowledgeCard/KnowledgeImport.cpp
    Source/UI/Assistant/KnowledgeCard/KnowledgeSwitch.cpp
    Source/UI/Assistant/KnowledgeCard/NoteTextEditor.cpp
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabKnowledge.cpp
)

# The chord symbol style setting (kept in its own file, the root CMakeLists.txt is at the file-size cap).
include(${CMAKE_CURRENT_LIST_DIR}/ChordSymbolStyleSources.cmake)
