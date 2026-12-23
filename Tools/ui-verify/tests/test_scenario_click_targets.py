"""Guard for the scenario-clicks-by-position kind: a combo box is clicked by id (`card:Filter > Filter Type`) and a
jack by name (`card:LFO > jack:out:CV`), never at fixed coordinates. A layout change moves the target, the press lands
on nothing, and the scenario fails many steps later looking like a bug in the app."""

import glob
import os
import re
import unittest

SCENARIOS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "scenarios")
COMBO_BY_POSITION = re.compile(r"click: \{[^}]*\bx: *\d+[^}]*\}[^#\n]*#.*\bcombo\b", re.IGNORECASE)
STEP = re.compile(r"\b(drag|mouseDown|click): \{([^{}]*)\}")
PAIR = re.compile(r"(\w+): *(\"[^\"]*\"|[^,]*)")

HEADER_BOTTOM = 30  # a press above this is on the card's header: a card move or a header button, not a jack
NOT_A_JACK = "# not a jack"  # the opt-out for a body press the rule mistakes for one
FIRST_ROWS_BOTTOM = 75  # the first jack rows
INPUT_GUTTER = 20  # an input jack's dot is 10 px in from the left edge
OUTPUT_GUTTER_FROM = 250  # an output jack's dot is 10 px in from the right edge of a card at least this wide


def _bare_card(value):
    return value is not None and value.startswith("card:") and ">" not in value


def _number(args, key):
    try:
        return int(args[key])
    except (KeyError, ValueError):
        return None


def jack_by_position(line):
    """True when the line presses or drops on a jack by card pixels. A heuristic over where jacks sit: a drag that
    leaves a card from below its header, a drag that ends in a card's input gutter, or a press in a first jack row."""
    if NOT_A_JACK in line:
        return False
    for command, body in STEP.findall(line.split(" #")[0]):
        args = {key: value.strip().strip('"') for key, value in PAIR.findall(body)}
        if command == "drag":
            source, target = args.get("from"), args.get("to")
            from_y, to_x, to_y = _number(args, "fromY"), _number(args, "toX"), _number(args, "toY")
            if _bare_card(source) and source != target and from_y is not None and from_y >= HEADER_BOTTOM:
                return True
            if (_bare_card(target) and source != target and to_x is not None and 0 <= to_x <= INPUT_GUTTER
                    and to_y is not None and to_y >= HEADER_BOTTOM):
                return True
        else:
            x, y = _number(args, "x"), _number(args, "y")
            if (_bare_card(args.get("id")) and x is not None and y is not None
                    and HEADER_BOTTOM <= y <= FIRST_ROWS_BOTTOM and (0 <= x <= INPUT_GUTTER or x >= OUTPUT_GUTTER_FROM)):
                return True
    return False


WINDOW_JACK_PRESS = re.compile(r"(mouseDown|click): \{[^}]*\bid: *window\b[^}]*\}[^#\n]*#.*\b(jack|output|input)\b", re.IGNORECASE)


def _lines_matching(predicate):
    found = []
    for path in sorted(glob.glob(os.path.join(SCENARIOS, "*.yaml"))):
        with open(path, encoding="utf-8") as f:
            for number, line in enumerate(f, 1):
                if predicate(line):
                    found.append(f"{os.path.basename(path)}:{number}")
    return found


class ScenarioClickTargetTests(unittest.TestCase):
    def test_no_scenario_clicks_a_combo_box_at_fixed_coordinates(self):
        self.assertEqual(_lines_matching(COMBO_BY_POSITION.search), [], "click the combo by id instead")

    def test_no_scenario_cables_a_jack_at_fixed_coordinates(self):
        self.assertEqual(_lines_matching(jack_by_position), [], "name the jack (card:X > jack:out:<label>) instead; a body press ends in `# not a jack`")

    def test_no_scenario_presses_a_jack_at_window_coordinates(self):
        self.assertEqual(_lines_matching(lambda line: NOT_A_JACK not in line and WINDOW_JACK_PRESS.search(line)), [],
                         "name the jack (card:X > jack:out:<label>) instead of a window pixel")

    def test_the_window_rule_refuses_a_pixel_press_that_names_a_jack(self):
        self.assertTrue(WINDOW_JACK_PRESS.search("- mouseDown: {id: window, x: 1482, y: 113}   # the EQ's audio output"))
        self.assertFalse(WINDOW_JACK_PRESS.search('- mouseDown: {id: "card:Parametric EQ > jack:out:Audio"}'))

    def test_the_jack_rule_refuses_card_pixels(self):
        for line in (
            '- drag: {from: "card:LFO", fromX: 268, fromY: 56, to: "card:Drum Kit > Level: Snare"}',
            '- drag: {from: "card:LFO > jack:out:CV", to: "card:Audio Output", toX: 10, toY: 58}',
            '- mouseDown: {id: "card:Oscillator 1", x: 269, y: 58}',
            '- glide: {name: a, do: {click: {id: "card:LFO", x: 268, y: 56}}}',
        ):
            self.assertTrue(jack_by_position(line), line)

    def test_the_jack_rule_allows_names_card_moves_and_body_presses(self):
        for line in (
            '- drag: {from: "card:LFO > jack:out:CV", to: "card:Delay > jack:in:Audio"}',
            '- drag: {from: "card:ADSR", fromX: 100, fromY: 10, to: "card:Audio Output", toX: -200, toY: 200}',
            '- drag: {from: "card:Filter", fromX: 120, fromY: 10, to: "card:Filter", toX: 120, toY: 130}',
            '- mouseDown: {id: "card:Sampler", x: 135, y: 160}',
            '- click: {id: "card:Oscillator 1", x: 720, y: 70}   # not a jack',
        ):
            self.assertFalse(jack_by_position(line), line)


if __name__ == "__main__":
    unittest.main()
