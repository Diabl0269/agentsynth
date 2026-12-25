# The card Undo / Apply again tests and the follow-up-on-a-built-track tests (docs/ai/timeline-ops.md), kept in their own list so Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/PlanRevert/PlanRevertTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/PlanRevert/PlanPlacementTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServicePlacementTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServicePlanRevertTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentCardUndoTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/AIIntegrationService/AIIntegrationServiceFollowUpEditTests.cpp
)
