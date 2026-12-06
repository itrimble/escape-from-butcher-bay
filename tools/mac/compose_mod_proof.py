#!/usr/bin/env python3
"""Compose labelled before/after proof images for a mod code hook.

Takes two engine captures (BMP from RECOMP_FB_DUMP / RECOMP_FB_DUMP_FLIPS,
or any Pillow-readable image), writes the two frames as PNG, and writes a
side-by-side comparison labelled Before / After with the pixel-diff metric.

Usage:
    tools/mac/compose_mod_proof.py --before base.bmp --after mod.bmp \
        --outdir pipeline/mod-phase2 \
        --before-label "BEFORE - mod disabled" \
        --after-label "AFTER - dutch-angle camera roll"
"""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

DIFF_THRESHOLD = 8       # per-channel; below this is capture noise
LABEL_HEIGHT = 44
METRIC_HEIGHT = 34
GAP = 4


def load_rgb(path: Path) -> Image.Image:
    image = Image.open(path)
    if image.mode != "RGB":
        image = image.convert("RGB")
    return image


def font(size: int):
    for candidate in ("/System/Library/Fonts/Supplemental/Arial.ttf",
                      "/System/Library/Fonts/Helvetica.ttc",
                      "/System/Library/Fonts/SFNS.ttf"):
        try:
            return ImageFont.truetype(candidate, size)
        except OSError:
            continue
    return ImageFont.load_default()


def metrics(before: Image.Image, after: Image.Image) -> dict:
    a = np.asarray(before, dtype=np.int16)
    b = np.asarray(after, dtype=np.int16)
    if a.shape != b.shape:
        raise SystemExit("frame sizes differ: %s vs %s" % (a.shape, b.shape))
    delta = np.abs(a - b)
    changed = (delta.max(axis=2) > DIFF_THRESHOLD)
    mse = float(np.mean(delta.astype(np.float64) ** 2))
    psnr = float("inf") if mse == 0 else 10.0 * np.log10((255.0 ** 2) / mse)
    return {
        "width": int(a.shape[1]),
        "height": int(a.shape[0]),
        "pixels": int(a.shape[0] * a.shape[1]),
        "changed_pixels": int(changed.sum()),
        "changed_percent": round(float(changed.mean() * 100.0), 4),
        "mean_abs_diff": round(float(delta.mean()), 4),
        "max_abs_diff": int(delta.max()),
        "mse": round(mse, 4),
        "psnr_db": round(psnr, 4) if np.isfinite(psnr) else None,
        "diff_threshold": DIFF_THRESHOLD,
        "before_mean_rgb": [round(float(v), 3) for v in a.reshape(-1, 3).mean(axis=0)],
        "after_mean_rgb": [round(float(v), 3) for v in b.reshape(-1, 3).mean(axis=0)],
    }


def panel(image: Image.Image, label: str) -> Image.Image:
    width = image.width
    out = Image.new("RGB", (width, LABEL_HEIGHT + image.height), (12, 12, 12))
    out.paste(image, (0, LABEL_HEIGHT))
    draw = ImageDraw.Draw(out)
    draw.text((12, 10), label, fill=(240, 240, 240), font=font(24))
    draw.line((0, LABEL_HEIGHT - 1, width, LABEL_HEIGHT - 1),
              fill=(90, 90, 90), width=1)
    return out


def compose(before: Image.Image, after: Image.Image, label_b: str, label_a: str,
            data: dict) -> Image.Image:
    left = panel(before, label_b)
    right = panel(after, label_a)
    width = left.width + GAP + right.width
    height = max(left.height, right.height) + METRIC_HEIGHT
    out = Image.new("RGB", (width, height), (12, 12, 12))
    out.paste(left, (0, 0))
    out.paste(right, (left.width + GAP, 0))
    draw = ImageDraw.Draw(out)
    draw.line((0, height - METRIC_HEIGHT, width, height - METRIC_HEIGHT),
              fill=(90, 90, 90), width=1)
    text = ("pixel diff %.2f%% (%d of %d px, per-channel > %d)   "
            "mean abs diff %.2f   PSNR %s dB"
            % (data["changed_percent"], data["changed_pixels"], data["pixels"],
               data["diff_threshold"], data["mean_abs_diff"],
               ("%.2f" % data["psnr_db"]) if data["psnr_db"] is not None else "inf"))
    draw.text((12, height - METRIC_HEIGHT + 7), text,
              fill=(230, 230, 230), font=font(17))
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--before", required=True, type=Path)
    ap.add_argument("--after", required=True, type=Path)
    ap.add_argument("--outdir", required=True, type=Path)
    ap.add_argument("--before-label", default="BEFORE - mod disabled")
    ap.add_argument("--after-label", default="AFTER - mod enabled")
    args = ap.parse_args()

    before = load_rgb(args.before)
    after = load_rgb(args.after)
    data = metrics(before, after)
    args.outdir.mkdir(parents=True, exist_ok=True)

    before.save(args.outdir / "before.png")
    after.save(args.outdir / "after.png")
    compose(before, after, args.before_label, args.after_label, data) \
        .save(args.outdir / "comparison.png")
    data["before_source"] = str(args.before)
    data["after_source"] = str(args.after)
    (args.outdir / "metrics.json").write_text(json.dumps(data, indent=2) + "\n")

    print("before:    %s" % (args.outdir / "before.png"))
    print("after:     %s" % (args.outdir / "after.png"))
    print("comparison:%s" % (args.outdir / "comparison.png"))
    print("diff: %.2f%% (%d/%d px), mean abs diff %.2f, PSNR %s dB"
          % (data["changed_percent"], data["changed_pixels"], data["pixels"],
             data["mean_abs_diff"],
             ("%.2f" % data["psnr_db"]) if data["psnr_db"] is not None else "inf"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
