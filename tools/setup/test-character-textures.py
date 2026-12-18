# SPDX-License-Identifier: MIT
"""Check that Setup applies and restores local previews on disposable game files."""

import argparse
import hashlib
import http.server
from io import BytesIO
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
from zipfile import ZipFile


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
        (dict(settings, packages=[dict(item, package="CookedPCConsole/Missing.pcc")]), "game file is missing"),
        (dict(settings, packages=[dict(item, staged_package="../Character.pcc")]), "missing or changed"),
        (dict(settings, packages=[dict(item, sha256="0" * 64)]), "differs from the bake"),
    ):
        manifest.write_text(json.dumps(invalid))
        assert expected in run("--apply-character-textures", manifest, success=False)
        assert package.read_bytes() == original and table.read_bytes() == base_toc

    # TOC-specific failure diagnostics and mod override protection.
    manifest.write_text(json.dumps(settings))
    table.write_bytes(b"not a toc")
    assert "couldn't be read" in run("--apply-character-textures", manifest, success=False)
    table.write_bytes(toc([(independent, 55)]))
    assert "has no entry for" in run("--apply-character-textures", manifest, success=False)
    for mod_entry in (
        "BioGame\\DLC\\DLC_MOD_LE1CP\\CookedPCConsole\\Character.pcc",
        "BioGame\\DLC\\DLC_MOD_LE1CP\\CookedPCConsole\\Normandy\\Character.pcc",
    ):
        mod_toc = toc([(mod_entry, 777), (independent, 55)])
        table.write_bytes(mod_toc)
        out = run("--apply-character-textures", manifest, success=False)
        assert "Another mod overrides" in out and "DLC_MOD_LE1CP" in out
        assert package.read_bytes() == original and table.read_bytes() == mod_toc

    # Basegame TOC entries with an accompanying DLC entry of the same filename (AutoTOC on LE2/LE3) match only the basegame entry.
    dlc_same_name = "BioGame\\DLC\\DLC_METR_Patch01\\CookedPCConsole\\Character.pcc"
    coexist_toc = toc([(entry, len(original)), (dlc_same_name, 999), (independent, 55)])
    table.write_bytes(coexist_toc)
    run("--apply-character-textures", manifest)
    assert package.read_bytes() == replacement
    assert table.read_bytes() == toc([(entry, len(replacement)), (dlc_same_name, 999), (independent, 55)])
    assert not list(asi.glob("character-textures-stage-*"))
    run("--restore-character-textures")
    assert package.read_bytes() == original and table.read_bytes() == coexist_toc
    table.write_bytes(base_toc)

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

            # The newer format shares identical target data across game files.
            legacy = local / "MEVR/character-textures/LE1"
            cached = legacy.with_name("LE1-v2")
            second = cooked / "Second.pcc"
            second.write_bytes(original)
            second_entry = "BioGame\\CookedPCConsole\\Second.pcc"
            base_two = toc([(entry, len(original)), (second_entry, len(original)), (independent, 100)])
            table.write_bytes(base_two)
            manifest.write_text(json.dumps(dict(settings, packages=[item, dict(item, package="CookedPCConsole/Second.pcc")])))
            modern = workspace / "shared"
            subprocess.run([sys.executable, builder, manifest, game, modern, "--shared"], check=True)
            with ZipFile(modern / asset) as bundle:
                readback = {name: bundle.read(name) for name in bundle.namelist()}
            assert readback["shared.bin"] == replacement
            modern_url = release_url.replace("v1", "v2")
            modern_asset = asset_path.replace("v1", "v2")

            def serve_modern(entries, tag="squadmates-v2"):
                payload = BytesIO()
                with ZipFile(payload, "w") as archive:
                    for name, content in entries.items():
                        archive.writestr(name, content)
                data = payload.getvalue()
                path = modern_asset.replace("squadmates-v2", tag)
                routes[path] = data
                routes[modern_url.replace("squadmates-v2", tag)] = json.dumps(dict(tag_name=tag, assets=[
                    dict(name=asset, size=len(data), digest="sha256:" + digest(data),
                         browser_download_url="https:/" + path)])).encode()

            serve_modern(readback | {"shared.bin": bytes(len(replacement))})
            assert "damaged shared data" in run(*args, success=False)
            assert not (cached / "manifest.json").exists()

            # A valid archive digest does not license a recipe to read beyond the data.
            bad = b"MEVRSH2\n" + struct.pack("<BII", 1, len(replacement), len(replacement))
            corrupt = json.loads(readback["manifest.json"])
            corrupt["packages"][1]["delta_sha256"] = digest(bad)
            serve_modern(readback | {"manifest.json": json.dumps(corrupt).encode(), "01.delta": bad})
            run(*args)
            assert "Couldn't assemble" in run("--enable-enhanced-squadmates", success=False)
            assert package.read_bytes() == second.read_bytes() == original
            assert table.read_bytes() == base_two
            assert not list(asi.glob("character-textures-stage-*"))

            # Refresh the existing shared cache in place. The legacy download is still present.
            serve_modern(readback)
            assert "pack downloaded" in run(*args)
            assert (legacy / "manifest.json").is_file()
            assert (cached / "manifest.json").read_bytes() == readback["manifest.json"]
            routes[modern_asset] = b"truncated"
            run(*args, success=False)
            assert (cached / "manifest.json").read_bytes() == readback["manifest.json"]

            # Simulate interruption after moving the prior cache aside, before publishing its replacement.
            previous = cached.with_name("LE1-v2.previous")
            cached.rename(previous)
            run("--enable-enhanced-squadmates")
            assert package.read_bytes() == second.read_bytes() == replacement
            run("--restore-character-textures")
            assert package.read_bytes() == second.read_bytes() == original
            assert table.read_bytes() == base_two
            serve_modern(readback)
            run(*args)
            assert (cached / "manifest.json").is_file() and not previous.exists()

            # A verified stock revision takes precedence over the cached v2 and v1 packs.
            newer = json.loads(readback["manifest.json"])
            newer["name"] = "Verified stock revision"
            serve_modern(readback | {"manifest.json": json.dumps(newer).encode()}, "squadmates-v3")
            run(*args)
            run("--enable-enhanced-squadmates")
            assert "Verified stock revision" in run("--character-textures-status")
            run("--restore-character-textures")
            assert package.read_bytes() == second.read_bytes() == original
            assert table.read_bytes() == base_two

            # A release pin in payload/downloads.json ignores stale cached revisions until the pinned archive is downloaded.
            v3_path = modern_asset.replace("squadmates-v2", "squadmates-v3")
            v3_bytes = routes[v3_path]
            pin_file = setup_folder / "payload/downloads.json"
            pin_file.parent.mkdir(parents=True, exist_ok=True)
            pin_file.write_text(json.dumps({
                "schema": 1,
                "version": "0.5.5",
                "productVersion": "0.5.5+test",
                "squadmates": {
                    "tag": "squadmates-v3",
                    "games": {
                        "LE1": {"name": asset, "size": len(v3_bytes), "sha256": digest(v3_bytes)},
                    },
                },
            }))
            shutil.rmtree(legacy.with_name("LE1-v3"))
            assert "unavailable for this game" in run("--enable-enhanced-squadmates", success=False)
            run(*args)
            run("--enable-enhanced-squadmates")
            assert "Verified stock revision" in run("--character-textures-status")
            run("--restore-character-textures")
            assert package.read_bytes() == second.read_bytes() == original
            assert table.read_bytes() == base_two
            pin_file.unlink()
        finally:
            server.shutdown()
            thread.join()
    print("Passed legacy and shared downloads, cache replacement and recovery, SHA-256 rejection, recipe bounds, application and restoration.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--setup", type=Path, required=True)
    parser.add_argument("--fake-game", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="ct-") as folder:
        exercise(args.setup.resolve(), args.fake_game.resolve(), Path(folder))
