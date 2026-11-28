# SPDX-License-Identifier: MIT
"""Contact sheets of a power VFX audit (tools/power-vfx-audit.ps1): per power, each frozen moment's two eyes side by side,
downscaled, with the moment written on each row, so a whole cast reads as one picture. The sheets are game imagery: they stay
in the run's folder (never commit them).

    python tools/vfx-audit-sheet.py <audit folder> [--width 560] [--crop x0,y0,x1,y1] [--power Throw]

--crop takes fractions of the eye image (0..1), the same for both eyes (default: the whole eye).
Writes <audit folder>/sheet-<power>.png and prints their paths.

--numbers (research/76 section 14, the cast's motion on the drawn body): per power and moment, from each snapshot's JSON, how far
each drawn hand is from its controller's grip (`mod.armIk.hands.*.fromGripM`), the drawn chest in the drawn head's frame
(`chestInHead`, units), whether the base pose was applied (`mod.bodyBase`) and arm IK's status; also to <folder>/numbers.txt.
"""
import argparse
import json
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


def numbers(rows, want):
    """One line per frozen moment from the snapshot's JSON (the left eye's PNG without -left.png)."""
    lines = []
    for power, moments in rows.items():
        key = re.sub(r"[^a-z0-9]", "", power.lower())
        if want and want not in key:
            continue
        lines.append(f"== {power}: moment, left/right hand from its grip (m), chest in the head (units), base pose, arm IK")
        for at, left, _ in moments:
            path = pathlib.Path(re.sub(r"-left\.png$", ".json", left))
            try:
                snap = json.loads(path.read_text(encoding="utf-8-sig"))
            except (OSError, ValueError):
                lines.append(f"   {at} s: no snapshot JSON ({path.name})")
                continue
            mod = snap.get("mod") or {}
            arm = mod.get("armIk") or {}
            hands = arm.get("hands") or {}
            base = mod.get("bodyBase") or {}

            def grip(side):
                h = hands.get(side) or {}
                v = h.get("fromGripM")
                return "-" if v is None else f"{v:.2f}"

            chest = hands.get("chestInHead")
            chest_text = "-" if not chest else "(" + ", ".join(f"{c:.1f}" for c in chest) + ")"
            applied = "applied" if base.get("applied") else "NOT applied"
            lines.append(f"   {at} s: hands {grip('left')} / {grip('right')}, chest {chest_text}, base {applied} ({base.get('why', '?')}), "
                         f"arm IK: {str(arm.get('status', '?'))[:70]}")
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--width", type=int, default=560, help="each eye's width in the sheet")
    ap.add_argument("--crop", default="", help="x0,y0,x1,y1 as fractions of the eye image")
    ap.add_argument("--power", default="", help="only this power (letters compared)")
    ap.add_argument("--numbers", action="store_true", help="the drawn body's numbers per moment from the snapshots' JSON")
    a = ap.parse_args()
    folder = pathlib.Path(a.folder)
    crop = [float(v) for v in a.crop.split(",")] if a.crop else [0.0, 0.0, 1.0, 1.0]
    rows = rows_of(folder / "audit.md")
    want = re.sub(r"[^a-z0-9]", "", a.power.lower())
    if a.numbers:
        lines = numbers(rows, want)
        (folder / "numbers.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
        print("\n".join(lines))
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
