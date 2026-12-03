# SPDX-License-Identifier: MIT
"""QA combinations for the three games: a class, its powers and ranks, the equipped power, weapons, the squad, the level and a
place, set up from one small JSON spec without a save made by hand (research/88; docs/trilogy-plan.md T61).

  python tools/qa-combos/combo.py plan <spec.json> [--base <save>]          what each adapter will set, and what it can't
  python tools/qa-combos/combo.py save <spec.json> --base <save> --out <new save> [--receipt <new.json>]
  python tools/qa-combos/combo.py console <spec.json>                       the runtime lines, one per line (after the load)
  python tools/qa-combos/combo.py check <spec.json> --status <qa-status.json>   `mevr qa status` against the spec
  python tools/qa-combos/combo.py matrix <matrix.json>                      the specs a matrix names, in order (for run.ps1)
  python tools/qa-combos/combo.py validate <spec.json>...                   refuse unknown keys, classes, powers

One shared core (the spec, its validation, the plan, the checks) and one adapter per game:
- LE1: the save (tools/le1-save.py: the level, the place, the facing) and the console (bonus talents: `GiveBonusTalent`,
  `ScaleTalentByIncrement`); the class is the career's (ME1's talent tree isn't rebuilt).
- LE2, LE3: the save (tools/le2-save.py, tools/le3-save.py: the class's pawn and powers, ranks, ME3's evolutions, the mapped
  powers, the loadout, the place) and the console (`mevr qa rank|power`: the game's own SFXPowerManager.AddPower and ranks).
- Every game: the equipped power and the cast through the power wheel (run.ps1), the check through `mevr qa status`.

Saves and statuses are private game data: write them to the game's career folder during a protected run (run.ps1, whose
restore moves them aside) or to scratch, never into the repository. An output file must be new.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
GAMES = ("LE1", "LE2", "LE3")
SLOTS = ("assault_rifle", "shotgun", "sniper_rifle", "submachine_gun", "pistol", "heavy_weapon")
SPEC_KEYS = {"schema_version", "id", "game", "description", "base", "class", "powers", "equip", "weapons", "squad", "level",
             "place", "console", "probe", "notes"}
POWER_KEYS = {"name", "rank", "class", "choices", "bonusId", "package"}
PROBES = ("status", "cast")


class ComboError(ValueError):
    pass


def _module(name):
    spec = importlib.util.spec_from_file_location("mevr_" + name.replace("-", "_").replace(".py", ""), TOOLS / name)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_SAVES = {}


def save_module(game):
    """The game's save reader/writer: one module per game, loaded once."""
    if game not in _SAVES:
        _SAVES[game] = _module({"LE1": "le1-save.py", "LE2": "le2-save.py", "LE3": "le3-save.py"}[game])
    return _SAVES[game]


def classes():
    return json.loads((HERE / "classes.json").read_text(encoding="utf-8"))


def _unique(pairs):
    out = {}
    for key, value in pairs:
        if key in out:
            raise ComboError(f"duplicate key {key!r}")
        out[key] = value
    return out


def read_json(path):
    try:
        return json.loads(Path(path).read_bytes().decode("utf-8-sig"), object_pairs_hook=_unique)
    except ValueError as exc:
        raise ComboError(f"{path}: {exc}") from exc


# ---- The spec ----

