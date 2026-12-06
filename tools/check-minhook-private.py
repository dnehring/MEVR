# SPDX-License-Identifier: MIT
"""Checks that core/Hook's private MinHook (mevr-minhook-private) exports only renamed names.

The library is MinHook compiled again with src/core/MinHookPrivate.h force-included. A name the header misses would be
defined by both it and mevr-minhook (Halcyon's instance); the linker may then quietly bind one instance's code to the
other's state. This reads the archive's first linker member (the symbol table of a COFF .lib) and fails on any
external name that is not a compiler or runtime name and lacks the mevr_private_ prefix.

Usage: check-minhook-private.py <mevr-minhook-private.lib>
"""
import struct
import sys

PREFIX = "mevr_private_"
# Names the compiler itself emits into every object (constants, security cookies, string literals...).
COMPILER = ("__real@", "__xmm@", "__ymm@", "__security", "??_C@", "__chkstk", "_fltused", "__imp_", "__guard")


def symbols(path):
    data = open(path, "rb").read()
    if not data.startswith(b"!<arch>\n"):
        raise SystemExit(f"{path}: not a COFF archive")
    header = data[8:8 + 60]
    if header[:16].rstrip() != b"/":
        raise SystemExit(f"{path}: no linker member")
    size = int(header[48:58])
    body = data[8 + 60:8 + 60 + size]
    count = struct.unpack(">I", body[:4])[0]
    names = body[4 + 4 * count:].split(b"\0")[:count]
    return [n.decode("ascii", "replace") for n in names]


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    names = symbols(sys.argv[1])
    bad = sorted({n for n in names if not n.startswith(PREFIX) and not n.startswith(COMPILER)})
    if not names:
        print("no symbols found")
        return 1
    if bad:
        print("names MinHookPrivate.h does not rename (add a #define for each):")
        for n in bad:
            print("  " + n)
        return 1
    print(f"ok: {len(names)} symbols, all renamed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
