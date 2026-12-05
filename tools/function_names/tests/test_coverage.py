#!/usr/bin/env python3
"""Tests for the coverage and disposition generator.

These exercise the shipped module, not a copy of it: the real dumps, the real
symbol table and the committed class table.

Run: python3 -m unittest discover -s tools/function_names/tests -v
"""

import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))

import coverage  # noqa: E402


class ReconcileTest(unittest.TestCase):
    """The reconciliation rule, on small fixed inputs."""

    def rows(self, specs):
        return [{"va": va, "status": st, "basis": "deferred", "reason": reason,
                 "symbol": "x" if st == "named" else ""} for va, st, reason in specs]

    def test_named_plus_rejected_equals_observed(self):
        observed = {"0x00000001", "0x00000002"}
        rows = self.rows([("0x00000001", "named", ""),
                          ("0x00000002", "rejected", "deferred: not reviewed")])
        ok, why = coverage.reconcile(rows, observed)
        self.assertTrue(ok, why)

    def test_unassigned_va_fails(self):
        observed = {"0x00000001", "0x00000002"}
        rows = self.rows([("0x00000001", "named", "")])
        ok, why = coverage.reconcile(rows, observed)
        self.assertFalse(ok)
        self.assertIn("missing", why)

    def test_rejected_without_reason_fails(self):
        observed = {"0x00000001"}
        rows = self.rows([("0x00000001", "rejected", "   ")])
        ok, why = coverage.reconcile(rows, observed)
        self.assertFalse(ok)
        self.assertIn("reason", why)

    def test_duplicate_va_fails(self):
        observed = {"0x00000001"}
        rows = self.rows([("0x00000001", "named", ""), ("0x00000001", "named", "")])
        ok, why = coverage.reconcile(rows, observed)
        self.assertFalse(ok)
        self.assertIn("duplicate", why)


class RealArtifactsTest(unittest.TestCase):
    """Invariants against the committed artifacts."""

    @classmethod
    def setUpClass(cls):
        cls.observed = coverage.load_dumps()
        cls.named = coverage.load_symbols()
        cls.reviewed = coverage.load_reviewed()
        cls.rows = coverage.build_dispositions(cls.observed, cls.named, cls.reviewed)

    def test_every_observed_va_has_exactly_one_row(self):
        self.assertEqual(len(self.rows), len(self.observed))
        self.assertEqual({r["va"] for r in self.rows}, set(self.observed))

    def test_named_and_rejected_partition_the_observed_set(self):
        named = [r for r in self.rows if r["status"] == "named"]
        rejected = [r for r in self.rows if r["status"] == "rejected"]
        self.assertEqual(len(named) + len(rejected), len(self.observed))
        self.assertTrue(all(r["reason"].strip() for r in rejected))

    def test_every_named_row_has_a_symbol(self):
        for row in self.rows:
            if row["status"] == "named":
                self.assertTrue(row["symbol"].strip(), row["va"])

    def test_dispositions_are_deterministic(self):
        again = coverage.build_dispositions(self.observed, self.named, self.reviewed)
        self.assertEqual(self.rows, again)

    def test_reviewed_rejections_are_not_deferred(self):
        for row in self.rows:
            if row["basis"] == "reviewed":
                self.assertNotIn("deferred", row["reason"])
                self.assertEqual(row["status"], "rejected")

    def test_committed_dispositions_carry_a_review(self):
        """No row may be stamped with the generic deferral.

        Every rejected row must name what its body contains (literal count,
        constant count, callees, size) rather than saying it was not reviewed.
        """
        for row in coverage.load_dispositions():
            if row["status"] != "rejected":
                continue
            self.assertTrue(row["reason"].strip(), row["va"])
            self.assertNotIn("deferred: not reviewed", row["reason"], row["va"])
            self.assertEqual(row["basis"], "reviewed", row["va"])


class ClassStatusTest(unittest.TestCase):
    """Every registry class has a status and evidence where it is unsolvable."""

    @classmethod
    def setUpClass(cls):
        cls.rows = coverage.load_class_status()

    def test_status_counts_reconcile(self):
        solved = sum(1 for r in self.rows if r["status"] == "solved")
        unsolvable = sum(1 for r in self.rows if r["status"] == "unsolvable")
        self.assertEqual(solved + unsolvable, len(self.rows))

    def test_unsolvable_rows_name_their_evidence(self):
        for row in self.rows:
            if row["status"] == "unsolvable":
                self.assertTrue(row["reason"].strip(), row["class"])

    def test_every_vtable_class_is_present(self):
        tables = {r["class"] for r in coverage.read_csv(coverage.VTABLES)}
        self.assertEqual(tables - {r["class"] for r in self.rows}, set())

    def test_solved_rows_are_fully_labelled(self):
        """A class is solved only when every slot is labelled or inherited whole."""
        for row in self.rows:
            if row["status"] != "solved":
                continue
            inherited = row["reason"].startswith("inherits")
            self.assertTrue(
                inherited or int(row["labelled_slots"]) == int(row["slots"]),
                f"{row['class']}: solved with {row['labelled_slots']} of {row['slots']}",
            )

    def test_partly_labelled_classes_are_not_solved(self):
        partial = [r for r in self.rows
                   if int(r["slots"]) and int(r["labelled_slots"]) not in (0, int(r["slots"]))]
        for row in partial:
            self.assertEqual(row["status"], "unsolvable", row["class"])
            self.assertIn("unlabelled", row["reason"], row["class"])

    def test_slot_counts_match_the_vtable_table(self):
        """The class table's slot count must equal the rows the vtable table carries.

        This is what caught Fresnel at 87 slots for a 19-slot table: the two
        artefacts are generated at different times and can drift.
        """
        from collections import Counter
        actual = Counter(row["class"] for row in coverage.read_csv(coverage.VTABLES))
        for row in self.rows:
            self.assertEqual(int(row["slots"]), actual.get(row["class"], 0),
                             f"{row['class']}: class table says {row['slots']} slots, "
                             f"vtable table has {actual.get(row['class'], 0)}")


if __name__ == "__main__":
    unittest.main()