def validate(spec, table=None):
    """Refuse a spec with unknown keys, classes or powers; return it with names normalised (the class table's spelling)."""
    table = table or classes()
    if not isinstance(spec, dict) or spec.keys() - SPEC_KEYS:
        raise ComboError(f"unknown spec keys: {sorted(spec.keys() - SPEC_KEYS) if isinstance(spec, dict) else spec!r}")
    if spec.get("schema_version") != 1:
        raise ComboError("schema_version must be 1")
    if not isinstance(spec.get("id"), str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,63}", spec["id"]):
        raise ComboError("id: 1-64 letters, digits, _ . -")
    game = spec.get("game")
    if game not in GAMES:
        raise ComboError(f"game must be one of {GAMES}")
    spec = copy.deepcopy(spec)
    known = table[game]["classes"]
    if "class" in spec:
        match = [name for name in known if name.lower() == str(spec["class"]).lower()]
        if not match:
            raise ComboError(f"{game} has no class {spec['class']!r} ({', '.join(known)})")
        spec["class"] = match[0]
    powers = spec.get("powers", [])
    if not isinstance(powers, list):
        raise ComboError("powers must be a list")
    for power in powers:
        if not isinstance(power, dict) or power.keys() - POWER_KEYS or "name" not in power:
            raise ComboError(f"a power needs a name and only {sorted(POWER_KEYS)}: {power!r}")
        rank = power.get("rank", 1)
        top = {"LE1": 12, "LE2": 3, "LE3": 6}[game]
        if type(rank) not in (int, float) or not math.isfinite(rank) or not 0 <= rank <= top:
            raise ComboError(f"{power['name']}: rank 0..{top} on {game}" + (" (rank 4, an evolution, isn't written yet)" if game == "LE2" else ""))
        choices = power.get("choices", [])
        if choices and (game != "LE3" or not isinstance(choices, list) or len(choices) > 3 or any(c not in (1, 2) for c in choices)):
            raise ComboError(f"{power['name']}: choices are ME3's, a list of up to three 1|2 (the evolutions at ranks 4, 5, 6)")
        if game == "LE3" and len(choices) > max(0, int(rank) - 3):
            raise ComboError(f"{power['name']}: {len(choices)} choices need rank {3 + len(choices)}")
        if game == "LE1" and "bonusId" not in power and find_power(table, game, spec.get("class"), power["name"]) is None:
            raise ComboError(f"{power['name']}: ME1 powers are given by bonusId (BIOG_2DA_Talents_X.Talent_BonusTalents)")
        if game != "LE1" and "class" not in power and find_power(table, game, spec.get("class"), power["name"]) is None:
            raise ComboError(f"{power['name']}: not a {spec.get('class', 'known')} power on {game}; give its class path")
    if "equip" in spec and not isinstance(spec["equip"], str):
        raise ComboError("equip: a power's name")
    weapons = spec.get("weapons", {})
    if not isinstance(weapons, dict) or weapons.keys() - set(SLOTS) or not all(isinstance(v, str) and "." in v for v in weapons.values()):
        raise ComboError(f"weapons: {{slot: Package.Class}} with slots {SLOTS}")
    squad = spec.get("squad", [])
    if not isinstance(squad, list) or not all(isinstance(t, str) for t in squad):
        raise ComboError("squad: a list of tags (hench_vixen, hench_garrus ...)")
    level = spec.get("level", {})
    if not isinstance(level, dict) or level.keys() - {"map", "via"} or level.get("via", "save") not in ("save", "open"):
        raise ComboError("level: {map, via: save|open}")
    place = spec.get("place")
    if place is not None and (not isinstance(place, dict) or place.keys() - {"x", "y", "z", "yaw"} or
                              not {"x", "y", "z"} <= place.keys() or
                              not all(type(v) in (int, float) and math.isfinite(v) for v in place.values())):
        raise ComboError("place: {x, y, z[, yaw degrees]} in Unreal units")
    lines = spec.get("console", [])
    if not isinstance(lines, list) or not all(isinstance(l, str) and l.strip() and "\n" not in l for l in lines):
        raise ComboError("console: a list of one-line commands")
    if spec.get("probe", "status") not in PROBES:
        raise ComboError(f"probe: one of {PROBES}")
    base = spec.get("base", {})
    if not isinstance(base, dict) or base.keys() - {"save", "career"}:
        raise ComboError("base: {save: <career>\\<file>.pcsav or a path, career}")
    return spec


def find_power(table, game, cls, name):
    """The table's row for a power by name: the class's own first, then ME2's bonus and shared powers, then any class's."""
    rows = []
    if cls:
        rows += table[game]["classes"][cls]["powers"] if game != "LE1" else []
    rows += table[game].get("bonus", []) + table[game].get("shared", [])
    if game != "LE1":
        rows += [p for c in table[game]["classes"].values() for p in c["powers"]]
    for row in rows:
        if row["name"].lower() == name.lower() or row["class"].rsplit(".", 1)[-1].lower() == name.lower():
            return row
    if game == "LE1":
        for row in table["LE1"]["bonusTalents"]:
            if row.get("label", "").lower() == name.lower():
                return row
    return None


def short(path):
    return path.rsplit(".", 1)[-1]


# ---- The sequels' save adapter (LE2, LE3) ----

def _class_of(save_class, table, game):
    for name, row in table[game]["classes"].items():
        if save_class.lower() in (row["pawn"].lower(), row.get("nonCombatPawn", "").lower()):
            return name
    return None


