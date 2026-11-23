# SPDX-License-Identifier: MIT
"""The classes' power tables for the QA combinations (tools/qa-combos), generated from the power census.

  python tools/qa-combos/classes.py <census folder> [--out tools/qa-combos/classes.json]

<census folder> holds le1.jsonl, le2.jsonl and le3.jsonl from `conversation-scan ... --power-census` (research/86 section 2;
private game data, scratch\\ only). The output is identifiers only (class paths, power names, talent IDs), committed so the
QA tool works without the census; rerun after a game update. No game text, art or script is copied.

The rules (research/88 section 3):
- ME2 and ME3 keep a class's powers in its package, CookedPCConsole\\SFXCharacterClass_<Class>.pcc (base game only). A class's
  own powers are the power classes there with a power name (inherited from their parents), minus the _NPC copies, minus every
  class another one there extends (the bases, ME2's SFXPower_Pull under SFXPower_Pull_Vanguard), minus ME2's evolutions (named
  in a base's EvolvedPowerClass1/2, kept as that base's) and ME2's powers every class has (the melee powers, First Aid, the
  drone's), minus ME3's drone and turret attacks (a class whose name extends another member's).
- ME2's bonus powers: the classes named SFXPower_*_Player, with Liara's Stasis.
- ME1's bonus talents: BIOG_2DA_Talents_X.Talent_BonusTalents (BonusID -> TalentID), named by the class talent tables'
  labels where the census has them; the QA spec may give a BonusID directly.
"""
from __future__ import annotations

import argparse
import collections
import json
from pathlib import Path
import sys

CLASSES = ("Adept", "Engineer", "Infiltrator", "Sentinel", "Soldier", "Vanguard")
ME2_SHARED = {"SFXPower_PlayerMelee", "SFXPower_PlayerMeleePistol", "SFXPower_FirstAid",
              "SFXPower_CombatDroneAttack", "SFXPower_CombatDroneDeath", "SFXPower_CombatDroneShock"}


def read(path):
    with open(path, encoding="utf-8") as stream:
        for line in stream:
            yield json.loads(line)


def sequel(census, game):
    supers, modules, props = {}, {}, collections.defaultdict(dict)
    packages = collections.defaultdict(set)
    for row in read(census / f"{game.lower()}.jsonl"):
        if row["kind"] == "class":
            supers.setdefault(row["name"], row["super"])
            modules.setdefault(row["name"], row["module"])
        elif row["kind"] == "default":
            for key in ("PowerName", "EvolvedPowerClass1", "EvolvedPowerClass2", "DisplayInHUD"):
                if key in row.get("props", {}):
                    props[row["class"]].setdefault(key, row["props"][key])
            package = row.get("package", "")
            if package.startswith("SFXCharacterClass_") and "DLC" not in row.get("file", ""):
                packages[package].add(row["class"])

    def inherited(cls, key):
        seen = set()
        while cls and cls not in seen:
            seen.add(cls)
            if key in props.get(cls, {}):
                return props[cls][key]
            cls = supers.get(cls)
        return None

    def ancestors(cls):
        out, seen = set(), set()
        cls = supers.get(cls)
        while cls and cls not in seen:
            seen.add(cls)
            out.add(cls)
            cls = supers.get(cls)
        return out

    def path(cls):
        return f"{modules.get(cls, '?')}.{cls}"

    prefix = "SFXPower_" if game == "LE2" else "SFXPowerCustomAction_"
    table = {}
    for name in CLASSES:
        members = {c for c in packages.get(f"SFXCharacterClass_{name}", ()) if c.startswith(prefix) and inherited(c, "PowerName")}
        if game == "LE2":
            members -= ME2_SHARED
            evolved = {(inherited(c, k) or "").rsplit(".", 1)[-1] for c in members for k in ("EvolvedPowerClass1", "EvolvedPowerClass2")}
            members -= evolved
        members -= {a for c in members for a in ancestors(c)}
        members = {c for c in members if not c.endswith("_NPC")}  # the squadmates' and enemies' copies (after: their bases go too)
        if game == "LE3":  # a drone's or turret's own attacks (CombatDroneRocket under CombatDrone)
            members = {c for c in members if not any(o != c and c.startswith(o) for o in members)}
        powers = []
        for cls in sorted(members):
            row = dict(name=inherited(cls, "PowerName"), **{"class": path(cls)})
            if game == "LE2":
                row["evolutions"] = [inherited(cls, k) for k in ("EvolvedPowerClass1", "EvolvedPowerClass2") if inherited(cls, k)]
            if str(inherited(cls, "DisplayInHUD")).lower() == "false" or row["name"].endswith("Passive"):
                row["passive"] = True
            powers.append(row)
        table[name] = dict(pawn=f"SFXGame.SFXPawn_Player{name}", powers=powers)
        if game == "LE2":
            table[name]["package"] = f"SFXGamePawns.SFXCharacterClass_{name}"  # BIOEngine.ini's DynamicLoadMapping
        else:
            table[name]["nonCombatPawn"] = f"SFXGame.SFXPawn_Player{name}NonCombat"
    result = dict(classes=table)
    if game == "LE2":
        result["shared"] = [dict(name=inherited(c, "PowerName"), **{"class": path(c)}) for c in sorted(ME2_SHARED) if c in modules]
        bonus = {c for c in modules if c.startswith("SFXPower_") and c.endswith("_Player") and inherited(c, "PowerName")} | (
            {"SFXPower_StasisNew"} if "SFXPower_StasisNew" in modules else set())
        bonus -= {(inherited(c, k) or "").rsplit(".", 1)[-1] for c in bonus for k in ("EvolvedPowerClass1", "EvolvedPowerClass2")}
        bonus = sorted(c for c in bonus if not str(inherited(c, "PowerName")).startswith("Evolved") and "_Evolved" not in c)
        result["bonus"] = [dict(name=inherited(c, "PowerName"), **{"class": path(c)}) for c in bonus]
    return result


def me1(census):
    bonus, labels = {}, {}
    for row in read(census / "le1.jsonl"):
        if row["kind"] != "2da":
            continue
        if row["name"] == "Talent_BonusTalents":
            for cells in (r["cells"] for r in row["rows"]):
                bonus.setdefault(int(cells["BonusID"]), int(cells["TalentID"]))
        for cells in (r["cells"] for r in row.get("rows", [])):
            if "TalentID" in cells and "Label" in cells:
                labels.setdefault(int(cells["TalentID"]), cells["Label"])
    return dict(bonusTalents=[dict(bonusId=b, talentId=t, **({"label": labels[t]} if t in labels else {})) for b, t in sorted(bonus.items())],
                classes={name: dict(playerClass=n) for n, name in enumerate(("Soldier", "Engineer", "Adept", "Infiltrator", "Sentinel", "Vanguard"))})


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("census", type=Path)
    parser.add_argument("--out", type=Path, default=Path(__file__).with_name("classes.json"))
    args = parser.parse_args(argv)
    table = dict(schema_version=1, generatedBy="tools/qa-combos/classes.py from the power census (research/86 section 2); identifiers only",
                 LE1=me1(args.census), LE2=sequel(args.census, "LE2"), LE3=sequel(args.census, "LE3"))
    args.out.write_text(json.dumps(table, indent=1) + "\n", encoding="utf-8", newline="\n")
    for game in ("LE2", "LE3"):
        for name, row in table[game]["classes"].items():
            print(game, name, ", ".join(p["name"] for p in row["powers"]))
    print("LE1 bonus talents:", len(table["LE1"]["bonusTalents"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
