# SPDX-License-Identifier: MIT
"""Export a timed MP4 from one or more direct stereo SR walking recordings."""
import argparse
import csv
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


def read_csv(path):
    with path.open(newline="") as handle:
        return list(csv.DictReader(handle))


class Recording:
    def __init__(self, directory):
        self.name = directory.name
        eyes = read_csv(directory / "eyes.csv")
        if [e["eye"] for e in eyes] != ["0", "1"] or any(e["format"] != "28" for e in eyes):
            raise ValueError(f"{directory}: expected two RGBA8 eyes")
        self.width, self.height = int(eyes[0]["width"]), int(eyes[0]["height"])
        self.source = tuple(int(eyes[0][key]) for key in ("sourceWidth", "sourceHeight"))
        if eyes[1]["width"] != eyes[0]["width"] or eyes[1]["height"] != eyes[0]["height"]:
            raise ValueError(f"{directory}: eye sizes disagree")
        frames = read_csv(directory / "frames.csv")
        self.times = np.array([float(f["elapsedMs"]) for f in frames])
        pairs = np.array([int(f["renderPair"]) for f in frames])
        if len(frames) < 2 or np.any(np.diff(self.times) <= 0) or np.any(np.diff(pairs) <= 0):
            raise ValueError(f"{directory}: missing or unordered stereo pairs")
        raw = np.memmap(directory / "eyes.raw", mode="r", dtype="u1")
        self.data = raw.reshape(len(frames), 2, self.height, self.width, 4)
        for eye in range(2):
            samples = self.data[::8, eye, ::16, ::16, :3]
            if np.max(np.ptp(samples.astype(np.int16), axis=0)) < 5:
                raise ValueError(f"{directory}: eye {eye} looks frozen")

    def at(self, milliseconds, eye):
        # Hold the most recent actual pair until its successor was sampled.
        index = max(0, int(np.searchsorted(self.times, milliseconds, side="right")) - 1)
        return Image.fromarray(self.data[index, eye, :, :, :3])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("captures", type=Path, nargs="+")
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--eye", choices=("left", "right", "both"), default="both")
    parser.add_argument("--match-view", action="store_true",
                        help="match centre field of view across different eye resolutions with identical FOVs")
    args = parser.parse_args()
    clips = [Recording(path) for path in args.captures]
    eyes = [0, 1] if args.eye == "both" else [int(args.eye == "right")]
    w, h = clips[0].width, clips[0].height
    if any((clip.width, clip.height) != (w, h) for clip in clips):
        raise ValueError("incompatible crop sizes")
    largest = [max(c.source[k] for c in clips) for k in (0, 1)]
    rectangles = []
    for clip in clips:
        cw = round(w*clip.source[0]/largest[0]) if args.match_view else w
        ch = round(h*clip.source[1]/largest[1]) if args.match_view else h
        x, y = (w-cw)//2, (h-ch)//2
        rectangles.append((x,y,x+cw,y+ch))
    canvas = Image.new("RGB", (w*len(clips), (h+32)*len(eyes)), "#17191b")
    draw = ImageDraw.Draw(canvas)
    font = ImageFont.load_default(size=20)
    for col, clip in enumerate(clips):
        for row, eye in enumerate(eyes):
            draw.text((col*w+10,row*(h+32)+3), f"{clip.name}  /  {['left','right'][eye]} eye",
                      font=font, fill="white")
    cmd = [args.ffmpeg,"-v","error","-n","-f","rawvideo","-pix_fmt","rgb24","-s",
           f"{canvas.width}x{canvas.height}","-framerate","20","-i","-","-an","-c:v","libx264",
           "-preset","veryfast","-crf","12","-pix_fmt","yuv420p","-movflags","+faststart",str(args.output)]
    with subprocess.Popen(cmd,stdin=subprocess.PIPE) as proc:
        for ms in range(0, int(min(c.times[-1] for c in clips))+1, 50):
            for col, clip in enumerate(clips):
                for row, eye in enumerate(eyes):
                    image = clip.at(ms,eye)
                    if args.match_view:
                        image = image.crop(rectangles[col]).resize((w,h),Image.Resampling.LANCZOS)
                    canvas.paste(image,(col*w,row*(h+32)+32))
            proc.stdin.write(canvas.tobytes())
        proc.stdin.close()
        if proc.wait():
            raise RuntimeError("ffmpeg encoding failed")


if __name__ == "__main__":
    main()
