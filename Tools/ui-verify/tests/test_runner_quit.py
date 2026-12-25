"""A crash on the way out fails the scenario (run.py, against a fake app)."""

import os
import tempfile
import unittest

from test_run import DrawingApp, TestModeError, run  # test_run puts Tools/ui-verify on the path


class CrashingApp(DrawingApp):
    """stop() reports a crash on the way out, once, as the launcher does."""

    def stop(self):
        was, self.stopped = self.stopped, True
        if not was:
            raise TestModeError("the app crashed (signal SIGSEGV)")


class CrashOnQuitTests(unittest.TestCase):
    # Regression test for FRO2796: a scenario passed although the app crashed on quit
    def test_a_crash_on_quit_fails_the_scenario_and_keeps_its_log(self):
        for text in ("steps:\n  - wait: {}\n",
                     "save_project: end\nsteps:\n  - expect: {id: a, exists: true}\n",
                     "steps:\n  - restart: {}\n"):
            with tempfile.TemporaryDirectory() as out:
                app = CrashingApp({"a": {"bounds": {"x": 0, "y": 0, "w": 1, "h": 1}}})
                runner = run.Runner(None, out, run.parse_scenario(text, "demo"), app_factory=lambda *a, **k: app)
                passed, message = runner.run()
                self.assertFalse(passed, text)
                self.assertIn("SIGSEGV", message)
                self.assertTrue(os.path.exists(os.path.join(out, "run.log")))


if __name__ == "__main__":
    unittest.main()
