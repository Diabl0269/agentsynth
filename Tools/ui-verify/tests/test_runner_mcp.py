"""The `mcp` scenario step and its client, against a stand-in server on loopback (no Agent Synth needed)."""

import json
import os
import sys
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import runner_mcp  # noqa: E402
from agentsynth_testmode import TestModeError  # noqa: E402
from mcp_client import McpError, parse_connect_command  # noqa: E402

TOKEN = "ab" * 32


class StandIn(BaseHTTPRequestHandler):
    seen = []

    def log_message(self, *args):
        pass

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        StandIn.seen.append((dict(self.headers), body))
        if self.headers.get("Authorization") != "Bearer " + TOKEN:
            self.send_response(401)
            self.end_headers()
            return
        if "id" not in body:
            self.send_response(202)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        method = body["method"]
        if method == "initialize":
            result = {"protocolVersion": "2025-06-18", "serverInfo": {"name": "agent-synth"}, "capabilities": {}}
        elif method == "tools/list":
            result = {"tools": [{"name": n} for n in runner_mcp.TOOLS]}
        else:
            patch = body["params"]["arguments"].get("patch", {})
            refused = "midiRemote" in patch
            result = {"content": [{"type": "text", "text": "Refused" if refused else "Applied"}], "isError": refused}
        data = json.dumps({"jsonrpc": "2.0", "id": body["id"], "result": result}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


class FakeApp:
    def __init__(self, state):
        self.state = state

    def call(self, command, **args):
        assert command == "getState" and args == {"id": "agentServerToggle"}
        return self.state


class RunnerMcpTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = HTTPServer(("127.0.0.1", 0), StandIn)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()
        port = cls.server.server_address[1]
        cls.command = ('claude mcp add --scope user --transport http agent-synth http://127.0.0.1:%d/mcp '
                       '--header "Authorization: Bearer %s"' % (port, TOKEN))

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()

    def app(self):
        return FakeApp({"running": True, "connectCommand": self.command})

    def test_reads_the_url_and_token_from_the_copied_command(self):
        url, token = parse_connect_command(self.command)
        self.assertTrue(url.startswith("http://127.0.0.1:") and url.endswith("/mcp"))
        self.assertEqual(token, TOKEN)
        with self.assertRaises(McpError):
            parse_connect_command("claude mcp add x https://example.com/mcp")

    def test_applies_a_fixture_patch_like_a_real_client(self):
        StandIn.seen = []
        reply = runner_mcp.run(self.app(), {"tool": "apply_patch", "patch": "simple-synth.json", "mode": "replace"})
        self.assertEqual(reply["reply"], "Applied")
        methods = [body.get("method") for _, body in StandIn.seen]
        self.assertEqual(methods, ["initialize", "notifications/initialized", "tools/list", "tools/call"])
        headers, call = StandIn.seen[-1]
        self.assertNotIn("Origin", headers)
        self.assertEqual(call["params"]["arguments"]["mode"], "replace")
        self.assertEqual(len(call["params"]["arguments"]["patch"]["nodes"]), 4)

    def test_a_refusal_fails_the_step_unless_it_is_expected(self):
        with self.assertRaises(TestModeError):
            runner_mcp.run(self.app(), {"tool": "apply_patch", "patch": "reserved-field.json"})
        reply = runner_mcp.run(self.app(), {"tool": "apply_patch", "patch": "reserved-field.json", "expect_error": True})
        self.assertIn("Refused", reply["refused"])

    def test_a_reply_over_max_chars_fails_the_step(self):
        step = {"tool": "apply_patch", "patch": "simple-synth.json", "max_chars": len("Applied")}
        self.assertEqual(runner_mcp.run(self.app(), step)["chars"], len("Applied"))
        with self.assertRaises(TestModeError):
            runner_mcp.run(self.app(), dict(step, max_chars=len("Applied") - 1))

    def test_the_server_must_be_on_and_the_step_well_formed(self):
        with self.assertRaises(TestModeError):
            runner_mcp.run(FakeApp({"running": False}), {"tool": "get_patch"})
        with self.assertRaises(TestModeError):
            runner_mcp.run(self.app(), {"tool": "get_patch", "bogus": 1})

    def test_is_a_runner_step_a_glide_cannot_send(self):
        import run
        self.assertIn("mcp", run.RUNNER_STEPS)
        steps = run.parse_scenario("steps:\n  - mcp: {tool: get_patch}\n").steps
        self.assertEqual(steps, [("mcp", {"tool": "get_patch"})])


if __name__ == "__main__":
    unittest.main()
