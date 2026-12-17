# The local agent server (MCP)

An AI agent running on your own computer, such as Claude Code, can read the patch open in Agent Synth and build or
change it: modules appear on the canvas with their cables, and every change is one undo step. Agent Synth offers this
through a small [Model Context Protocol](https://modelcontextprotocol.io) server that is **off unless you turn it on**
and can only be reached from this computer.

## Connecting Claude Code

1. Open **Settings > Preferences > AI** and turn on **Let AI agents on this computer edit your patch**.
2. Press **Copy connect command**. It copies a command like this one (the port and key are different each time):

   ```bash
   claude mcp add --scope user --transport http agent-synth http://127.0.0.1:53124/mcp --header "Authorization: Bearer 3f9c...e1"
   ```

3. Paste it into a terminal and run it. Start Claude Code (or type `/mcp` in a running one) and ask for a patch, for
   example: *"In Agent Synth, build a saw bass through a low-pass filter with an LFO on the cutoff."*

The key changes every time the server starts (each launch of Agent Synth with the switch on, and each time you turn the
switch off and on). After that, replace the old entry: `claude mcp remove --scope user agent-synth`, then paste the new
command. Any other MCP client that speaks Streamable HTTP connects the same way: the URL plus the
`Authorization: Bearer <key>` header.

Only the standalone app has the switch. The plugin inside a DAW never opens the server.

## Tools

| Tool | What it does |
|---|---|
| `get_patch` | `{ids?}`. The open patch as JSON: every module (id, type, parameters) and every cable. The same view the built-in assistant gets ([request-context](request-context.md)). |
| `get_module_catalog` | `{types?}`. One line per module type a patch may use (purpose, port numbers, parameter count); with `types`, those modules' parameters, ranges and choices ([reply size](#reply-size)). |
| `get_patch_schema` | The JSON schema of a patch ([patch-format](patch-format.md)). |
| `apply_patch` | `{patch, mode}`: `merge` (default) adds to and edits the current patch, `replace` builds it anew. |

`apply_patch` runs `AIIntegrationService::applyAgentPatch`, which is the chat's own Apply (`applyPatch`) with one
difference: the chat's last request does not turn an agent's replace into a merge (the agent read the whole patch, not
the chat's collapsed or local-model view; [request-context](request-context.md#replace-becomes-merge)). So an agent's
patch goes through exactly what a model's does:

- `validatePatch(..., trusted=false)`, the untrusted door ([patch-safety](patch-safety.md)): unknown modules or
  parameters, reserved fields (`timeline`, `macros`, `midiRemote`, ...) and node `state` outside the allowed exceptions
  are refused, and the patch is refused whole, never applied in part;
- the structural gate (a replace must reach an Audio Output; a merge must not break a working chain);
- one undo step (`AI patch` / `AI merge`), the macro router for cables into a macro, and the same canvas notifications;
- the "Still loading" gate while a project opens.

A refusal comes back as a tool error whose text is the reason, so the agent can correct its patch and try again.
Nothing else in the app is reachable: no files, no project open or save, no timeline, and none of the test-mode
commands.

## Reply size

A client such as Claude Code does not take a very large tool result in one reply (the full module catalog is about
134,000 characters), so no tool answers with more than 60,000 characters (`McpToolReplies.cpp`,
`kMaxToolResultChars`):

- `get_module_catalog` lists one line per type; `types` asks for the full entries of the named modules, read from the
  same `AIStateMapper::getModuleCatalogJson` the built-in assistant's server vendors (which is unchanged).
- `get_patch` of a patch too large to show whole leaves out the parameters and says so; `ids` asks for some modules.
- Anything else over the limit is a tool error saying how long it was and to ask for less.

## Transport

Streamable HTTP, JSON replies only (no event streams): one POST per JSON-RPC message to `/mcp`, one request per
connection (`Connection: close`). `initialize`, `ping`, `tools/list` and `tools/call` are answered; a notification gets
`202 Accepted` with no body; batches and other methods get JSON-RPC errors. Supported protocol versions:
`McpProtocol.cpp` (`supportedProtocolVersions`).

Each request passes this gate on the socket thread before the app sees it (`McpHttp.cpp`, `gateRequest`):

1. Only `POST /mcp` (404 for another path, 405 with `Allow: POST` for another method).
2. **Any `Origin` header is refused (403)**: a web page in a browser always sends one, so no site can drive the app,
   even one that guessed the port and key.
3. The `Host` must be `127.0.0.1`, `localhost` or `[::1]` (403 otherwise; stops DNS rebinding).
4. **`Authorization: Bearer <key>`**, compared in constant time (401 otherwise). The key is 64 hex characters from the
   operating system's secure random source (`std::random_device`; never `juce::Random`), new at every start, and never
   logged.
5. Headers are capped at 16 KB and the body at 1 MB, and the body must come with a `Content-Length` (411 for chunked,
   413 when too big). A client gets 10 s to send its request and 10 s to take the reply.

A body, or a patch sent as a string, that nests more than 64 levels deep is refused before it is parsed.

The server binds `127.0.0.1` only, so nothing off this computer can connect whatever the firewall says. The socket
thread does I/O and the gate; the JSON-RPC handling and every tool run on the message thread (`MessageManager::callAsync`,
with a 60 s deadline), like the test-mode server.

## Turning it on

`McpServerController` (owned by the standalone app's `AppApplication` in `Source/Main.cpp`, never by `MainComponent`,
which the plugin also builds) is made at every standalone launch so the switch exists, and starts the server only when
the user setting `agentServerEnabled` is true; nothing listens otherwise. The switch
(`PreferencesSettingsTabAgentServer.cpp`, in the AI group under "Show follow-up suggestions") starts or stops the
server and saves what actually happened: if the port cannot be opened the switch goes back off and the row says why.
While it runs, the row shows the address and a **Copy connect command** button (it copies the key, so the key is never
shown on screen). Where there is no controller (a plugin instance) the rows are never added.

## Code and tests

| Unit | Concern | Tests |
|---|---|---|
| `Source/AI/Mcp/McpHttp` | HTTP framing, the gate, responses | `Tests/AI/Mcp/McpHttpTests.cpp` |
| `Source/AI/Mcp/McpProtocol` | JSON-RPC dispatch | `Tests/AI/Mcp/McpProtocolTests.cpp` |
| `Source/AI/Mcp/McpPatchTools` | the four tools | `Tests/AI/Mcp/McpPatchToolsTests.cpp` (undo, refusals) |
| `Source/AI/Mcp/McpToolReplies` | reply size: the short catalog, a large patch | `McpPatchToolsTests.cpp` |
| `Source/Net/SocketWrite.h` | whole, SIGPIPE-safe replies, shared with the test-mode server | `McpServerTests.cpp`, `Tests/TestMode/TestModeServerTests.cpp` |
| `Source/AI/Mcp/McpServer` | the socket thread | `Tests/AI/Mcp/McpServerTests.cpp` (large, abandoned and unread replies), `McpPatchToolsTests.cpp` (the controller over real loopback requests) |
| `Source/AI/Mcp/McpServerController` | on/off, key, connect command | same |
| `PreferencesSettingsTabAgentServer.cpp` | the Settings rows | `Tests/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAgentServerTests.cpp` |

In test mode the switch's `getState` (`id: agentServerToggle`) has `running`, `port`, `url` and `connectCommand`, and
the scenario step `mcp` ([ui-verify](../../Tools/ui-verify/README.md)) runs a real MCP client
(`Tools/ui-verify/mcp_client.py`) against it: `Tools/ui-verify/scenarios/agent-server-builds-a-patch.yaml`.
