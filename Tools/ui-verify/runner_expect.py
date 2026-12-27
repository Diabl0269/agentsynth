"""The equality half of the runner's `expect` step: one getState field against a wanted value.

A wanted value is a plain value, `{remembered: name}` (what a `remember` step kept), `{differsFrom: name}` (anything
but what it kept, for a display that must have moved), or `{atLeast: n}` / `{atMost: n}` (a measured number).
"""

from agentsynth_testmode import TestModeError


def read_remembered(app, args):
    """The field a `remember` step keeps. A missing one fails the step: nothing compared against it would prove anything."""
    field = args.get("field", "value")
    value = app.call("getState", id=args["id"]).get(field)
    if value is None:
        raise TestModeError("remember: %r reports no %r" % (args["id"], field))
    return value


def compare_field(component, field, want, got, remembered):
    """The problem text for one field, or None when it matches."""
    kept = remembered or {}
    if isinstance(want, dict) and "differsFrom" in want:
        if got == kept.get(want["differsFrom"], object()):
            return "%s of %r: expected it to move, still %r" % (field, component, got)
        return None
    if isinstance(want, dict) and ("atLeast" in want or "atMost" in want):
        low, high = want.get("atLeast"), want.get("atMost")
        number = isinstance(got, (int, float)) and not isinstance(got, bool)
        if not number or (low is not None and got < low) or (high is not None and got > high):
            return "%s of %r: expected %r, got %r" % (field, component, want, got)
        return None
    if isinstance(want, dict) and "remembered" in want:
        if want["remembered"] not in kept:
            return "nothing remembered as %r" % want["remembered"]
        want = kept[want["remembered"]]
    if got != want:
        return "%s of %r: expected %r, got %r" % (field, component, want, got)
    return None
