"""A minimal MCP client for Agent Synth's local agent server (docs/ai/mcp-server.md), standard library only.

It speaks the same Streamable HTTP an MCP client such as Claude Code does: POST one JSON-RPC message to the URL with
`Authorization: Bearer <token>`, read one JSON reply. Used by the `mcp` scenario step (runner_mcp.py) and by hand:

    python3 Tools/ui-verify/mcp_client.py --command '<the copied connect command>' tools
    python3 Tools/ui-verify/mcp_client.py --url http://127.0.0.1:PORT/mcp --token TOKEN call apply_patch patch.json
"""

import argparse
import json
import re
import sys
import urllib.error
import urllib.request

PROTOCOL_VERSION = "2025-06-18"


class McpError(RuntimeError):
    """The server refused the request or answered a JSON-RPC error."""


def parse_connect_command(command):
    """(url, token) from the `claude mcp add ...` command the Settings switch copies."""
    url = re.search(r"(http://127\.0\.0\.1:\d+/mcp)", command or "")
    token = re.search(r"Authorization: Bearer ([0-9a-f]+)", command or "")
    if not url or not token:
        raise McpError("not a connect command: %r" % command)
    return url.group(1), token.group(1)


class McpClient:
    def __init__(self, url, token, timeout=60):
        self.url, self.token, self.timeout, self.next_id = url, token, timeout, 1

    def _post(self, message):
        request = urllib.request.Request(self.url, data=json.dumps(message).encode("utf-8"), method="POST", headers={
            "Content-Type": "application/json",
            "Accept": "application/json, text/event-stream",
            "Authorization": "Bearer " + self.token,
            "MCP-Protocol-Version": PROTOCOL_VERSION,
        })
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as response:
                body = response.read().decode("utf-8")
                return response.status, json.loads(body) if body else None
        except urllib.error.HTTPError as error:
            raise McpError("HTTP %d: %s" % (error.code, error.read().decode("utf-8", "replace")))

    def request(self, method, params=None):
        message = {"jsonrpc": "2.0", "id": self.next_id, "method": method}
        self.next_id += 1
        if params is not None:
            message["params"] = params
        _, reply = self._post(message)
        if "error" in reply:
            raise McpError("%s: %s" % (method, reply["error"].get("message")))
        return reply["result"]

    def notify(self, method):
        status, _ = self._post({"jsonrpc": "2.0", "method": method})
        if status != 202:
            raise McpError("%s: expected 202, got %d" % (method, status))

    def initialize(self):
        result = self.request("initialize", {"protocolVersion": PROTOCOL_VERSION, "capabilities": {},
                                             "clientInfo": {"name": "ui-verify", "version": "1"}})
        self.notify("notifications/initialized")
        return result

    def tools(self):
        return [tool["name"] for tool in self.request("tools/list")["tools"]]

    def call(self, name, arguments=None):
        """The tool's text; raises McpError when the tool answers isError."""
        result = self.request("tools/call", {"name": name, "arguments": arguments or {}})
        text = "".join(part.get("text", "") for part in result.get("content", []))
        if result.get("isError"):
            raise McpError("%s refused: %s" % (name, text))
        return text


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--command", help="the connect command copied from Settings")
    parser.add_argument("--url")
    parser.add_argument("--token")
    parser.add_argument("action", choices=["tools", "call"])
    parser.add_argument("tool", nargs="?")
    parser.add_argument("arguments", nargs="?", help="a JSON file of the tool's arguments (or of the patch alone)")
    args = parser.parse_args(argv)
    url, token = parse_connect_command(args.command) if args.command else (args.url, args.token)
    client = McpClient(url, token)
    print(json.dumps(client.initialize()["serverInfo"]))
    if args.action == "tools":
        print("\n".join(client.tools()))
        return 0
    arguments = {}
    if args.arguments:
        with open(args.arguments, encoding="utf-8") as handle:
            arguments = json.load(handle)
        if args.tool == "apply_patch" and "patch" not in arguments:
            arguments = {"patch": arguments, "mode": "replace"}
    print(client.call(args.tool, arguments))
    return 0


if __name__ == "__main__":
    sys.exit(main())
