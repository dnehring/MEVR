# SPDX-License-Identifier: MIT
"""Check that Setup applies and restores local previews on disposable game files."""

import argparse
import hashlib
import http.server
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import threading


def toc(entries):
    table = bytearray(struct.pack("<5I", 0x3AB70C13, 0, 1, 8, len(entries)))
    for i, (name, size) in enumerate(entries):
        name = name.encode("ascii") + b"\0"
        name += b"\0" * (-len(name) % 4)
        table += struct.pack("<HHI20s", 28 + len(name) if i < len(entries) - 1 else 0, 1, size, b"")
        table += name
    return bytes(table)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def exercise(exe, fake_game, workspace):
    setup_folder = workspace / "setup"
    setup_folder.mkdir()
    fixture_exe = setup_folder / exe.name
    shutil.copyfile(exe, fixture_exe)
    game = workspace / "LE"
    win64 = game / "Game/ME1/Binaries/Win64"
    asi = win64 / "ASI"
    asi.mkdir(parents=True)
    (win64 / "MassEffect1.exe").write_bytes(b"placeholder")
    record = asi / "MEVR-install.json"
    record.write_text(json.dumps({"schema": 1, "game": "LE1", "modVersion": "0.5.0", "files": [], "dirs": []}))
    game_data = game / "Game/ME1/BioGame"
    cooked = game_data / "CookedPCConsole"
    cooked.mkdir(parents=True)
    original = b"\xc1\x83\x2a\x9eOriginal"
    replacement = b"\xc1\x83\x2a\x9eAuthored texture"
    package = cooked / "Character.pcc"
    package.write_bytes(original)
    table = game_data / "PCConsoleTOC.bin"
    entry = "BioGame\\CookedPCConsole\\Character.pcc"
    independent = "BioGame\\CookedPCConsole\\Unrelated.pcc"
    base_toc = toc([(entry, len(original)), (independent, 55)])
    table.write_bytes(base_toc)
    profile = workspace / "preview"
    profile.mkdir()
    (profile / "Character.pcc").write_bytes(replacement)
    manifest = profile / "manifest.json"
    item = dict(package="CookedPCConsole/Character.pcc", staged_package="Character.pcc",
                sha256=digest(original), staged_sha256=digest(replacement))
    settings = dict(game="LE1", preview_only=True, name="Liara face", packages=[item])
    local = workspace / "local"
    local.mkdir()

    def run(*args, success=True):
        result_path = workspace / "console.txt"
        result_path.unlink(missing_ok=True)
        result = subprocess.run([fixture_exe, *args, "--game", game, "--out", result_path],
                                timeout=30, creationflags=subprocess.CREATE_NO_WINDOW, check=False,
                                env=os.environ | {"LOCALAPPDATA": str(local)})
        log = result_path.read_text() if result_path.exists() else ""
        assert (result.returncode == 0) == success, (args, result.returncode, log)
        return log

    for invalid, expected in (
        (dict(settings, staging_only=True), "stages a portrait scene"),
        (dict(settings, game="LE2"), "different game"),
        (dict(settings, packages=[item, item]), "duplicate"),
        (dict(settings, packages=[dict(item, staged_package="../Character.pcc")]), "missing or changed"),
        (dict(settings, packages=[dict(item, sha256="0" * 64)]), "differs from the bake"),
    ):
        manifest.write_text(json.dumps(invalid))
        assert expected in run("--apply-character-textures", manifest, success=False)
        assert package.read_bytes() == original and table.read_bytes() == base_toc

    assert "unavailable for this game" in run("--enable-enhanced-squadmates", success=False)
    assert package.read_bytes() == original and table.read_bytes() == base_toc
    manifest.write_text(json.dumps(settings))
    payload = setup_folder / "payload/character-textures/LE1"
    shutil.copytree(profile, payload)
    run("--enable-enhanced-squadmates")
    assert "Liara face (1 packages)" in run("--character-textures-status")
    assert package.read_bytes() == replacement
    assert table.read_bytes() == toc([(entry, len(replacement)), (independent, 55)])
    assert "Restore the current" in run("--enable-enhanced-squadmates", success=False)
    package.write_bytes(b"another mod")
    assert "changed" in run("--restore-character-textures", success=False)
    assert package.read_bytes() == b"another mod"
    package.write_bytes(replacement)
    table.write_bytes(toc([(entry, len(replacement)), (independent, 100)]))
    run("--restore-character-textures")
    assert package.read_bytes() == original
    assert table.read_bytes() == toc([(entry, len(original)), (independent, 100)])
    assert "off (0 packages)" in run("--character-textures-status")
    (asi / "character-textures").mkdir()
    payload.rename(asi / "character-textures/LE1")
    # Use an inert named process in the disposable game folder. An idle launcher may stay open.
    launcher = game / "Game/Launcher/MassEffectLauncher.exe"
    launcher.parent.mkdir()
    shutil.copyfile(fake_game, launcher)
    with subprocess.Popen([launcher, "--test-restart-window", "MEVR character-texture test fixture"],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                          creationflags=subprocess.CREATE_NO_WINDOW) as process:
        assert process.poll() is None
        try:
            run("--enable-enhanced-squadmates")
            assert process.poll() is None
        finally:
            if process.poll() is None:
                process.terminate()
    assert package.read_bytes() == replacement
    run("--restore-character-textures")
    assert package.read_bytes() == original
    print("Passed character-texture install, conflict checks and selective restoration.")

    (asi / "character-textures/LE1").rename(profile.parent / "previous")
    builder = Path(__file__).resolve().parents[1] / "portrait-study/package-squadmates.py"
    subprocess.run([sys.executable, builder, manifest, game, workspace], check=True)
    asset = "MEVR-Squadmates-LE1.zip"
    archive = (workspace / asset).read_bytes()
    release_url = "/api.github.com/repos/dnehring/MEVR/releases/tags/squadmates-v1"
    asset_path = f"/github.com/dnehring/MEVR/releases/download/squadmates-v1/{asset}"
    listing = dict(tag_name="squadmates-v1", assets=[
        dict(name=asset, size=len(archive), digest="sha256:" + digest(archive),
             browser_download_url="https:/" + asset_path)])
    routes = {release_url: b"", asset_path: archive}

    class Server(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            content = routes.get(self.path)
            self.send_response(200 if content else 404)
            self.send_header("Content-Length", str(len(content or b"")))
            self.end_headers()
            if content:
                self.wfile.write(content)

        def log_message(self, *_):
            pass

    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server) as server:
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        args = ("--download-enhanced-squadmates", "--repo", "https://github.com/dnehring/MEVR",
                "--test-server", f"http://127.0.0.1:{server.server_port}")
        try:
            assert "not been published" in run(*args, success=False)
            routes[release_url] = json.dumps(listing).encode()
            routes[asset_path] = b"x" * len(archive)
            run(*args, success=False)
            assert not (local / "MEVR/character-textures/LE1/manifest.json").exists()
            routes[asset_path] = archive
            assert "pack downloaded" in run(*args)
            assert package.read_bytes() == original
            assert "off (0 packages)" in run("--character-textures-status")
            run("--enable-enhanced-squadmates")
            assert package.read_bytes() == replacement
            run("--restore-character-textures")
            assert package.read_bytes() == original
        finally:
            server.shutdown()
            thread.join()
    print("Passed fresh download, SHA-256 rejection, delta application and restoration.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--setup", type=Path, required=True)
    parser.add_argument("--fake-game", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="ct-") as folder:
        exercise(args.setup.resolve(), args.fake_game.resolve(), Path(folder))
