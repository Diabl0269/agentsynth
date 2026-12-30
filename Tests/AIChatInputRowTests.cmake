# The AI chat request field's wrap and growing input row tests, and the AI cards' one action-row rule
# (docs/ai/chat-component.md) and the History list's names, pins and row menu tests and the chat a project carries (docs/ai/history.md), the reply-on-a-card, reply-on-words, names-in-replies and selection-chip tests, the chip flow and account placement tests, and the no-em-dash sweep, kept in their own list so
# Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentInputRowTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatCardActionRowTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/SongCardTipsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/SongSectionDetailsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/PlaceRowTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentPlacementTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/SongDetailsRowsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentHistoryNamesTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/ReviewChatFileTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentSavedChatTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainComponent/MainComponentReviewChatTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentCardReplyTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentQuestionTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentWordReplyTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentEditVersionsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentSelectionChipTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentPinTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentChipGroupTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/ChatNameLinksTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatPanelChipFlowTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/ChatPointLinksTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/SelectionContextPointTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/SelectionContextAddedTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/PointOverlayTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AskSynthyMenuTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AskSynthyCardTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AskSynthyTimelineTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AskSynthyPianoRollTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Layout/NoEmDashTests.cpp
)
