# SPDX-License-Identifier: MIT
"""Build the LE2 release patches from the stock and reviewed Firewalker mission cooks.

Firewalker.delta: stock -> the v055 cockpit; Terminal.delta: the v055 cockpit -> the terminal pose clip; Scope.delta: the v055
cockpit -> v056 (the gun-camera scope rows); Screen.delta: v056 -> v058 (the taller digital screen, its bezel and its light on the cabin, tools/hammerhead/scope; v057 was never released).
Setup applies them in that order from whichever of stock, v055 and v056 it finds. `--scope-only <v055> <v056>` makes
Scope.delta alone, `--screen-only <v056> <v058>` Screen.delta alone."""
import argparse
import ctypes
from ctypes import wintypes
import hashlib
from pathlib import Path
import tempfile

STOCK = "9ae65ee2921c8be34441e7c816a96c44cc3158a52c5ddcf1e11dcd879290de32"
COCKPIT = "05fd618aa716a5c3e5f4ca33aab92cbc1cdf1cbb98f7159887e1cf68811ef10f"


TERMINAL = "5832bc0a9bb74590826704a11acfe7d671ad5dd11104a9ece0657f5930931ed0"
SCOPED = "10225b39d9d06e495e87546c5ef183128594266d76b8342855019fd356e4ffca"
SCREEN = "997ce422c974857b782fb5342d4fee4ea234174275f1cf672ba97a548d052a0d"


class DeltaInput(ctypes.Structure):
    _fields_ = [("data", ctypes.c_void_p), ("size", ctypes.c_size_t), ("editable", wintypes.BOOL)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", type=Path, nargs="+",
                        help="<stock> <cockpit> <terminal> [<scoped> [<screen>]], with --scope-only <cockpit> <scoped>, with --screen-only <scoped> <screen>")
    parser.add_argument("--scope-only", action="store_true")
    parser.add_argument("--screen-only", action="store_true")
    parser.add_argument("--output", type=Path, default=Path("build/hammerhead"))
    args = parser.parse_args()
    only = args.scope_only or args.screen_only
    names = ("cockpit", "scoped") if args.scope_only else ("scoped", "screen") if args.screen_only else ("stock", "cockpit", "terminal", "scoped", "screen")
    if not (len(names) - (0 if only else 2) <= len(args.paths) <= len(names)):
        parser.error("expected " + " ".join(f"<{n}>" for n in names))
    given = dict(zip(names, args.paths))
    expected_of = {"stock": STOCK, "cockpit": COCKPIT, "terminal": TERMINAL, "scoped": SCOPED, "screen": SCREEN}
    for name, path in given.items():
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected_of[name]:
            parser.error(f"Unexpected SHA-256 for {name} {path}")

    lib = ctypes.WinDLL("msdelta", use_last_error=True)
    path_type = wintypes.LPCWSTR
    flag = ctypes.c_int64
    lib.CreateDeltaW.argtypes = [flag, flag, flag, path_type, path_type, path_type, path_type,
                                 DeltaInput, ctypes.POINTER(wintypes.FILETIME), wintypes.UINT, path_type]
    lib.ApplyDeltaW.argtypes = [flag, path_type, path_type, path_type]
    args.output.mkdir(parents=True, exist_ok=True)
    # The second patch uses the fitted mission as its base, including when Setup
    # adopts an already-fitted local cockpit that lacks the terminal pose file.
    pairs = []
    if "stock" in given:
        pairs += [(given["stock"], given["cockpit"], COCKPIT, "Firewalker.delta"),
                  (given["cockpit"], given["terminal"], TERMINAL, "Terminal.delta")]
    if "scoped" in given and "cockpit" in given:
        pairs.append((given["cockpit"], given["scoped"], SCOPED, "Scope.delta"))
    if "screen" in given:
        pairs.append((given["scoped"], given["screen"], SCREEN, "Screen.delta"))
    for source, target, expected, name in pairs:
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
