# Launch-time guards: sizing the main window with no main display, and logging an exception that escapes a
# message-thread callback. Kept out of the root CMakeLists.txt so it stays under the file-size cap.
target_sources(Core PRIVATE
    Source/MainWindowPlacement.h
    Source/UnhandledExceptionLog.cpp
    Source/UnhandledExceptionLog.h
)
# Without this JUCE lets such an exception reach std::terminate inside MessageQueue::runLoopCallback with no
# message; with it, AppApplication::unhandledException logs what() first. Only the app target: the plugin has no
# JUCEApplication to receive it.
target_compile_definitions(AgentSynth PRIVATE JUCE_CATCH_UNHANDLED_EXCEPTIONS=1)

# The log also carries the throw-site stack: libAgentSynthThrowSite interposes __cxa_throw (dyld ignores an interpose
# section in the main executable, so it has to be a dylib the app links at launch) and the log looks its recorder up
# with dlsym. It is embedded in Contents/Frameworks like Sparkle; this file is included before the DevSign step, so
# the bundle signature covers it. The app and the test binary link it; the plugins and tools do not.
if(APPLE)
    add_library(AgentSynthThrowSite SHARED Source/Diagnostics/ThrowSiteHook.cpp)
    set_target_properties(AgentSynthThrowSite PROPERTIES
        BUILD_WITH_INSTALL_RPATH TRUE
        INSTALL_NAME_DIR "@rpath"
        BUILD_WITH_INSTALL_NAME_DIR TRUE
        CXX_VISIBILITY_PRESET hidden
    )
    target_link_libraries(AgentSynth PRIVATE AgentSynthThrowSite)
    add_custom_command(TARGET AgentSynth POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:AgentSynth>/Frameworks"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:AgentSynthThrowSite>" "$<TARGET_BUNDLE_CONTENT_DIR:AgentSynth>/Frameworks/"
        COMMENT "Embedding libAgentSynthThrowSite.dylib"
    )
endif()
