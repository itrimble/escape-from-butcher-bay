#!/usr/bin/env python3
"""Build the level-coverage contact sheet from level_smoke.py results."""
import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "pipeline/level-smoke.json"
OUT = ROOT / "docs/screenshots/level-coverage.jpg"

COLUMNS = 5
TILE_W, TILE_H = 320, 180
LABEL_H = 26
GAP = 10
MARGIN = 16

STATUS_COLOR = {
    "ok": (46, 160, 67),
    "low_fps": (210, 153, 34),
    "black": (218, 54, 51),
    "timeout": (218, 54, 51),
    "crash": (218, 54, 51),
    "boot_failed": (218, 54, 51),
    "no_frame": (210, 153, 34),
    "bad_frame": (218, 54, 51),
    "stalled": (218, 54, 51),
    "unreachable": (227, 98, 9),
    "unchanged": (210, 153, 34),
}


def font(size, bold=True):
    for path in ("/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                 "/System/Library/Fonts/HelveticaNeue.ttc"):
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            pass
    return ImageFont.load_default()


def main() -> int:
    rows = json.loads(DATA.read_text())
    rows.sort(key=lambda r: r["level"])
    cols = min(COLUMNS, len(rows))
    nrows = (len(rows) + cols - 1) // cols
    width = MARGIN * 2 + cols * TILE_W + (cols - 1) * GAP
    header = 64
    height = header + MARGIN + nrows * (TILE_H + LABEL_H) + (nrows - 1) * GAP + MARGIN
    sheet = Image.new("RGB", (width, height), (11, 14, 19))
    draw = ImageDraw.Draw(sheet)
    title = font(24)
    small = font(14)
    draw.text((MARGIN, 16), "Escape from Butcher Bay — shipped level coverage",
              fill=(242, 246, 252), font=title)
    counts = {}
    for r in rows:
        counts[r["status"]] = counts.get(r["status"], 0) + 1
    summary = "  ·  ".join(f"{k}: {v}" for k, v in sorted(counts.items()))
    draw.text((MARGIN, 44), f"{len(rows)} levels  ·  {summary}", fill=(150, 158, 168), font=small)

    for i, r in enumerate(rows):
        cx = i % cols
        cy = i // cols
        x = MARGIN + cx * (TILE_W + GAP)
        y = header + MARGIN + cy * (TILE_H + LABEL_H + GAP)
        frame = r.get("frame")
        img = None
        if frame and (ROOT / frame).is_file():
            img = Image.open(ROOT / frame).convert("RGB").resize((TILE_W, TILE_H), Image.LANCZOS)
        else:
            img = Image.new("RGB", (TILE_W, TILE_H), (24, 28, 34))
            d = ImageDraw.Draw(img)
            d.text((12, TILE_H // 2 - 8), "no frame", fill=(120, 128, 138), font=small)
        sheet.paste(img, (x, y))
        color = STATUS_COLOR.get(r["status"], (120, 128, 138))
        draw.rectangle([x, y + TILE_H, x + TILE_W, y + TILE_H + LABEL_H], fill=(18, 22, 28))
        draw.rectangle([x, y + TILE_H, x + 5, y + TILE_H + LABEL_H], fill=color)
        label = r["level"] if len(r["level"]) <= 26 else r["level"][:25] + "…"
        draw.text((x + 11, y + TILE_H + 6), label, fill=(235, 240, 246), font=small)
        stat = r["status"].upper()
        if r.get("fps"):
            stat += f" {r['fps']:.0f}fps"
        tw = draw.textbbox((0, 0), stat, font=small)[2]
        draw.text((x + TILE_W - tw - 8, y + TILE_H + 6), stat, fill=color, font=small)

    OUT.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(OUT, quality=88, optimize=True)
    print(f"wrote {OUT.relative_to(ROOT)} ({sheet.width}x{sheet.height})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
