# SPDX-License-Identifier: MIT
"""Lazarus (ME2's BioP_ProCer) fixtures at a later level state, from a save made earlier in the level (lane BETA5).

ME2's Lazarus runs one state machine: the plot integer ProCer_LevelState (plot.integers.477) is switched by each tutorial's
own SequenceReference (NewState 35, 36, 37, ... 120), and the level's CheckLevelState remote event fires the LS<n> sequences
of the state it finds (research/le2-tutorial-gates.md "The level states"). A save restores that state, the streaming levels it
records as loaded and visible, and the place: so a copy of an early save with the state, the room's levels and a floor point in
the room changed is the game's own resume at that tutorial. The runner cannot stream ME2's rooms otherwise (no `streamlevelin`;
a pawn put in a room whose art level isn't visible falls through the world).

    python -I tools/le2-halcyon-run/lazarus-fixture.py <a Lazarus save copy> <new .pcsav> --state 35|65|82|85|90 [--receipt out.json]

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
          "streaming_state:stream_leading_00": True, "streaming_state:stream_wilson_00": True}),
}
STATE_PLOT = "plot.integers.477"  # ProCer_LevelState (BioSeqVar_StoryManagerInt m_nIndex=477)


def load_tool():
    spec = importlib.util.spec_from_file_location("le2_save", ROOT / "tools" / "le2-save.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def recipe_for(le2, save, state):
    what, (x, y, z), visible, loaded, extra = ROOMS[state]
    if save.data.get("base_level_name", "").lower() != "biop_procer":
        raise le2.SaveError("not a Lazarus save (base level %s)" % save.data.get("base_level_name"))
    names = {level["name"].lower(): i for i, level in enumerate(save.data["levels"])}
    edits = {STATE_PLOT: state, "location.x": x, "location.y": y, "location.z": z}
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
    return dict(schema_version=1, id="lazarus-ls%d" % state, expected_input_sha256=le2.sha256(save.raw),
                description="Lazarus at level state %d: %s (tools/le2-halcyon-run/lazarus-fixture.py)" % (state, what),
                expect={path: save.value(path) for path in edits}, set=edits)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("output")
    parser.add_argument("--state", type=int, required=True, choices=sorted(ROOMS))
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
    print("lazarus-fixture: state %s -> %d (%s), %d edits -> %s" % (save.value(STATE_PLOT), args.state, ROOMS[args.state][0],
                                                                    len(changes), args.output))
    return 0


if __name__ == "__main__":
    sys.exit(main())
