# The AI panel's title bar (New chat, History, Export chat), the history list and export it opens, and their wiring,
# appended to APPUI_SOURCES (cmake/AppUISources.cmake is at the file-size cap).
list(APPEND APPUI_SOURCES
    Source/UI/Assistant/AIChatComponent/AIChatComponentHistory.cpp
    Source/UI/Assistant/AIChatComponent/ChatHistoryPicker.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentExport.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentTitleBar.cpp
    Source/UI/Assistant/AIChatComponent/AIChatTitleBar.h
    Source/UI/Assistant/AIChatComponent/AIChatTitleBar.cpp
    Source/UI/Assistant/AIChatComponent/UsageWidget.h
    Source/UI/Assistant/AIChatComponent/UsageWidget.cpp
    Source/UI/Assistant/AIChatComponent/UsageCard.h
    Source/UI/Assistant/AIChatComponent/UsageCard.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentUsage.cpp
    Source/UI/Assistant/AIChatComponent/GlyphTextButton.h
    Source/UI/Assistant/AIChatComponent/ChatCrossFade.h
    Source/UI/Assistant/AIChatComponent/AIChatNotice.h
    Source/UI/Assistant/AIChatComponent/AIChatNotice.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentNotices.cpp
    Source/UI/Assistant/AIChatComponent/FollowUpRow.h
    Source/UI/Assistant/AIChatComponent/FollowUpRow.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentFollowUps.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentCardReply.h
    Source/UI/Assistant/AIChatComponent/AIChatComponentCardReply.cpp
    Source/UI/Assistant/AIChatComponent/CardReplyContext.h
    Source/UI/Assistant/AIChatComponent/CardReplyViews.h
    Source/UI/Assistant/AIChatComponent/CardReplyViews.cpp
    Source/UI/Assistant/AIChatComponent/ReplyQuoteStrip.h
    Source/UI/Assistant/AIChatComponent/ReplyQuoteStrip.cpp
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAI.cpp
)
