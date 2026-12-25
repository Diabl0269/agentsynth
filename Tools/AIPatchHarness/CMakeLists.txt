include(${CMAKE_SOURCE_DIR}/cmake/AiHarness.cmake)

# UpdateManagerStub.cpp: AppUI's main-window code references UpdateManager; see the file.
synth_add_harness(AIPatchHarness Main.cpp ../AIEvalHarness/UpdateManagerStub.cpp)
