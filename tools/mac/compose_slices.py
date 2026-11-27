#!/usr/bin/env python3
"""Build sliced on/off showcase images from a matched pair of frames.

Two outputs per pair:

* `-split.jpg`  a 50/50 slice: left half OFF, right half ON, one seam, labels.
* `-wipe.gif`   a sweeping divider that reveals the ON frame over the OFF one.

The inputs must be the same frame under two settings (the RT and FX A/B dumps
are), otherwise the seam shows motion instead of the effect.

Usage:
    tools/mac/compose_slices.py --before off.bmp --after on.bmp \
        --out docs/screenshots/rt-slice --label-before "RT OFF" --label-after "RT ON"
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

FONT_CANDIDATES = (
    "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
    "/System/Library/Fonts/HelveticaNeue.ttc",
)


def load_font(size: int):
    for path in FONT_CANDIDATES:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def prepare(path: str, crop: str | None, lift: float, size: tuple[int, int]) -> Image.Image:
    img = Image.open(path).convert("RGB")
    if crop:
        x, y, w, h = (int(v) for v in crop.split(","))
        img = img.crop((x, y, x + w, y + h))
    if lift > 0:
        a = np.asarray(img).astype(np.float32) / 255.0
        img = Image.fromarray((np.power(a, 1.0 / lift) * 255.0).astype(np.uint8))
    if img.size != size:
        img = img.resize(size, Image.LANCZOS)
    return img


def label(draw: ImageDraw.ImageDraw, x: int, y: int, text: str, font, anchor_right=False):
    pad = 10
    box = draw.textbbox((0, 0), text, font=font)
    w, h = box[2] - box[0], box[3] - box[1]
    if anchor_right:
        x -= w + 2 * pad
    draw.rectangle([x, y, x + w + 2 * pad, y + h + 2 * pad], fill=(8, 10, 14))
    draw.text((x + pad, y + pad - box[1]), text, fill=(240, 244, 250), font=font)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--before", required=True)
    ap.add_argument("--after", required=True)
    ap.add_argument("--out", required=True, help="output prefix, e.g. docs/screenshots/rt-slice")
    ap.add_argument("--label-before", default="OFF")
    ap.add_argument("--label-after", default="ON")
    ap.add_argument("--crop", default=None, help="x,y,w,h in source pixels")
    ap.add_argument("--lift", type=float, default=0.0, help="display gamma lift (1.5 for pre-scale frames)")
    ap.add_argument("--width", type=int, default=1920)
    ap.add_argument("--height", type=int, default=1080)
    ap.add_argument("--gif-width", type=int, default=960)
    ap.add_argument("--gif-frames", type=int, default=26)
    ap.add_argument("--gif-colors", type=int, default=0,
                    help="quantize the GIF to this many colours (0 keeps RGB)")
    ap.add_argument("--loupe", action="store_true",
                    help="add a magnified inset around the seam")
    args = ap.parse_args()

    size = (args.width, args.height)
    before = prepare(args.before, args.crop, args.lift, size)
    after = prepare(args.after, args.crop, args.lift, size)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)

    # 50/50 slice with one seam.
    split = before.copy()
    split.paste(after.crop((args.width // 2, 0, args.width, args.height)),
                (args.width // 2, 0))
    d = ImageDraw.Draw(split)
    d.rectangle([args.width // 2 - 1, 0, args.width // 2 + 1, args.height], fill=(245, 248, 252))
    font = load_font(30)
    label(d, 24, 20, args.label_before, font)
    label(d, args.width - 24, 20, args.label_after, font, anchor_right=True)
    if args.loupe:
        lw = min(220, args.width // 5)
        lh = min(140, args.height // 4)
        cx, cy = args.width // 2, args.height // 2
        box = (cx - lw // 2, cy - lh // 2, cx + lw // 2, cy + lh // 2)
        inset = split.crop(box).resize((lw * 2, lh * 2), Image.LANCZOS)
        ix = args.width - inset.width - 24
        iy = args.height - inset.height - 24
        d.rectangle([ix - 3, iy - 3, ix + inset.width + 3, iy + inset.height + 3],
                    fill=(245, 248, 252))
        split.paste(inset, (ix, iy))
        label(d, ix + 6, iy + 6, "2x SEAM", load_font(16))
    split.save(f"{out}-split.jpg", quality=92)

    # Sweeping divider; ping-pong so the GIF loops without a jump.
    gw, gh = args.gif_width, max(2, int(args.gif_width * args.height / args.width))
    small_before = np.asarray(before.resize((gw, gh), Image.LANCZOS))
    small_after = np.asarray(after.resize((gw, gh), Image.LANCZOS))
    steps = [i / (args.gif_frames // 2) for i in range(args.gif_frames // 2 + 1)]
    steps = steps + steps[-2::-1]
    frames = []
    gif_font = load_font(max(14, gw // 42))
    for f in steps:
        x = max(1, int(gw * f))
        frame = small_before.copy()
        frame[:, x:] = small_after[:, x:]
        img = Image.fromarray(frame)
        fd = ImageDraw.Draw(img)
        fd.rectangle([x - 1, 0, x + 1, gh], fill=(245, 248, 252))
        label(fd, 12, 10, args.label_before, gif_font)
        label(fd, gw - 12, 10, args.label_after, gif_font, anchor_right=True)
        frames.append(img)
    if args.gif_colors > 0:
        palette = frames[len(frames) // 2].quantize(colors=args.gif_colors,
                                                    method=Image.MEDIANCUT)
        frames = [f.quantize(palette=palette, dither=Image.FLOYDSTEINBERG) for f in frames]
    frames[0].save(f"{out}-wipe.gif", save_all=True, append_images=frames[1:],
                   duration=110, loop=0, optimize=True)
    print(f"wrote {out}-split.jpg and {out}-wipe.gif ({len(frames)} frames)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
