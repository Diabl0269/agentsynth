"""Guard for bug kind scenario-clicks-by-position (FRO2719): Tools/ui-verify/known-failing.txt is the baseline of the
nightly full run. Every line names a scenario that exists and says which ticket fixes it, so the list cannot become a
place to hide failures."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIMIT = 7  # shrink-only: lower this when a line is removed; never raise it


class KnownFailingTest(unittest.TestCase):
    def lines(self):
        out = []
        for raw in (ROOT / "known-failing.txt").read_text().splitlines():
            if raw.strip() and not raw.lstrip().startswith("#"):
                out.append(raw)
        return out

    def test_every_entry_is_a_scenario_with_a_ticket(self):
        for raw in self.lines():
            m = re.fullmatch(r"([a-z0-9-]+)\s+# ([A-Z]{3}\d+): \S.*", raw)
            self.assertIsNotNone(m, f"bad line (want `<scenario>  # <ticket>: why`): {raw!r}")
            self.assertTrue((ROOT / "scenarios" / f"{m.group(1)}.yaml").exists(), f"no scenario {m.group(1)}")

    def test_list_only_shrinks(self):
        self.assertLessEqual(len(self.lines()), LIMIT, "known-failing.txt grew: file a ticket and fix the scenario instead")


if __name__ == "__main__":
    unittest.main()
