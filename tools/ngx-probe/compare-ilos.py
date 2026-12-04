# SPDX-License-Identifier: MIT
"""Compare three returned-pose Ilos snapshots. Requires Pillow and NumPy."""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


def world_images(receipt, mode):
    shot = json.loads(receipt.read_text(encoding="utf-8"))
    eyes = {eye["eye"]: eye for eye in shot["eyes"]}
    if shot["errors"] or set(eyes) != {"left", "right"}:
        raise ValueError(f"{receipt} has an incomplete eye pair")
    if mode:
        depth = json.loads((receipt.parent / "depth" / receipt.name).read_text(encoding="utf-8"))
        guides = [eye["guide"] for eye in depth["eyes"]]
        if (depth["errors"] or len(guides) != 2 or guides[0]["pair"] != guides[1]["pair"]
                or any(g["dlssSr"] != mode or g["previousPair"] + 1 != g["pair"] for g in guides)):
            raise ValueError(f"{receipt} has no consecutive stereo SR pair in mode {mode}")
    images = []
    for name in ("left", "right"):
        with Image.open(receipt.parent / eyes[name]["worldFile"]) as image:
            images.append(image.convert("RGB"))
    return images


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("fsr", "full", "fixed"):
        parser.add_argument(name, type=Path, help=f"top-level {name} snapshot receipt")
    parser.add_argument("--out", type=Path, required=True, help="output PNG with 1:1 ground crops")
    args = parser.parse_args()
    figure = Image.new("RGB", (930, 922), (24, 26, 28))
    draw = ImageDraw.Draw(figure)
    try:
        font = ImageFont.truetype("segoeui.ttf", 18)
    except OSError:
        font = ImageFont.load_default()
    size = None
    for mode, (receipt, title) in enumerate(((args.fsr, "FSR 1"), (args.full, "Full-eye DLSS SR"),
                                             (args.fixed, "Fixed-foveated DLSS SR"))):
        left = mode * 310
        draw.text((left + 8, 5), title, font=font)
        for e, image in enumerate(world_images(receipt, mode)):
            if size is None:
                size = image.size
            if image.size != size:
                raise ValueError("Rendered eye dimensions differ across the comparison")
            w, h = image.size
            top = 38 + e * 434
            cx, cy = round(w * (.37 if e else .63)), round(h * .56)
            rect = (cx - 150, cy - 88, cx + 150, cy + 88)
            crop = image.crop(rect)
            figure.paste(image.resize((230, 234), Image.Resampling.LANCZOS), (left + 38, top))
            draw.rectangle((left + 38 + rect[0]*230/w, top + rect[1]*234/h,
                            left + 38 + rect[2]*230/w, top + rect[3]*234/h), outline=(255, 176, 74))
            figure.paste(crop, (left + 5, top + 239))
            eye = ("left", "right")[e]
            draw.text((left + 5, top + 3), eye[0].upper(), font=font)
            luma = np.asarray(crop, dtype=float) @ [.2126, .7152, .0722]
            contrast = (np.abs(np.diff(luma, axis=0)).mean() + np.abs(np.diff(luma, axis=1)).mean()) / 2
            print(f"{receipt.stem} {title} {eye}: mean luma {luma.mean():.3f}, adjacent delta {contrast:.3f}")
    figure.save(args.out, format="PNG")


if __name__ == "__main__":
    main()
