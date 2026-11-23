# SPDX-License-Identifier: MIT
"""Offline checks of tools/qa-combos (research/88): the sequels' re-encoder byte for byte, the spec, the save adapters' edits
on synthetic saves, the console lines and the check. No private save is read unless QA_COMBO_TEST_SAVES names some (a
path-separated list of ME2/ME3 .pcsav files, read only): each must re-encode byte for byte and take a class change."""
import importlib.util
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


combo = load(ROOT / "tools" / "qa-combos" / "combo.py", "qa_combo")
le2_tests = load(ROOT / "tests" / "Le2SaveTests.py", "le2_save_tests")
le3_tests = load(ROOT / "tests" / "Le3SaveTests.py", "le3_save_tests")
le2 = combo.save_module("LE2")
le3 = combo.save_module("LE3")
TABLE = combo.classes()


def spec(**fields):
    base = dict(schema_version=1, id="t", game="LE2")
    base.update(fields)
    return base


def soldier_le2():
    """The synthetic LE2 save made a Soldier: the class's pawn and its powers, plus a shared one."""
    save = le2.Save(le2_tests.fixture())
    player = save.data["player"]
    player["class_name"] = "SFXGame.SFXPawn_PlayerSoldier"
    player["powers"] = [dict(name=p["name"], rank=1.0 if n == 0 else 0.0, power_class_name=p["class"], wheel_display_index=n)
                        for n, p in enumerate(TABLE["LE2"]["classes"]["Soldier"]["powers"])]
    player["powers"].append(dict(name="FirstAid", rank=1.0, power_class_name="SFXGameContent_Powers.SFXPower_FirstAid", wheel_display_index=2))
    player["mapped_power_2"] = "SFXPower_AdrenalineRush_Soldier"
    return save.rebuild()


class EncoderTests(unittest.TestCase):
    def test_le2_reencodes_the_synthetic_save_byte_for_byte(self):
        save = le2.Save(le2_tests.fixture())
        self.assertEqual(save.rebuild().raw, save.raw)

    def test_le3_reencodes_the_synthetic_save_byte_for_byte(self):
        save = le3.Save(le3_tests.fixture()[0])
        self.assertEqual(save.rebuild().raw, save.raw)

    def test_string_forms_kept_and_new_values_take_their_natural_form(self):
        save = le2.Save(le2_tests.fixture())
        self.assertLess(save.string_forms["debug_name"], 0)  # the fixture's wide name stays wide
        save.data["debug_name"] = "Renamed"
        save.data["player"]["first_name"] = "Šepard"  # cp1252 carries it: narrow
        save.data["base_level_name"] = "Ελληνικά"  # not cp1252: wide
        after = save.rebuild()
        self.assertEqual(after.data["debug_name"], "Renamed")
        self.assertLess(after.string_forms["debug_name"], 0)
        self.assertGreater(after.string_forms["player.first_name"], 0)
        self.assertLess(after.string_forms["base_level_name"], 0)
        self.assertEqual(after.data["base_level_name"], "Ελληνικά")

    def test_encoder_refuses_values_the_wire_cannot_carry(self):
        save = le2.Save(le2_tests.fixture())
        save.data["player"]["level"] = 2 ** 31
        with self.assertRaises(le2.SaveError):
            save.rebuild()
        save = le2.Save(le2_tests.fixture())
        save.data["difficulty"] = 9
        with self.assertRaises(le2.SaveError):
            save.rebuild()


class SpecTests(unittest.TestCase):
    def test_validate_normalises_and_refuses(self):
        self.assertEqual(combo.validate(spec(**{"class": "vanguard"}))["class"], "Vanguard")
        for bad in (spec(extra=1), spec(game="LE4"), spec(**{"class": "Wizard"}), spec(powers=[{"name": "Fireball"}]),
                    spec(powers=[{"name": "BioticCharge", "rank": 4}]), spec(powers=[{"name": "BioticCharge", "choices": [1]}]),
                    spec(game="LE3", powers=[{"name": "BioticCharge", "rank": 4, "choices": [1, 2]}]),
                    spec(game="LE1", powers=[{"name": "Throw"}]), spec(weapons={"knife": "A.B"}), spec(probe="dance"),
                    spec(id="no spaces")):
            with self.assertRaises(combo.ComboError, msg=json.dumps(bad)):
                combo.validate(bad)
        combo.validate(spec(game="LE3", **{"class": "Vanguard"}, powers=[{"name": "BioticCharge", "rank": 6, "choices": [1, 2, 2]}]))
        combo.validate(spec(game="LE1", powers=[{"name": "Throw", "bonusId": 49, "rank": 1}]))

    def test_class_tables_match_the_soldier_save_this_machine_had(self):
        # ME2's Soldier, as a real save lists it (research/88 section 3): six powers, the class's own copies.
        names = [p["class"].rsplit(".", 1)[-1] for p in TABLE["LE2"]["classes"]["Soldier"]["powers"]]
        self.assertEqual(sorted(names), sorted(["SFXPower_AdrenalineRush_Soldier", "SFXPower_ConcussiveShot_Soldier",
            "SFXPower_CryoAmmo_Soldier", "SFXPower_DisruptorAmmo_Soldier", "SFXPower_IncendiaryAmmo_Soldier", "SFXPower_SoldierPassive"]))
        vanguard = {p["name"]: p["class"] for p in TABLE["LE2"]["classes"]["Vanguard"]["powers"]}
        self.assertEqual(vanguard["BioticCharge"], "SFXGameContent_Powers.SFXPower_BioticCharge")
        self.assertEqual(TABLE["LE2"]["classes"]["Vanguard"]["package"], "SFXGamePawns.SFXCharacterClass_Vanguard")
        self.assertIn("BioticCharge", {p["name"] for p in TABLE["LE3"]["classes"]["Vanguard"]["powers"]})
        self.assertIn(49, {b["bonusId"] for b in TABLE["LE1"]["bonusTalents"]})


