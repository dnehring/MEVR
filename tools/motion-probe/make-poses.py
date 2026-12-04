# SPDX-License-Identifier: MIT
"""Write the Ilos fixed poses and continuous head and pistol sweeps used in research/116."""
import argparse
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from mevrrec import FRAME, HEADER, MAGIC


def write_pose(path, head_x, right_hand_x, head_swing=0.0, hand_swing=0.0):
    orientation = (0.0, 0.0, 0.0, 1.0)
    left_hand = (*orientation, -0.22, -0.32, -0.45)
    left_fov = tuple(map(math.radians, (-54, 40, 44, -55)))
    right_fov = tuple(map(math.radians, (-40, 54, 44, -55)))
    hand_flags = (1 << 4) | (1 << 5)  # valid grip and aim, no buttons pressed
    analog = (0.0, 0.0, 0.0, 0.0)
    with path.open("wb") as stream:
        stream.write(HEADER.pack(MAGIC, 1, HEADER.size, FRAME.size, 0, 0))
        for tick in range(180):
            wave = math.sin(tick * 2 * math.pi / 180)
            x = head_x + head_swing * wave
            right_hand = (*orientation, right_hand_x + hand_swing * wave, -0.20, -0.43)
            stream.write(FRAME.pack(
                round(tick * 1e9 / 90), 3,
                *orientation, x - 0.032, 0.0, 0.0, *left_fov,
                *orientation, x + 0.032, 0.0, 0.0, *right_fov,
                hand_flags, *analog, *left_hand, *left_hand,
                hand_flags, *analog, *right_hand, *right_hand,
            ))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="output directory for base, lean and move .mevrrec files")
    directory = parser.parse_args().directory
    directory.mkdir(parents=True, exist_ok=True)
    for name, head, hand in (("base", 0.0, 0.18), ("lean", 0.09, 0.18), ("move", 0.09, -0.12)):
        write_pose(directory / f"{name}.mevrrec", head, hand)
    write_pose(directory / "sweep-hand.mevrrec", 0.09, 0.03, hand_swing=0.15)
    write_pose(directory / "sweep-head.mevrrec", 0.045, 0.18, head_swing=0.045)
