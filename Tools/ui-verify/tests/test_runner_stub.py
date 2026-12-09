"""runner_stub: a scenario's `stub` names a known stand-in server, and a bad name is refused when the file is read."""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import run  # noqa: E402
import runner_stub  # noqa: E402


class StubTests(unittest.TestCase):
    def test_a_stub_names_a_known_stand_in_server(self):
        self.assertEqual(run.parse_scenario("stub: ollama_stall\nsteps:\n  - wait: {}\n").stub, "ollama_stall")
        self.assertIsNone(run.parse_scenario("steps:\n  - wait: {}\n").stub)
        with self.assertRaises(run.ScenarioError):
            run.parse_scenario("stub: nope\nsteps:\n  - wait: {}\n")

    def test_no_stub_starts_nothing(self):
        self.assertIsNone(runner_stub.start(None))
        runner_stub.stop(None)


if __name__ == "__main__":
    unittest.main()
