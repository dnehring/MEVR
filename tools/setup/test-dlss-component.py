# SPDX-License-Identifier: MIT
"""Exercise the extracted DLSS package on temporary trilogy installations with isolated AppData."""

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


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def exercise(package, fake_exe, work, server_url, routes, requests):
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
    assert not (payload / "dlss").exists(), "The main release must not contain the optional binaries"
    # Since 0.5.3 one pinned list of every add-on (payload\downloads.json); DLSS is its "dlss" section.
    downloads = json.loads((payload / "downloads.json").read_bytes())
    assert not (payload / "dlss-downloads.json").exists(), "0.5.2's DLSS list must be gone"
    version = downloads["version"]
    index = downloads["dlss"]
    tag = index["tag"]
    assert tag == f"dlss-v{version}", f"unexpected DLSS release tag {tag}"
    prefix = f"/github.com/dnehring/MEVR/releases/download/{tag}/MEVR-{version}-DLSS-"
    components = {}
    archives = {}
    for key, entry in {"Runtime": index["runtime"], **index["games"]}.items():
        archive = package.parent / f"MEVR-{version}-DLSS-{key}.zip"
        assert archive.stat().st_size == entry["size"] and digest(archive) == entry["sha256"]
        name = "nvngx_dlss.dll" if key == "Runtime" else f"{key}MEVR.asi"
        expected = {name, "LICENSE.txt" if key == "Runtime" else "main.rml"}
        components[key] = work / key
        with zipfile.ZipFile(archive) as zipped:
            assert set(zipped.namelist()) == expected
            zipped.extractall(components[key])
        archives[key] = archive
    component = components["LE1"]
    runtime_source = components["Runtime"] / "nvngx_dlss.dll"
    asi = win64 / "ASI"
    host = asi / "LE1MEVR.asi"
    menu = asi / "menu/main.rml"
    dll = asi / "ngx/nvngx_dlss.dll"
    manifest = asi / "MEVR-install.json"
    output = work / "setup.log"

    def run(*args, success=True):
        output.unlink(missing_ok=True)
        invocation = [package / "MEVR-Setup.exe", *args, "--game", game, "--out", output, "--test-server", server_url]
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
        record = json.loads(manifest.read_bytes())
        assert record.get("dlss", False) == enabled
        # The install record names the DLSS release files in use (addOns), and the game's copy of Setup keeps the pins.
        add_ons = {a["id"]: a for a in record.get("addOns", [])}
        if enabled:
            assert digest(dll) == digest(runtime_source)
            assert add_ons["dlss-runtime"] == {"id": "dlss-runtime", "tag": tag, "name": f"MEVR-{version}-DLSS-Runtime.zip",
                                               "sha256": index["runtime"]["sha256"]}, add_ons
            assert add_ons["dlss-renderer"]["sha256"] == index["games"]["LE1"]["sha256"], add_ons
        else:
            assert "dlss-runtime" not in add_ons and "dlss-renderer" not in add_ons, add_ons
        assert digest(asi / "downloads.json") == digest(payload / "downloads.json")

    install = ("--install", "--no-bodies", "--no-settings")
    run(*install)
    check_variant(False)
    assert not dll.exists() and not requests
    print("PASS fresh install defaults to the ordinary renderer")

    dll.parent.mkdir()
    dll.write_bytes(b"pre-existing local runtime")
    before = digest(manifest)
    runtime_url, renderer_url = prefix + "Runtime.zip", prefix + "LE1.zip"
    assert "404" in run(*install, "--dlss", success=False)
    assert requests == [runtime_url]
    assert digest(manifest) == before and dll.read_bytes() == b"pre-existing local runtime"
    check_variant(False)

    routes[runtime_url] = archives["Runtime"]
    bad_archive = work / "damaged.zip"
    shutil.copyfile(archives["LE1"], bad_archive)
    with bad_archive.open("r+b") as stream:
        first = stream.read(1)[0]
        stream.seek(0)
        stream.write(bytes([first ^ 1]))
    routes[renderer_url] = bad_archive
    requests.clear()
    assert "SHA-256" in run(*install, "--dlss", success=False)
    assert requests == [runtime_url, renderer_url]
    assert digest(manifest) == before and dll.read_bytes() == b"pre-existing local runtime"
    check_variant(False)
    print("PASS unavailable and corrupted downloads leave the installation intact")

    routes[renderer_url] = archives["LE1"]
    requests.clear()
    run(*install, "--dlss")
    assert requests == [renderer_url], "The verified runtime must be reused"
    check_variant(True)
    assert "dlss-full-eye" in menu.read_text(encoding="utf-8")
    assert not (local / "ngx").exists()
    print("PASS opt-in installs the matching host, menu and game-local runtime")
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
    for path in (host, menu, dll):
        path.write_bytes(b"damaged")
    run("--repair")
    check_variant(True)
    run("--apply-update")
    check_variant(True)
    assert digest(settings) == original_settings and not requests
    print("PASS offline repair and update reuse verified downloads and preserve the choice and settings")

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
    assert dll.read_bytes() == b"pre-existing local runtime" and not requests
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
        assert digest(binary) == digest(payload / name) and not runtime.exists() and not requests
        component = components[key]
        url = prefix + key + ".zip"
        routes[url] = archives[key]
        run("--install-dlss-component", "--for", key)
        assert digest(binary) == digest(component / name) and digest(runtime) == digest(runtime_source)
        assert requests == [url], "A second game must only download its renderer"
        requests.clear()
        routes.clear()
        verify_restart(exe, key)
        binary.unlink()
        runtime.unlink()
        run("--repair", "--for", key)
        assert digest(binary) == digest(component / name) and digest(runtime) == digest(runtime_source)
        run("--apply-update", "--for", key)
        assert digest(sequel / "ASI/menu/main.rml") == digest(component / "main.rml")
        run(*install, "--for", key, "--no-dlss")
        assert digest(binary) == digest(payload / name) and not runtime.exists()
        run(*install, "--for", key, "--dlss")
        assert digest(binary) == digest(component / name)
        run("--uninstall", "--for", key)
        assert not binary.exists() and not runtime.exists() and not requests
        print(f"PASS {key} component-only install, restart, repair, update, deselection and uninstall")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path, help="extracted release containing MEVR-Setup.exe")
    parser.add_argument("fake_exe", type=Path, help="MassEffect1.exe from the mevr-fake-game target")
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
                     f"http://127.0.0.1:{server.server_port}", routes, requests)
        finally:
            server.shutdown()
            thread.join()
