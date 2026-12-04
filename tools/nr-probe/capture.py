# SPDX-License-Identifier: MIT
"""Check a stereo NR input capture and pass its six source-grid planes to mevr-nr-transport."""
import argparse
import json
from pathlib import Path
import struct
import subprocess

import numpy as np
from PIL import Image


def read_eye(folder, stamp, eye, index):
    name = ("left", "right")[index]
    if eye["eye"] != name:
        raise ValueError(f"expected {name} eye")
    prefix = f"{stamp}-{name}"
    guide = eye.get("guide") or {}
    if not guide.get("previousPair") or guide["pair"] != guide["previousPair"] + 1:
        raise ValueError(f"{name} eye lacks a consecutive captured motion guide")
    if guide["jitterPx"] != [0, 0] or guide["previousJitterPx"] != [0, 0] or guide["dlssSr"]:
        raise ValueError("this reference capture requires unjittered source colour and SR off")
    if (eye["sourceColourFile"], eye["motionFile"], guide["file"]) != (
            prefix + "-source.png", prefix + ".mevrmotion", prefix + "-guide.npy"):
        raise ValueError(f"mismatched {name} attachments")
    w, h = eye["colourSource"]
    path = folder / eye["motionFile"]
    with path.open("rb") as stream:
        magic, width, height, eye_id, pid, epoch, frame = struct.unpack("<8s4I2Q", stream.read(40))
    if (magic, width, height, eye_id) != (b"MEVRMV01", w, h, index) or path.stat().st_size != 120 + 8*w*h:
        raise ValueError("invalid motion snapshot header or length")
    depth, luma = np.memmap(path, dtype="<f4", mode="r", offset=120, shape=(2, h, w))
    if not np.isfinite(depth).all() or depth.min() < 0 or depth.max() > 1:
        raise ValueError(f"invalid {name} device depth")
    with Image.open(folder / eye["sourceColourFile"]) as image:
        if image.size != (w, h):
            raise ValueError("source colour and depth grids differ")
        rgba = np.array(image.convert("RGBA"))
    # The motion snapshot stores luma from exactly these source texels. This also catches
    # same-sized eye swaps, wrong frames and accidental post-upscale/HUD screenshots.
    y = rgba[:, :, :3].astype("f4") @ np.array([.2126, .7152, .0722], dtype="f4")
    if not np.isfinite(luma).all() or np.max(np.abs(y/255 - luma)) > 2e-6:
        raise ValueError(f"colour does not reproduce {name} motion snapshot luma")
    field = np.load(folder / guide["file"], mmap_mode="r", allow_pickle=False)
    if field.shape != (h, w, 4) or field.dtype != np.dtype("<f2") or not np.isfinite(field).all():
        raise ValueError("invalid temporal guide")
    motion = np.ascontiguousarray(field[:, :, :2])
    return (w, h, pid, epoch, frame, guide["pair"]), (rgba, depth, motion)


def run(receipt, transport):
    data = json.loads(receipt.read_text(encoding="utf-8-sig"))
    if data["errors"] or data["stamp"] != receipt.stem or len(data["eyes"]) != 2:
        raise ValueError("incomplete depth receipt")
    eyes = [read_eye(receipt.parent.parent, receipt.stem, eye, i) for i, eye in enumerate(data["eyes"])]
    state = eyes[0][0]
    if state != eyes[1][0]:
        raise ValueError("eyes belong to different render pairs, epochs, processes or grids")
    print(f"{receipt.stem}: matching stereo colour, depth and camera motion, pair {state[-1]}", flush=True)
    with subprocess.Popen([transport], stdin=subprocess.PIPE) as process:
        try:
            with process.stdin as stream:
                stream.write(struct.pack("<2I", *state[:2]))
                for _, planes in eyes:
                    for plane in planes:
                        stream.write(memoryview(plane).cast("B"))
        except BrokenPipeError:
            if process.wait():
                raise SystemExit(process.returncode)
            raise
        if process.wait():
            raise SystemExit(process.returncode)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("receipt", type=Path, help="snapshots/depth/<stamp>.json")
    parser.add_argument("transport", type=Path, help="built mevr-nr-transport.exe")
    args = parser.parse_args()
    run(args.receipt, args.transport.resolve())
