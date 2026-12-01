<!-- SPDX-License-Identifier: MIT -->
# Dance stage (local)

A companion in Shepard's quarters, looping the clubs' exotic dances, in the jiggle-rigged body with the club dancers' boost.
ME3 works for Liara (2026-11-26); ME2 (Afterlife) and ME1 (Chora's Den) are next. Development build only (the console request
file). Not offered in any menu; the dance package is built from the player's own files and never leaves the machine.

## Use

```powershell
tools\dance-stage\build.ps1 -Game LE3      # once, game closed: build MEVR_Dances_LE3.pcc and add its TOC entry
tools\dance-stage\stage.ps1                # in the game, on the Normandy (the cabin): Liara dances 2 m in front of Shepard
tools\dance-stage\stage.ps1 -CycleS 0      # one dance (default: the next one every 30 s)
tools\dance-stage\stage.ps1 -Next          # the next dance now
tools\dance-stage\stage.ps1 -Stop          # put back, her level unloaded
tools\dance-stage\build.ps1 -Game LE3 -Uninstall
```

The mod side, `mevr dance ...` (game/DanceStage): `load`, `list`, `stream <level>`, `pending`, `add <who> <dance|any>
[slot|bed] [rate]`, `head <who> <mesh text> [material text]`, `show <who>`, `move <who> <slot|bed>`, `next`, `cycle <s>|off`,
`stop`, `status`. Dancers are game/Hair's club people wherever they are (`hair::SetDancers`): `[Hair] clubJiggle` (x2) and
the club size (Liara's LIAd has no baked club copy: the uniform fallback, breasts +8%, glutes +5.5%, cap 1.10).

## How Liara is brought in (the route that works)

1. `mevr dance stream BioD_Nor_130RomLiara`: her romance level loaded HIDDEN, every SequenceEvent in it `bEnabled = false`,
   then shown. Only so her conversation archetype `char_henchmen.Archetypes.Liara.VariantN.LiaraN_NC_Conv` is in memory.
2. `mevr instances SFXStuntActor LiaraN_NC_Conv` then `mevr spawnarch 0 X Y Z 0 noai`: a fresh stunt actor from that
   archetype beside Shepard (X+100 of his place from `mevr state`). game/Hair puts her rigged LIAd body on by itself
   (`MEVR_Bodies_LE3.ASA_ARM_LIAd_MDL_MEVR`, jiggle x1, x2 as a dancer).
3. `mevr dance add PersistentLevel.SFXStuntActor_N standing 0`: on the arc, her body's `MatineeAnim` node, our set added
   to her AnimSets.
4. `mevr dance head PersistentLevel.SFXStuntActor_N PROLiara_R.Liara.ASA_HED_PROBASE_MDL ASA_HED_PROLiara_Mat_1a`: the head
   mesh and her material on her HeadMesh component, following the body. Her own face morph is not applied (plainer face).

## What went wrong on the way (read before changing anything)

- **The dance package crashed the game on load** (`MassEffect3.exe+0x11A671`, reading 0, inside DynamicLoadObject; the
  hidden error is UnSkeletalAnim.cpp's "Animation compression method out of date for sequence"). Twice:
  - copying sequences with their dependencies brought the club level's forced `BIOG_HMF_AM_A` package along;
  - sequences under our own AnimSet: ME3's sequences live at a package's root, owned by a `BioAnimSetData`
    (`m_pBioAnimSetData`), never inside an AnimSet. Fixed: sequences and the set data at our package's root, no forced
    exports, nothing ported by dependency (tools/rig/Dances.cs). `--compare` checks our copies byte for byte.
- **Our AnimSet loads with an empty `Sequences`** (and ME3's AnimSet has no `TrackBoneNames`: the tracks are the set data's),
  so the mod fills `Sequences` from the package's loaded sequences at `mevr dance load`. Nothing references the set, so the
  collector frees it within seconds: `add` loads it in the same tick (then a body's AnimSets holds it).
- **Streaming a romance level in starts its scene** (its level-loaded event): the game goes to its cinematic (mode 8, the 3D
  screen), its music loops, and the actors are moved by its matinees. Stopping the `SeqAct_Interp`s does NOT end it; the
  `BioSeqAct_BioToggleCinematicMode` Disable input (1) does, but drops Shepard at the world origin (`mevr setloc` him back).
  Firing the level's `BioSeqAct_SetActive` actions carried the scene on to its second part. Hence `mevr dance stream`
  (events off before the level shows) and never firing anything in that level.
- **The level's own Liara (`SFXStuntActor_20`) is unusable**: her scene builds her. At rest she sits at the world origin,
  her Head/Hair/Gear components have no mesh, and with the scene off she stays that way. A fresh spawn from the archetype
  has no head mesh either (the game assembles the morph head): `mevr dance head` puts one on.
- **A spawned actor's short name can be another actor's** (2026-11-30): `PersistentLevel.SFXStuntActor_0` is Liara's spawn in
  `BioP_Nor` and also Joker's actor in `BioD_Nor_001Global`; `mevr dance add`/`head` match by name part, so Joker danced and
  got Liara's head mesh (`dance stop` does not put a head back: a load does). stage.ps1 now passes the full path
  (`BioP_Nor.TheWorld.PersistentLevel.SFXStuntActor_N`); `mevr dance add`'s first match should become an exact one.
- **`mevr hair stream <name>` matches by name part**: `RomLiara` also loaded `RomLiara2`, whose Liara stood on the player.
  `mevr dance stream` matches the whole name. `mevr instances` filters case-sensitively (use the lower-case level name).
- **Placement**: Shepard's pawn is not where the player stands in the room, and his facing is not the head's; "1.1 m
  ahead" missed the bed. The bed search (`bed`: downward traces in 2.5 m for a surface 30-80 units up) found a 0.7-0.8 m
  surface 1.8-2.1 m away that wasn't the bed. A romance actor's own spot is the origin (useless).
- **The game pauses while the player chats** (Virtual Desktop takes focus: game mode 9, GUI). Kismet and the cycle wait for
  the unpause; snapshots then show the pause menu.
- **A hot reload of the mod drops every dancer** (Shutdown puts them back): add again after a rebuild. One hot reload froze
  the game thread (13:47:23, generation 7, not explained); restarting the game fixed it.
- **The console script's exit code**: `$LASTEXITCODE` from an earlier native command in the caller's shell read as a
  failure; stage.ps1 resets it before every call.

## Status

- Miranda (ME3, 2026-11-30): `stage.ps1 -Who miranda`, seen in a snapshot dancing in her rigged underwear body with her own
  head and hair. A human-female conversation actor (`HumanFemale_ARC_MTR_Conversation`, already in memory: no level to
  stream), her body `MEVR_Miranda.HMF_ARM_NKDc_MEVR` (`mevr hair body`), head `BIOG_HMF_HED_PROMorph_R.PROMiranda.HMF_HED_PROMiranda_MDL`
  and hair `BIOG_HMF_HIR_PRO.Hair_PROMiranda.HMF_HIR_PROMiranda_MDL` (`mevr dance head` / `hair`, loaded by full path). On
  Liara's actor it failed: the asari skeleton kept the blue body and the hair stretched into a spike.
- The room (`mevr dance room`, `stage.ps1 -ClearRoom`, opt-in): its first version hid whole StaticMeshCollectionActors, which
  hold the cabin's walls and floor (the cabin went black, 2026-11-30); collection actors now hide only the components in range.
  Not yet seen working in the game.

- Liara (ME3): working by the route above, seen in a snapshot (nude, head on, dancing, 2026-11-26).
- Ashley (`BioD_Nor_131RomAshley`, ASHc; `-Underwear` NKDc) and Traynor (`BioD_Nor_135RomTraynor`, NKDc): not working yet.
  They need the same route: their conversation archetypes (`char_henchmen.Archetypes.Ashley.VariantN.AshleyN_NC_Conversation`,
  `biochar_nor.Archetypes.nor_comm_naked_Con`) and their head meshes and materials (Ashley's `biog_hmf_hir_pro.Hair_PROAshley`
  hair too) in stage.ps1's `$cast`.
- The bed: not working (see Placement). A next try: the player's head place and facing from the snapshot JSON / host view
  rather than the pawn, or a fixed spot measured once in the cabin.
- ME2 and ME1: not started. ME2's dances are `HMF_WI_Dancing_Sexy_Beam_01..03` (pole), `Sexy_Wall_01..03` in
  `BioD_OmgHub_200Den`/`220DenBar` and `BioD_Nor_002CabinKelly`; ME1's `HMF_AM_Towny_AM_DanceSexyKneeling00..02`,
  `DanceSexyStanding` in `BIOA_STA60_05women_DSG`. Expect the same crash class on the package and the same scene problems.

## The dances (ME3)

`MEVR_Dances_LE3.pcc`, 7 sequences from `BioD_CitHub_WardsFlux*` (Purgatory): `HMF_AM_Towny_AM_DanceSexyStanding`,
`Kneeling01`, `Kneeling04`, `HMF_WI_Dancing_Sexy_Pod_01..03`, `Sexy_Wall_02`. `mevr-rig dances <out> <regex> <sources...>`.
