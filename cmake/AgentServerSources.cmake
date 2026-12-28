# The local agent server (docs/ai/mcp-server.md): an opt-in MCP endpoint on 127.0.0.1 that lets an AI agent on this
# computer read and change the patch through the AI's own untrusted apply, plus its switch in Settings. AppUI, since
# the switch reads the settings file; only the standalone app (Source/Main.cpp) ever creates the controller, so a
# plugin instance never listens. Kept out of the main lists, which sit at the file-size cap.
target_sources(AppUI PRIVATE
    Source/AI/Mcp/McpAccessKey.cpp
    Source/AI/Mcp/McpAgentAsk.h
    Source/AI/Mcp/McpAskTools.cpp
    Source/AI/Mcp/McpAskTools.h
    Source/AI/Mcp/McpAccessKey.h
    Source/AI/Mcp/McpHttp.cpp
    Source/AI/Mcp/McpHttp.h
    Source/AI/Mcp/McpPatchTools.cpp
    Source/AI/Mcp/McpPatchTools.h
    Source/AI/Mcp/McpProtocol.cpp
    Source/AI/Mcp/McpProtocol.h
    Source/AI/Mcp/McpToolReplies.cpp
    Source/AI/Mcp/McpToolReplies.h
    Source/AI/Mcp/McpServer.cpp
    Source/AI/Mcp/McpServer.h
    Source/AI/Mcp/McpServerController.cpp
    Source/AI/Mcp/McpServerController.h
    Source/Net/SocketWrite.h
    Source/UI/Assistant/AIChatComponent/AIChatComponentAgentAsk.cpp
    Source/UI/Assistant/AIChatComponent/AIChatComponentAgentAsk.h
    Source/UI/Settings/PreferencesSettingsTab/AgentServerToggle.h
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAgentServer.cpp
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAgentServerKey.cpp
    Source/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAgentAi.cpp
)
include(${CMAKE_CURRENT_LIST_DIR}/CliSources.cmake) # the command line client of this server
