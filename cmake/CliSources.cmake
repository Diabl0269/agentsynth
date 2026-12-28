# `agent-synth`, the command line client of the local agent server (docs/ai/command-line.md). A small console program on
# juce_core and juce_data_structures: it links neither Core nor AppUI, and compiles only the server units it shares (the
# key file, the nesting limit). The app depends on it and carries a copy beside its own executable, added before the
# dev-sign step so the signature covers it.
set(SYNTH_CLI_SOURCES
    Source/Cli/CliArgs.cpp
    Source/Cli/CliArgs.h
    Source/Cli/CliFormat.cpp
    Source/Cli/CliFormat.h
    Source/Cli/CliHttp.cpp
    Source/Cli/CliHttp.h
    Source/Cli/CliRun.cpp
    Source/Cli/CliRun.h
)

juce_add_console_app(AgentSynthCli PRODUCT_NAME "agent-synth")
# JUCE names a console program after its target, whatever PRODUCT_NAME says.
set_target_properties(AgentSynthCli PROPERTIES OUTPUT_NAME "agent-synth")
target_sources(AgentSynthCli PRIVATE
    ${SYNTH_CLI_SOURCES}
    Source/Cli/CliMain.cpp
    Source/AI/Mcp/McpAccessKey.cpp
    Source/AI/Mcp/McpProtocol.cpp
)
target_include_directories(AgentSynthCli PRIVATE "${CMAKE_SOURCE_DIR}/Source")
target_compile_definitions(AgentSynthCli PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    SYNTH_CLI_VERSION="${SYNTH_MARKETING_VERSION}"
)
target_link_libraries(AgentSynthCli PRIVATE juce::juce_data_structures juce::juce_core)
if(MSVC)
    target_compile_options(AgentSynthCli PRIVATE /W4)
else()
    target_compile_options(AgentSynthCli PRIVATE -Wall -Wextra)
endif()

add_dependencies(AgentSynth AgentSynthCli)
add_custom_command(TARGET AgentSynth POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:AgentSynthCli>" "$<TARGET_FILE_DIR:AgentSynth>"
    COMMENT "Putting agent-synth beside the app's executable"
)

# The Tests program compiles the same units (its copies of the shared server units come with AppUI).
set(SYNTH_CLI_TEST_SOURCES ${SYNTH_CLI_SOURCES})
list(TRANSFORM SYNTH_CLI_TEST_SOURCES PREPEND "${CMAKE_SOURCE_DIR}/")
