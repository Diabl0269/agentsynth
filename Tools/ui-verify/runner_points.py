"""Where a recorded drag presses and releases: a point local to a component, in window or screen coordinates."""


def _centre_of(state):
    """Where a click with no x/y goes, local to the component: a jack's centre (`anchor` in its getState), else the
    middle."""
    anchor = state.get("anchor")
    if anchor is not None:
        return anchor["x"], anchor["y"]
    return state["bounds"]["w"] // 2, state["bounds"]["h"] // 2


def screen_point(app, component, x, y):
    """A point local to `component` as (screen x, screen y, component bounds): the coordinates every getState
    reports, relative to the main window's corner and not clipped to it, so a point in another window resolves."""
    state = app.call("getState", id=component)
    bounds = state["bounds"]
    centre = _centre_of(state)
    return bounds["x"] + (x if x is not None else centre[0]), bounds["y"] + (y if y is not None else centre[1]), bounds


def point(app, component, x, y):
    """A point local to `component` (default its centre, or its jack's) in window coordinates, or None outside the
    main window."""
    px, py, _ = screen_point(app, component, x, y)
    window = app.call("getState", id="window")["bounds"]
    return (px, py) if 0 <= px < window["w"] and 0 <= py < window["h"] else None
