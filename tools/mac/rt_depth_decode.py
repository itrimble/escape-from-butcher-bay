#!/usr/bin/env python3
"""Decode EFBB_RT_TRACE_DIAG=2's lossless float-depth PGM mask."""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image


def decode_depth_mask(path: Path) -> np.ndarray:
    with Image.open(path) as image:
        raw = np.asarray(image.convert("L"), dtype=np.uint8).copy()
    if raw.ndim != 2 or raw.shape[1] % 4:
        raise ValueError("depth mask width must be divisible by four")
    return raw.reshape(raw.shape[0], raw.shape[1] // 4, 4).view("<f4").reshape(
        raw.shape[0], raw.shape[1] // 4)


def describe_depth(depth: np.ndarray) -> dict:
    finite = depth[np.isfinite(depth)]
    if not finite.size:
        return {"samples": int(depth.size), "finite": 0}
    return {
        "samples": int(depth.size),
        "finite": int(finite.size),
        "min": float(np.min(finite)),
        "max": float(np.max(finite)),
        "percentiles": [float(x) for x in np.percentile(finite, [1, 25, 50, 75, 99])],
        "at_or_above_0992_pct": float(np.mean(finite >= 0.992) * 100.0),
        "exact_one_pct": float(np.mean(finite == 1.0) * 100.0),
        "unique_values": int(np.unique(finite).size),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mask", type=Path)
    args = parser.parse_args()
    print(json.dumps(describe_depth(decode_depth_mask(args.mask)), indent=2))


if __name__ == "__main__":
    main()
