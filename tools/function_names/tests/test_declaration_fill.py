"""Tests for declaration_fill: the forced-blank rules, on synthetic classes.

These do not read the reference tree or the real tables; they pin how a run is
filled (count-equal, or a unique contiguous signature window) and that an
ambiguous run is left alone.
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import declaration_fill as fill  # noqa: E402


def class_order(methods):
    """A one-class declaration: no parent in the trusted set, so just its own virtuals."""
    return {"CTest": ("CBase", list(methods))}


def table(offsets):
    """offset -> a fake VA, so sizes can be looked up by offset."""
    return {offset: f"0x{0x1000 + index * 4:08X}" for index, offset in enumerate(offsets)}


class ForcedBlankTest(unittest.TestCase):
    def test_count_equal_run_is_filled(self):
        uniq = class_order([("A", 0), ("B", 1), ("X", 2), ("Y", 3), ("D", 0), ("E", 1)])
        slots = table(["+0x014", "+0x018", "+0x01C", "+0x020", "+0x024", "+0x028"])
        labels = {"+0x014": "A", "+0x018": "B", "+0x024": "D", "+0x028": "E"}
        sizes = {int(va, 16): 0 for va in slots.values()}
        got = fill.fills_for("CTest", slots, labels, uniq, sizes)
        self.assertEqual(got, [("+0x01C", "X"), ("+0x020", "Y")])

    def test_unique_signature_window_is_filled(self):
        uniq = class_order([("A", 0), ("X", 2), ("P", 1), ("Q", 2), ("Z", 9),
                            ("D", 0), ("E", 1), ("F", 2)])
        slots = table(["+0x014", "+0x018", "+0x01C", "+0x020", "+0x024", "+0x028", "+0x02C"])
        labels = {"+0x014": "A", "+0x020": "D", "+0x024": "E", "+0x028": "F"}
        sizes = {int(slots["+0x014"], 16): 0, int(slots["+0x018"], 16): 1,
                 int(slots["+0x01C"], 16): 2, int(slots["+0x020"], 16): 0,
                 int(slots["+0x024"], 16): 1, int(slots["+0x028"], 16): 2}
        got = fill.fills_for("CTest", slots, labels, uniq, sizes)
        self.assertEqual(got, [("+0x018", "P"), ("+0x01C", "Q")])

    def test_ambiguous_signature_window_is_left_blank(self):
        uniq = class_order([("A", 0), ("P", 1), ("Q", 2), ("S", 1), ("R", 2),
                            ("D", 0), ("E", 1), ("F", 2)])
        slots = table(["+0x014", "+0x018", "+0x020", "+0x024", "+0x028", "+0x02C"])
        labels = {"+0x014": "A", "+0x020": "D", "+0x024": "E", "+0x028": "F"}
        sizes = {int(slots["+0x014"], 16): 0, int(slots["+0x018"], 16): 1,
                 int(slots["+0x020"], 16): 0, int(slots["+0x024"], 16): 1,
                 int(slots["+0x028"], 16): 2}
        got = fill.fills_for("CTest", slots, labels, uniq, sizes)
        self.assertEqual(got, [])

    def test_poor_alignment_is_not_used(self):
        uniq = class_order([("A", 0), ("B", 1), ("C", 2), ("D", 0), ("E", 1)])
        slots = table(["+0x014", "+0x018", "+0x01C", "+0x020", "+0x024"])
        labels = {"+0x014": "A", "+0x018": "Nope", "+0x01C": "Nada",
                  "+0x020": "D", "+0x024": "E"}
        sizes = {int(va, 16): 0 for va in slots.values()}
        got = fill.fills_for("CTest", slots, labels, uniq, sizes)
        self.assertEqual(got, [])

    def test_override_is_not_duplicated_in_the_order(self):
        uniq = {"CBase": ("CObj", [("A", 0), ("B", 1)]),
                "CTest": ("CBase", [("B", 1), ("C", 2)])}
        order = fill.vtable_order(uniq, "CTest")
        self.assertEqual(order, [("A", 0), ("B", 1), ("C", 2)])


if __name__ == "__main__":
    unittest.main()
