#!/usr/bin/env python3
"""Merge scene-gate manifests into one classified 39-package coverage report.

Each input manifest is a `verify_scene_ready.py` run. The same package can
appear in more than one run (the boot level is also in `--remaining`), so a
record is chosen per package: a stamped pass beats a black classification,
which beats a failure. The verifier's own status is kept; this tool adds the
release-facing class the milestone asks for and refuses to call the set
complete when a package is missing or unresolved.

Usage:
    tools/mac/level_coverage.py --out pipeline/level-verify-20261208 \
        pipeline/level-verify-20261208/manifest.json \
        pipeline/level-verify-20261208-remaining/manifest.json

Writes `coverage.json` and `coverage.md` next to `--out`.
"""

import argparse
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
XDF_DIR = Path(os.environ.get("LEVEL_COVERAGE_XDF",
                              ROOT / "game_files/Content/XDF"))

# Black at entry is the intentional state for the two cinematic packages.
CINEMATIC = {"pa2_intro", "pa3_intro"}

# A frame this bright keeps its stamped pass; the flag is diagnostic only.
OVERBRIGHT_MEAN = 100.0

STATUS_CLASS = {
    "ok": "rendered",
    "black after scene ready": None,  # cinematic or black, decided below
    "presentation collapsed": "stalled",
    "no frame after scene ready": "stalled",
    "load in progress": "stalled",
    "no post-ready frame": "stalled",
    "same-level skipped": "load failed",
    "no scene ready": "load failed",
    "scene timeout": "load failed",
    "scene mismatch": "load failed",
    "boot failed": "load failed",
    "no boot transition": "load failed",
}

GOOD_STATUSES = {"ok", "black after scene ready"}
FAILURE_STATUSES = set(STATUS_CLASS) - GOOD_STATUSES

FALLBACK_REASON = {
    "no scene ready": "guest never reported the scene ready for this request",
    "scene timeout": "the guest did not finish the requested load before the timeout",
    "scene mismatch": "the engine moved to a level other than the one requested",
    "boot failed": "the title did not reach the tutorial courtyard",
    "same-level skipped": "guest ignored a warp to the level it was already in",
    "no boot transition": "the log has no boot transition for this package",
}


def packages():
    return sorted(path.name[: -len("_Server.XDF")]
                  for path in XDF_DIR.glob("*_Server.XDF"))


def record_score(record):
    status = record.get("status", "")
    if status == "ok" and record.get("provenance_ok"):
        return 3
    if status == "black after scene ready" and record.get("provenance_ok"):
        return 2
    if record.get("transition") == "boot" and status in GOOD_STATUSES:
        return 2
    return 1


def frame_for(manifest_path, record):
    after = record.get("after") or {}
    rel = after.get("path")
    if rel:
        path = manifest_path.parent / rel
        if path.is_file():
            return path
    path = manifest_path.parent / "frames" / f"{record['level']}-after.jpg"
    return path if path.is_file() else None


def log_for(manifest_path, record):
    path = manifest_path.parent / "logs" / f"{record['level']}.txt"
    if path.is_file():
        return path
    for candidate in sorted((manifest_path.parent / "logs").glob("boot-*.txt")):
        try:
            text = candidate.read_text(errors="ignore")
        except OSError:
            continue
        if f"scene ready -> {record['level']} " in text:
            return candidate
    return None


def rel(path, out):
    if path is None:
        return None
    return os.path.relpath(path, out)


