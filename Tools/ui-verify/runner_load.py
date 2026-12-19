"""How loaded the machine is right now, so the runner can tell a slow machine from a slow app.

A scenario run beside builds and other runs answers late for reasons that are not the app's: the stall limit grows, an
`expect` waits longer and a failed run is tried again. None of it applies on an idle machine, where every limit stays as
written and a real pop, stall or missing fade fails at once.
"""

import os
import statistics
import time

SPIN_CPU_SECONDS = 0.004  # how much CPU time one probe sample asks for
SPIN_SAMPLES = 5
MAX_CONTENTION = 8.0  # a reading above this is a stuck machine, not a slower app: the limits stop growing here
LOADED_AT = 1.5  # a machine at least this contended counts as visibly loaded
MAX_ATTEMPTS = 3  # a scenario that fails on a loaded machine is run again, up to this many runs in all


def contention(clock=time.perf_counter, cpu_clock=time.process_time, samples=SPIN_SAMPLES):
    """How many times longer than its CPU time a short spin of this process takes on the wall clock (1 when the process is
    never kept off the CPU): about the number of busy threads per core. The median of a few samples, from 1 to MAX_CONTENTION."""
    ratios = []
    for _ in range(samples):
        wall, cpu = clock(), cpu_clock()
        while cpu_clock() - cpu < SPIN_CPU_SECONDS:
            pass
        used = cpu_clock() - cpu
        ratios.append((clock() - wall) / used if used > 0 else 1.0)
    return min(MAX_CONTENTION, max(1.0, statistics.median(ratios)))


def load_average_factor():
    """The one-minute load average per core, at least 1 (it lags: a burst that just ended still shows)."""
    try:
        return max(1.0, os.getloadavg()[0] / (os.cpu_count() or 1))
    except (OSError, AttributeError):
        return 1.0


def machine_slowdown():
    """The larger of the load average per core and the live spin reading, from 1 (idle) to MAX_CONTENTION."""
    return min(MAX_CONTENTION, max(load_average_factor(), contention()))


def visibly_loaded(slowdown=machine_slowdown):
    return slowdown() >= LOADED_AT
