# SPDX-License-Identifier: MIT
"""Build the LE2 release patch from the stock and reviewed Firewalker mission cooks."""
import argparse
import ctypes
from ctypes import wintypes
import hashlib
from pathlib import Path
import tempfile

STOCK = "9ae65ee2921c8be34441e7c816a96c44cc3158a52c5ddcf1e11dcd879290de32"
COCKPIT = "05fd618aa716a5c3e5f4ca33aab92cbc1cdf1cbb98f7159887e1cf68811ef10f"


TERMINAL = "5832bc0a9bb74590826704a11acfe7d671ad5dd11104a9ece0657f5930931ed0"


class DeltaInput(ctypes.Structure):
    _fields_ = [("data", ctypes.c_void_p), ("size", ctypes.c_size_t), ("editable", wintypes.BOOL)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stock", type=Path)
    parser.add_argument("cockpit", type=Path)
    parser.add_argument("terminal", type=Path)
    parser.add_argument("--output", type=Path, default=Path("build/hammerhead"))
    args = parser.parse_args()
    for path, expected in ((args.stock, STOCK), (args.cockpit, COCKPIT), (args.terminal, TERMINAL)):
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            parser.error(f"Unexpected mission SHA-256 for {path}")

    lib = ctypes.WinDLL("msdelta", use_last_error=True)
    path_type = wintypes.LPCWSTR
    flag = ctypes.c_int64
    lib.CreateDeltaW.argtypes = [flag, flag, flag, path_type, path_type, path_type, path_type,
                                 DeltaInput, ctypes.POINTER(wintypes.FILETIME), wintypes.UINT, path_type]
    lib.ApplyDeltaW.argtypes = [flag, path_type, path_type, path_type]
    args.output.mkdir(parents=True, exist_ok=True)
    # The second patch uses the fitted mission as its base, including when Setup
    # adopts an already-fitted local cockpit that lacks the terminal pose file.
    for source, target, expected, name in ((args.stock, args.cockpit, COCKPIT, "Firewalker.delta"),
                                           (args.cockpit, args.terminal, TERMINAL, "Terminal.delta")):
        with tempfile.TemporaryDirectory(dir=args.output) as tmp:
            patch = Path(tmp) / name
            restored = Path(tmp) / "result"
            timestamp = wintypes.FILETIME()
            if not lib.CreateDeltaW(1, 0, 0, str(source), str(target), None, None, DeltaInput(),
                                    ctypes.byref(timestamp), 0, str(patch)):
                raise ctypes.WinError(ctypes.get_last_error())
            if not lib.ApplyDeltaW(0, str(source), str(patch), str(restored)):
                raise ctypes.WinError(ctypes.get_last_error())
            if hashlib.sha256(restored.read_bytes()).hexdigest() != expected:
                raise ValueError(f"{name} did not reproduce the reviewed asset")
            patch.replace(args.output / name)
        print(f"{name}: {hashlib.sha256((args.output / name).read_bytes()).hexdigest()}")



if __name__ == "__main__":
    main()
