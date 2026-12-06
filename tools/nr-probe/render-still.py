# SPDX-License-Identifier: MIT
"""Render one offline SDR eye using the pinned dlssnr-pytorch full-eye reference."""
import argparse
import configparser
import hashlib
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
from time import perf_counter

# Eager reference arithmetic on CUDA, including on Windows hosts without Triton.
os.environ["DLSSNR_COMPILE"] = "0"
os.environ["DLSSNR_TRITON"] = "0"
import numpy as np
import torch
from PIL import Image
from dlssnr.io import Controls, frame_to_tensor, tensor_to_frame
from dlssnr.model import NRNet
from dlssnr.weights import Weights


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


@torch.inference_mode()
def render(args, output):
    weights = Weights.load(args.weights)
    with Image.open(args.source) as src:
        pixels = np.array(src.convert("RGB"))
    h, w = pixels.shape[:2]
    net = NRNet(weights, w, h).to("cuda").eval()
    if net.network != "ht":
        raise ValueError("expected the original HT weights")
    original = frame_to_tensor(pixels, "cuda", net.network)
    # For a non-aligned input, re-pad each pass from the actual output rectangle.
    def indices(n, padded):
        ix = torch.arange(padded, device="cuda")
        return torch.where(ix < n, ix, 2*n-ix-2).clamp(0, n-1)
    rows = indices(h, net.padding.height)
    cols = indices(w, net.padding.width)
    model_input = original.half().float()
    if args.neutral_sweep:
        # compose() in dlssnr/layers/pre_post.py applies intensity <= 1 as a
        # linear interpolation of the input and the clamped full-strength edit.
        # Do this before converting to FP16 or quantizing any comparison PNG.
        neutral = Controls(intensity=1.0, style=0, local_tone=1.0, local_structure=1.0,
                           skin_structure=-1.0, auto_mask=True)
        outputs = net.run(model_input, neutral)
        full = outputs[len(net.plan)-1][:, :, :h, :w]
        if not torch.isfinite(full).all().item():
            raise ValueError("non-finite neutral output")
        base = model_input[:, :, :h, :w]
        files = {}
        for percent in args.intensities:
            intensity = percent / 100.0
            result = (base + intensity * (full - base)).half().float()
            path = output / f"neutral-{percent}.png"
            Image.fromarray(tensor_to_frame(result, w, h)).save(path)
            files[path.name] = sha(path)
        receipt = dict(source=args.source.name, source_sha256=sha(args.source),
                       weights_sha256=sha(args.weights), network=net.network,
                       backend="mauri870/dlssnr-pytorch", width=w, height=h,
                       gpu=torch.cuda.get_device_name(), torch=torch.__version__, passes=1,
                       network_controls=vars(neutral), intensities=[percent / 100 for percent in args.intensities],
                       sdr_blend=1.0, temporal_history=False, files=files)
        (output / "receipt.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")
        print(f"{args.source.name}: neutral single-pass intensity sweep complete", flush=True)
        return
    ini = configparser.ConfigParser()
    with args.preset.open(encoding="utf-8-sig") as f:
        ini.read_file(f)
    cfg = ini["CheekyFoveatedDLSS"]
    if not (cfg.getboolean("NrEnabled") and cfg.getint("NrPreset") == 1
            and not cfg.getboolean("NrFoveated") and cfg.getfloat("NrWorkingScale") == 1
            and cfg.getint("NrPasses") == 3 and cfg.getboolean("NrPass2SameAsPass1")
            and cfg.getboolean("NrPass3SameAsPass1")):
        raise ValueError("expected the original, three identical full-resolution passes")
    controls = Controls(intensity=cfg.getfloat("NrIntensity"), style=cfg.getint("NrStyle"),
                        local_tone=cfg.getfloat("NrLocalToneStrength"),
                        local_structure=cfg.getfloat("NrLocalStructureStrength"),
                        skin_structure=cfg.getfloat("NrSkinStructureStrength"),
                        auto_mask=cfg.getboolean("NrAutomaticMask"))
    timings = []
    for p in range(1, 4):
        start = perf_counter()
        outputs = net.run(model_input, controls)
        result = outputs[len(net.plan)-1][:, :, :h, :w].half().float()
        if not torch.isfinite(result).all().item():
            raise ValueError("non-finite output")
        timings.append(perf_counter()-start)
        # Store the unamplified result so users can see what the model contributed.
        rgb = tensor_to_frame(result, w, h)
        Image.fromarray(rgb).save(output / f"pass-{p}.png")
        print(f"{args.source.name}: pass {p}/3 ({timings[-1]:.1f} s)", flush=True)
        if p < 3:
            model_input = result.index_select(2, rows).index_select(3, cols).contiguous()
        del outputs
    factor = cfg.getfloat("NrHdrTransferStrength") * cfg.getfloat("NrColorStrength")
    base = original[:, :, :h, :w]
    mixed = base + factor * (result - base)
    clipped = ((mixed < 0) | (mixed > 1)).any(dim=1).float().mean().item()
    final = tensor_to_frame(mixed, w, h)
    Image.fromarray(final).save(output / "near-maximum.png")
    receipt = dict(source=args.source.name, source_sha256=sha(args.source), weights_sha256=sha(args.weights),
                   preset_sha256=sha(args.preset), backend="mauri870/dlssnr-pytorch", network=net.network,
                   width=w, height=h, gpu=torch.cuda.get_device_name(), torch=torch.__version__,
                   controls=vars(controls), pass_seconds=timings, sdr_blend=factor,
                   clipped_pixel_fraction=clipped, temporal_history=False,
                   final_sha256=sha(output / "near-maximum.png"))
    (output / "receipt.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("weights", "source", "output"):
        parser.add_argument(arg, type=Path)
    parser.add_argument("--preset", type=Path, default=Path(__file__).with_name("squadmate-upper-bound.ini"))
    parser.add_argument("--neutral-sweep", action="store_true",
                        help="use neutral single-pass settings at 25, 50 and 100 percent intensity")
    parser.add_argument("--intensities", nargs="+", type=int, choices=range(101), default=None,
                        metavar="PERCENT", help="override the strengths in the neutral single-pass sweep")
    args = parser.parse_args()
    if args.intensities is not None and not args.neutral_sweep:
        parser.error("--intensities requires --neutral-sweep")
    args.intensities = list(dict.fromkeys(args.intensities)) if args.intensities is not None else [25, 50, 100]
    if args.output.exists():
        parser.error("output directory already exists")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=args.output.parent) as stage:
        eye = Path(stage) / "eye"
        eye.mkdir()
        render(args, eye)
        eye.rename(args.output)
