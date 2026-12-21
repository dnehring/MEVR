# SPDX-License-Identifier: MIT
"""Exercise real MEVR Setup on an isolated copy of the retail Firewalker mission."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

STOCK = "9ae65ee2921c8be34441e7c816a96c44cc3158a52c5ddcf1e11dcd879290de32"
COCKPIT = "05fd618aa716a5c3e5f4ca33aab92cbc1cdf1cbb98f7159887e1cf68811ef10f"  # v055, what 0.5.x installed
SCOPED = "10225b39d9d06e495e87546c5ef183128594266d76b8342855019fd356e4ffca"  # v056, the scope rows (0.5.6)
FITTED = "997ce422c974857b782fb5342d4fee4ea234174275f1cf672ba97a548d052a0d"  # v058, the taller digital screen with its bezel and light spill
COCKPIT_TABLE = "728b3e5b6222048c992d9f04c686a0685973ca826131d5eda40cf14d56f6df1a"
SCOPED_TABLE = "8a1ea1c4bc211378a3e7559027248c55882ad05039cdb17fa337e10b6046dbd2"
TABLE = "e0af0b7f43f72e191ecc7c1d6446535707ea2256ded2f65f28bb36b5532b5b58"
CLIP = "5832bc0a9bb74590826704a11acfe7d671ad5dd11104a9ece0657f5930931ed0"


def hash_file(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("stock-mission", "stock-toc", "payload", "setup", "stand-in-exe", "bink"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--cockpit-mission", type=Path, help="the v055 cockpit: also test the upgrade from it")
    parser.add_argument("--scoped-mission", type=Path, help="0.5.6's v056 scope rows: also test the upgrade from them")
    parser.add_argument("--game-toc", type=Path, help="ME2's BioGame/PCConsoleTOC.bin, for a payload whose other ME2 parts list a package in it")
    args = parser.parse_args()
    if hash_file(args.stock_mission) != STOCK:
        parser.error("Supply an original LE2 Firewalker mission")
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        root = base / "Mass Effect Legendary Edition"
        dlc = root / "Game/ME2/BioGame/DLC/DLC_UNC_Hammer01"
        mission = dlc / "CookedPCConsole/BioD_N7DriveBy.pcc"
        mission.parent.mkdir(parents=True)
        table = dlc / "PCConsoleTOC.bin"
        shutil.copyfile(args.stock_mission, mission)
        shutil.copyfile(args.stock_toc, table)
        if args.game_toc:
            shutil.copyfile(args.game_toc, root / "Game/ME2/BioGame/PCConsoleTOC.bin")
        for game in ("ME1", "ME2", "Launcher"):
            win = root / f"Game/{game}/Binaries/Win64" if game != "Launcher" else root / "Game/Launcher"
            win.mkdir(parents=True)
            exe = "MassEffectLauncher" if game == "Launcher" else "MassEffect" + game[-1]
            shutil.copyfile(args.stand_in_exe, win / (exe + ".exe"))
            shutil.copyfile(args.bink, win / "bink2w64.dll")
        clip = root / "Game/ME2/Binaries/Win64/ASI/HammerheadTerminal.mevrclip.json"
        receipt = base / "cli.txt"

        def setup(*command, expect=True):
            receipt.unlink(missing_ok=True)
            result = subprocess.run([str(args.setup.resolve()), *command, "--game", str(root), "--for", "LE2",
                                     "--payload", str(args.payload.resolve()), "--out", str(receipt)],
                                    env=dict(os.environ, LOCALAPPDATA=str(base / "local")), timeout=120)
            log = receipt.read_text(encoding="utf-8-sig")
            if (result.returncode == 0) != expect:
                raise RuntimeError(f"{command}: {log}")
            return log

        setup("--install", "--no-settings", "--source", "Steam")
        assert hash_file(mission) == FITTED and hash_file(table) == TABLE and hash_file(clip) == CLIP
        print("Install reproduced the reviewed mission, DLC index and terminal motion.")
        # An earlier Setup's mission with its DLC entry, no stock backup in reach: the install adds only what is newer.
        for earlier, expected, its_table, what in ((args.cockpit_mission, COCKPIT, COCKPIT_TABLE, "the v055 cockpit added the scope and the screen"),
                                                   (args.scoped_mission, SCOPED, SCOPED_TABLE, "0.5.6's v056 scope rows added the screen")):
            if not earlier:
                continue
            if hash_file(earlier) != expected:
                parser.error(f"{earlier} is not the mission it names")
            shutil.copyfile(earlier, mission)
            entry = bytearray(table.read_bytes())
            at = entry.index(b"CookedPCConsole\\BioD_N7DriveBy.pcc\0")
            entry[at - 24:at - 20] = earlier.stat().st_size.to_bytes(4, "little")
            entry[at - 20:at] = hashlib.sha1(earlier.read_bytes()).digest()
            table.write_bytes(entry)
            assert hash_file(table) == its_table
            setup("--install", "--no-settings", "--source", "Steam")
            assert hash_file(mission) == FITTED and hash_file(table) == TABLE and hash_file(clip) == CLIP
            print(f"Install over {what}.")
        shutil.copyfile(args.stock_mission, mission)
        shutil.copyfile(args.stock_toc, table)
        clip.unlink()
        setup("--repair")
        assert hash_file(mission) == FITTED and hash_file(table) == TABLE and hash_file(clip) == CLIP
        # Change another DLC entry to simulate an independent mod between install and uninstall.
        modified = bytearray(table.read_bytes())
        loc = modified.index(b"CookedPCConsole")
        modified[loc - 20] ^= 1
        table.write_bytes(modified)
        setup("--uninstall")
        expected = bytearray(args.stock_toc.read_bytes())
        expected[loc - 20] ^= 1
        assert hash_file(mission) == STOCK and table.read_bytes() == expected and not clip.exists()
        print("Repair recovered all three files. Uninstall restored stock and kept an unrelated DLC entry.")
        mission.write_bytes(b"another mod owns this mission")
        setup("--install", "--no-settings", "--source", "Steam", expect=False)
        assert mission.read_bytes() == b"another mod owns this mission" and table.read_bytes() == expected
        print("An incompatible mission was preserved.")


if __name__ == "__main__":
    main()
