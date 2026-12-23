# Launch-time guard tests (Source/MainWindowPlacement.h, Source/UnhandledExceptionLog.h), in their own list so
# Tests/CMakeLists.txt stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/App/MainWindowPlacementTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/App/UnhandledExceptionLogTests.cpp
)
# The throw-site hook must be live in the test binary so the throw-site tests see real recordings.
if(APPLE)
    target_link_libraries(Tests PRIVATE AgentSynthThrowSite)
    target_link_options(Tests PRIVATE "-Wl,-rpath,$<TARGET_FILE_DIR:AgentSynthThrowSite>")
endif()
