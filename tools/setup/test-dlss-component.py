# SPDX-License-Identifier: MIT
"""Exercise MEVR Setup's DLSS component on temporary trilogy installations with isolated AppData.

Since 0.5.5 DLSS is a content pack: MEVR-DLSS.zip (the plugin MEVR-DLSS.dll and NVIDIA's nvngx_dlss.dll) in its own release
dlss-<N>, pinned by the main release's payload/downloads.json and installed in ASI/ngx beside the ordinary host. This test
copies an extracted release, pins a DLSS archive in the copy (the real one with --dlss-zip, else a stand-in: Setup only
moves and verifies the files) and serves it from a local server, then checks every path Setup takes.
"""

import argparse
import ctypes
import hashlib
import http.server
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import threading
import time
import zipfile

TAG = "dlss-1"
ARCHIVE = "MEVR-DLSS.zip"
FILES = ("MEVR-DLSS.dll", "nvngx_dlss.dll")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def stand_in_archive(path):
    with zipfile.ZipFile(path, "w") as zipped:
        zipped.writestr("MEVR-DLSS.dll", b"MZ stand-in DLSS plugin")
        zipped.writestr("nvngx_dlss.dll", b"MZ stand-in NVIDIA runtime")
        zipped.writestr("NVIDIA-RTX-SDK.txt", b"licence")


