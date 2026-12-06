# SPDX-License-Identifier: MIT
"""Build Liara's upper lashes on the three measured UV rows of the ME1 cards."""
import argparse
import json
from pathlib import Path

import cv2
import numpy as np
from PIL import Image
from scipy.interpolate import PchipInterpolator

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("surface", "atlas", "recipe", "output"):
        parser.add_argument(field, type=Path)
    args = parser.parse_args()
    mesh = json.loads(args.surface.read_text())
    recipe = json.loads(args.recipe.read_text())
    # Each column follows the attached root, middle and free edge.
    columns = np.asarray(recipe["columns"], dtype=np.intp)
    uv = np.array([v["uv"] for v in mesh["vertices"]])[columns]
    position = np.array([v["position"] for v in mesh["vertices"]])[columns]
    if not set(columns.flat) <= set(np.ravel(mesh["sections"][recipe["section"]]["triangles"])):
        raise ValueError("Measured lash rows do not match the target mesh section")
    arc = np.r_[0., np.cumsum(np.linalg.norm(np.diff(position[:,0],axis=0),axis=1))]
    arc /= arc[-1]
    offsets = []
    for s, rows, xyz in zip(arc, uv, position):
        gain = .29 + .57 * s
        for row, fraction in ((1,.34),(2,1.)):
            delta = (xyz[row] - xyz[0]) * gain
            delta[1] = -delta[1] + .17 * s**1.5 * fraction  # magnitude toward outer corner
            delta[2] += .15 * np.sin(np.pi * s / 1.6) * fraction
            offsets.append([*rows[row], *delta])


    with Image.open(args.atlas) as image:
        atlas = np.array(image.convert("RGBA"))
    size = atlas.shape[0]
    if atlas.shape[1] != size or size % 2:
        raise ValueError("Expected an even square two-band lash atlas")
    scale = 4
    field = np.zeros((size*scale//2, size*scale), dtype=np.uint8)
    rows = [PchipInterpolator(arc, uv[:,i], axis=0) for i in range(3)]
    rng = np.random.default_rng(recipe["seed"])
    def strand(start, reach, sweep, width):
        t = np.linspace(0,1,36)
        s = np.clip(start + sweep*t**1.45, 0, 1)
        u = (reach*t)[:,None]
        base, middle, tip = (curve(s) for curve in rows)
        control = 2*middle - (base+tip)/2
        line = (1-u)**2*base + 2*u*(1-u)*control + u**2*tip
        line *= size*scale
        direction = np.gradient(line,axis=0)
        norm = np.linalg.norm(direction,axis=1,keepdims=True)
        side = direction[:,::-1]*np.array([-1,1])/np.maximum(norm,.001)
        edge = side*(width*(1-t)**.78*scale/2)[:,None]
        outline = np.vstack([line+edge,(line-edge)[::-1]]).round().astype(np.int32)
        cv2.fillPoly(field,[outline],255,lineType=cv2.LINE_AA)

    for center in np.linspace(.012,.976,33):
        center += rng.uniform(-.005,.005)
        long = np.clip(.63+.28*center+rng.uniform(-.1,.10), .5, .98)
        sweep = .003+.030*center
        strand(center,long,sweep,5.6+rng.uniform(-.4,1.))
        strand(center-.008,long*rng.uniform(.58,.88),sweep+.008,3.8)
    upper = cv2.resize(field,(size,size//2),interpolation=cv2.INTER_AREA)
    atlas[:size//2,:,:3] = upper[:,:,None]
    args.output.mkdir(parents=True, exist_ok=False)
    np.savetxt(args.output / "lash-offsets.txt", offsets, fmt="%.8f")
    Image.fromarray(atlas).save(args.output / "lash.png")


if __name__ == '__main__':
    main()
