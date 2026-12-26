"""Turns the signals that end a run from outside into an ordinary exit."""

import signal


def exit_on_signals():
    """SIGTERM and SIGHUP raise SystemExit, so every `finally` runs: the apps are quit and the settings folders removed.
    Further ones are ignored while that cleanup runs. A SIGHUP already ignored (nohup) stays ignored."""
    caught = [signal.SIGTERM]
    hangup = getattr(signal, "SIGHUP", None)  # not on Windows
    if hangup is not None and signal.getsignal(hangup) != signal.SIG_IGN:
        caught.append(hangup)

    def leave(signum, _frame):
        for other in caught:
            signal.signal(other, signal.SIG_IGN)
        raise SystemExit(128 + signum)

    for signum in caught:
        signal.signal(signum, leave)