def sequel_save(save, spec, table):
    """Edit a decoded LE2/LE3 save to the spec. Returns (changes, refused): what was set and what the save can't carry."""
    game = spec["game"]
    data = save.data
    player = data["player"]
    changes, refused = [], []

    def note(what, before, after):
        if before != after:
            changes.append(dict(path=what, before=before, after=after))

    level = spec.get("level", {})
    if level.get("map") and level.get("via", "save") == "save" and level["map"].lower() != data["base_level_name"].lower():
        refused.append(f"level {level['map']}: the save adapter keeps the base's level ({data['base_level_name']}); use a base "
                       f"save there, or level.via open")

    was = _class_of(player["class_name"], table, game)
    want = spec.get("class", was)
    powers = player["powers"]
    if want and want != was:
        row = table[game]["classes"][want]
        noncombat = player["class_name"].lower().endswith("noncombat")
        pawn = row.get("nonCombatPawn") if noncombat else row["pawn"]
        note("player.class_name", player["class_name"], pawn)
        player["class_name"] = pawn
        old = {p["class"].lower() for p in table[game]["classes"][was]["powers"]} if was else set()
        new = {p["class"].lower() for p in row["powers"]}
        # Only the old class's own go (ME3's Soldier and Vanguard share Unity and the ammo powers: kept with their ranks).
        removed = [p for p in powers if p["power_class_name"].lower() in old - new]
        kept = [p for p in powers if p["power_class_name"].lower() not in old - new]
        present = {p["power_class_name"].lower() for p in kept}
        added = []
        for n, p in enumerate(row["powers"]):
            if p["class"].lower() in present:
                continue
            entry = dict(name=p["name"], rank=0.0, power_class_name=p["class"], wheel_display_index=0 if p.get("passive") else n)
            if game == "LE3":
                entry = dict(name=p["name"], rank=0.0, **{f"evolved_choice_{k}": 0 for k in range(6)},
                             power_class_name=p["class"], wheel_display_index=0 if p.get("passive") else n)
            added.append(entry)
        powers[:] = added + kept
        note("player.powers (the class's)", [p["name"] for p in removed], [p["name"] for p in added])
        gone = {short(p["power_class_name"]).lower() for p in removed} | {p["name"].lower() for p in removed}
        for k in (1, 2, 3):
            key = f"mapped_power_{k}"
            if player[key].lower() in gone:
                note(f"player.{key}", player[key], "None")
                player[key] = "None"
        if game == "LE3":
            for n, hotkey in enumerate(player["hotkeys"]):
                if hotkey["power_name"].lower() in gone:
                    note(f"player.hotkeys.{n}", dict(hotkey), dict(pawn_name="None", power_name="None"))
                    hotkey.update(pawn_name="None", power_name="None")
    elif want is None and spec.get("class"):
        refused.append(f"class: the base's pawn {player['class_name']} isn't a class the table knows")

    for power in spec.get("powers", []):
        row = find_power(table, game, want, power["name"]) if "class" not in power else dict(name=power["name"], **{"class": power["class"]})
        path = row["class"].lower()
        entry = next((p for p in powers if p["power_class_name"].lower() == path or p["name"].lower() == power["name"].lower()), None)
        if entry is None:
            entry = dict(name=row["name"], rank=0.0, power_class_name=row["class"], wheel_display_index=0)
            if game == "LE3":
                entry = dict(name=row["name"], rank=0.0, **{f"evolved_choice_{k}": 0 for k in range(6)},
                             power_class_name=row["class"], wheel_display_index=0)
            powers.append(entry)
            changes.append(dict(path="player.powers (added)", before=None, after=row["name"]))
        rank = float(power.get("rank", 1))
        note(f"player.powers.{entry['name']}.rank", entry["rank"], rank)
        entry["rank"] = rank
        if game == "LE3":
            choices = power.get("choices", [])
            want_choices = [0] * 6
            for step, choice in enumerate(choices):  # [verify] read off real saves: rank 4+n's pair, the chosen one holds n+1
                want_choices[2 * step + choice - 1] = step + 1
            before = [entry[f"evolved_choice_{k}"] for k in range(6)]
            if choices or any(before[2 * s] or before[2 * s + 1] for s in range(max(0, int(rank) - 3), 3)):
                for k in range(6):
                    entry[f"evolved_choice_{k}"] = want_choices[k]
                note(f"player.powers.{entry['name']}.evolved_choice", before, want_choices)

    equip = spec.get("equip")
    if equip:
        row = find_power(table, game, want, equip)
        mapped = short(row["class"]) if row else equip
        if all(player[f"mapped_power_{k}"].lower() != mapped.lower() for k in (1, 2, 3)):
            slot = next((k for k in (1, 2, 3) if player[f"mapped_power_{k}"] in ("None", "")), 1)
            note(f"player.mapped_power_{slot}", player[f"mapped_power_{slot}"], mapped)
            player[f"mapped_power_{slot}"] = mapped
        if game == "LE3" and all(h["power_name"].lower() != (row["name"] if row else equip).lower() for h in player["hotkeys"]):
            free = next((n for n, h in enumerate(player["hotkeys"]) if h["power_name"] == "None"), None)
            if free is not None:
                note(f"player.hotkeys.{free}", dict(player["hotkeys"][free]), dict(pawn_name="Player", power_name=row["name"] if row else equip))
                player["hotkeys"][free].update(pawn_name="Player", power_name=row["name"] if row else equip)

    for slot, cls in spec.get("weapons", {}).items():
        note(f"player.weapons_loadout.{slot}", player["weapons_loadout"][slot], cls)
        player["weapons_loadout"][slot] = cls
        carried = any(short(w["class_name"]).lower() == short(cls).lower() for w in player["weapons"])
        if not carried and game == "LE3" and player["weapons"]:
            # ME3: a carried record of its own, shaped as the base's first one (a fresh magazine, not drawn); the save's load
            # makes the weapon from it (heavy loot's check gives the grenade launcher this way, 2026-12-03).
            entry = dict(player["weapons"][0], class_name=short(cls), ammo_used_count=0, ammo_total=10, current_weapon=False,
                         was_last_weapon=False, ammo_power_name="None", ammo_power_source_tag="None")
            player["weapons"].append(entry)
            changes.append(dict(path="player.weapons (added)", before=None, after=cls))
        elif not carried:
            refused.append(f"weapon {cls}: in the loadout only; the carried list keeps the base's (the game's rebuild of it is [verify]; "
                           "or `mevr give` at run time if its class is loaded)")

    place = spec.get("place")
    if place:
        for axis in "xyz":
            note(f"location.{axis}", data["location"][axis], float(place[axis]))
            data["location"][axis] = float(place[axis])
        if "yaw" in place:
            units = int(round((place["yaw"] % 360.0) * 65536 / 360.0)) % 65536
            note("rotation.yaw", data["rotation"]["yaw"], units)
            data["rotation"]["yaw"] = units

    if spec.get("squad"):
        refused.append("squad: the level's party is chosen in the game (its squad screen); checked, not written")
    return changes, refused


