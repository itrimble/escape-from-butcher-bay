#!/usr/bin/env python3
"""Summarise a selected RT sweep into a campaign-ordered table and showcase.

The sweep saves one A/B/delta panel per level. This includes only records
with explicit capture validation; legacy rows remain unverified.

Usage:
    tools/mac/rt_level_report.py --data results.json --panels panels --out report.md
"""
import argparse
import json
import os
import statistics
import sys
from pathlib import Path
from urllib.parse import quote

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]

# Same campaign order and titles as the in-engine level switcher
# (src/warp_hotkeys.c, kCuratedLevels).
CATALOG = [
    ("Pa1_Intro", "Intro: Arrival Flight", 0, 1),
    ("Pa1_TheDream", "The Dream (Tutorial)", 0, 0),
    ("Pa1_Arrival", "Landing Bay / Arrival", 0, 0),
    ("Pa1_PrisonArea", "Prison Yard", 0, 0),
    ("Pa1_Aquila", "Aquila Territory", 0, 0),
    ("Pa1_Infirmary", "Infirmary", 0, 0),
    ("Pa1_MainFrame", "Mainframe", 0, 0),
    ("Pa1_Riot", "Prison Riot", 0, 0),
    ("Pa1_Pit", "The Pit", 0, 0),
    ("Pa1_PopeJoe", "Pope Joe's Den", 0, 0),
    ("Pa1_Nightvision", "Dark Tunnels (Eyeshine)", 0, 0),
    ("I1_Showers", "Showers", 1, 0),
    ("I1_Pigsville", "Guard Quarters (Pigsville)", 1, 0),
    ("I1_Abbott", "Abbott's Apartment", 1, 0),
    ("Pa2_t17", "Tower 17", 2, 0),
    ("Pa2_t17_base", "Tower 17 Base", 2, 0),
    ("Pa2_Courtyard", "Recreation Courtyard", 2, 0),
    ("Pa2_Diner", "Feed Ward (Diner)", 2, 0),
    ("Pa2_WorkPass", "Work Pass", 2, 0),
    ("Pa2_M_Rift", "Mine Rift", 2, 0),
    ("Pa2_M_Entrance", "Mine Entrance", 2, 0),
    ("Pa2_M_Upper", "Upper Mines", 2, 0),
    ("Pa2_Transport", "Cargo Transport", 2, 0),
    ("Pa2_M_Lower", "Lower Mines", 2, 0),
    ("Pa2_t19", "Tower 19", 2, 0),
    ("Pa2_Rail", "Mining Rail", 2, 0),
    ("Pa2_Cellcrash", "Cell Crash", 2, 0),
    ("Pa2_Lair", "The Lair (Dwellers)", 2, 0),
    ("Pa2_M_Exit", "Mine Exit", 2, 0),
    ("Pa2_PrisonExit", "Prison Exit", 2, 0),
    ("Pa2_FuelTransport", "Fuel Transport", 2, 0),
    ("Pa2_Hangar", "Hangar", 2, 0),
    ("Pa2_Intro", "Act 2 Intro (Cutscene)", 2, 1),
    ("Pa3_RecArea", "Facility Rec Area", 3, 0),
    ("Pa3_CryoPyramids", "Cryo Pyramids", 3, 0),
    ("Pa3_PowerShutDown", "Power Central", 3, 0),
    ("Pa3_CorpOffice", "Corporate Office", 3, 0),
    ("Pa3_FinalBattle", "Final Battle (Hoxie)", 3, 0),
    ("Pa3_Intro", "Act 3 Intro (Cutscene)", 3, 1),
]
TITLE = {c[0]: c[1] for c in CATALOG}
ORDER = {c[0]: i for i, c in enumerate(CATALOG)}
CUTSCENE = {c[0] for c in CATALOG if c[3]}


def font(size: int):
    try:
        return ImageFont.truetype(
            "/System/Library/Fonts/Supplemental/Arial Bold.ttf", size)
    except OSError:
        return ImageFont.load_default()


