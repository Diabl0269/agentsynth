# The local agent server (MCP)

An AI agent running on your own computer, such as Claude Code, can read the patch open in Agent Synth and build or
change it: modules appear on the canvas with their cables, and every change is one undo step. Agent Synth offers this
through a small [Model Context Protocol](https://modelcontextprotocol.io) server that is **off unless you turn it on**
and can only be reached from this computer.

## Connecting an agent

1. Open **Settings > Preferences > AI** and turn on **MCP server: let AI agents on this computer edit your patch**.
2. Pick your agent in the menu next to **Copy setup** (Claude Code, Codex, VS Code or Other) and press the button. It
   copies the text that agent takes, with the address and key in it:

   | Agent | What is copied | Where it goes |
   |---|---|---|
   | Claude Code | `claude mcp add --scope user --transport http agent-synth <url> --header "Authorization: Bearer <key>"` | a terminal |
   | Codex | a `[mcp_servers.agent-synth]` table with `url` and `http_headers` | `~/.codex/config.toml` |
   | VS Code (Copilot) | an `mcpServers` JSON object with `type`, `url`, `headers` | `~/.copilot/mcp-config.json` |
   | Other | the address, and the header `Authorization: Bearer <key>` | whatever your agent asks for |

   Formats follow the agents' own docs (<https://code.claude.com/docs/en/mcp>,
   <https://learn.chatgpt.com/docs/extend/mcp?surface=cli>,
   <https://code.visualstudio.com/docs/agents/reference/mcp-configuration>). Cursor is not listed yet: its page could
   not be read to confirm the format; use Other for it.
3. Start the agent (Claude Code: type `/mcp` in a running one) and ask for a patch, for example: *"In Agent Synth,
   build a saw bass through a low-pass filter with an LFO on the cutoff."*

## The key

The key is a password that only an agent on this computer uses; it is not your account and costs nothing. It is
64 hex characters from the operating system's secure random source (`std::random_device`; never `juce::Random`) and is
never logged.

- **It lasts.** Key, issue time and port are kept in `agent-server-key.json` under the app's settings folder
  (`McpAccessKey.cpp`), created user-only (mode 0600 from the first byte on macOS and Linux; the Windows profile is
  private to the user). Not the keychain (a dev build's keychain prompt stalls test mode) and not the settings file. After
  a restart the same key and the same port come back, so an agent that is set up keeps working.
- **How long** is **Key lasts**: Every start (a new key each launch), 7, 30 (the default), 90 days, Never, or Custom
  days (any whole number 1-3650, committed on Return or when the field loses focus; 0 and empty become 1 because Never is
  its own choice). Saved as `agentServerKeyDays` (-1 every start, 0 never, else days). Never shows a one-line warning in
  the status row.
- **Checked twice.** At start a key past its lifetime is replaced by a new one. On every request the gate refuses a right
  key whose lifetime ended (401, `key expired`, after the token check so a wrong key learns nothing); the server holds the
  expiry in an atomic the socket thread reads, so no settings are read there. Changing the lifetime re-dates the key now
  in use from when it was made, and the running server follows at once; it does not renew the key.
- **New key** stops the server and starts it again on the same port with a new key: every agent holding the old one is
  locked out until the new setup is copied into it.
- **The port** is the one saved with the key. If it is busy at start the server takes any free port, saves it and the
  status row says so ("Port N was busy, so the server uses M now. Copy the setup again.").

Only the standalone app has the switch. The plugin inside a DAW never opens the server.

The same server can be used from a terminal, without an MCP client: [the `agent-synth` command](command-line.md).

## Tools

| Tool | What it does |
|---|---|
| `get_patch` | `{ids?}`. The open patch as JSON: every module (id, type, parameters) and every cable. The same view the built-in assistant gets ([request-context](request-context.md)). |
| `get_module_catalog` | `{types?}`. One line per module type a patch may use (purpose, port numbers, parameter count); with `types`, those modules' parameters, ranges and choices ([reply size](#reply-size)). |
| `get_patch_schema` | The JSON schema of a patch ([patch-format](patch-format.md)). |
| `apply_patch` | `{patch, mode}`: `merge` (default) adds to and edits the current patch, `replace` builds it anew. |
| `ask_agent_synth` | `{request}`. Sends `request` (1-2000 characters) to Agent Synth's own AI as a chat message and returns a job number at once ([asking Agent Synth's AI](#asking-agent-synths-ai)). |
| `get_ask_result` | `{job}`. `Working: ...`, `Done: ...` or `Failed: ...` (a tool error) for that job. |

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
Besides these and the chat's own send behind the second switch ([below](#asking-agent-synths-ai)), nothing else in the
app is reachable: no files, no project open or save, no direct timeline edits, and none of the test-mode commands.

## Asking Agent Synth's AI

An agent can also ask the app's own AI for a song or a big edit. That spends the person's AI uses, so it sits behind a
second switch, **Let agents use Agent Synth's AI (counts against your AI uses)**, which shows under the key rows only
while the server is on and is **off by default** (`agentAiEnabled`, `PreferencesSettingsTabAgentAi.cpp`; the
controller reads it at start and the switch tells it at once). Both tools are listed whenever the app has a chat to
ask; with the switch off `ask_agent_synth` is refused with the place to turn it on.

- **Start, then poll; never wait.** The server takes one connection at a time and runs every tool on the message thread
  under a 60 s deadline, while a song takes minutes. So `ask_agent_synth` starts a job and returns at once ("Sent to
  Agent Synth's AI as a chat message (job 3) ... Call get_ask_result with {"job": 3} every 10 seconds"), and
  `get_ask_result` answers `Working: <what it is doing>` (for a song, `building the song, step k of n`), `Done:
  <what changed>` or `Failed: <why>`. Jobs are numbered from 1; the last 20 are kept.
- **Exactly a typed message.** The chat's `AgentAskTarget` (`AIChatComponentAgentAsk.cpp`) sends through the same
  `sendRequest` as Send: the same routing (song, edit, patch or chat), the same model text and request body, the
  person's sign-in and the server's quota. The bubble carries a **From your agent** badge
  ([chat-component](chat-component.md#requests-from-an-agent)). Nothing on the server changes.
- **Refused before anything is sent**, as a tool error: a project opening, the chat busy (a request out, a song building
  or re-planning, a song plan waiting for Build, which would read the request as a change to that plan), signed out
  ("Sign in to Agent Synth first: open the AI panel and press Sign in."), no uses left ("No AI uses left this month
  (30 of 30 used). Nothing was sent."). A local (Ollama) provider has no quota and is allowed.
- **Run to the end like the person pressing the buttons.** An edit plan the preview accepts is applied with the card's
  own Apply (one undo step; the card reads Applied with Undo); a song plan is built with the plan card's Build (one undo
  step), unless the known uses left are fewer than the plan's price: then `Failed: The song needs N uses and you have M
  left; nothing was built. The plan is in the AI chat.` A plan the plan retry asks for again stays Working.
- **What it costs** is what the same message typed costs: 1 use for an edit or an answer, the plan's price for a song.
  Done says so with the count left (`It used 1 AI use; M left.`), read from the account's `UsageSummary` when the agent
  asks, and only for the hosted service with a known count.
- **How a job ends early:** Cancel in the chat (`Failed: Cancelled in the AI chat.`), a new chat, a restored chat, an
  opened project or a new or preset document (`Failed: The chat was cleared or another project opened.`; a late answer is then shown but never
  applied), a timeout, a failed request or a quota notice (`Failed:` with the reason).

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
4. **`Authorization: Bearer <key>`**, compared in constant time (401 otherwise), then the key's lifetime ([the key](#the-key); 401 when it ended).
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
While it runs, the rows show the address with when the key ends, **Key lasts**, **New key**, and the agent menu with
**Copy setup** (it copies the key, so the key is never shown on screen; `PreferencesSettingsTabAgentServerKey.cpp`). The
rows fade in with the switch like the status line, are Tab stops with names and tooltips, and the days field takes digits only. Where there is no controller (a plugin instance) the rows are never added.

## Code and tests

| Unit | Concern | Tests |
|---|---|---|
| `Source/AI/Mcp/McpHttp` | HTTP framing, the gate, responses | `Tests/AI/Mcp/McpHttpTests.cpp` |
| `Source/AI/Mcp/McpProtocol` | JSON-RPC dispatch | `Tests/AI/Mcp/McpProtocolTests.cpp` |
| `Source/AI/Mcp/McpPatchTools` | the four patch tools, and the ask tools when there is a chat | `Tests/AI/Mcp/McpPatchToolsTests.cpp` (undo, refusals) |
| `Source/AI/Mcp/McpAskTools`, `McpAgentAsk.h` | `ask_agent_synth` / `get_ask_result` and the chat's interface | `Tests/AI/Mcp/McpAskToolsTests.cpp` (the switch, limits, results, over loopback) |
| `AIChatComponentAgentAsk.cpp` | an agent's request through the chat, auto apply and build, how jobs end | `Tests/UI/Assistant/AIChatComponent/AIChatComponentAgentAskTests.cpp` |
| `Source/AI/Mcp/McpToolReplies` | reply size: the short catalog, a large patch | `McpPatchToolsTests.cpp` |
| `Source/Net/SocketWrite.h` | whole, SIGPIPE-safe replies, shared with the test-mode server | `McpServerTests.cpp`, `Tests/TestMode/TestModeServerTests.cpp` |
| `Source/AI/Mcp/McpServer` | the socket thread | `Tests/AI/Mcp/McpServerTests.cpp` (large, abandoned and unread replies), `McpPatchToolsTests.cpp` (the controller over real loopback requests) |
| `Source/AI/Mcp/McpAccessKey` | lifetime rules, key file, setup text per agent | `Tests/AI/Mcp/McpAccessKeyTests.cpp` |
| `Source/AI/Mcp/McpServerController` | on/off, the kept key and port, New key | `McpPatchToolsTests.cpp` (restart, expiry, New key, busy port) |
| `PreferencesSettingsTabAgentServer.cpp`, `...AgentServerKey.cpp`, `...AgentAi.cpp` | the Settings rows | `Tests/UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAgentServerTests.cpp` |

In test mode the switch's `getState` (`id: agentServerToggle`) has `running`, `port`, `url`, `connectCommand`, `keyDays`, `keyExpiresMs`, `portNote` and `agentAi` (the second switch; its own id is `agentAiToggle`), and
the scenario step `mcp` ([ui-verify](../../Tools/ui-verify/README.md)) runs a real MCP client
(`Tools/ui-verify/mcp_client.py`) against it: `Tools/ui-verify/scenarios/agent-server-builds-a-patch.yaml`, and
`agent-asks-ai.yaml` for an ask applied and undone.
