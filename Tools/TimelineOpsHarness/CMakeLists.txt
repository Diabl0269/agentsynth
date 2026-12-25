include(${CMAKE_SOURCE_DIR}/cmake/AiHarness.cmake)

# UpdateManagerStub.cpp: AppUI's main-window code references UpdateManager; see the file.
synth_add_harness(TimelineOpsHarness Main.cpp ../AIEvalHarness/UpdateManagerStub.cpp)

target_compile_definitions(TimelineOpsHarness PRIVATE
    TIMELINE_OPS_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures"
)
