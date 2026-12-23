# The AI Knowledge tests (docs/ai/knowledge.md), kept in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/KnowledgeStoreTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/KnowledgeRequestTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/KnowledgeNotesFileTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Project/ProjectBundleKnowledgeTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/KnowledgeCard/KnowledgeCardTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/KnowledgeCard/KnowledgeCardMultilineTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/KnowledgeCard/KnowledgeCardImportTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabKnowledgeTests.cpp
)
include(${CMAKE_CURRENT_SOURCE_DIR}/PlanRevertTests.cmake) # the card Undo / Apply again tests
