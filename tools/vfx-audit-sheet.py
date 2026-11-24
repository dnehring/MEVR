# SPDX-License-Identifier: MIT
"""Contact sheets of a power VFX audit (tools/power-vfx-audit.ps1): per power, each frozen moment's two eyes side by side,
downscaled, with the moment written on each row, so a whole cast reads as one picture. The sheets are game imagery: they stay
in the run's folder (never commit them).

    python tools/vfx-audit-sheet.py <audit folder> [--width 560] [--crop x0,y0,x1,y1] [--power Throw]

--crop takes fractions of the eye image (0..1), the same for both eyes (default: the whole eye).
Writes <audit folder>/sheet-<power>.png and prints their paths.
"""
import argparse
import pathlib
import re
import sys

from PIL import Image, ImageDraw


def rows_of(audit_md: pathlib.Path):
    power = None
    out = {}
    for line in audit_md.read_text(encoding="utf-8-sig").splitlines():
        m = re.match(r"^## (.+?)(?::.*)?$", line)
        if m:
            power = m.group(1).strip()
            continue
        m = re.match(r"^\| ([\d.]+) s \| (\S+) \| (\S+) \|$", line)
        if m and power:
            out.setdefault(power, []).append((m.group(1), m.group(2), m.group(3)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--width", type=int, default=560, help="each eye's width in the sheet")
    ap.add_argument("--crop", default="", help="x0,y0,x1,y1 as fractions of the eye image")
    ap.add_argument("--power", default="", help="only this power (letters compared)")
    a = ap.parse_args()
    folder = pathlib.Path(a.folder)
    crop = [float(v) for v in a.crop.split(",")] if a.crop else [0.0, 0.0, 1.0, 1.0]
    rows = rows_of(folder / "audit.md")
    want = re.sub(r"[^a-z0-9]", "", a.power.lower())
    for power, moments in rows.items():
        key = re.sub(r"[^a-z0-9]", "", power.lower())
        if want and want not in key:
            continue
        tiles = []
        for at, left, right in moments:
            pair = []
            for path in (left, right):
                p = pathlib.Path(path)
                if not p.exists():
                    pair.append(None)
                    continue
                im = Image.open(p).convert("RGB")
                w, h = im.size
                im = im.crop((int(crop[0] * w), int(crop[1] * h), int(crop[2] * w), int(crop[3] * h)))
                scale = a.width / im.size[0]
                pair.append(im.resize((a.width, max(1, int(im.size[1] * scale))), Image.LANCZOS))
            tiles.append((at, pair))
        if not tiles:
            continue
        th = max((p.size[1] for _, pair in tiles for p in pair if p is not None), default=a.width)
        sheet = Image.new("RGB", (2 * a.width + 6, len(tiles) * (th + 4)), (20, 20, 20))
        draw = ImageDraw.Draw(sheet)
        for r, (at, pair) in enumerate(tiles):
            y = r * (th + 4)
            for c, im in enumerate(pair):
                if im is not None:
                    sheet.paste(im, (c * (a.width + 6), y))
            draw.rectangle((0, y, 150, y + 26), fill=(0, 0, 0))
            draw.text((6, y + 6), f"{power} {at} s  L | R", fill=(255, 255, 0))
        out = folder / f"sheet-{key}.png"
        sheet.save(out)
        print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