# ---- ME1's save adapter ----

def me1_save(save, spec, table):
    data, player = save.data, save.data["player"]
    changes, refused = [], []
    if spec.get("class"):
        want = table["LE1"]["classes"][spec["class"]]["playerClass"]
        if player["player_class"] != want:
            refused.append(f"class {spec['class']}: ME1's class is the career's (player_class {player['player_class']}); "
                           "use a career of that class, or give its powers as bonus talents")
    level = spec.get("level", {})
    if level.get("map") and level.get("via", "save") == "save" and level["map"].lower() != str(data["base_level_name"]).lower():
        before = str(data["base_level_name"])
        save.set_level(level["map"])
        changes.append(dict(path="base_level_name", before=before, after=level["map"]))
    place = spec.get("place")
    if place:
        before = (dict(data["location"]), data["rotation"])
        save.set_place((place["x"], place["y"], place["z"]), place.get("yaw"))
        changes.append(dict(path="location/rotation", before=str(before), after=str((dict(data["location"]), data["rotation"]))))
    if spec.get("weapons"):
        refused.append("weapons: ME1's inventory isn't written by the save adapter")
    if spec.get("squad"):
        refused.append("squad: the party is chosen in the game; checked, not written")
    return changes, refused


def write_save(spec, base, out, receipt=None):
    spec = validate(spec)
    game = spec["game"]
    module = save_module(game)
    table = classes()
    out = Path(out)
    if out.exists() or (receipt and Path(receipt).exists()):
        raise ComboError("the output save and receipt must be new files")
    raw_in = Path(base).read_bytes()
    if game == "LE1":
        save = module.Save.load(str(base))
        changes, refused = me1_save(save, spec, table)
        save.stamp_now()
        save.set_file_name(out.stem)
        save.save(str(out))
        module.Save.load(str(out))  # parses again
    else:
        save = module.Save.load(base)
        changes, refused = sequel_save(save, spec, table)
        rebuilt = save.rebuild()  # every field encoded again from the edited values, then parsed again
        with out.open("xb") as stream:
            stream.write(rebuilt.raw)
    result = dict(schema_version=1, operation="qa-combo-save", game=game, spec=spec["id"],
                  input_sha256=hashlib.sha256(raw_in).hexdigest(), output_sha256=hashlib.sha256(out.read_bytes()).hexdigest(),
                  changes=changes, refused=refused, evidence="offline; the game's load and the cast are run.ps1's")
    if receipt:
        with Path(receipt).open("x", encoding="utf-8") as stream:
            stream.write(json.dumps(result, indent=2) + "\n")
    return result


