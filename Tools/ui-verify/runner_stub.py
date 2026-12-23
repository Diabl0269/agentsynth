"""`stub: <name>` in a scenario: the runner starts a stand-in server from fixtures/ for the run and stops it after, so a
scenario that needs a model server never depends on someone starting it by hand. The port is the one the scenario's
settings name."""

import os
import socket
import subprocess
import sys
import time

from agentsynth_testmode import TestModeError
from scenario_checks import ScenarioError

HERE = os.path.dirname(os.path.abspath(__file__))
STUBS = {"ollama_stall": ("ollama_stall_stub.py", 18935), "ollama_answer": ("ollama_answer_stub.py", 18936)}


def check(stub, name):
    """`stub` as given in the scenario (None when it has none), or a ScenarioError when it names no known server."""
    if stub is not None and stub not in STUBS:
        raise ScenarioError("%s: `stub` must be one of %s, got %r" % (name, ", ".join(sorted(STUBS)), stub))
    return stub


def start(stub):
    """Starts the stub server `stub` (None starts nothing) and waits until it answers; returns the process or None.
    Raises TestModeError (the run's `could not run`) when it does not come up."""
    if not stub:
        return None
    script, port = STUBS[stub]
    process = subprocess.Popen([sys.executable, os.path.join(HERE, "fixtures", script), str(port)])
    for _ in range(50):
        try:
            socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
            return process
        except OSError:
            time.sleep(0.1)
    process.kill()
    raise TestModeError("the %s stub did not start on port %d (is another run using it?)" % (stub, port))


def stop(process):
    if process is not None:
        process.kill()
        process.wait()
