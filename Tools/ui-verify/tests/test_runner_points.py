import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import runner_points  # noqa: E402
import test_run  # noqa: E402


class JackAnchorTests(unittest.TestCase):
    STATES = test_run.RecordingTests.STATES
    run_scenario = test_run.RecordingTests.run_scenario

    def test_a_recorded_drag_from_a_jack_presses_on_the_jack_not_the_card_centre(self):
        # Regression test: a recorded drag between jack ids pressed the card's middle (a knob) because the runner
        # ignored the jack's "anchor" that getState reports.
        states = dict(self.STATES)
        states["a"] = {"bounds": {"x": 10, "y": 20, "w": 100, "h": 40}, "anchor": {"x": 95, "y": 8}}
        app = test_run.DrawingApp(states)
        text = "record: true\nstraight_drags: exact points\nsteps:\n  - drag: {from: a, to: b, steps: 2}\n"
        with tempfile.TemporaryDirectory() as out:
            (ok, _), _ = self.run_scenario(text, app, out)
        self.assertTrue(ok)
        press = [c for c in app.calls if c[0] == "mouseDown"][0]
        self.assertEqual((press[1]["x"], press[1]["y"]), (105, 28))  # a's origin + the jack's anchor

    def test_a_component_without_an_anchor_gets_its_middle(self):
        app = test_run.DrawingApp(self.STATES)
        self.assertEqual(runner_points.point(app, "a", None, None), (60, 40))


if __name__ == "__main__":
    unittest.main()