def lbl(draw, xy, text, size=14):
    draw.text(xy, text, fill=(240, 244, 250), font=font(size))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--top", type=int, default=4)
    ap.add_argument("--data", type=Path, required=True, help="results JSON to review")
    ap.add_argument("--panels", type=Path, required=True, help="directory of A/B panels")
    ap.add_argument("--out", type=Path, required=True, help="new report path")
    ap.add_argument("--showcase", type=Path, help="optional new showcase image path")
    args = ap.parse_args()
    if not args.data.is_file():
        sys.exit(f"missing {args.data}")
    if args.out.exists() or (args.showcase and args.showcase.exists()):
        ap.error("output already exists; choose new paths")
    if args.top < 1:
        ap.error("--top must be positive")
    rows = json.loads(args.data.read_text())
    rows.sort(key=lambda r: (ORDER.get(r["level"], 999), r["level"]))
    ok = [r for r in rows if r.get("loaded") and r.get("capture_ready") and
          r.get("capture_valid") and r.get("best")]
    missing = [r["level"] for r in rows if r not in ok]

    lines = ["# Ray-traced shadows per level", "",
             f"Attempted {len(rows)} levels · {len(ok)} with a usable entry-view A/B pair.",
             "Active-map and image checks do not prove gameplay, complete level coverage, or correct shadows; review frames for overlays and cutscenes.",
             "", "| Level | Title | FPS | RT delta | Changed px | Occluded | Panel |",
             "|---|---|---|---|---|---|---|"]
    for r in ok:
        b = r["best"]
        title = TITLE.get(r["level"], r["level"])
        if r["level"] in CUTSCENE:
            title += " (cutscene)"
        fps = r.get("fps")
        fps = statistics.median(fps) if isinstance(fps, list) and fps else fps
        panel_name = f"{r['level']}-ab.jpg"
        panel_path = args.panels / panel_name
        panel_link = (f"[panel]({quote(os.path.relpath(panel_path.resolve(), args.out.parent.resolve()), safe='/')})"
                      if panel_path.is_file() else "unavailable")
        lines.append(
            f"| `{r['level']}` | {title} | {fps if fps is not None else ''} | "
            f"{b['delta_mean']:.2f} | {b.get('changed_pct', 0):.1f}% | "
            f"{b.get('occluded_pct', 0):.1f}% | "
            f"{panel_link} |")
    if missing:
        lines += ["", "No validated A/B pair (including unverified legacy records): " +
                  ", ".join(f"`{m}`" for m in missing)]
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text("\n".join(lines) + "\n")

    if not args.showcase:
        print(f"wrote {args.out}")
        return 0
    picks = [r for r in ok if (args.panels / f"{r['level']}-ab.jpg").is_file()
             and r["best"]["delta_mean"] >= 0.5]
    picks.sort(key=lambda r: r["best"]["delta_mean"], reverse=True)
    picks = picks[:args.top]
    if not picks:
        print("no panels above 0.5 delta yet")
        return 0
    width = 1440
    scaled = []
    for r in picks:
        im = Image.open(args.panels / f"{r['level']}-ab.jpg").convert("RGB")
        h = int(im.height * width / im.width)
        scaled.append((r, im.resize((width, h), Image.LANCZOS)))
    head = 30
    gap = 10
    total_h = sum(im.height + head for _, im in scaled) + gap * (len(scaled) - 1)
    sheet = Image.new("RGB", (width, total_h), (8, 10, 14))
    draw = ImageDraw.Draw(sheet)
    y = 0
    for r, im in scaled:
        b = r["best"]
        fps = r.get("fps")
        fps = statistics.median(fps) if isinstance(fps, list) and fps else (fps or 0)
        lbl(draw, (8, y + 7),
            f"{TITLE.get(r['level'], r['level'])}  ·  RT delta "
            f"{b['delta_mean']:.2f}/255  ·  {b.get('changed_pct', 0):.1f}% pixels "
            f"changed  ·  {fps:.0f} fps", 16)
        y += head
        sheet.paste(im, (0, y))
        y += im.height + gap
    args.showcase.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(args.showcase, quality=88)
    print(f"wrote {args.out}")
    print(f"wrote {args.showcase} ({sheet.width}x{sheet.height})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