class Le2AdapterTests(unittest.TestCase):
    def test_class_change_swaps_the_class_powers_and_keeps_the_rest(self):
        save = soldier_le2()
        changes, refused = combo.sequel_save(save, combo.validate(spec(**{"class": "Vanguard"},
            powers=[{"name": "BioticCharge", "rank": 2}], equip="BioticCharge")), TABLE)
        after = save.rebuild()
        player = after.data["player"]
        self.assertEqual(player["class_name"], "SFXGame.SFXPawn_PlayerVanguard")
        classes = {p["power_class_name"] for p in player["powers"]}
        self.assertIn("SFXGameContent_Powers.SFXPower_BioticCharge", classes)
        self.assertIn("SFXGameContent_Powers.SFXPower_FirstAid", classes)  # shared: kept
        self.assertFalse(any(c.endswith("_Soldier") for c in classes))
        charge = next(p for p in player["powers"] if p["name"] == "BioticCharge")
        self.assertEqual(charge["rank"], 2.0)
        mapped = [player[f"mapped_power_{k}"] for k in (1, 2, 3)]
        self.assertNotIn("SFXPower_AdrenalineRush_Soldier", mapped)  # left with the Soldier
        self.assertIn("SFXPower_BioticCharge", mapped)
        self.assertEqual(refused, [])
        self.assertTrue(any(c["path"] == "player.class_name" for c in changes))
        # Everything else is as it was.
        before = soldier_le2().data
        for key in ("plot", "squad", "galaxy_map", "location", "base_level_name", "levels"):
            self.assertEqual(after.data[key], before[key], key)

    def test_place_weapons_level_and_squad(self):
        save = soldier_le2()
        _, refused = combo.sequel_save(save, combo.validate(spec(place={"x": 10, "y": -20, "z": 30.5, "yaw": 90},
            weapons={"pistol": "SFXGameContent_Inventory.SFXWeapon_HeavyPistol"}, level={"map": "BioP_ProFre"}, squad=["Jacob"])), TABLE)
        after = save.rebuild().data
        self.assertEqual(after["location"], {"x": 10.0, "y": -20.0, "z": 30.5})
        self.assertEqual(after["rotation"]["yaw"], 16384)
        self.assertEqual(after["player"]["weapons_loadout"]["pistol"], "SFXGameContent_Inventory.SFXWeapon_HeavyPistol")
        self.assertTrue(any(r.startswith("level BioP_ProFre") for r in refused))
        self.assertTrue(any(r.startswith("squad") for r in refused))
        self.assertTrue(any(r.startswith("weapon ") for r in refused))  # the synthetic save carries no heavy pistol

    def test_a_bonus_power_is_added(self):
        save = soldier_le2()
        combo.sequel_save(save, combo.validate(spec(powers=[{"name": "Slam", "rank": 3}])), TABLE)
        slam = next(p for p in save.rebuild().data["player"]["powers"] if p["name"] == "Slam")
        self.assertEqual((slam["power_class_name"], slam["rank"]), ("SFXGameContent_Powers.SFXPower_Crush_Player", 3.0))

    def test_write_save_makes_a_new_file_and_a_receipt(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder) / "base.pcsav"
            base.write_bytes(soldier_le2().raw)
            out, receipt = Path(folder) / "Save_0901.pcsav", Path(folder) / "receipt.json"
            result = combo.write_save(spec(**{"class": "Vanguard"}, powers=[{"name": "BioticCharge", "rank": 1}]), base, out, receipt)
            self.assertEqual(le2.Save.load(out).data["player"]["class_name"], "SFXGame.SFXPawn_PlayerVanguard")
            self.assertEqual(json.loads(receipt.read_text())["output_sha256"], result["output_sha256"])
            with self.assertRaises(combo.ComboError):
                combo.write_save(spec(), base, out)


