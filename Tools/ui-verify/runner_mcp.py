"""`mcp: {...}` in a scenario: an MCP client talks to the app's local agent server over its real HTTP transport, the way
Claude Code does (docs/ai/mcp-server.md). The address and token come from the Settings switch's state (the command its
Copy button copies), so the switch must be on first: `click: {id: agentServerToggle}`, and the first `mcp` step runs
while Settings is open (later ones reuse that address after Settings closes).

    - mcp: {tool: apply_patch, patch: simple-synth.json, mode: replace}    # a patch file from fixtures/mcp/
    - mcp: {tool: get_patch, expect_contains: "Filter"}
    - mcp: {tool: get_patch, expect_absent: "Reverb"}                       # the text must not be in the reply
    - mcp: {tool: get_module_catalog, arguments: {types: [Filter]}, max_chars: 60000}
    - mcp: {tool: apply_patch, patch: bad.json, expect_error: true}         # the refusal is the check
    - mcp: {tool: get_patch, remember: first}      # keep this address and key under a name ...
    - mcp: {tool: get_patch, use_remembered: first}  # ... and talk with them later, after a restart or New key
    - mcp: {tool: get_ask_result, arguments: {job: 1}, until_contains: "Done:", within_s: 90}  # poll every 2 s

Each step initializes, lists the tools (all four must be there) and makes the one call. The reply text is recorded."""

import json
import os
import time

from agentsynth_testmode import TestModeError
from mcp_client import McpClient, McpError, parse_connect_command

HERE = os.path.dirname(os.path.abspath(__file__))
PATCHES = os.path.join(HERE, "fixtures", "mcp")
TOOLS = ["get_patch", "get_module_catalog", "get_patch_schema", "apply_patch"]
ASK_TOOLS = ["ask_agent_synth", "get_ask_result"]  # listed after them in the app, which has a chat to ask
KEYS = {"tool", "patch", "mode", "arguments", "expect_error", "expect_contains", "max_chars", "remember", "use_remembered",
        "until_contains", "within_s", "expect_absent"}
POLL_S = 2
_SAVED = {}  # (id(app), name) -> (url, token) kept by `remember`, so a later step can talk with an older setup


_KNOWN = {}  # id(app) -> (url, token) read while the switch was on screen: Settings may be closed by a later step


def _connection(app):
    try:
        state = app.call("getState", id="agentServerToggle")
    except TestModeError:
        if id(app) in _KNOWN:
            return _KNOWN[id(app)]
        raise TestModeError("mcp: the first mcp step must run while Settings shows agentServerToggle")
    if not state.get("running"):
        raise TestModeError("mcp: the agent server is off; click agentServerToggle first")
    _KNOWN[id(app)] = parse_connect_command(state.get("connectCommand"))
    return _KNOWN[id(app)]


def run(app, args):
    """Runs one `mcp` step against the app; returns the reply to record, or raises TestModeError."""
    unknown = set(args) - KEYS
    if unknown or "tool" not in args:
        raise TestModeError("mcp takes `tool` and optionally %s, got %r" % (", ".join(sorted(KEYS - {"tool"})), sorted(args)))
    if "use_remembered" in args:
        if (id(app), args["use_remembered"]) not in _SAVED:
            raise TestModeError("mcp: nothing was remembered as %r" % args["use_remembered"])
        url, token = _SAVED[(id(app), args["use_remembered"])]
    else:
        url, token = _connection(app)
    if "remember" in args:
        _SAVED[(id(app), args["remember"])] = (url, token)
    client = McpClient(url, token)
    try:
        info = client.initialize()
        tools = client.tools()
        if tools not in (TOOLS, TOOLS + ASK_TOOLS):
            raise TestModeError("mcp: the server lists %r, expected %r (and maybe %r)" % (tools, TOOLS, ASK_TOOLS))
        arguments = dict(args.get("arguments") or {})
        if "patch" in args:
            with open(os.path.join(PATCHES, args["patch"]), encoding="utf-8") as handle:
                arguments["patch"] = json.load(handle)
            arguments["mode"] = args.get("mode", "merge")
        text = client.call(args["tool"], arguments)
        # `until_contains`: the same call again every POLL_S seconds until its reply holds the text (an ask's result
        # turning Done); a tool error (Failed) ends it at once, and so does `within_s` (default 120).
        deadline = time.time() + float(args.get("within_s", 120))
        while args.get("until_contains") and args["until_contains"] not in text:
            if time.time() > deadline:
                raise TestModeError("mcp: %r never appeared within %ss; last reply: %s"
                                    % (args["until_contains"], args.get("within_s", 120), text[:300]))
            time.sleep(POLL_S)
            text = client.call(args["tool"], arguments)
    except McpError as error:
        if args.get("expect_error"):
            return {"refused": str(error), "url": url}
        raise TestModeError("mcp: %s" % error)
    if args.get("expect_error"):
        raise TestModeError("mcp: %s was expected to be refused, but answered: %s" % (args["tool"], text[:300]))
    if args.get("expect_contains") and args["expect_contains"] not in text:
        raise TestModeError("mcp: %r not in the reply: %s" % (args["expect_contains"], text[:300]))
    if args.get("expect_absent") and args["expect_absent"] in text:
        raise TestModeError("mcp: %r is still in the reply: %s" % (args["expect_absent"], text[:300]))
    if args.get("max_chars") and len(text) > args["max_chars"]:
        raise TestModeError("mcp: the reply is %d characters, over %d" % (len(text), args["max_chars"]))
    return {"chars": len(text), "server": info.get("serverInfo"), "protocolVersion": info.get("protocolVersion"), "url": url,
            "reply": text if len(text) < 600 else text[:600] + "..."}
