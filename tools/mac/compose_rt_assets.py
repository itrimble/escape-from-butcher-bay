#!/usr/bin/env python3
"""Compose README ray-tracing figures from a capture_rt_showcase run.

The A/B frames are the presenter's pre-scale images: `*_rt_off` is the same
frame re-rendered with the ray-traced visibility term forced to lit, and
`*_rt_on` is the normal composite. They are pre-CAS/pre-gamma, so a display
gamma lift (the presenter's 1/1.5) is applied here for presentation; both
sides get exactly the same treatment.

Usage:
    tools/mac/compose_rt_assets.py --run /tmp/efbb-rt-abmax-... --frame 18 \
        --crop 0,520,640,400 --out-prefix docs/screenshots/raytracing
"""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

DISPLAY_GAMMA = 1.5


def lift(img: Image.Image) -> Image.Image:
    a = np.asarray(img.convert("RGB")).astype(np.float32) / 255.0
    return Image.fromarray((np.power(a, 1.0 / DISPLAY_GAMMA) * 255.0).astype(np.uint8))


def load_mask(path: Path, size) -> np.ndarray:
    """RT visibility mask upsampled to `size`; 1 = lit, 0 = occluded."""
    return np.asarray(Image.open(path).convert("L").resize(size, Image.LANCZOS)).astype(np.float32) / 255.0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", required=True)
    ap.add_argument("--frame", type=int, default=18)
    ap.add_argument("--crop", default="0,540,520,340", help="x,y,w,h in 1920x1080 A/B space")
    ap.add_argument("--out-prefix", default="docs/screenshots/raytracing")
    ap.add_argument("--zoom", type=int, default=2)
    ap.add_argument("--strength", type=float, default=1.0,
                    help="RECOMP_RT_SHADOW_STRENGTH used for the capture, for labels")
    args = ap.parse_args()

    run = Path(args.run)
    snaps = run / "snaps"
    tag = f"snap_{args.frame:03d}"

    off = lift(Image.open(snaps / f"{tag}_rt_off.bmp"))
    on = lift(Image.open(snaps / f"{tag}_rt_on.bmp"))
    mask = load_mask(snaps / f"{tag}_mask.pgm", on.size)

    out = Path(args.out_prefix)
    out.parent.mkdir(parents=True, exist_ok=True)

    # Full-frame A/B.
    off.save(f"{out}-before.jpg", quality=90)
    on.save(f"{out}-after.jpg", quality=90)

    # Detail pair: before | after, labelled, at 2x.
    x, y, w, h = (int(v) for v in args.crop.split(","))
    box = (x, y, x + w, y + h)
    pa, pb = off.crop(box), on.crop(box)
    gap = 12
    panel = Image.new("RGB", (w * 2 + gap, h), (10, 13, 17))
    panel.paste(pa, (0, 0))
    panel.paste(pb, (w + gap, 0))
    panel = panel.resize((panel.width * args.zoom, panel.height * args.zoom), Image.LANCZOS)
    draw = ImageDraw.Draw(panel)
    try:
        font = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                                  15 * args.zoom)
    except OSError:
        font = ImageFont.load_default()
    for i, label in enumerate(("RT BYPASSED", f"RT COMPOSITED (strength {args.strength:.1f})")):
        lx = i * (w + gap) * args.zoom + 8 * args.zoom
        ly = 7 * args.zoom
        tw = draw.textbbox((0, 0), label, font=font)[2]
        draw.rectangle([lx - 4 * args.zoom, ly - 2 * args.zoom,
                        lx + tw + 4 * args.zoom, ly + 19 * args.zoom], fill=(8, 10, 14))
        draw.text((lx, ly), label, fill=(240, 244, 250), font=font)
    panel.save(f"{out}-before-after-detail.jpg", quality=92)

    # The same crop's amplified difference, which is what the pass actually adds.
    delta = np.abs(np.asarray(pb).astype(np.float32) - np.asarray(pa).astype(np.float32)).mean(axis=2)
    heat = Image.fromarray(np.clip(delta * 8.0, 0, 255).astype(np.uint8)).convert("RGB")
    heat = heat.resize((w * args.zoom, h * args.zoom), Image.LANCZOS)
    hd = ImageDraw.Draw(heat)
    hd.rectangle([0, 0, 210, 30], fill=(8, 10, 14))
    hd.text((8, 5), "8x RT DELTA", fill=(240, 244, 250), font=font)
    heat.save(f"{out}-delta.jpg", quality=92)

    # RT shadow mask over the real 4K composite.
    full = Image.open(snaps / f"{tag}.bmp").convert("RGB")
    fmask = load_mask(snaps / f"{tag}_mask.pgm", full.size)
    base = np.asarray(full).astype(np.float32)
    occ = (1.0 - fmask)[..., None]
    tint = np.array([255.0, 42.0, 38.0], dtype=np.float32)
    overlay = np.clip(base * (1.0 - occ * 0.55) + tint * occ * 0.55, 0, 255).astype(np.uint8)
    Image.fromarray(overlay).resize((1920, 1080), Image.LANCZOS).save(
        f"{out}-shadow-mask.jpg", quality=90)

    # Two-frame toggle on the detail crop, so the eye sees the shadow term land.
    big = (w * args.zoom, h * args.zoom)
    small = (pa.resize(big, Image.LANCZOS), pb.resize(big, Image.LANCZOS))
    small[0].save(f"{out}-toggle.gif", save_all=True, append_images=[small[1]],
                  duration=[1200, 1200], loop=0, optimize=True)

    summary = {
        "run": str(run),
        "frame": tag,
        "crop": [x, y, w, h],
        "lifted_mean_delta": round(float(delta.mean()), 3),
        "lifted_p99_delta": round(float(np.percentile(delta, 99)), 3),
        "occluded_pct": round(float((fmask < 0.25).mean() * 100.0), 2),
    }
    Path(f"{out}-summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