class Le3AdapterTests(unittest.TestCase):
    def test_class_powers_choices_mapped_and_hotkeys(self):
        save = le3.Save(le3_tests.fixture()[0])
        player = save.data["player"]
        player["class_name"] = "SFXGame.SFXPawn_PlayerSoldier"
        player["powers"] = [dict(name=p["name"], rank=1.0, **{f"evolved_choice_{k}": 0 for k in range(6)}, power_class_name=p["class"],
                                 wheel_display_index=n) for n, p in enumerate(TABLE["LE3"]["classes"]["Soldier"]["powers"])]
        player["mapped_power_1"] = "SFXPowerCustomAction_AdrenalineRush"
        player["hotkeys"] = [dict(pawn_name="Player", power_name="AdrenalineRush")] + [dict(pawn_name="None", power_name="None")] * 7
        save = save.rebuild()
        combo.sequel_save(save, combo.validate(spec(game="LE3", **{"class": "Vanguard"},
            powers=[{"name": "BioticCharge", "rank": 6, "choices": [1, 2, 2]}], equip="BioticCharge")), TABLE)
        after = save.rebuild().data["player"]
        self.assertEqual(after["class_name"], "SFXGame.SFXPawn_PlayerVanguard")
        charge = next(p for p in after["powers"] if p["name"] == "BioticCharge")
        self.assertEqual([charge[f"evolved_choice_{k}"] for k in range(6)], [1, 0, 0, 2, 0, 3])  # as a real rank-6 Charge reads
        self.assertEqual(charge["rank"], 6.0)
        self.assertNotIn("AdrenalineRush", {p["name"] for p in after["powers"]})
        self.assertEqual(after["mapped_power_1"], "SFXPowerCustomAction_BioticCharge")
        self.assertEqual(after["hotkeys"][0], dict(pawn_name="Player", power_name="BioticCharge"))

    def test_a_noncombat_pawn_stays_noncombat(self):
        save = le3.Save(le3_tests.fixture()[0])
        save.data["player"]["class_name"] = "SFXGame.SFXPawn_PlayerSoldierNonCombat"
        save = save.rebuild()
        combo.sequel_save(save, combo.validate(spec(game="LE3", **{"class": "Adept"})), TABLE)
        self.assertEqual(save.rebuild().data["player"]["class_name"], "SFXGame.SFXPawn_PlayerAdeptNonCombat")


class RuntimeAndCheckTests(unittest.TestCase):
    def test_console_lines(self):
        lines = combo.console_lines(spec(**{"class": "Vanguard"}, powers=[{"name": "BioticCharge", "rank": 1}], console=["god"]))
        self.assertEqual(lines, ["mevr qa power SFXGameContent_Powers.SFXPower_BioticCharge 1 SFXGamePawns.SFXCharacterClass_Vanguard", "god"])
        self.assertEqual(combo.console_lines(spec(game="LE1", powers=[{"name": "Throw", "bonusId": 49, "rank": 1}])),
                         ["GiveBonusTalent 49", "ScaleTalentByIncrement 49 1"])

    def test_check_reads_the_status(self):
        s = spec(**{"class": "Vanguard"}, powers=[{"name": "BioticCharge", "rank": 1}], equip="BioticCharge", level={"map": "BioP_ProFre"},
                 squad=["Jacob"])
        status = {"game": "LE2", "world": "BioP_ProFre.TheWorld", "pawnClass": "SFXGame.SFXPawn_PlayerVanguard",
                  "powers": [{"name": "BioticCharge", "class": "SFXGameContent_Powers.SFXPower_BioticCharge", "rank": 1}],
                  "wheel": {"equipped": "BioticCharge", "roster": ["Biotic Charge"]}, "squad": {"members": [{"name": "Jacob Taylor"}]}}
        result = combo.check(s, status)
        self.assertTrue(result["passed"], result)
        status["powers"][0]["rank"] = 0
        status["pawnClass"] = "SFXGame.SFXPawn_PlayerSoldier"
        failed = {r["item"] for r in combo.check(s, status)["rows"] if not r["ok"]}
        self.assertEqual(failed, {"class Vanguard", "power BioticCharge rank 1"})

    def test_shipped_specs_and_matrices_validate(self):
        specs = sorted((ROOT / "tools" / "qa-combos" / "specs").glob("*.json"))
        self.assertTrue(specs)
        for path in specs:
            combo.validate(combo.read_json(path))
            combo.plan(combo.read_json(path))
        for path in sorted((ROOT / "tools" / "qa-combos" / "matrices").glob("*.json")):
            self.assertTrue(combo.matrix(path))


class PrivateCorpusTests(unittest.TestCase):
    def test_private_saves_reencode_and_take_a_class(self):
        paths = [Path(p) for p in os.environ.get("QA_COMBO_TEST_SAVES", "").split(os.pathsep) if p]
        if not paths:
            self.skipTest("QA_COMBO_TEST_SAVES not set")
        for path in paths:
            game = "LE2" if struct.unpack_from("<i", path.read_bytes())[0] == 30 else "LE3"
            module = combo.save_module(game)
            save = module.Save.load(path)
            self.assertEqual(save.rebuild().raw, save.raw, path.name)
            combo.sequel_save(save, combo.validate(spec(game=game, **{"class": "Vanguard"}, powers=[{"name": "BioticCharge", "rank": 1}])), TABLE)
            after = save.rebuild()
            self.assertIn("Vanguard", after.data["player"]["class_name"])


if __name__ == "__main__":
    unittest.main()