# ---- The runtime adapter: console lines after the load ----

def console_lines(spec, table=None):
    """The lines run.ps1 sends after the load: grants the save can't carry, ranks made sure, the spec's own lines."""
    table = table or classes()
    spec = validate(spec, table)
    game, lines = spec["game"], []
    for power in spec.get("powers", []):
        rank = power.get("rank", 1)
        if game == "LE1":
            row = find_power(table, "LE1", spec.get("class"), power["name"])
            bonus = power.get("bonusId", row.get("bonusId") if row else None)
            lines += [f"GiveBonusTalent {bonus}", f"ScaleTalentByIncrement {bonus} {int(rank)}"]
        else:
            row = find_power(table, game, spec.get("class"), power["name"]) if "class" not in power else dict(name=power["name"], **{"class": power["class"]})
            package = power.get("package") or (table[game]["classes"][spec["class"]].get("package") if spec.get("class") and game == "LE2" else None)
            # The save carries it; `power` only adds it when the load didn't (the class must be loadable), then the rank.
            lines.append(f"mevr qa power {row['class']} {rank:g}" + (f" {package}" if package else ""))
    place = spec.get("place")
    if place and game == "LE1" and not spec.get("base", {}).get("save"):  # no save to carry it: the game's own SetLocation
        lines.append(f"mevr qa place {place['x']:g} {place['y']:g} {place['z']:g}" + (f" {place['yaw']:g}" if "yaw" in place else ""))
    lines += spec.get("console", [])
    return lines


# ---- The check: `mevr qa status` against the spec ----

def check(spec, status, table=None):
    """Each item of the spec as applied, not applied or unchecked, from the game's own answer (`mevr qa status`)."""
    table = table or classes()
    spec = validate(spec, table)
    game, rows = spec["game"], []

    def row(item, ok, seen):
        rows.append(dict(item=item, ok=ok, seen=seen))

    if status.get("game") != game:
        row("game", False, status.get("game"))
    if spec.get("class"):
        pawn = status.get("pawnClass", "")
        if game != "LE1":
            row(f"class {spec['class']}", f"player{spec['class']}".lower() in pawn.lower(), pawn)
        else:  # ME1's class is the career's: the save's player_class (the runner checks the base), not the pawn's
            row(f"class {spec['class']}", None, "the career's class (not read in the game)")
    powers = {p.get("name", "").lower(): p for p in status.get("powers", [])}
    by_class = {short(p.get("class", "")).lower(): p for p in status.get("powers", [])}
    wheel = status.get("wheel", {}) or {}
    for power in spec.get("powers", []):
        want = power.get("rank", 1)
        if game == "LE1":
            names = [r.lower() for r in wheel.get("roster", [])]
            ok = power["name"].lower() in names
            row(f"power {power['name']}", ok, "on the wheel" if ok else f"wheel roster {wheel.get('roster')}")
            continue
        found = by_class.get(short(power.get("class", "")).lower()) if power.get("class") else None
        if found is None:
            r = find_power(table, game, spec.get("class"), power["name"])
            found = by_class.get(short(r["class"]).lower()) if r else None
        found = found or powers.get(power["name"].lower())
        if found is None:
            row(f"power {power['name']} rank {want:g}", False, "missing")
        else:
            ok = abs(float(found.get("rank", -1)) - want) < 1e-3
            row(f"power {power['name']} rank {want:g}", ok, f"rank {found.get('rank')}" + (", evolved" if found.get("evolved") else ""))
    if spec.get("equip"):
        equipped = wheel.get("equipped", "") or status.get("mappedPower", "")
        r = find_power(table, game, spec.get("class"), spec["equip"])
        names = {spec["equip"].lower()} | ({r["name"].lower(), short(r["class"]).lower()} if r and "class" in r else set())
        row(f"equip {spec['equip']}", equipped.lower() in names or any(n in equipped.lower() for n in names), equipped)
    carried = [short(w).lower() for w in status.get("weapons", [])]
    for slot, cls in spec.get("weapons", {}).items():
        row(f"weapon {short(cls)}", short(cls).lower() in carried, status.get("weapons"))
    for tag in spec.get("squad", []):
        squad = json.dumps(status.get("squad", "")).lower()
        row(f"squad {tag}", tag.lower() in squad, status.get("squad"))
    level = spec.get("level", {})
    if level.get("map"):
        world = str(status.get("world", ""))
        row(f"level {level['map']}", world.lower().startswith(level["map"].lower()), world)
    place = spec.get("place")
    if place and status.get("place"):
        at = status["place"]
        d = math.dist((at["x"], at["y"]), (place["x"], place["y"]))
        row("place", d < 300.0, f"{d / 100.0:.1f} m from it")
    return dict(spec=spec["id"], game=game, passed=all(r["ok"] is not False for r in rows), rows=rows)


