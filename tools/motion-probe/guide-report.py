# SPDX-License-Identifier: MIT
"""Measure an armed stereo guide snapshot, optionally within one source-grid rectangle."""
import argparse
import json
from pathlib import Path

import numpy as np


def measure(eye, directory, roi):
    info = eye.get("guide")
    if not info or not info.get("file"):
        raise ValueError(f"{eye['eye']} eye has no readable guide capture")
    if not info["previousPair"] or info["pair"] != info["previousPair"] + 1:
        raise ValueError(f"{eye['eye']} eye has no consecutive history")
    guide = np.load(directory / info["file"], mmap_mode="r", allow_pickle=False)
    w, h = eye["colourSource"]
    if guide.shape != (h, w, 4) or guide.dtype != np.dtype("<f2"):
        raise ValueError("unexpected guide grid or format")
    if roi:
        x, y, rw, rh = roi
        if x < 0 or y < 0 or min(rw, rh) <= 0 or x + rw > w or y + rh > h:
            raise ValueError("rectangle outside render grid")
        guide = guide[y:y+rh, x:x+rw]
    dx, dy, error, flags = np.moveaxis(guide, 2, 0)
    if not np.isfinite(guide).all():
        raise ValueError("nonfinite guide")
    depth = error >= 0
    foreground = flags >= 2
    result = dict(eye=eye["eye"], previousPair=info["previousPair"], pair=info["pair"],
                  previousJitter=info["previousJitterPx"], jitter=info["jitterPx"], pixels=depth.size)
    for name, mask in (("camera", depth), ("world", depth & ~foreground), ("excludedForeground", depth & foreground)):
        n = int(np.count_nonzero(mask))
        group = dict(pixels=n, coverage=n/depth.size)
        if n:
            group["fixedMAE"] = float(np.mean(flags[mask].astype("f4") - 2*foreground[mask], dtype="f8")*255)
            group["warpedMAE"] = float(np.mean(error[mask], dtype="f8")*255)
            group["meanMotionPx"] = float(np.mean(np.hypot(dx[mask].astype("f4"), dy[mask].astype("f4")), dtype="f8"))
        result[name] = group
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("metadata", type=Path, help="snapshots/depth/<stamp>.json")
    parser.add_argument("--roi", nargs=4, type=int, metavar=("X","Y","W","H"))
    args = parser.parse_args()
    data = json.loads(args.metadata.read_text(encoding="utf-8-sig"))
    results = [measure(eye, args.metadata.parent.parent, args.roi) for eye in data["eyes"]]
    if [r["eye"] for r in results] != ["left", "right"] or results[0]["pair"] != results[1]["pair"]:
        raise ValueError("incomplete or mismatched stereo pair")
    print(json.dumps(results, indent=2, allow_nan=False))
