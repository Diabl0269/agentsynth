#!/usr/bin/env python3
"""A stand-in Ollama server that answers every structured chat with one fixed edit plan: a wobble bass the app groups
into one folded custom module with Cutoff, Wobble and Speed on its face (fixtures/ollama_answer_plan.json). Any other
chat (a title, say) gets a short plain answer.

    python3 Tools/ui-verify/fixtures/ollama_answer_stub.py [port]     # default 18936; stop it with Ctrl+C
"""

import http.server
import json
import os
import socketserver
import sys

PLAN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ollama_answer_plan.json")


class Handler(http.server.BaseHTTPRequestHandler):
    def _send(self, payload):
        body = json.dumps(payload).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self._send({"models": [{"name": "stub:latest", "model": "stub:latest"}]})

    def do_POST(self):
        request = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
        if "format" in request:
            with open(PLAN) as f:
                content = json.dumps(json.load(f))
        else:
            content = "Wobble bass"
        self._send({"model": "stub:latest", "message": {"role": "assistant", "content": content}, "done": True})

    def log_message(self, *args):
        pass


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


if __name__ == "__main__":
    Server(("127.0.0.1", int(sys.argv[1]) if len(sys.argv) > 1 else 18936), Handler).serve_forever()
