#!/usr/bin/env python3
"""Compose the strict-Hor+ 16:10 before/after proof.

The engine dumps the guest's 640x480 (4:3) framebuffer.  A strict Hor+ build
renders that buffer anamorphically at the display aspect, so the proof canvas
is the display: 768x480 at 16:10.

  before  the unmodified 4:3 frame, centred with black pillarbox bars
  after   the modded frame stretched horizontally by 1.2 (the same stretch the
          presenter applies), which restores square pixels and the HUD's
          original proportions inside the centred 4:3 safe area

Usage:
    tools/mac/compose_ws_proof.py --before base.bmp --after mod.bmp \
        --outdir pipeline/mod-widescreen-horplus --aspect 1.6
"""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

DIFF_THRESHOLD = 8
LABEL_HEIGHT = 44
METRIC_HEIGHT = 34
GAP = 4


def font(size):
    for candidate in ("/System/Library/Fonts/Supplemental/Arial.ttf",
                      "/System/Library/Fonts/Helvetica.ttc",
                      "/System/Library/Fonts/SFNS.ttf"):
        try:
            return ImageFont.truetype(candidate, size)
        except OSError:
            continue
    return ImageFont.load_default()


def load_rgb(path):
    image = Image.open(path)
    if image.mode != "RGB":
        image = image.convert("RGB")
    return image


def display_canvas(image, aspect, stretch, pillarbox):
    width = int(round(image.height * aspect))
    height = image.height
    if stretch:
        return image.resize((width, height), Image.LANCZOS)
    canvas = Image.new("RGB", (width, height), (0, 0, 0))
    x = (width - image.width) // 2 if pillarbox else 0
    canvas.paste(image, (x, 0))
    return canvas


def bright_hud_bbox(image):
    """Rough anchor for the light HUD caption in the lower quarter.

    The caption is the brightest large text region in that band; the probe is
    only used to compare its placement and width, not to classify pixels.
    """
    a = np.asarray(image, dtype=np.int16)
    h, w, _ = a.shape
    band = a[int(h * 0.72):, :, :]
    luma = band.mean(axis=2)
    mask = luma > 80
    # Ignore isolated sparkle: keep rows/columns with a few lit pixels.
    rows = np.where(mask.sum(axis=1) >= 4)[0]
    cols = np.where(mask.sum(axis=0) >= 4)[0]
    if not len(rows) or not len(cols):
        return None
    return {
        "x0": int(cols[0]),
        "x1": int(cols[-1]),
        "y0": int(rows[0] + int(h * 0.72)),
        "y1": int(rows[-1] + int(h * 0.72)),
    }


def metrics(before, after):
    a = np.asarray(before, dtype=np.int16)
    b = np.asarray(after, dtype=np.int16)
    if a.shape != b.shape:
        raise SystemExit("frame sizes differ: %s vs %s" % (a.shape, b.shape))
    delta = np.abs(a - b)
    changed = delta.max(axis=2) > DIFF_THRESHOLD
    mse = float(np.mean(delta.astype(np.float64) ** 2))
    psnr = float("inf") if mse == 0 else 10.0 * np.log10((255.0 ** 2) / mse)
    w = a.shape[1]
    bar = (w - 640) // 2
    central = changed[:, bar:bar + 640]
    left = changed[:, :bar]
    right = changed[:, bar + 640:]
    data = {
        "canvas_width": int(w),
        "canvas_height": int(a.shape[0]),
        "display_aspect": round(w / a.shape[0], 5),
        "changed_pixels": int(changed.sum()),
        "changed_percent": round(float(changed.mean() * 100.0), 4),
        "mean_abs_diff": round(float(delta.mean()), 4),
        "max_abs_diff": int(delta.max()),
        "mse": round(mse, 4),
        "psnr_db": round(psnr, 4) if np.isfinite(psnr) else None,
        "diff_threshold": DIFF_THRESHOLD,
        "central_4x3_changed_percent": round(float(central.mean() * 100.0), 4),
        "left_band_changed_percent": round(float(left.mean() * 100.0), 4)
        if left.size else 0.0,
        "right_band_changed_percent": round(float(right.mean() * 100.0), 4)
        if right.size else 0.0,
        "before_pillarbox_px": int(bar),
        "after_stretch_x": round(w / 640.0, 5),
        "before_mean_rgb": [round(float(v), 3) for v in a.reshape(-1, 3).mean(axis=0)],
        "after_mean_rgb": [round(float(v), 3) for v in b.reshape(-1, 3).mean(axis=0)],
    }
    hb = bright_hud_bbox(before)
    ha = bright_hud_bbox(after)
    data["hud_probe"] = {"before": hb, "after": ha}
    if hb and ha:
        data["hud_probe"]["y_delta"] = int(ha["y0"] - hb["y0"])
        data["hud_probe"]["width_delta"] = int((ha["x1"] - ha["x0"]) -
                                               (hb["x1"] - hb["x0"]))
    return data


def panel(image, label):
    width = image.width
    out = Image.new("RGB", (width, LABEL_HEIGHT + image.height), (12, 12, 12))
    out.paste(image, (0, LABEL_HEIGHT))
    draw = ImageDraw.Draw(out)
    draw.text((12, 10), label, fill=(240, 240, 240), font=font(24))
    draw.line((0, LABEL_HEIGHT - 1, width, LABEL_HEIGHT - 1),
              fill=(90, 90, 90), width=1)
    return out


def compose(before, after, label_b, label_a, data):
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
    text = ("diff %.2f%%   central 4:3 %.2f%%   side bands %.1f%% / %.1f%%   "
            "PSNR %s dB"
            % (data["changed_percent"], data["central_4x3_changed_percent"],
               data["left_band_changed_percent"],
               data["right_band_changed_percent"],
               ("%.2f" % data["psnr_db"]) if data["psnr_db"] is not None else "inf"))
    draw.text((12, height - METRIC_HEIGHT + 7), text,
              fill=(230, 230, 230), font=font(17))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--before", required=True, type=Path)
    ap.add_argument("--after", required=True, type=Path)
    ap.add_argument("--outdir", required=True, type=Path)
    ap.add_argument("--aspect", type=float, default=1.6)
    ap.add_argument("--before-label", default="BEFORE - 4:3 original")
    ap.add_argument("--after-label", default="AFTER - strict Hor+ 16:10")
    args = ap.parse_args()

    before = display_canvas(load_rgb(args.before), args.aspect, False, True)
    after = display_canvas(load_rgb(args.after), args.aspect, True, False)
    data = metrics(before, after)
    data["target_aspect"] = args.aspect
    data["before_source"] = str(args.before)
    data["after_source"] = str(args.after)

    args.outdir.mkdir(parents=True, exist_ok=True)
    before.save(args.outdir / "before.png")
    after.save(args.outdir / "after.png")
    compose(before, after, args.before_label, args.after_label, data) \
        .save(args.outdir / "comparison.png")
    (args.outdir / "metrics.json").write_text(json.dumps(data, indent=2) + "\n")

    print("before:    %s" % (args.outdir / "before.png"))
    print("after:     %s" % (args.outdir / "after.png"))
    print("comparison:%s" % (args.outdir / "comparison.png"))
    print("diff %.2f%%, central %.2f%%, sides %.1f/%.1f%%, HUD y-delta %s"
          % (data["changed_percent"], data["central_4x3_changed_percent"],
             data["left_band_changed_percent"], data["right_band_changed_percent"],
             data.get("hud_probe", {}).get("y_delta", "?")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
