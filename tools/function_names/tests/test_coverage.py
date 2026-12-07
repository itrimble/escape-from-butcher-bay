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


class ReportConsistencyTest(unittest.TestCase):
    """The prose tables in the coverage report must match the generated data.

    The tables are written by hand while the CSVs are generated, so they drift.
    This is the check that caught the report claiming 44 reviewed refusals when
    the disposition table held 2,281.
    """

    @classmethod
    def setUpClass(cls):
        cls.report = (coverage.PIPE / "coverage-20261205.md").read_text()
        cls.s = coverage.summary()

    def test_numbers_table_matches_summary(self):
        s = self.s
        for line in (
            f"| named among observed | {s['named']:,} (",
            f"| rejected among observed | {s['rejected']:,} (",
            f"| — reviewed and refused | {s['reviewed']:,} |",
            f"| — deferred, not reviewed | {s['deferred']:,} |",
            f"| symbol rows in the table | {s['named_total']:,} (",
            f"| registry classes fully solved | {s['solved']:,} (",
            f"| registry classes unsolvable with evidence | {s['unsolvable']:,} (",
            f"| vtable slots labelled | {s['labelled_slots']:,} of {s['slots']:,} (",
        ):
            self.assertIn(line, self.report, f"report line missing or stale: {line}")

    def test_class_table_matches_the_csv(self):
        rows = coverage.load_class_status()

        def count(predicate):
            return sum(1 for r in rows if predicate(r["reason"]))

        buckets = {
            "unlabelled": count(lambda r: "unlabelled" in r),
            "override": count(lambda r: "override" in r),
            "no class definition": count(lambda r: "no class definition" in r),
            "multiple inheritance": count(lambda r: "multiple inheritance" in r),
            "drift": count(lambda r: "drift" in r),
            "no discoverable vtable": count(lambda r: "no discoverable vtable" in r),
        }
        solved = sum(1 for r in rows if r["status"] == "solved")
        self.assertIn(f"| solved | {solved} |", self.report)
        for n in buckets.values():
            if n:  # an empty bucket is not a row in the report
                self.assertIn(f"| unsolvable | {n} |", self.report, f"missing bucket of {n}")
        self.assertEqual(solved + sum(buckets.values()), len(rows))

    def test_literal_denominator_matches_the_symbol_table(self):
        total = coverage.count_total_functions()
        named = len(coverage.load_symbols())
        self.assertIn(f"| literal, every recompiled function | {total:,} | {named:,} |", self.report)
        self.assertIn(f"| observed (the five dumps) | {self.s['observed']:,} | {self.s['named']:,} |", self.report)
        self.assertIn(f"| named (all symbol rows) | {named:,} |", self.report)
        self.assertIn(f"| remaining | **{total - named:,}** |", self.report)

    def test_no_slot_has_two_names(self):
        """Every (class, slot) across every label table carries one method name.

        The tables are written by different passes, so a slot covered twice can
        end up with two names; the coverage count would pick whichever table is
        read last.  Two conflicts (the folded FogVolume destructor and
        Object_SetDirty) were resolved this way.
        """
        seen = {}
        conflicts = []
        for path in coverage.SLOT_TABLES:
            if not path.exists():
                continue
            for row in coverage.read_csv(path):
                key = (row["class"], row["slot_offset"])
                name = row["method"]
                if key in seen and seen[key] != name:
                    conflicts.append((key, seen[key], name, path.name))
                seen[key] = name
        self.assertEqual(conflicts, [], f"{len(conflicts)} slot(s) carry two names")


if __name__ == "__main__":
    unittest.main()
