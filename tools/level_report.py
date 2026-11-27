#!/usr/bin/env python3
"""Classify level_smoke results using the saved failure logs and rebuild reports.

`level_smoke.py` records a coarse status from the frame it managed to capture.
Some targets start a transition and then stop presenting entirely, which looks
like "black" or "timeout" in the raw result. This pass separates:

* `stalled`     - the target opened, then the presenter stopped (0 fps);
* `unreachable` - the target package never appeared and the game kept running.

Usage: tools/level_report.py
"""
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JSON_OUT = ROOT / "pipeline/level-smoke.json"
LOG_DIR = ROOT / "pipeline/level-smoke-logs"


def last_presented(text: str) -> float | None:
    vals = [float(m.group(1)) for m in
            re.finditer(r"\[FBWIN\] presented ([\d.]+) fps", text)]
    return vals[-1] if vals else None


def main() -> int:
    results = json.loads(JSON_OUT.read_text())
    for r in results:
        if r["status"] not in ("black", "timeout", "no_frame"):
            continue
        log = LOG_DIR / f"{r['level']}.log"
        if not log.is_file():
            continue
        text = log.read_text(errors="ignore")
        marker = re.search(re.escape(r["level"]) + r"_Server\.XDF", text, re.IGNORECASE)
        fps = last_presented(text)
        if fps is not None and fps < 1.0:
            r["status"] = "stalled"
            r["notes"] = f"0 fps after warp; target {'opened' if marker else 'never opened'}"
        elif marker and fps is not None:
            r["status"] = "black"
            r["notes"] = f"target opened but stayed black ({fps:.0f} fps)"
        elif not marker:
            r["status"] = "unreachable"
            r["notes"] = "target package never appeared"

    JSON_OUT.write_text(json.dumps(results, indent=2) + "\n")

    # Reuse the harness writer so the table stays in one place.
    import sys
    sys.path.insert(0, str(ROOT / "tools"))
    import level_smoke
    level_smoke.write_markdown(results)

    counts = {}
    for r in results:
        counts[r["status"]] = counts.get(r["status"], 0) + 1
    print(" · ".join(f"{k}: {v}" for k, v in sorted(counts.items())))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
