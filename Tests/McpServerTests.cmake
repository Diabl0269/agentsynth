# The local agent server's tests (docs/ai/mcp-server.md): HTTP gate, JSON-RPC, the patch tools over the real AI
# service, the server over a loopback socket, and its Settings switch. Kept in their own list so Tests/CMakeLists.txt
# stays under the file-size cap.
target_sources(Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/Mcp/McpAccessKeyTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/Mcp/McpHttpTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/Mcp/McpProtocolTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/Mcp/McpPatchToolsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/Mcp/McpAskToolsTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Assistant/AIChatComponent/AIChatComponentAgentAskTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/AI/Mcp/McpServerTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAgentServerTests.cpp
)
# The command line client (docs/ai/command-line.md): its units, and it against the real server over loopback.
target_sources(Tests PRIVATE
    ${SYNTH_CLI_TEST_SOURCES}
    ${CMAKE_CURRENT_SOURCE_DIR}/Cli/CliTests.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Cli/CliServerTests.cpp
)
