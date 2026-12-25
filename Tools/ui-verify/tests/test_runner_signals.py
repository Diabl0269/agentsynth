"""run.py's signal handling: a run ended by SIGTERM or SIGHUP still reaches its `finally` blocks."""

import os
import signal
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
UI_VERIFY = os.path.dirname(HERE)

# The cleanup waits for a line on stdin, so a second signal can be sent while it is surely running.
CHILD = """
import signal, sys, time
sys.path.insert(0, sys.argv[1])
# Set both ways: a run started under nohup hands an ignored hangup down to every child.
signal.signal(signal.SIGHUP, signal.SIG_IGN if sys.argv[3] == "nohup" else signal.SIG_DFL)
import runner_signals
runner_signals.exit_on_signals()
try:
    print("ready", flush=True)
    while True:
        time.sleep(1)
finally:
    print("cleaning", flush=True)
    sys.stdin.readline()
    open(sys.argv[2], "w").close()
"""


@unittest.skipUnless(hasattr(signal, "SIGHUP"), "POSIX signals")
class SignalTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.marker = os.path.join(self.tmp.name, "cleaned")

    def child(self, mode="plain"):
        process = subprocess.Popen([sys.executable, "-c", CHILD, UI_VERIFY, self.marker, mode],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.addCleanup(process.stdout.close)
        self.addCleanup(process.kill)
        self.assertEqual(process.stdout.readline(), "ready\n")
        return process

    def finish(self, process):
        process.stdin.write("go\n")
        process.stdin.close()
        return process.wait(timeout=60)

    def test_each_signal_runs_the_cleanup_and_exits_with_its_number(self):
        for signum in (signal.SIGTERM, signal.SIGHUP):
            process = self.child()
            process.send_signal(signum)
            self.assertEqual(process.stdout.readline(), "cleaning\n")
            self.assertEqual(self.finish(process), 128 + signum)
            self.assertTrue(os.path.exists(self.marker))
            os.remove(self.marker)

    def test_a_second_signal_does_not_cut_the_cleanup_short(self):
        process = self.child()
        process.send_signal(signal.SIGTERM)
        self.assertEqual(process.stdout.readline(), "cleaning\n")
        process.send_signal(signal.SIGTERM)
        process.send_signal(signal.SIGHUP)
        self.assertEqual(self.finish(process), 128 + signal.SIGTERM)
        self.assertTrue(os.path.exists(self.marker))

    def test_an_ignored_hangup_stays_ignored(self):
        process = self.child("nohup")
        process.send_signal(signal.SIGHUP)
        process.send_signal(signal.SIGTERM)
        self.assertEqual(process.stdout.readline(), "cleaning\n")
        self.assertEqual(self.finish(process), 128 + signal.SIGTERM)


if __name__ == "__main__":
    unittest.main()
