#!/usr/bin/env python3
"""The slot-table writers must not drop rows appended by later passes.

Each pass appends rows to the committed tables; the generator's curated SLOTS
only knows its own. A rewrite that discarded the rest would silently lose names,
so the writer merges and the merge must be idempotent.
"""

import csv
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))

import cwclient_slots  # noqa: E402

HEADER = ("class,slot_offset,method,source_file,source_line,confidence,evidence")


class MergeWriterTest(unittest.TestCase):
    def test_appended_rows_survive_a_rewrite(self):
        first_off = sorted(cwclient_slots.SLOTS)[0]
        kept_off = 0x7F0  # not in SLOTS
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "slots.csv"
            path.write_text(
                HEADER + "\n"
                f"CWClient_Mod,+0x{first_off:03X},Old_Name,P5/x.h,1,high,old curated row\n"
                f"CWClient_Mod,+0x{kept_off:03X},Kept_By_Later_Pass,P5/y.h,2,high,appended later\n"
            )
            cwclient_slots.write_csv(path)
            rows = list(csv.DictReader(path.open()))
            offsets = {row["slot_offset"] for row in rows}
            self.assertIn(f"+0x{kept_off:03X}", offsets)
            self.assertIn(f"+0x{first_off:03X}", offsets)
            kept = next(r for r in rows if r["slot_offset"] == f"+0x{kept_off:03X}")
            self.assertEqual(kept["method"], "Kept_By_Later_Pass")
            curated = next(r for r in rows if r["slot_offset"] == f"+0x{first_off:03X}")
            self.assertNotEqual(curated["method"], "Old_Name")

    def test_rewrite_is_idempotent(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "slots.csv"
            path.write_text(HEADER + "\nCWClient_Mod,+0x7F0,Kept,P5/y.h,2,high,appended\n")
            cwclient_slots.write_csv(path)
            first = path.read_bytes()
            cwclient_slots.write_csv(path)
            self.assertEqual(first, path.read_bytes())

    def test_every_row_has_seven_fields(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "slots.csv"
            path.write_text(HEADER + "\nCWClient_Mod,+0x7F0,Kept,P5/y.h,2,high,appended\n")
            cwclient_slots.write_csv(path)
            for row in csv.reader(path.open()):
                self.assertEqual(len(row), 7)


if __name__ == "__main__":
    unittest.main()
