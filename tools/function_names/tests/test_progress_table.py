#!/usr/bin/env python3
"""Checks on the ten-minute mapping progress table.

The table is appended to by hand and by a background job, and rows have twice
been inserted out of order.  These tests guard the two things that broke:
time order, and the percentage column agreeing with the slot counts.

Run: python3 -m unittest discover -s tools/function_names/tests -v
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
TABLE = ROOT / "pipeline/omarchy-profile-20261203/mapping-progress-20261206.md"

ROW = re.compile(
    r"^\| (\d{2}:\d{2}) \| ([\d,]+) / ([\d,]+) \| ([\d.]+)% \|"
)
SECTION = "## What is left for 100 %"


def table_rows(text):
    """Data rows in file order: (time, labelled, total, percent)."""
    out = []
    for line in text.splitlines():
        match = ROW.match(line)
        if match:
            out.append((match.group(1),
                        int(match.group(2).replace(",", "")),
                        int(match.group(3).replace(",", "")),
                        float(match.group(4))))
    return out


class ProgressTableTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.text = TABLE.read_text()
        cls.rows = table_rows(cls.text)

    def test_table_has_rows(self):
        self.assertGreater(len(self.rows), 10, "the progress table lost its rows")

    def test_rows_are_in_time_order(self):
        # The session ran across midnight, so a row whose clock time is lower than
        # its predecessor is the start of the next day.  Every such wrap must look
        # like a midnight crossing (late evening to early morning); anything else
        # is a genuine ordering mistake.
        previous = None
        for time in (row[0] for row in self.rows):
            if previous is not None and time < previous:
                self.assertGreaterEqual(
                    previous, "17:00",
                    f"row {time} drops back from {previous}, which is not a midnight wrap")
                self.assertLessEqual(
                    time, "12:00",
                    f"row {time} follows {previous} but is not a next-morning start")
            previous = time

    def test_rows_come_before_the_closing_section(self):
        body, _, tail = self.text.partition(SECTION)
        self.assertEqual(table_rows(tail), [],
                         "a progress row landed below the closing section")

    def test_percentage_matches_the_counts(self):
        for time, labelled, total, percent in self.rows:
            expected = round(labelled / total * 100.0, 2)
            self.assertAlmostEqual(
                percent, expected, places=2,
                msg=f"row {time}: {labelled}/{total} is {expected}%, not {percent}%")

    def test_labelled_never_exceeds_total(self):
        for time, labelled, total, _ in self.rows:
            self.assertLessEqual(labelled, total, f"row {time} labels more slots than exist")


if __name__ == "__main__":
    unittest.main()
