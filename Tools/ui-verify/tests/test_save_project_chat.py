"""Unit tests for `save_project_chat`: the saved project carries the open AI chat only when the scenario asks for it."""

import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))
import run  # noqa: E402
from test_run import DrawingApp  # noqa: E402


class SaveProjectChat(unittest.TestCase):
    def saved_with(self, option):
        app = DrawingApp({"a": {"id": "a", "bounds": {"x": 0, "y": 0, "w": 10, "h": 10}}})
        scenario = run.parse_scenario("save_project: end\n" + option + "steps:\n  - wait: {}\n", "demo")
        with tempfile.TemporaryDirectory() as out:
            ok, message = run.Runner(None, out, scenario, app_factory=lambda *a, **k: app).run()
        self.assertTrue(ok, message)
        saves = [args for command, args in app.calls if command == "saveProject"]
        self.assertEqual(len(saves), 1)
        self.assertEqual(os.path.basename(saves[0].pop("path")), "end.agsproj")
        return saves[0]

    def test_it_is_sent_only_when_asked_for(self):
        self.assertEqual(self.saved_with(""), {})
        self.assertEqual(self.saved_with("save_project_chat: false\n"), {})
        self.assertEqual(self.saved_with("save_project_chat: true\n"), {"chat": True})

    def test_it_needs_a_saved_project_and_a_yes_or_no(self):
        for bad in ["save_project_chat: true\n", "save_project: end\nsave_project_chat: please\n"]:
            with self.assertRaises(run.ScenarioError, msg=bad):
                run.parse_scenario(bad + "steps:\n  - wait: {}\n", "x")


if __name__ == "__main__":
    unittest.main()
