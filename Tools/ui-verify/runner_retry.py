"""Runs a scenario again when it failed while the machine was visibly loaded."""

import sys

import runner_load
from agentsynth_testmode import TestModeError


def run_with_retries(name, make_runner, loaded=runner_load.visibly_loaded, attempts=runner_load.MAX_ATTEMPTS, log=sys.stderr):
    """Runs the scenario; a run that failed while the machine was visibly loaded is run again on a fresh app, up to
    `attempts` runs. The same failure on every run still fails (a real pop, stall or missing fade does not go away with a
    second try), and an idle machine never retries. Returns (runner, passed, message)."""
    for attempt in range(1, attempts + 1):
        runner = None
        try:
            runner = make_runner()
            passed, message = runner.run()
        except TestModeError as error:
            passed, message = False, "could not run: %s" % error
        if passed or attempt == attempts or not loaded():
            if passed and attempt > 1:
                print("ui-verify: %s passed on run %d: the machine was loaded and the earlier run failed" % (name, attempt), file=log)
            return runner, passed, message
        print("ui-verify: %s failed while the machine was loaded, running it again (run %d of %d): %s"
              % (name, attempt + 1, attempts, message.splitlines()[0] if message else ""), file=log)
