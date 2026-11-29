# SPDX-License-Identifier: MIT
"""Lazarus (ME2's BioP_ProCer) fixtures at a later level state, from a save made earlier in the level (lane BETA5).

ME2's Lazarus runs one state machine: the plot integer ProCer_LevelState (plot.integers.477) is switched by each tutorial's
own SequenceReference (NewState 35, 36, 37, ... 120), and the level's CheckLevelState remote event fires the LS<n> sequences
of the state it finds (research/le2-tutorial-gates.md "The level states"). A save restores that state, the streaming levels it
records as loaded and visible, and the place: so a copy of an early save with the state, the room's levels and a floor point in
the room changed is the game's own resume at that tutorial. The runner cannot stream ME2's rooms otherwise (no `streamlevelin`;
a pawn put in a room whose art level isn't visible falls through the world).

    python -I tools/le2-halcyon-run/lazarus-fixture.py <a Lazarus save copy> <new .pcsav> --state 35|65|82|85|90|100|veetor [--receipt out.json]

`veetor` is Freedom's Progress (BioP_ProFre) before Veetor's door, from a save at its courtyard (T15's pre-Veetor fixture).

The input is read only and the output must not exist (tools/le2-save.py's rules: every edit declared with its value before,
the CRC rewritten, byte-preserving otherwise). Put the output in the career folder under a slot of the run's own (Save_0091...;
never over the player's saves): tools/le2-halcyon-run/restore.ps1 moves it aside at the end. Load it with load.ps1 -Save.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]

# state: (what it is, a floor point in the room (Shepard's place), visible levels, loaded levels, other edits). The points are
# beside the rooms' cover links (BioD_ProCer_*'s CoverLink locations, conversation-scan --class-dump CoverLink) and were stood on.
ROOMS = {
    35: ("150ServerRoom: LS35 (use the grenade launcher's point of interest), then LS36 (equip it on the weapon wheel)",
         (2096.0, -33343.0, 1050.0),
         ["BioD_ProCer_150ServerRoom", "BioD_ProCer_120Observe", "BioA_ProCer_150", "BioA_ProCer_160", "BioA_ProCer_170",
          "BioA_ProCer_140", "BioA_ProCer_100"],
         ["Biod_Procer_170logtrans"], {}),
    65: ("200Catwalk: LS65 (the forced cover at CoverLink_3 slot 2, Pull at BioSquadCombat_4)",
         (300.0, -25950.0, 960.0),
         ["BioD_ProCer_200Catwalk", "BioD_ProCer_220ctrltrans", "BioH_Leading_00", "BioA_ProCer_170", "BioA_ProCer_200",
          "BioA_ProCer_210", "BioA_ProCer_220", "BioA_ProCer_230", "BioA_ProCer_240"],
         ["Biod_Procer_170logtrans", "BioH_Vixen_00"], {}),
    # The game's own way into LS85 (lane BETA6): LS82's medi-gel pickup (StaticMeshActor_1157 at 6656 -22493 1328, used with A)
    # gives the medi-gel and makes Wilson join the squad (plot transitions 573 "Wilson joined", 1580 "Wilson in squad"), then
    # sets state 85. The point is the room's PathNode_6, 13.7 m from the pickup; walk there.
    82: ("250ControlRoom: LS82 (pick up the medi-gel: Wilson joins the squad), then LS85 (First Aid)",
         (6600.0, -23862.0, 1360.0),
         ["BioD_ProCer_250ControlRoom", "BioD_ProCer_220ctrltrans", "bioh_wilson", "BioH_Leading_00", "BioA_ProCer_200",
          "BioA_ProCer_240", "BioA_ProCer_250", "BioA_ProCer_260", "BioA_ProCer_270", "BioA_ProCer_280"],
         ["BioD_ProCer_300ShuttleBay", "BioH_Vixen_00"], {}),
    85: ("250ControlRoom: LS85 (First Aid with Wilson hurt; medi-gel given)",
         (4700.0, -24288.0, 960.0),
         ["BioD_ProCer_250ControlRoom", "BioD_ProCer_220ctrltrans", "bioh_wilson", "BioH_Leading_00", "BioA_ProCer_200",
          "BioA_ProCer_240", "BioA_ProCer_250", "BioA_ProCer_260", "BioA_ProCer_270", "BioA_ProCer_280"],
         ["BioD_ProCer_300ShuttleBay", "BioH_Vixen_00"], {"player.medigel": 3}),
    # The shuttle bay (lane BETA9): LS90 is the door SFXDoor_13 (8000 -20955 1045; its Opened sets state 95), LS95 the mechs'
    # fight (state 100 once its four combat squads are dead), LS100 Miranda's conversation by SFXPointOfInterest_3 (A), LS110
    # the shuttle's conversation and its movies (state 120). Shepard stands at the corridor's PathNode_264 (250ControlRoom's,
    # 0.3 m before the door), facing it. The squad is the game's at that point, Jacob and Wilson: their in-squad plot bools
    # (BioP_ProCer's LookupHenchmanFromPlotManager: 22 "Jacob or Joe", 1665 "Wilson"; 21 is Miranda's) and their henchman
    # levels' streaming states, as the Freedom's Progress saves record Jacob's and Miranda's.
    90: ("300ShuttleBay: LS90 (open SFXDoor_13), LS95 (the mechs), LS100/LS110 (Miranda, the shuttle)",
         (8097.0, -21270.0, 1130.0),
         ["BioD_ProCer_250ControlRoom", "BioD_ProCer_300ShuttleBay", "bioh_wilson", "BioH_Leading_00", "BioA_ProCer_250",
          "BioA_ProCer_260", "BioA_ProCer_270", "BioA_ProCer_280", "BioA_ProCer_300", "BioA_ProCer_310"],
         ["BioD_ProCer_220ctrltrans", "BioD_Procer_350BriefRoom", "BioA_ProCer_350", "BioH_Vixen_00"],
         {"player.medigel": 3, "plot.booleans.22": True, "plot.booleans.1665": True, "rotation.yaw": 16384,
          "streaming_state:stream_leading_00": True, "streaming_state:stream_wilson_00": True,
          # the pistol loaded and five clips (a player has picked up clips since LS10; the early save's pistol is empty)
          "player.weapons.0.ammo_used_count": 0, "player.weapons.0.ammo_total": 60}),
    # Miranda's first meeting (lane AUD2, research/96): the shuttle bay after the mechs (state 100: LS100 unlocks SFXDoor_0 and
    # makes the level's ShuttleAutoSave; LS95's mechs are never spawned), Shepard 1.6 m east of SFXPointOfInterest_3 (4990 -16896
    # 1384, the door-shaped point of interest whose use starts procer_vixen_intro_d_dlg through state 110), facing it (west).
    100: ("300ShuttleBay: LS100 (A at SFXPointOfInterest_3: Miranda's conversation procer_vixen_intro_d), LS110 (the shuttle)",
          (5150.0, -16896.0, 1331.0),
          ["BioD_ProCer_250ControlRoom", "BioD_ProCer_300ShuttleBay", "bioh_wilson", "BioH_Leading_00", "BioA_ProCer_250",
           "BioA_ProCer_260", "BioA_ProCer_270", "BioA_ProCer_280", "BioA_ProCer_300", "BioA_ProCer_310"],
          ["BioD_ProCer_220ctrltrans", "BioD_Procer_350BriefRoom", "BioA_ProCer_350", "BioH_Vixen_00"],
          {"player.medigel": 3, "plot.booleans.22": True, "plot.booleans.1665": True, "rotation.yaw": 32768,
           "streaming_state:stream_leading_00": True, "streaming_state:stream_wilson_00": True,
           "player.weapons.0.ammo_used_count": 0, "player.weapons.0.ammo_total": 60}),
    # Freedom's Progress (BioP_ProFre; lane BETA9), from a save at the courtyard (the 400Turrets, 300Drones and 500Warhouse
    # levels loaded and shown, the follower tutorial ahead: the test career's AutoSave): before Veetor's door SFXDoor_16
    # (-9900 750 -13400, BioD_ProFre_501Veetor's), the heavy mech dead. The door's Veetor_Door sequence opens only with
    # "Heavy Mech Dead?" (1981); used with A it makes the authored autosave (Autosave: 1933 "Armour_Tutorial_Success?" true,
    # 2431 "AutoSave_Veetor" false), then profre_veetor_door_d_dlg (T15's interrupt). 1928 and 2325 are the follower
    # tutorial's success and the heavy mech's door. Shepard at 500Warhouse's PathNode_145's platform, facing the door (south).
    "veetor": ("501Veetor: before Veetor's door SFXDoor_16 (A: the authored autosave, then Veetor's conversation)",
               (-9900.0, 1000.0, -13310.0),
               ["BioD_ProFre_500Warhouse", "BioD_ProFre_501Veetor", "BioA_ProFre_190Arena", "BioD_ProFre_400Turrets"],
               ["BioA_ProFre_500IlluMan"],
               {"plot.booleans.1981": True, "plot.booleans.1933": True, "plot.booleans.1928": True,
                "plot.booleans.2325": True, "rotation.yaw": 49152}),
}
STATE_PLOT = "plot.integers.477"  # ProCer_LevelState (BioSeqVar_StoryManagerInt m_nIndex=477)
BASE = {"veetor": "biop_profre"}  # a named place's base level; a number is Lazarus's level state (biop_procer)


def load_tool():
    spec = importlib.util.spec_from_file_location("le2_save", ROOT / "tools" / "le2-save.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def recipe_for(le2, save, state):
    what, (x, y, z), visible, loaded, extra = ROOMS[state]
    base = BASE.get(state, "biop_procer")
    if save.data.get("base_level_name", "").lower() != base:
        raise le2.SaveError("not a %s save (base level %s)" % (base, save.data.get("base_level_name")))
    names = {level["name"].lower(): i for i, level in enumerate(save.data["levels"])}
    edits = {"location.x": x, "location.y": y, "location.z": z}
    if isinstance(state, int):
        edits[STATE_PLOT] = state
    for name in visible + loaded:
        if name.lower() not in names:
            raise le2.SaveError("the save records no streaming level %s" % name)
        i = names[name.lower()]
        edits["levels.%d.should_be_loaded" % i] = True
        if name in visible:
            edits["levels.%d.should_be_visible" % i] = True
    states = {state["name"].lower(): i for i, state in enumerate(save.data["streaming_states"])}
    for key, value in extra.items():
        if key.startswith("streaming_state:"):  # a world streaming state by its name (a henchman's level)
            name = key.split(":", 1)[1].lower()
            if name not in states:
                raise le2.SaveError("the save records no streaming state %s" % name)
            edits["streaming_states.%d.is_active" % states[name]] = value
        else:
            edits[key] = value
    return dict(schema_version=1, id="lazarus-ls%s" % state if isinstance(state, int) else "profre-%s" % state,
                expected_input_sha256=le2.sha256(save.raw),
                description="%s %s: %s (tools/le2-halcyon-run/lazarus-fixture.py)" % (
                    "Lazarus at level state" if isinstance(state, int) else "Freedom's Progress at", state, what),
                expect={path: save.value(path) for path in edits}, set=edits)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("output")
    parser.add_argument("--state", required=True, type=lambda text: int(text) if text.isdigit() else text,
                        choices=sorted(ROOMS, key=str), help="a Lazarus level state, or a named place (veetor)")
    parser.add_argument("--receipt")
    args = parser.parse_args(argv)
    le2 = load_tool()
    try:
        save = le2.Save.load(args.input)
        recipe = recipe_for(le2, save, args.state)
        output, changes = save.prepare(recipe)
        receipt = le2.make_receipt("prepare", save, output, changes, recipe=recipe, recipe_raw=json.dumps(recipe).encode())
        le2.write_outputs(args.output, output.raw, args.receipt, receipt)
    except (le2.SaveError, OSError) as exc:
        print("lazarus-fixture: %s" % exc, file=sys.stderr)
        return 2
    print("lazarus-fixture: state %s -> %s (%s), %d edits -> %s" % (save.value(STATE_PLOT), args.state, ROOMS[args.state][0],
                                                                    len(changes), args.output))
    return 0


if __name__ == "__main__":
    sys.exit(main())
