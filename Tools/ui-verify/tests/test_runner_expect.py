#!/usr/bin/env python3
"""Unit tests for runner_expect: what a `remember` step may keep, and what `exists: false` accepts."""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import run  # noqa: E402
import runner_expect  # noqa: E402
from agentsynth_testmode import TestModeError  # noqa: E402


class App:
    def call(self, cmd, **args):
        return {"value": 1}


class ReadRememberedTests(unittest.TestCase):
    def test_a_reported_field_is_kept(self):
        self.assertEqual(runner_expect.read_remembered(App(), {"id": "a"}), 1)

    def test_a_field_the_component_does_not_report_fails(self):
        with self.assertRaisesRegex(TestModeError, "reports no 'bounds'"):
            runner_expect.read_remembered(App(), {"id": "a", "field": "bounds"})


class MissingJackTests(unittest.TestCase):
    def test_a_jack_that_is_not_there_does_not_exist(self):
        class NoJack:
            def call(self, cmd, **args):
                raise TestModeError('getState failed: no jack "jack:in:Key 2" on "%s"' % args["id"])

        self.assertIsNone(run.check_expect({"id": "card:EQ > jack:in:Key 2", "exists": False}, NoJack()))
        self.assertIn("no state", run.check_expect({"id": "card:EQ > jack:in:Key 2", "exists": True}, NoJack()))


class CompareBoundsTests(unittest.TestCase):
    def problem(self, want, got):
        return runner_expect.compare_field("card", "frames", want, got, None)

    def test_a_number_inside_the_bounds_passes(self):
        self.assertIsNone(self.problem({"atLeast": 5}, 5))
        self.assertIsNone(self.problem({"atMost": 50}, 50))

    def test_a_number_outside_or_missing_fails(self):
        self.assertIn("expected", self.problem({"atLeast": 5}, 4))
        self.assertIn("expected", self.problem({"atMost": 50}, 51))
        self.assertIn("expected", self.problem({"atMost": 50}, None))


if __name__ == "__main__":
    unittest.main()
