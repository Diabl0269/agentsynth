# The `agent-synth` command

`agent-synth` reads and changes the patch open in Agent Synth from a terminal or a script. It is a client of the
[local agent server](mcp-server.md): the same tools, the same JSON, the same checks and one undo step per change. It can
do nothing the server does not offer.

First turn on **Settings > Preferences > AI > MCP server: let AI agents on this computer edit your patch** in the
standalone app. The command finds the address and the key by itself, so there is nothing to copy. The plugin inside a
DAW has no server.

## Getting the command

It ships with the app, on PATH only if you put it there.

| System | Where it is | To type just `agent-synth` |
|---|---|---|
| macOS | `/Applications/Agent Synth.app/Contents/MacOS/agent-synth` | `mkdir -p ~/.local/bin && ln -s "/Applications/Agent Synth.app/Contents/MacOS/agent-synth" ~/.local/bin/agent-synth`, with `~/.local/bin` on your PATH |
| Windows | `%LOCALAPPDATA%\AgentSynth\agent-synth.exe` (the folder chosen at install) | add that folder to your user PATH (Edit environment variables for your account) |
| Linux | the release asset `agent-synth-Linux-x64` | `mkdir -p ~/.local/bin && mv agent-synth-Linux-x64 ~/.local/bin/agent-synth && chmod +x ~/.local/bin/agent-synth` |

On macOS and Windows an app update replaces the command with the app. On Linux download it again with the app.

## Commands

```text
agent-synth patch [ID...]        the open patch: modules and cables
agent-synth modules [TYPE...]    module types; with types, their parameters
agent-synth schema               the JSON schema of a patch
agent-synth apply FILE|-         add a patch (a file, or - for stdin) to the open one
      --replace                  build the patch anew instead; one undo step either way
agent-synth tools                the server's tools and their arguments
agent-synth call TOOL [JSON|-]   call a tool with its arguments as JSON
```

The first four are the server's `get_patch`, `get_module_catalog`, `get_patch_schema` and `apply_patch`
([tools](mcp-server.md#tools)). `call` reaches any tool the server lists, including ones added later;
`ask_agent_synth` still needs its own switch and still spends AI uses.

Add a filter between an oscillator and the output:

```bash
agent-synth apply - <<'JSON'
{"nodes":[{"id":100,"type":"Filter","params":{"cutoff":800}}],
 "connections":[{"src":1,"srcPort":0,"dst":100,"dstPort":0},{"src":100,"srcPort":0,"dst":2,"dstPort":0}]}
JSON
agent-synth patch
```

`patch` shows the ids of the modules already there; `modules Filter` shows parameter names and ranges.

## Output and exit codes

Results go to stdout as readable text. `--json` prints JSON instead: the server's own JSON where the reply is JSON, and
`{"text": "..."}` where it is a sentence (the module list, the answer to an apply). An error is one line on stderr.

| Code | Meaning |
|---|---|
| 0 | Done |
| 1 | The app refused the request or the patch; the line says why and nothing changed |
| 2 | The command line or the input file is wrong; nothing was sent |
| 3 | The server was never turned on, is switched off, or the app is not running |
| 4 | The key expired (press **New key**) or the app did not accept it |
| 5 | No reply, or one that could not be read. After an `apply` or `call`, check the patch before trying again |

`--settings-dir DIR` points the command at an app started with the same option
([test mode](../development/test-mode.md)); without it the command reads your own app's files.

## The key

The command reads `agent-server-key.json` ([the key](mcp-server.md#the-key)) each time. It never prints it, logs it or
takes it as an argument, sends it only to `127.0.0.1` without going through a proxy, and sends nothing while the switch
is off.

## Code and tests

`Source/Cli/`, built as the `AgentSynthCli` target (`cmake/CliSources.cmake`), which links only `juce_core` and
`juce_data_structures`.

| Unit | Concern | Tests |
|---|---|---|
| `CliArgs` | the command line and the help text | `Tests/Cli/CliTests.cpp` |
| `CliFormat` | replies as readable text | `Tests/Cli/CliTests.cpp` |
| `CliRun` | each command's request, errors and exit codes | `Tests/Cli/CliTests.cpp` (no server), `CliServerTests.cpp` (the real server over loopback, and that every tool and argument a command names is one `tools/list` declares) |
| `CliHttp` | one request and reply on the socket | `Tests/Cli/CliServerTests.cpp` |
| `CliMain` | arguments, stdin and the app's folders | run by hand |
