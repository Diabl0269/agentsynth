"""A loaded machine must not fail a scenario that passes on an idle one, and an idle machine must not get any slack
(runner_load.py, runner_retry.py, run_expect, the stall limit). Fake clocks and apps, no Agent Synth."""

import io
import os
import sys
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)
import run  # noqa: E402
import runner_load  # noqa: E402
import runner_realism  # noqa: E402
import runner_retry  # noqa: E402


class FakeClocks:
    """A wall clock and a CPU clock: each CPU second the spin gets costs `slowdown` wall seconds."""

    def __init__(self, slowdown):
        self.slowdown, self.cpu = slowdown, 0.0

    def cpu_clock(self):
        self.cpu += 0.001
        return self.cpu

    def clock(self):
        return self.cpu * self.slowdown


class ContentionTests(unittest.TestCase):
    def test_a_process_that_always_gets_the_cpu_reads_one(self):
        clocks = FakeClocks(1.0)
        self.assertLess(runner_load.contention(clocks.clock, clocks.cpu_clock), runner_load.LOADED_AT)

    def test_a_process_kept_off_the_cpu_reads_the_wait_it_had(self):
        clocks = FakeClocks(4.0)
        self.assertGreater(runner_load.contention(clocks.clock, clocks.cpu_clock), 3.0)

    def test_the_reading_stops_growing_at_a_stuck_machine(self):
        clocks = FakeClocks(500.0)
        self.assertEqual(runner_load.contention(clocks.clock, clocks.cpu_clock), runner_load.MAX_CONTENTION)


class StallUnderLoadTests(unittest.TestCase):
    TIMED = mock.Mock(slowest=(531, 531, "wheel"))

    def test_a_late_answer_on_a_machine_the_live_reading_calls_busy_passes(self):
        # The load average lags a burst: it still says idle while the spin already reads 3.
        with mock.patch.object(runner_load, "load_average_factor", lambda: 1.0), mock.patch.object(runner_load, "contention", lambda: 3.0):
            self.assertEqual(runner_realism.stall_message(self.TIMED, 400), "")

    def test_the_same_answer_on_an_idle_machine_still_froze_the_app(self):
        with mock.patch.object(runner_load, "load_average_factor", lambda: 1.0), mock.patch.object(runner_load, "contention", lambda: 1.0):
            self.assertIn("wheel froze the app", runner_realism.stall_message(self.TIMED, 400))

    def test_a_real_hang_still_fails_on_a_busy_machine(self):
        with mock.patch.object(runner_load, "load_average_factor", lambda: 1.0), mock.patch.object(runner_load, "contention", lambda: 3.0):
            self.assertIn("froze the app", runner_realism.stall_message(mock.Mock(slowest=(5000, 5000, "key")), 400))


class ExpectUnderLoadTests(unittest.TestCase):
    class Never:
        def call(self, *a, **k):
            return {"bounds": {}}

    def wait(self, slowdown):
        now = [0.0]
        def sleep(seconds):
            now[0] += seconds
        calls = []
        with mock.patch.object(run, "check_expect", lambda *a: calls.append(now[0]) or "never there"):
            ok, _ = run.run_expect({"id": "x", "within_ms": 1000}, None, sleep=sleep, clock=lambda: now[0], slowdown=lambda: slowdown)
        return ok, now[0]

    def test_an_idle_machine_waits_exactly_within_ms(self):
        ok, waited = self.wait(1.0)
        self.assertFalse(ok)
        self.assertAlmostEqual(waited, 1.0, delta=0.06)

    def test_a_loaded_machine_waits_its_slowdown_times_as_long_and_then_fails(self):
        ok, waited = self.wait(3.0)
        self.assertFalse(ok)
        self.assertAlmostEqual(waited, 3.0, delta=0.06)


class RetryTests(unittest.TestCase):
    class Run:
        def __init__(self, results):
            self.results, self.runs = list(results), 0

        def make(self):
            return self

        def run(self):
            self.runs += 1
            return self.results.pop(0)

    def go(self, results, loaded):
        fake = self.Run(results)
        log = io.StringIO()
        _, passed, message = runner_retry.run_with_retries("demo", fake.make, loaded=lambda: loaded, log=log)
        return fake.runs, passed, message, log.getvalue()

    def test_a_failure_on_a_loaded_machine_is_run_again_and_can_pass(self):
        runs, passed, _, log = self.go([(False, "pop after click ... 0 frames seen"), (True, "")], loaded=True)
        self.assertEqual((runs, passed), (2, True))
        self.assertIn("passed on run 2", log)

    def test_a_failure_on_an_idle_machine_is_not_run_again(self):
        runs, passed, message, _ = self.go([(False, "pop after click"), (True, "")], loaded=False)
        self.assertEqual((runs, passed, message), (1, False, "pop after click"))

    def test_a_failure_that_comes_back_every_time_still_fails_after_three_runs(self):
        runs, passed, message, _ = self.go([(False, "real pop")] * 3, loaded=True)
        self.assertEqual((runs, passed, message), (3, False, "real pop"))


if __name__ == "__main__":
    unittest.main()
