<!-- SPDX-License-Identifier: MIT -->
# 132. ME2's Illusive Man calls as a projection in the player's room (feasibility, 2026-12-17)

**The owner, 2026-12-17:** in the Illusive Man's calls, stay in Shepard's room and see only his projection there, in first
person, instead of seeing him in his office in front of the dying star. This is the inverse of the owner's report of 2026-11-29
(`2026-11-29-204717-LE2`, docs/knowledge/first-person-dialogue/open-issues.md: his world revealed as the pad's scan rises).

**Verdict: feasible, with the pieces the mod already has.** The calls already keep Shepard's body in his own room (the Normandy's
comm room, the Cerberus station's). Only the game's cameras go to the office. The office stays loaded, and his pawn, chair, props,
lip sync and smoke play there. Two head-tracked scene captures of his chair, one per eye, can show him as a stereo projection in
front of the player. That is the game's own trick (section 2) done once per eye. The mod has the capture rig and the per-eye
drawing from the galaxy map's stereo window (`game/SceneCaptureRig`, `game/Le2GalaxyCapture`, `plugin/GalaxyHologram`). Nothing
here was run in the game. Everything below comes from the offline census of the installed packages (skill `game-data-census`, scans
in `scratch\tim-qec\`, local). Facts marked **[verify]** still need the game.

## 1. The calls (ME2 base game, by the census)

| conversation | level (start sequence) | Shepard's node | his chair's node | apart |
|---|---|---|---|---|
| `procer_illusive_intro_d` | `BioD_Procer_350BriefRoom` (`LS120_Illusive_Man_Talk`, a trigger touch) | Node1 (-23828, 25206) | Node2 (-27943, 53342) | 284 m |
| `profre_illusive_d` | `BioD_ProFre_501Veetor` (`Illusive_Man_Conversation`), the same stage asset | Node1 (5386, 56209) | Node2 (9501, 28073) | 284 m |
| `norcr1_begin_d`, `norcr2_begin_d` | `BioD_Nor_104aCommIM` (`Crit_Path_Messages_from_IM`, remote event `re_PreCritIM`) | Node4 (4, 6103), the pad Node8 (4, 6387) | Node2 (207, 30091) | 237-240 m |
| `norcr1_debriefing_d`, `norcr2_debriefing_d`, `bchlml_epilogue_h`, the Geth activation debrief | `BioD_Nor_110DebriefLeadVixen`, `BioD_Nor_121DebriefCR2` | the same stage (`ST_nor_illusiveman_jacob_loy`); two squadmates at node7 (-94, 6342) and Node9 (101, 6345) beside the pad | Node2 | 237 m |
| `norcr4_illusive_d` | `BioD_EndGm1_115IllusiveConv` (`SEQ_Endgame_Introduction`) | the same stage | Node2 | 237 m |
| `endgm2_illusive_d` | `BioD_EndGm2_430FinalDecision` (the squad present) | stage at (47411, 4314) | his pawn at (80314, 128) | 332 m |
| `endgm3_epilogue_c` | `BioP_EndGm3`, the stage at the comm room's place (-24, 6233) | as the Normandy's | Node2 (203, 30096) | 239 m |
| `pronor_illusive_c` | `BioD_ProNor` (Miranda's report, no Shepard) | none | | stays on the 3D screen |

- **The Normandy.** `SFXSeqAct_StartConversation_2`/`_3` bind Node2 to his pawn (`nor_illusive_man`) and Node4 to the player.
  Node4 is in the comm room: `BioD_Nor_104Comm` holds the comm room's `comm_map` (-68, 6396, 82). The same level holds the
  office's sun `illusive_horizon_sun` (1784, 29449, -31). His glass (`prop_im_shortglass`, hidden until a line shows it) sits at
  (288, 30192). Most stage cameras are in the office (`cam8_2_5`, `cam2_8_1`, `cam2_8_3`, `cam10_2_3`...: Y 29769 to 30417).
  Four are in the comm room (`cam2_1_4`, `cam1_2_2`, `Cam8_7_2`, `Cam7_8_3`) and film the pad and the squad beside it.
- **Freedom's Progress.** The player engages at Veetor's door, 286 m from Node1 (research/96 row 3c). The stage puts Shepard in a
  station room 284 m from the office **[verify]**: the flat game takes Shepard back to a comm room for this call.

## 2. How the game draws Shepard into his office (`SFXSeqAct_RenderToTexture3Dizer`)

- `BioD_Nor_104aCommIM`, sequence `Illusive_Utilities`: remote events `illusive_3d_on` and `illusive_3d_off` start and stop one
  `SFXGameContent.SFXSeqAct_RenderToTexture3Dizer` (`m_fCamDistance` 320). Its links are the player (`Player Camera`), the
  Emitter `screen_hologram` (`Screen`, (202, 30647) in the office, `PHYS_Interpolating`), the `SceneCapture2DActor` `scenecap_1`
  (`RTT Camera`: FOV 55, FarPlane 400, a green ClearColor) and the TargetPoint `target_player_hologram_base` (`RTT Target`,
  (12, 6386): the pad). `illusive_3d_on` fires when the call starts (`SeqAct_ActivateRemoteEvent_2`, after "Make Illusive Man
  active"). `illusive_3d_off` fires when it ends.
- Its `Update` (script in `SFXGameContent`, read locally, not quoted) runs every tick. It sets the capture's location to the
  target minus the camera-to-screen direction times `m_fCamDistance`, and aims the capture at the target. So the office's flat
  particle screen always shows the pad seen from the angle the cinematic camera sees the screen: a billboard impostor of the live
  Shepard. The green clear colour and the 4 m far plane cut the comm room away.
- The action is in 18 packages (class census, base and DLC). There are 13 base-game levels: `BioD_Nor_104aCommIM`,
  `BioD_Nor_110DebriefLeadVixen` (`GethActivationDebrief`), `BioD_Procer_350BriefRoom`, `BioD_ProFre_501Veetor`,
  `BioD_EndGm1_115IllusiveConv`, `BioD_EndGm1_310Huddle`, `BioD_EndGm2_430FinalDecision`, `BioP_EndGm3`, `BioD_CitHub_Embassy`
  (`Anderson_Interactions`), `BioD_JunCvL_100Landing`, `BioD_QuaTlL_502MainLab` (`Talk_To_Tali_Pt_3`),
  `BioD_ShpCr2_140CommandDeck` (`CommandRoom_Console_Conversation`) and `BioD_SunTlA_202BaseCamp`. Kasumi's DLC has two
  (`BioD_PtyMtL_300Vault`, and `BioD_PtyMtL_510CDResolution`'s `3dhologramprefab`). Overlord's three `BioD_Unc1Base4_*` levels
  use a newer `SFXSeqAct_NewRenderToTexture3Dizer`. ME2 has one way of drawing a person who is somewhere else. Who is remote in
  each of the non-Illusive-Man levels is **[verify]**.
- Every character material also has the `CombinedEffect_EMT_HoloWipe` variant (research/57 section 4): the game's own
  hologram wipe on a pawn.

## 3. What MEVR does with them today

The 3D cinema screen. The absent rule's sight range (`[Cinematics] worldAbsentSightM` 40,
docs/systems/conversations-world.md) sends a conversation whose owner is past 40 m to the screen. `profre_illusive_d` and
`procer_illusive_intro_d` were checked (research/96 row 3c). In first person before that rule, the player faced a figure 284 m
away. In first person the player's body stays where they stood, so the office's screen would film an empty pad. Nobody sees that.

## 4. The options

**A. Head-tracked stereo projection (recommended; what was asked).** The player stays on the pad. He appears at a spot P in the
room, in his chair, as a hologram:
1. Frames. O is his office, centred on Node2 and facing its yaw. R is the room, centred on P, facing the pad. P lies `distance`
   in front of the pad, along the direction the player faces when the call starts. In the office his chair is 3.4 m from Shepard's
   hologram (node10 (203, 30427)) and 5.2 m from node5 (207, 30615). T maps O rigidly onto R (a yaw and a translation).
2. Each frame, for each eye e: the virtual eye is v = T^-1(e) in his office. That eye's `capture_rig::Rig` is pointed from v at
   the centre of a bounding sphere around his chair (radius about 1.2 m **[verify]**). Its FOV just covers the sphere, its near
   plane is at the sphere's front and its far plane at the sphere's back. The sun (15+ m away) and the office's walls fall outside.
3. The host draws each eye's capture on a quad at T(the sphere's centre), perpendicular to that eye's view of it. That is exact
   for that eye at the capture's moment: the 3Dizer's principle, once per eye, in stereo. Use a hologram shader: additive over a
   black clear colour, a tint, scan lines and flicker. When the call starts, a wipe rising from the floor reveals him, like the
   pad's scan (the owner's image of 2026-11-29). The drawing is `plugin/GalaxyHologram`'s window pipeline: the capture texture
   found behind `Rig::Resource()`, one draw into each eye's projection layer.
4. The floor of his office inside the sphere. Either hide the office's primitives within the sphere, except his pawn, the chair
   and the props, during the call (nobody sees the office in first person), or mask the floor with a cylinder test in the shader.
   Which is cleaner is **[verify]**.
5. His look. The authored look target is his hologram's head (`BioLookAtTarget_2`, research/96). With `distance` at the office's
   3.4 m it lands at the virtual eyes. Closer, move a look stand-in to T^-1(eyes), as `cw::EyesStandIn` does for people in the
   room.
6. The squad in the debriefs stands beside the pad (node7, Node9). Their places are authored: keep them, facing P.

It costs two captures a frame of one character, a chair and a few props, without the post-process chain. ME2's render thread
faulted with depth of field on near the galaxy projector, so the captures use a FloatRGB target with postProcess off. The office
floor's planar reflection is already held at 240 m by `[Performance] captureHoldM` (`game/CaptureHold`). Measure with the skill
`perf-measurement` before choosing a rate (every frame, or each eye at 45 Hz, which suits a hologram). The projection lags the
head by one game frame (the capture uses the game thread's pose), which is fine for a hologram. Hands in front of him are drawn
over unless the draw tests the eye's depth (`plugin/DepthCapture*`).

**B. The game's own impostor, turned round (a quick look, not the answer).** Point `scenecap_1` at his chair, move
`screen_hologram` into the comm room and let the 3Dizer run with the VR camera. It costs almost nothing to try. Both eyes see one
flat card, with motion parallax but no stereo depth inside his body. It is only worth doing to judge P and the look before A.

**C. A pose-mirror copy (fallback).** A bare `SkeletalMeshActor` in the room, its meshes copied from his pawn,
`ParentAnimComponent` set to his body, and the `EMT_HoloWipe` effect. It would be fully in the world (real depth, occlusion,
the room's light). Against it: spawning from a live pawn crashed the game (research/57 section 4). His face's FaceFX and morphs,
his chair and his props each need copying.

**D. The owner's 2026-11-29 idea (his world revealed around the player as the scan rises).** First person in his office, at the
hologram's node. That is the opposite of this request. It could be a setting of A (`reveal = off | him | office`).

## 5. Which scenes, by rule

This is one class, not a list of scenes (the rule of research/119). It covers a conversation that:
- has a stage that films the owner's node more than `worldAbsentSightM` from the Player's node, and
- starts a `SFXSeqAct_RenderToTexture3Dizer` in its start sequence, either through the chain (`procer`, `norcr4`, `endgm3`) or by
  a remote event fired there (`illusive_3d_on`: `norcr1_begin`, `norcr2_begin`).

`tools/conversation-presence.py` could write it as a generated table beside `ConversationPresence.inc`: the conversation, the
owner's node and the player's node. It would then replace the absent rule's 3D screen for these calls. ME3 needs no adapter: its
QEC callers are holograms in Shepard's room already. ME1's comm calls are in the room too (EMT_HoloWipe). Its parity-ledger row
would read "ME2 only by necessity".

## 6. Open: the owner's choices

1. Where he appears: at the office's own 3.4 m (his look needs no change), or closer, 2 to 2.5 m (a look stand-in). It depends on
   the comm room's open floor in front of the pad **[verify]** (one snapshot from the pad).
2. The look: his own lighting with a hologram tint and scan lines, or ME3's full blue-orange hologram.
3. Him and the chair only, or a small disc of his floor too. The sun and the office stay out (as asked).
4. Freedom's Progress: should the player go to the station room with a fade, as the flat game does?
5. The default. First-person dialogue is experimental and off on all three games, with the 3D screen the default (T49). This
   would be a setting of it, off until the owner's yes.

## 7. Next steps, if wanted

1. The core math (frames, T, per-eye capture placement, sphere fit) in `core/vr/`, with unit tests (mevr-tests).
2. The game-thread module (a new `game/RemoteProjection`, ME2 adapter): two `capture_rig::Rig`s, pointed every tick; the class
   rule; the cut; the look. Every engine name gets an `engine/ReflectCheck` row.
3. The host draw: the galaxy window's pipeline with a hologram shader.
4. The first run on `procer_illusive_intro_d`. The headset tour's fire path reaches it by script from a Lazarus save
   (`tools/headset-tour-example.json`: `LS120_Illusive_Man_Talk`). The Normandy's calls need a save before plot 737
   (`re_PreCritIM`). The debrief's slot 998 stalled at load (open-issues "A save before the debriefing").
5. Coordinate with the first-person dialogue owner (docs/knowledge/first-person-dialogue/start-here.md). The presence decision
   in `game/SequelConversationWorld` is theirs.