def exercise(source, fake_exe, work, server_url, routes, requests, dlss_zip):
    # The release copy with this archive pinned (the main release's own pin, when it has one, is another archive).
    package = work / "release"
    shutil.copytree(source, package)
    payload = package / "payload"
    assert not (payload / "dlss").exists(), "The main release must not contain the DLSS plugin"
    assert not any(payload.glob("dlss*.json")), "0.5.2's DLSS list must be gone"
    archive = work / ARCHIVE
    if dlss_zip:
        shutil.copyfile(dlss_zip, archive)
    else:
        stand_in_archive(archive)
    downloads = json.loads((payload / "downloads.json").read_bytes())
    downloads["dlss"] = {"tag": TAG, "name": ARCHIVE, "size": archive.stat().st_size, "sha256": digest(archive)}
    (payload / "downloads.json").write_text(json.dumps(downloads, indent=2), encoding="utf-8")
    extracted = work / "dlss-files"
    with zipfile.ZipFile(archive) as zipped:
        assert set(FILES) <= set(zipped.namelist()), zipped.namelist()
        zipped.extractall(extracted)
    url = f"/github.com/dnehring/MEVR/releases/download/{TAG}/{ARCHIVE}"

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
    asi = win64 / "ASI"
    host = asi / "LE1MEVR.asi"
    menu = asi / "menu/main.rml"
    ngx = asi / "ngx"
    dll, plugin = ngx / "nvngx_dlss.dll", ngx / "MEVR-DLSS.dll"
    manifest = asi / "MEVR-install.json"
    output = work / "setup.log"

    def run(*args, success=True, setup=package):
        output.unlink(missing_ok=True)
        invocation = [setup / "MEVR-Setup.exe", *args, "--game", game, "--out", output, "--test-server", server_url]
        result = subprocess.run(invocation, env=dict(os.environ, LOCALAPPDATA=str(local.parent)),
                                timeout=120, creationflags=subprocess.CREATE_NO_WINDOW, check=False)
        log = output.read_text(encoding="utf-8-sig") if output.exists() else ""
        if (result.returncode == 0) != success:
            raise RuntimeError(f"Setup {args} returned {result.returncode}\n{log}")
        return log

    def check_variant(enabled, win=win64, name="LE1MEVR.asi"):
        # The ordinary host and menu either way: DLSS is the plugin beside them.
        here = win / "ASI"
        assert digest(here / name) == digest(payload / name)
        assert digest(here / "menu/main.rml") == digest(payload / "menu/main.rml")
        record = json.loads((here / "MEVR-install.json").read_bytes())
        assert record.get("dlss", False) == enabled
        add_ons = {a["id"]: a for a in record.get("addOns", [])}
        assert "dlss-runtime" not in add_ons and "dlss-renderer" not in add_ons, add_ons
        if enabled:
            for f in FILES:
                assert digest(here / "ngx" / f) == digest(extracted / f), f
            assert add_ons["dlss"] == {"id": "dlss", "tag": TAG, "name": ARCHIVE, "sha256": downloads["dlss"]["sha256"]}, add_ons
        else:
            assert "dlss" not in add_ons, add_ons
            assert not (here / "ngx/MEVR-DLSS.dll").exists()
        assert digest(here / "downloads.json") == digest(payload / "downloads.json")

    install = ("--install", "--no-bodies", "--no-settings")
    run(*install)
    check_variant(False)
    assert not dll.exists() and not requests
    print("PASS fresh install is the ordinary host without the DLSS plugin")

    ngx.mkdir()
    dll.write_bytes(b"pre-existing local runtime")
    before = digest(manifest)
    assert "404" in run(*install, "--dlss", success=False)
    assert requests == [url]
    assert digest(manifest) == before and dll.read_bytes() == b"pre-existing local runtime"
    check_variant(False)

    bad_archive = work / "damaged.zip"
    shutil.copyfile(archive, bad_archive)
    with bad_archive.open("r+b") as stream:
        first = stream.read(1)[0]
        stream.seek(0)
        stream.write(bytes([first ^ 1]))
    routes[url] = bad_archive
    requests.clear()
    assert "SHA-256" in run(*install, "--dlss", success=False)
    assert requests == [url]
    assert digest(manifest) == before and dll.read_bytes() == b"pre-existing local runtime"
    check_variant(False)
    print("PASS unavailable and corrupted downloads leave the installation intact")

    routes[url] = archive
    requests.clear()
    run(*install, "--dlss")
    assert requests == [url]
    check_variant(True)
    assert "dlss-full-eye" in menu.read_text(encoding="utf-8")
    assert not (local / "ngx").exists()
    print("PASS opt-in installs the DLSS plugin and runtime beside the ordinary host")
    routes.clear()
    requests.clear()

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
    for path in (host, menu, dll, plugin):
        path.write_bytes(b"damaged")
    run("--repair")
    check_variant(True)
    run("--apply-update")
    check_variant(True)
    assert digest(settings) == original_settings and not requests
    print("PASS offline repair and update reuse the verified download and keep the choice and settings")

    # 0.5.2-0.5.4 installed a whole DLSS renderer per version and recorded it as dlss-runtime and dlss-renderer: an update
    # puts the ordinary host back and the plugin beside it.
    state = json.loads(manifest.read_bytes())
    state["addOns"] = [a for a in state.get("addOns", []) if a["id"] != "dlss"] + [
        {"id": "dlss-runtime", "tag": "dlss-v0.5.4", "name": "MEVR-0.5.4-DLSS-Runtime.zip", "sha256": "a" * 64},
        {"id": "dlss-renderer", "tag": "dlss-v0.5.4", "name": "MEVR-0.5.4-DLSS-LE1.zip", "sha256": "b" * 64}]
    manifest.write_text(json.dumps(state), encoding="utf-8")
    host.write_bytes(b"0.5.4's DLSS renderer")
    plugin.unlink()
    run("--apply-update")
    check_variant(True)
    print("PASS an install of 0.5.4's DLSS renderer moves to the ordinary host and the plugin")

    # A release that pins no DLSS can't install it: refused before anything changes.
    legacy = work / "legacy"
    shutil.copytree(package, legacy)
    listing = json.loads((legacy / "payload/downloads.json").read_bytes())
    listing.pop("dlss")
    (legacy / "payload/downloads.json").write_text(json.dumps(listing), encoding="utf-8")
    shutil.rmtree(local / "dlss-downloads", ignore_errors=True)
    plugin.unlink()
    before = digest(manifest)
    log = run("--repair", success=False, setup=legacy)
    assert "doesn't name a DLSS component" in log, log
    assert digest(manifest) == before and not requests
    routes[url] = archive
    run("--repair")   # this release: the cache was emptied, so it downloads again
    assert requests == [url], requests
    check_variant(True)
    requests.clear()
    print("PASS a release without a DLSS pin is refused before changing the installation")

    # Mimic a switch interrupted after recording the choice, before the files changed.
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
    assert dll.read_bytes() == b"pre-existing local runtime" and not host.exists() and not plugin.exists()
    assert digest(settings) == original_settings
    dll.unlink()
    run(*install, "--dlss")
    check_variant(True)
    run("--uninstall")
    assert not dll.exists() and not plugin.exists() and not menu.exists() and not host.exists()
    print("PASS deselection and uninstall restore prior files and remove newly installed files")
    requests.clear()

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
        check_variant(False, sequel, name)
        run("--install-dlss-component", "--for", key)
        check_variant(True, sequel, name)
        assert not requests, "Every game shares the one verified download"
        verify_restart(exe, key)
        for f in FILES:
            (sequel / "ASI/ngx" / f).unlink()
        run("--repair", "--for", key)
        check_variant(True, sequel, name)
        run("--apply-update", "--for", key)
        check_variant(True, sequel, name)
        run(*install, "--for", key, "--no-dlss")
        check_variant(False, sequel, name)
        run(*install, "--for", key, "--dlss")
        check_variant(True, sequel, name)
        run("--uninstall", "--for", key)
        assert not (sequel / "ASI" / name).exists() and not (sequel / "ASI/ngx/MEVR-DLSS.dll").exists() and not requests
        print(f"PASS {key} component-only install, restart, repair, update, deselection and uninstall")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="extracted release containing MEVR-Setup.exe")
    parser.add_argument("fake_exe", type=Path, help="MassEffect1.exe from the mevr-fake-game target")
    parser.add_argument("--dlss-zip", type=Path, help="a real MEVR-DLSS.zip (tools/package-dlss.ps1); else a stand-in")
    args = parser.parse_args()
    routes, requests = {}, []

    class DownloadServer(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            requests.append(self.path)
            archive = routes.get(self.path)
            if archive is None:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Length", str(archive.stat().st_size))
            self.end_headers()
            with archive.open("rb") as stream:
                shutil.copyfileobj(stream, self.wfile)

        def log_message(self, *_):
            pass

    with (tempfile.TemporaryDirectory(prefix="mevr-dlss-setup-") as temporary,
          http.server.ThreadingHTTPServer(("127.0.0.1", 0), DownloadServer) as server):
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            exercise(args.package.resolve(), args.fake_exe.resolve(), Path(temporary),
                     f"http://127.0.0.1:{server.server_port}", routes, requests,
                     args.dlss_zip.resolve() if args.dlss_zip else None)
        finally:
            server.shutdown()
            thread.join()