def classify(record):
    status = record.get("status", "")
    level_key = record.get("level", "").lower()
    # The two Act intro packages are cutscenes by catalog intent. They are
    # never counted as rendered gameplay, whether the entry view is lit or
    # black; only a failed/collapsed one is not classed cinematic.
    if level_key in CINEMATIC and status in GOOD_STATUSES:
        return "cinematic"
    if status == "black after scene ready":
        return "black"
    return STATUS_CLASS.get(status, "unknown")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("manifests", nargs="+")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    expected = packages()
    if not expected:
        print(f"[coverage] No *_Server.XDF packages found in {XDF_DIR}",
              file=sys.stderr)
        return 1
    by_key = {name.lower(): name for name in expected}
    merged = {}
    sources = {}

    for raw in args.manifests:
        manifest = Path(raw)
        if not manifest.is_absolute():
            manifest = Path.cwd() / manifest
        data = json.loads(manifest.read_text())
        for record in data.get("records", []):
            key = record.get("level", "").lower()
            if key not in by_key:
                print(f"[coverage] {manifest}: unknown package {record.get('level')}",
                      file=sys.stderr)
                continue
            previous = merged.get(key)
            if previous is None or record_score(record) >= record_score(previous[0]):
                merged[key] = (record, manifest)
            sources.setdefault(key, []).append(str(manifest))

    rows = []
    problems = []
    for key in sorted(by_key):
        name = by_key[key]
        if key not in merged:
            rows.append({"package": name, "class": "missing",
                         "verifier_status": None, "reason": "no record in any manifest"})
            problems.append(f"{name}: no record")
            continue
        record, manifest = merged[key]
        cls = classify(record)
        mean = (record.get("after") or {}).get("mean")
        stamp = record.get("provenance") or {}
        frame = frame_for(manifest, record)
        log = log_for(manifest, record)
        flags = []
        if mean is not None and mean > OVERBRIGHT_MEAN:
            flags.append("overbright")
        if mean is not None and mean > 248.0:
            flags.append("white frame")
        if record.get("status") == "black after scene ready":
            flags.append("black")
        if record.get("level", "").lower() in CINEMATIC:
            flags.append("cutscene package")
        if record.get("status") == "same-level skipped":
            flags.append("same-level skipped")
        fps = record.get("presented_fps")
        if fps is not None and fps < 20.0 and record.get("status") in GOOD_STATUSES:
            flags.append("low fps")
        reason = (record.get("notes") or record.get("decision")
                  or FALLBACK_REASON.get(record.get("status"), ""))
        if record.get("status") == "ok" and not record.get("notes"):
            reason = "stamped scene-ready frame"
        if cls == "unknown":
            problems.append(f"{name}: unclassified verifier status {record.get('status')!r}")
        if record.get("status") == "ok" and not record.get("provenance_ok"):
            problems.append(f"{name}: ok without provenance")
        if cls != "rendered" and not reason:
            problems.append(f"{name}: non-ok without a reason")
        if frame is None and log is None:
            problems.append(f"{name}: no frame and no log")
        rows.append({
            "package": name,
            "class": cls,
            "verifier_status": record.get("status"),
            "transition": record.get("transition"),
            "warp_command": record.get("warp_command"),
            "request_id": record.get("request_id"),
            "fps": record.get("presented_fps"),
            "frame_mean": mean,
            "frame_std": (record.get("after") or {}).get("std"),
            "diff_before_after": record.get("diff_before_after"),
            "diff_after_reference": record.get("diff_after_reference"),
            "stamp_level": stamp.get("level"),
            "load_refcount": stamp.get("load_refcount"),
            "post_ready_frames": stamp.get("post_ready_frames"),
            "provenance_ok": bool(record.get("provenance_ok")),
            "reason": reason,
            "flags": flags,
            "frame": rel(frame, args.out),
            "log": rel(log, args.out),
            "manifest": rel(manifest, args.out),
            "scene_ready_line": record.get("scene_ready_line"),
        })

    counts = {}
    for row in rows:
        counts[row["class"]] = counts.get(row["class"], 0) + 1
    accounted = sum(1 for row in rows if row["class"] != "missing")
    summary = {
        "generated": __import__("time").strftime("%Y-%m-%d %H:%M:%S"),
        "expected_packages": len(expected),
        "packages_accounted": accounted,
        "duplicates_removed": sum(len(v) - 1 for v in sources.values()),
        "counts": counts,
        "manifests": [str(Path(m)) for m in args.manifests],
        "problems": problems,
        "records": rows,
    }
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "coverage.json").write_text(json.dumps(summary, indent=2) + "\n")

    lines = ["# Level coverage", "",
             f"{accounted} of {len(expected)} shipped `*_Server.XDF` packages "
             f"have a record. Counts: " +
             ", ".join(f"{k} {v}" for k, v in sorted(counts.items())) + ".",
             "", "| Package | Class | Verifier | FPS | Mean | Stamp | Load | Transition | Reason | Flags | Evidence |",
             "|---|---|---|---|---|---|---|---|---|---|---|"]
    for row in rows:
        evidence = []
        if row.get("frame"):
            evidence.append(f"[frame]({row['frame']})")
        if row.get("log"):
            evidence.append(f"[log]({row['log']})")
        lines.append(
            f"| `{row['package']}` | {row['class']} | {row.get('verifier_status') or ''} | "
            f"{row.get('fps') if row.get('fps') is not None else ''} | "
            f"{row.get('frame_mean') if row.get('frame_mean') is not None else ''} | "
            f"{row.get('stamp_level') or ''} | "
            f"{row.get('load_refcount') if row.get('load_refcount') is not None else ''} | "
            f"{row.get('transition') or ''} | {row.get('reason') or ''} | "
            f"{', '.join(row.get('flags') or [])} | "
            f"{' '.join(evidence) or row.get('reason') or ''} |")
    if problems:
        lines += ["", "## Problems", ""] + [f"- {problem}" for problem in problems]
    (out / "coverage.md").write_text("\n".join(lines) + "\n")

    print(f"[coverage] {accounted}/{len(expected)} accounted; "
          f"counts {counts}; problems {len(problems)}")
    for problem in problems:
        print(f"[coverage] PROBLEM {problem}")
    return 0 if accounted == len(expected) and not problems else 1


if __name__ == "__main__":
    sys.exit(main())
