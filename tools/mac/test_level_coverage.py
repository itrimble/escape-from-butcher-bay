"""Fixture tests for the 39-package coverage merger.

Uses a temporary XDF directory and synthetic manifests so the test does not
need the proprietary game files. The point is the merge rule: a stamped pass
wins over a skipped duplicate, a black intro is classified cinematic, an
unresolved package keeps the run red.
"""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).resolve().parent / "level_coverage.py"


def record(level, status="ok", transition="warp", mean=40.0, notes="",
           provenance_ok=True, stamp_level=None):
    return {
        "level": level,
        "status": status,
        "transition": transition,
        "request_id": "3",
        "after": {"path": f"frames/{level}-after.jpg", "mean": mean, "std": 10.0},
        "presented_fps": 59.9,
        "notes": notes,
        "provenance_ok": provenance_ok,
        "provenance": {"level": stamp_level or level, "load_refcount": 0,
                       "post_ready_frames": 10},
    }


class CoverageTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.xdf = self.tmp / "XDF"
        self.xdf.mkdir()
        for name in ("Alpha", "Pa2_Intro", "Gamma"):
            (self.xdf / f"{name}_Server.XDF").write_bytes(b"x")
        self.env = dict(os.environ, LEVEL_COVERAGE_XDF=str(self.xdf))

    def tearDown(self):
        import shutil
        shutil.rmtree(self.tmp, ignore_errors=True)

    def write_manifest(self, name, records):
        run = self.tmp / name
        (run / "frames").mkdir(parents=True)
        (run / "logs").mkdir()
        for item in records:
            (run / "frames" / f"{item['level']}-after.jpg").write_bytes(b"jpg")
            (run / "logs" / f"{item['level']}.txt").write_text("log\n")
        path = run / "manifest.json"
        path.write_text(json.dumps({"records": records}))
        return path

    def run_tool(self, *manifests):
        out = self.tmp / "report"
        result = subprocess.run(
            [sys.executable, str(TOOL), "--out", str(out),
             *[str(path) for path in manifests]],
            env=self.env, capture_output=True, text=True)
        report = out / "coverage.json"
        data = json.loads(report.read_text()) if report.is_file() else None
        return result, data

    def test_stamped_pass_beats_skipped_duplicate(self):
        first = self.write_manifest("first", [
            record("Alpha"), record("Pa2_Intro", status="black after scene ready",
                                    mean=1.0, notes="cinematic intro"),
            record("Gamma", status="same-level skipped",
                   notes="guest ignored a warp")])
        second = self.write_manifest("second", [
            record("Alpha", status="same-level skipped"),
            record("Gamma")])
        result, data = self.run_tool(first, second)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        rows = {row["package"]: row for row in data["records"]}
        self.assertEqual(rows["Alpha"]["verifier_status"], "ok")
        self.assertEqual(rows["Pa2_Intro"]["class"], "cinematic")
        self.assertEqual(rows["Gamma"]["verifier_status"], "ok")
        self.assertEqual(data["duplicates_removed"], 2)
        self.assertEqual(rows["Alpha"]["frame"], "../first/frames/Alpha-after.jpg")
        self.assertEqual(rows["Alpha"]["log"], "../first/logs/Alpha.txt")

    def test_empty_catalog_fails_before_writing_a_report(self):
        self.env["LEVEL_COVERAGE_XDF"] = str(self.tmp / "missing-xdf")
        manifest = self.write_manifest("one", [record("Alpha")])
        result, data = self.run_tool(manifest)
        self.assertEqual(result.returncode, 1)
        self.assertIn("No *_Server.XDF packages found", result.stderr)
        self.assertIsNone(data)

    def test_missing_package_keeps_the_report_red(self):
        manifest = self.write_manifest("only", [record("Alpha"), record("Pa2_Intro")])
        result, data = self.run_tool(manifest)
        self.assertEqual(result.returncode, 1)
        rows = {row["package"]: row for row in data["records"]}
        self.assertEqual(rows["Gamma"]["class"], "missing")
        self.assertTrue(any("Gamma" in problem for problem in data["problems"]))


if __name__ == "__main__":
    unittest.main()
