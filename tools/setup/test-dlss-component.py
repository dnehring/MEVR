# SPDX-License-Identifier: MIT
"""Exercise the extracted DLSS package on temporary trilogy installations with isolated AppData."""

import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import time


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def exercise(package, fake_exe, work):
    game = work / "Mass Effect Legendary Edition"
    win64 = game / "Game/ME1/Binaries/Win64"
    win64.mkdir(parents=True)
    shutil.copyfile(fake_exe, win64 / "MassEffect1.exe")
    (win64 / "bink2w64.dll").write_bytes(b"another ASI loader")
    (win64 / "bink2w64_original.dll").write_bytes(b"original")
    biogame = game / "Game/ME1/BioGame"
    biogame.mkdir()
    (biogame / "PCConsoleTOC.bin").write_bytes(struct.pack("<5I", 0x3AB70C13, 0, 1, 0, 0))
    local = work / "Local/MEVR"
    local.mkdir(parents=True)
    settings = local / "settings.ini"
    settings.write_bytes(b"[Stereo.LE1]\r\ndlssSr=0\r\n")
    original_settings = digest(settings)
    payload = package / "payload"
    component = payload / "dlss"
    asi = win64 / "ASI"
    host = asi / "LE1MEVR.asi"
    menu = asi / "menu/main.rml"
    dll = asi / "ngx/nvngx_dlss.dll"
    manifest = asi / "MEVR-install.json"
    output = work / "setup.log"

    def run(*args, success=True):
        output.unlink(missing_ok=True)
        invocation = [package / "MEVR-Setup.exe", *args, "--game", game, "--out", output]
        result = subprocess.run(invocation, env=dict(os.environ, LOCALAPPDATA=str(local.parent)),
                                timeout=120, creationflags=subprocess.CREATE_NO_WINDOW, check=False)
        log = output.read_text(encoding="utf-8-sig") if output.exists() else ""
        if (result.returncode == 0) != success:
            raise RuntimeError(f"Setup {args} returned {result.returncode}\n{log}")
        return log

    def check_variant(enabled):
        selected = component if enabled else payload
        assert digest(host) == digest(selected / "LE1MEVR.asi")
        assert digest(menu) == digest((selected if enabled else payload / "menu") / "main.rml")
        assert json.loads(manifest.read_bytes()).get("dlss", False) == enabled
        if enabled:
            assert digest(dll) == digest(component / "nvngx_dlss.dll")

    install = ("--install", "--no-bodies", "--no-settings")
    run(*install)
    check_variant(False)
    assert not dll.exists()
    print("PASS fresh install defaults to the ordinary renderer")

    dll.parent.mkdir()
    dll.write_bytes(b"pre-existing local runtime")
    run(*install, "--dlss")
    check_variant(True)
    assert "dlss-full-eye" in menu.read_text(encoding="utf-8")
    assert not (local / "ngx").exists()
    print("PASS opt-in installs the matching host, menu and game-local runtime")

    def verify_restart(exe, key):
        title = f"MEVR {key} restart test {work.name}"
        with subprocess.Popen([exe, "--test-restart-window", title],
                              creationflags=subprocess.CREATE_NO_WINDOW) as original:
            try:
                find = ctypes.windll.user32.FindWindowW
                find.argtypes = [ctypes.c_wchar_p, ctypes.c_wchar_p]
                find.restype = ctypes.c_void_p
                end = time.monotonic() + 5
                window = find("STATIC", title)
                while not window and time.monotonic() < end:
                    time.sleep(0.05)
                    window = find("STATIC", title)
                assert window, "Rebuild mevr-fake-game with --test-restart-window support"
                run("--restart-game", "--for", key, "--wait-pid", "0", "--game-window", str(window), success=False)
                assert original.poll() is None
                log = run("--restart-game", "--for", key, "--wait-pid", str(original.pid), "--game-window", str(window))
                assert original.wait(5) == 0 and "started (pid " in log
            finally:
                if original.poll() is None:
                    original.terminate()

    verify_restart(win64 / "MassEffect1.exe", "LE1")
    for path in (host, menu, dll):
        path.write_bytes(b"damaged")
    run("--repair")
    check_variant(True)
    run("--apply-update")
    check_variant(True)
    assert digest(settings) == original_settings
    print("PASS repair and update preserve the selection and the player's settings")

    # A legacy release still has a valid core payload. Its installer input lacks the optional files.
    legacy = work / "legacy-payload"
    legacy.mkdir()
    for name in ("bink2w64.dll", "LE1MEVR.asi"):
        shutil.copyfile(payload / name, legacy / name)
    (legacy / "fonts").mkdir()
    (legacy / "menu").mkdir()
    before = digest(manifest)
    log = run(*install, "--payload", legacy, success=False)
    assert "complete DLSS-enabled setup package" in log
    assert digest(manifest) == before
    check_variant(True)
    print("PASS incomplete update is rejected before changing the installation")

    # Mimic a switch interrupted after recording the choice, before replacing the host and menu.
    state = json.loads(manifest.read_bytes())
    state.update(dlss=False, dlssChangePending=True)
    manifest.write_text(json.dumps(state), encoding="utf-8")
    run("--repair")
    check_variant(False)
    assert dll.read_bytes() == b"pre-existing local runtime"
    run(*install, "--dlss")
    check_variant(True)
    print("PASS repair finishes an interrupted component switch")

    run(*install, "--no-dlss")
    check_variant(False)
    assert dll.read_bytes() == b"pre-existing local runtime"
    run(*install, "--dlss")
    run("--uninstall")
    assert dll.read_bytes() == b"pre-existing local runtime" and not host.exists()
    assert digest(settings) == original_settings
    dll.unlink()
    run(*install, "--dlss")
    check_variant(True)
    run("--uninstall")
    assert not dll.exists() and not menu.exists() and not host.exists()
    print("PASS deselection and uninstall restore prior files and remove newly installed files")

    for number in (2, 3):
        key = f"LE{number}"
        name = f"{key}MEVR.asi"
        if not (payload / name).exists():
            continue
        sequel = game / f"Game/ME{number}/Binaries/Win64"
        sequel.mkdir(parents=True)
        for bink in ("bink2w64.dll", "bink2w64_original.dll"):
            shutil.copyfile(win64 / bink, sequel / bink)
        exe = sequel / f"MassEffect{number}.exe"
        shutil.copyfile(fake_exe, exe)
        run(*install, "--for", key)
        binary, runtime = sequel / "ASI" / name, sequel / "ASI/ngx/nvngx_dlss.dll"
        assert digest(binary) == digest(payload / name) and not runtime.exists()
        run("--install-dlss-component", "--for", key)
        assert digest(binary) == digest(component / name) and digest(runtime) == digest(component / runtime.name)
        verify_restart(exe, key)
        binary.unlink()
        runtime.unlink()
        run("--repair", "--for", key)
        assert digest(binary) == digest(component / name) and digest(runtime) == digest(component / runtime.name)
        run("--apply-update", "--for", key)
        assert digest(sequel / "ASI/menu/main.rml") == digest(component / "main.rml")
        run(*install, "--for", key, "--no-dlss")
        assert digest(binary) == digest(payload / name) and not runtime.exists()
        run(*install, "--for", key, "--dlss")
        assert digest(binary) == digest(component / name)
        run("--uninstall", "--for", key)
        assert not binary.exists() and not runtime.exists()
        print(f"PASS {key} component-only install, restart, repair, update, deselection and uninstall")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="extracted release containing MEVR-Setup.exe")
    parser.add_argument("fake_exe", type=Path, help="MassEffect1.exe from the mevr-fake-game target")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="mevr-dlss-setup-") as temporary:
        exercise(args.package.resolve(), args.fake_exe.resolve(), Path(temporary))