def matrix(path):
    data = read_json(path)
    if not isinstance(data, dict) or data.keys() - {"schema_version", "id", "specs", "description"} or data.get("schema_version") != 1:
        raise ComboError("a matrix is {schema_version: 1, id, specs: [paths relative to it]}")
    base = Path(path).resolve().parent
    out = []
    for item in data["specs"]:
        spec_path = (base / item).resolve()
        validate(read_json(spec_path))
        out.append(spec_path)
    return out


def plan(spec, base=None):
    """What each adapter will do with the spec (and, with a base save, what it can't)."""
    table = classes()
    spec = validate(spec, table)
    steps = []
    if base:
        module = save_module(spec["game"])
        save = module.Save.load(str(base) if spec["game"] == "LE1" else base)
        changes, refused = (me1_save if spec["game"] == "LE1" else sequel_save)(save, spec, table)
        steps += [dict(how="save", **c) for c in changes] + [dict(how="refused", why=r) for r in refused]
    else:
        steps.append(dict(how="save", what="class, powers, ranks, mapped powers, loadout, place (needs --base to list)"))
    steps += [dict(how="console", line=l) for l in console_lines(spec, table)]
    if spec.get("equip"):
        steps.append(dict(how="run", what=f"equip {spec['equip']} through the power wheel (mevr powerwheel open/pick/equip)"))
    if spec.get("probe", "status") == "cast":
        steps.append(dict(how="run", what="cast the equipped power at the nearest hostile (lock, push), then read the wheel's casts"))
    steps.append(dict(how="check", what="mevr qa status against the spec"))
    return dict(spec=spec["id"], game=spec["game"], steps=steps)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("plan")
    p.add_argument("spec")
    p.add_argument("--base")
    p = sub.add_parser("save")
    p.add_argument("spec")
    p.add_argument("--base", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--receipt")
    p = sub.add_parser("console")
    p.add_argument("spec")
    p = sub.add_parser("check")
    p.add_argument("spec")
    p.add_argument("--status", required=True)
    p = sub.add_parser("matrix")
    p.add_argument("matrix")
    p = sub.add_parser("validate")
    p.add_argument("specs", nargs="+")
    args = parser.parse_args(argv)
    try:
        if args.command == "plan":
            print(json.dumps(plan(read_json(args.spec), args.base), indent=2))
        elif args.command == "save":
            print(json.dumps(write_save(read_json(args.spec), args.base, args.out, args.receipt), indent=2))
        elif args.command == "console":
            print("\n".join(console_lines(read_json(args.spec))))
        elif args.command == "check":
            result = check(read_json(args.spec), read_json(args.status))
            print(json.dumps(result, indent=2))
            return 0 if result["passed"] else 1
        elif args.command == "matrix":
            print("\n".join(str(p) for p in matrix(args.matrix)))
        else:
            for path in args.specs:
                validate(read_json(path))
                print(f"ok {path}")
        return 0
    except (ComboError, OSError, KeyError) as exc:
        print(f"qa combo: {exc}", file=sys.stderr)
        return 2
    except Exception as exc:  # the save modules' own refusals (SaveError) and the rest
        print(f"qa combo: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
