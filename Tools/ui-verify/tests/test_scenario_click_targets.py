"""Guard for the scenario-clicks-by-position kind: a combo box is clicked by id (`card:Filter > Filter Type`), never at
fixed coordinates. A layout change moves the box, the click lands on nothing, the keys meant for its list go
elsewhere, and the scenario fails many steps later looking like a bug in the app."""

import glob
import os
import re
import unittest

SCENARIOS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "scenarios")
COMBO_BY_POSITION = re.compile(r"click: \{[^}]*\bx: *\d+[^}]*\}[^#\n]*#.*\bcombo\b", re.IGNORECASE)


class ScenarioClickTargetTests(unittest.TestCase):
    def test_no_scenario_clicks_a_combo_box_at_fixed_coordinates(self):
        found = []
        for path in sorted(glob.glob(os.path.join(SCENARIOS, "*.yaml"))):
            with open(path, encoding="utf-8") as f:
                for number, line in enumerate(f, 1):
                    if COMBO_BY_POSITION.search(line):
                        found.append(f"{os.path.basename(path)}:{number}")
        self.assertEqual(found, [], "click the combo by id instead")


if __name__ == "__main__":
    unittest.main()
