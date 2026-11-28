#!/usr/bin/env python3
"""Summarise pipeline/rt-levels.json into a campaign-ordered table + showcase.

The sweep saves one A/B/delta panel per level. This writes the per-level
table, then stacks the frames with the largest ray-traced contribution into
`docs/screenshots/rt-levels-showcase.jpg` for the README.

Usage:
    tools/mac/rt_level_report.py [--top 4]
"""
import argparse
import json
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "pipeline/rt-levels.json"
PANELS = ROOT / "pipeline/rt-levels"
MD = ROOT / "pipeline/rt-levels.md"
SHOWCASE = ROOT / "docs/screenshots/rt-levels-showcase.jpg"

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
    args = ap.parse_args()
    if not DATA.is_file():
        sys.exit(f"missing {DATA}")
    rows = json.loads(DATA.read_text())
    rows.sort(key=lambda r: (ORDER.get(r["level"], 999), r["level"]))
    ok = [r for r in rows if r.get("loaded") and r.get("best")]
    missing = [r["level"] for r in rows if not r.get("loaded")]

    lines = ["# Ray-traced shadows per level", "",
             f"Captured {len(rows)} levels · {len(ok)} with a ray-traced A/B pair.",
             "", "| Level | Title | FPS | RT delta | Changed px | Occluded | Panel |",
             "|---|---|---|---|---|---|---|"]
    for r in ok:
        b = r["best"]
        title = TITLE.get(r["level"], r["level"])
        if r["level"] in CUTSCENE:
            title += " (cutscene)"
        lines.append(
            f"| `{r['level']}` | {title} | {r.get('fps') or ''} | "
            f"{b['delta_mean']:.2f} | {b.get('changed_pct', 0):.1f}% | "
            f"{b.get('occluded_pct', 0):.1f}% | "
            f"[panel](rt-levels/{r['level']}-ab.jpg) |")
    if missing:
        lines += ["", "No lit A/B frame captured: " +
                  ", ".join(f"`{m}`" for m in missing)]
    MD.write_text("\n".join(lines) + "\n")

    picks = [r for r in ok if (PANELS / f"{r['level']}-ab.jpg").is_file()
             and r["best"]["delta_mean"] >= 0.5]
    picks.sort(key=lambda r: r["best"]["delta_mean"], reverse=True)
    picks = picks[:args.top]
    if not picks:
        print("no panels above 0.5 delta yet")
        return 0
    width = 1440
    scaled = []
    for r in picks:
        im = Image.open(PANELS / f"{r['level']}-ab.jpg").convert("RGB")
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
        lbl(draw, (8, y + 7),
            f"{TITLE.get(r['level'], r['level'])}  ·  RT delta "
            f"{b['delta_mean']:.2f}/255  ·  {b.get('changed_pct', 0):.1f}% pixels "
            f"changed  ·  {r.get('fps') or 0:.0f} fps", 16)
        y += head
        sheet.paste(im, (0, y))
        y += im.height + gap
    SHOWCASE.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(SHOWCASE, quality=88)
    print(f"wrote {MD}")
    print(f"wrote {SHOWCASE} ({sheet.width}x{sheet.height})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
