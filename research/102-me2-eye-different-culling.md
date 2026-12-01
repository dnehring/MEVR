<!-- SPDX-License-Identifier: MIT -->
# 102. ME2: each eye drops different meshes (black boxes between the eyes)

Status (2026-11-29): **open**. One contributing cause is fixed (a1b4e90d, section 3). The main cause is not found yet;
section 4 lists the hypotheses and section 5 the steps that decide between them. Written as a handoff: an agent with no
memory of the session that wrote it should be able to continue from here.

## 1. The symptom (the owner, ME2, Quest 3 over Virtual Desktop, 2026-11-29)

Two in-game reports from the menu, both on Lazarus (`Biop_Procer`, ME2's opening level):

- `%LOCALAPPDATA%\MEVR\reports\inbox\2026-11-29-193353-LE2` (build 12cff8c8): "strange dual shadow problem where left
  eye and right eye has an overlapping black box in the depths". Spoken in the headset as "dark shadows that differ
  between the left and right eye, a weird flicker".
- `%LOCALAPPDATA%\MEVR\reports\inbox\2026-11-29-202144-LE2` (build a1b4e90d, the fix in section 3 running): "black
  shadow through the mist". The owner also described steam at a doorway whose "depth is slightly wrong between the eyes";
  in this report's snapshot the steam itself is fine, and the "wrong depth" is the same missing-mesh effect seen through it.

Each report folder holds `snapshot/<time>-left-world.png` and `-right-world.png` (4352 x 2448, each eye as drawn, the
game paused in the menu), the snapshot JSON, `logs/LE2MEVR.log` and `logs/MELE2VR_Log.txt`. The images are game data:
never commit them.

**It is not shadows.** Both logs read `system settings: back to gameplay ...: the shadows are still as wanted (the game's
own switches: dynamic off, character off)`: dynamic and character shadows were off.

## 2. What the eye images show (how to see it again)

Scale both eyes to 1088 wide, find the horizontal shift that best aligns them over the middle rows (the far scenery:
266-267 px at that scale for both reports, from the eyes' asymmetric frusta), and compare the aligned pair. The script
used is short; rewrite it from this description (PIL + numpy: mean absolute difference over shifts 150-350, then crop
the region that differs at full resolution). Everything differs only by parallax except one region in each report:

- **Report 1 (the stairs, doorway to a far room):** through the doorway at the top of the stairs, the left eye is
  missing a horizontal band at the far room's counter; the right eye is missing a large block at the doorway's upper left.
  Where a mesh is missing, the void behind it shows black: the "black box".
- **Report 2 (the corridor, a two-panel door with mist):** the far door has two panels. **The left eye draws the left
  panel and drops the right one; the right eye draws the right panel and drops the left one** (mirror images). Through
  the gap the dark misty room behind shows: the "black bar through the mist".

Both are whole meshes present in one eye and absent in the other: a **visibility (culling) difference between the eyes**,
not lighting, shading or depth.

## 3. Fixed: the second eye's borrowed Umbra answers (a1b4e90d)

ME2's default `[Performance] umbraShareResults = 1` (since 2026-11-17, research/sequel-render-levers.md "The batch
before the headset test") lets the second eye's unready Umbra query reads take the first eye's result of the same frame,
**matched by position** (the i-th read gets the first eye's i-th result; `GetQueryDataHook` in
`src/plugin/RenderLevers.cpp`). On the sequels each eye has its own frustum, so the two eyes' query lists can differ;
after the first difference every borrowed answer belongs to another occluder, and a borrowed 0 ("no pixels passed")
hid meshes the second eye sees. Umbra's one camera serves both passes, so a wrong "hidden" can carry into the first
eye's next frame.

The fix: a borrowed answer may only make something drawn. A borrowed 0 becomes the largest result the first eye read
that frame (`1 << 20` with none); a nonzero one is kept (`src/core/vr/BorrowedUmbraResult.hpp`, compile-time checked).
The levers line counts it: `Umbra results from the first eye: N a frame (M answered visible instead of hidden), ...`.
Same code on ME3 (its default is also 1); ME1 has the lever off and is unchanged.

**Why this is not the whole story:** in report 2 (with the fix) the levers line reads `Umbra results from the first eye:
0 a frame (0.1 answered visible instead of hidden)`. At that spot the second eye almost never borrows, yet the panels
still split. [verify] whether the fix changed anything at report 1's doorway; it was never A/B'd.

Unverified detail of the fix: Umbra may compare a result against a threshold larger than 1 pixel. The fix answers with
a count the first eye actually got for a visible occluder, which should clear any threshold, but a borrowed *small
nonzero* result is still passed through and could fall under one. [verify] if holes persist with `umbraShareResults = 1`
and vanish with 0.

## 4. Hypotheses for the main cause

The mirror image in report 2 is the strongest clue: **each eye's culling looks shifted sideways, in opposite
directions per eye.** That is what happens when a visibility test is drawn or computed with a different frustum than the
one the eye's image (and depth buffer) is drawn with.

Background: ME2 renders life-size stereo in **mode 2** (each eye its own off-centre frustum; the log's `[MEVR-STEREO]
stereo mode 2: life-size, each eye's own frustum ... pass 0 = left eye ... tan (-1.376, 0.839, 0.966, -1.428)`). In mode
2 only the view's TranslatedViewProjection (FViewInfo `+0x1D0`) carries the eye's frustum; the world-space
ViewProjection (`+0x260`) keeps the CPU's **symmetric window** (research/30 sections 9.4-9.6, research/35 attempt 36).
Anything that projects through `+0x260` lands up to the eye's off-centre offset away from where the eye drew it, in
opposite directions for the two eyes. Known cases of this class: ME1's Umbra queries (fixed by `umbraEyeMatrix`), ME1's
sun sprite (REN-05), ME3's lens flares (fixed by `flareWindow`).

| # | Hypothesis | For | Against / unknown | Decides it |
|---|---|---|---|---|
| H1 | **The engine's own per-primitive occlusion test** (UE3's, not Umbra's: LE1 `0x759240` "before-lights pass", ME2 `0x336B20` in research/sequel-render-levers.md's table) draws its bounding boxes with `+0x260` on ME2, or with a matrix that isn't the eye's | On LE1 it uses `+0x1D0` (research/35 attempt 36, research/37 line ~410), but ME2's build differs by 22 bytes of offsets there; mirror-image loss fits exactly | Not read on ME2 | Ghidra: which view offset ME2's occlusion-box draw passes to the RHI; or an A/B with `ue3QueryWait` and a lever that skips that test |
| H2 | **Umbra's own camera** (one per local player, shared by both passes; parameter getter `0xD59740` on ME2) is set from the symmetric window or the eyes' centre, so Umbra's software culling or its choice of which objects to query is per-eye wrong | One camera for two eyes; Umbra decides before the queries `umbraEyeMatrix` fixes | `umbraEyeMatrix` reports `8218 renders fixed, 0 already right` in report 2, so the query *matrix* is fixed, but the camera Umbra culls with is not touched by it | A/B mode 1 vs mode 2 (below); read what the getter returns per pass |
| H3 | **`umbraEyeMatrix` itself is wrong on ME2** (it puts the world-space equivalent of `+0x1D0` into `+0x260` around `UmbraCommander::IssueOcclusionQueries`; ME2's `+0x1D0` is the translated one, and the log's `the view matrix is the translated one moved by plus the pre-view translation` says the conversion is applied), e.g. a sign or pre-view-translation slip that shifts the queries | It is the one place the mod rewrites a culling matrix on ME2; research/sequel-render-levers.md called it "a no-op until each eye has its own frustum", and mode 2 on ME2 came after that note | It fixed the same symptom on ME1 | A/B `umbraEyeMatrix` 0 vs 1 at the door |
| H4 | **Per-eye scene view states** (`perEyeViewState = 1`, ME2's default, Halcyon's own): each eye's own occlusion history, so a mesh hidden once in one eye stays hidden by its stale history | Flicker; each eye different | Doesn't explain a mirror image by itself | A/B `perEyeViewState` 0 vs 1 (0 costs 7-12 ms: a test only) |
| H5 | The remaining `umbraShareResults` path (section 3's threshold caveat) | It caused at least part of report 1 | Report 2 borrows ~0 a frame | A/B `umbraShareResults` 0 vs 1 |

Expected result if the mode-2 class is right (H1-H3): **with the eyes on the shared symmetric window (mode 1) the
panels are whole in both eyes.** That one control separates "a frustum mismatch somewhere" from "per-eye state" (H4, H5).

## 5. Next steps (in order; each is one settings change and a same-pose eye pair)

All `[Performance]` keys are re-read once a second from `%LOCALAPPDATA%\MEVR\settings.ini` (put them under
`[Performance.LE2]`), so the whole A/B runs inside one game launch.

1. **Get a save at the door.** The owner's career autosaves on Lazarus are there (report 2 was taken in the corridor
   with the two-panel door). Back up the Save folder and inis first (memory: back up saves before runs). Use the skill
   `sequel-run` (`tools/le2-halcyon-run/`, take `run-lock.ps1` first; prep/restore scripts) and load the save by
   script (`load.ps1`).
2. **Use the owner's eye shapes, not the fake headset's.** The null driver's symmetric eyes hide every mode-2 bug (they
   hid ME3's flares: research/30 9.4). Replay a still pose with the Quest 3's FOVs from the report's log: left
   (-54.0, 40.0, 44.0, -55.0) deg, right (-40.0, 54.0, 44.0, -55.0), 63 mm apart (`tools/replay.ps1 -Fovs`, a still
   recording made with `make-look-recording.py`; skill `test-loop`). Face the two-panel door.
3. **Baseline pair** (`tools/snapshot.ps1`): confirm the mirrored panel loss reproduces. If it doesn't, the bug needs
   the owner's runtime (Virtual Desktop) or head motion: then ask for a headset A/B with the same keys instead.
4. **The control:** mode 1 (each eye cut from the shared symmetric window). On ME3 this is `MELE3VR.ini [VR]
   MetricEyeFrustum = 0`; find ME2's equivalent in `src/halcyon/le2` (`MevrPlanStereo` / `SetMevrEyeFrustum`, and what
   `ApplyMevrBaseline` pins). Panels whole in mode 1 -> H1-H3; still split -> H4/H5.
5. **One lever at a time**, a pair each: `umbraEyeMatrix = 0`, `umbraShareResults = 0`, `perEyeViewState = 0`,
   `ue3QueryWait = 0`. Note which change makes both panels appear in both eyes, and read the levers line
   (`tools/mevr-log.ps1 -Game LE2 -Tag "render levers"`) for each.
6. **Then the fix**, by what step 4-5 found:
   - H1: give ME2's engine occlusion test the eye's matrix, as `umbraEyeMatrix` does for Umbra (a new address: skill
     `native-code`, row in `engine/Addresses.hpp`, ctest `mevr-rva-table`).
   - H2: set Umbra's camera per pass from the eye (position and the eye's own frustum), or from a frustum that is the
     union of both eyes; check ME1 (it uses mode 2 too: does it have the same split in a doorway? if not, why not).
   - H3: correct the matrix `umbraEyeMatrix` writes on ME2 (compare against the eye's `+0x1D0` plus the pre-view
     translation, numerically, in a log line for one render).
   - H4: not a fix by itself (0 costs 7-12 ms); look at why the stale history isn't refreshed.
7. **Keep ME1 unchanged:** the same-pose pair before and after on ME1 (CLAUDE.md "How we work"), since
   `plugin/RenderLevers` is shared.
8. Record the outcome here, add a row to `docs/knowledge/gotchas` if it is a recurrence of the mode-2 class
   (`symptom`: black boxes / bars, different per eye, through doorways; `check`: the aligned eye diff of section 2), and
   update docs/trilogy-parity-ledger.md if a lever's state on ME2 changes.

## 5a. The first A/B attempt: no reproduction on the fake headset (2026-11-30)

Run `%LOCALAPPDATA%\MEVR\sessions\20261130-061836-027-LE2-eyecull` (holder `eyecull`, build-trilogy at main 3074a21c (with
a1b4e90d), restored with 0 differences). The owner's career `John_32_Vanguard_261126_4c6fa39`, `AutoSave.pcsav`
(Biop_Procer, the pawn at (-26703, 25796, 991)). Still poses with the Quest 3's eyes: `tools/make-look-recording.py out
10 90 --yaw <deg> --eye-fovs -54,40,44,-55,-40,54,44,-55 --ipd 0.0628` (the two options added for this), replayed with
`tools/replay.ps1 -Loop -Fovs`; the log confirmed mode 2 with those frusta.

- Yaw 90 from that spot looks down a corridor at a far two-panel Cerberus door through a doorway: the same kind of
  view as report 2. **Both eyes drew both panels** in every snapshot (5 pairs: still, the game running, our menu open
  through `mainmenu.request` `open`/`close`, and a second still a few seconds later). The aligned eye diff (section 2)
  showed parallax only. Yaws 0, 180 and 270: nothing missing either.
- **The save was past the reports' place** (the owner, 2026-11-30: "that auto save went too far, it's no longer in the
  mission"). Its header streams `BioA_ProCer_350`, `_310`, `_270` (Lazarus's late part); report 2's snapshot JSON says the
  hand's aim ray hit `StaticMeshCollectionActor_1320` in **`BioA_ProCer_210`**, so the misty door is in sublevel 210.
  The career's saves: `Save_0001.pcsav` (11-26) starts at `BioD_ProCer_100RezRoom` (the mission's start, before 210),
  `ChapterSave.pcsav` (11-29 20:49) is already Freedom's Progress. Reaching 210 means playing on from Save_0001 or a save
  the owner makes at the door (one `Save` there from the game's menu is the cheapest start point).
- So the run did not test the reported place, and the bug may also need something else the fake headset run did not have. Candidates, in order: (a) the exact place of report 2
  (its door may be another one: the snapshot JSON has no world position; the owner's `ChapterSave.pcsav` of 20:49 is a
  second start point); (b) real head motion: Umbra's query results arrive a render or more after they were issued and
  its query pipeline "runs across consecutive resolves regardless of eye" (research/35 attempt 46), so with a moving
  head each eye's visibility can come from tests drawn from the other eye's or an older pose; a still replay hides that;
  (c) Virtual Desktop's frame timing (the GPU busier, more unready reads) on the owner's machine.
- Next: a replayed **moving** pose (`--sweep 10` with the same `--eye-fovs`, a 2-4 s period) at report 2's door, a
  snapshot burst (`snapshot.ps1 -Count 6 -Interval 1`), and only then the A/B of section 5's step 5. If (b) holds, the fix
  is in the shared Umbra camera and pipeline (H2), not in a matrix. In the headset meanwhile, the owner's quick check
  stays `umbraEyeMatrix=0` / `umbraShareResults=0` under `[Performance.LE2]` (notes/headset-checklist.md).

## 5b. Live A/B with the owner in the headset: the first eye's own answers are wrong (2026-11-30)

The owner, in the headset in the very first hallway (`BioA_ProCer_110`, aiming at `biod_ProCer_110hallway` `SFXDoor_3`),
installed build 913f6d02 (a1b4e90d in), levers live through `%LOCALAPPDATA%\MEVR\settings.ini` `[Performance.LE2]`:

| Change (one at a time, put back after) | The owner's verdict |
|---|---|
| `umbraEyeMatrix=0` | **worse**: the floor in front of and behind the doorway starts culling too |
| `umbraShareResults=0` (each eye waits for its own results) | the shadow stays |
| console `show lensflares` (off) | stays (the flare discs do sit differently per eye: a separate, smaller matter) |
| console `show dynamicshadows` (off) | stays |
| which eye | **only the right eye** sees it; the left sees nothing there |

What it is (snapshots `2026-11-30_19-40-49-843`, `19-41-51-046` taken through the request file, the eyes aligned on
the room beyond the door, shift ~267 px at 1088 wide): **the right eye draws a door leaf (grey, a Cerberus logo, in the
fog it reads as a grey "shadow") just inside the doorway's left jamb; the left eye draws nothing there and sees the far
room's wall through it.** A leaf standing in the open doorway cannot be occluded, so the right eye is right and the left
eye (the first pass) drops a visible mesh. The levers line agrees: 12.5 of the 14 answers a frame the right eye borrowed
were 0 from the first eye ("answered visible instead of hidden", a1b4e90d's rule), and with sharing off the right eye's
own results still draw it.

The likeliest mechanism (H2, sharpened): Umbra's query pipeline runs across consecutive resolves regardless of eye
(research/35 attempt 46), so **the first eye reads results of queries issued in the previous resolve, which was the
previous frame's second eye** (its depth buffer, its position): each eye culls by the other eye's occlusion. That is the
mirrored pattern of report 2 (each eye drops the panel the other eye cannot see) and the doorway here (the left jamb
hides the leaf from one eye's view). `umbraEyeMatrix=0` made it worse because the queries then also miss the eye's depth.

Fix candidates, in order:
1. **Conservative, both eyes** (a1b4e90d's rule extended to the first eye): an object the first eye's answer hides is drawn
   when the other eye's latest answer for the same query was visible; costs a few draws, ends every disagreement.
2. **Per-eye query pipelines**: keep Umbra's pending queries and results per eye (ping-pong by pass), so each eye reads
   the answers of its own previous pass. Right, but the area attempt 46 broke three times; needs care.
Check: the owner's place (the first hallway, look at the open door's left jamb), right eye against left; then the
mirrored door of report 2. ME1 is untouched (the levers involved are LE2's defaults).

**Built: candidate 1, becf7d02** (the owner's yes, 2026-11-30): `[Performance] umbraNeverHide` (default 1 on LE2 and LE3,
0 on LE1; `plugin/RenderLeversTable.hpp`). In a stereo frame every Umbra read that returns 0 in either eye is answered
with the largest count read so far (`BorrowedUmbraResult::Choose`, `UmbraNeverHide` in `plugin/RenderLevers.cpp`), so
Umbra's occlusion never hides anything there; frustum and portal culling still do, flat rendering is untouched. The levers
line says `Umbra answers of hidden drawn anyway (umbraNeverHide): N a frame in the first eye, M in the second`.
**It did not fix it** (the owner, 2026-11-30, build 619b961f; becf7d02's gate never acted on the sequels, 619b961f fixed
the gate): the levers line showed `Umbra answers of hidden drawn anyway (umbraNeverHide): 9.3 a frame in the first eye,
9.3 in the second`, and the right eye still drew the leaf the left eye dropped. So Umbra's occlusion is not what drops it.
Left: the engine's own per-primitive occlusion (H1; `ue3QueryWait`, the view state's occlusion history), the per-pass
view states (H4, `perEyeViewState`), or no culling at all (the leaf posed or placed differently per eye). The owner asked
for a test that does not need the owner in the loop: next is an oracle on the fake headset (section 5c).

**Later the same evening (the owner in the headset, `Save_0002` of the owner's current career made at the door, 20:23;
each result read from snapshots taken through the request file, not from verdicts):**

- The owner's reading changed the question: the right eye's leaf stands where a closed or half-open door's leaf would be,
  the left eye shows the opening clear (the leaf in the wall). Culling only removes, never moves, so the right eye (pass 1)
  may be drawing a **stale pose or position** of a door that opened, not the left eye hiding it. The owner also sees the
  ME2 title sequence flicker in the left eye only, and black lines in ME3's Shepard's quarters (eye not yet known).
- `perEyeViewState=0` (one shared view state, ME1's way; log `both SFR passes render through the game's one scene view
  state`): **no change**, the right eye still draws the leaf (snapshot `2026-11-30_20-30-58-531`). Per-eye view state ruled out.
- Console `scale set MotionBlurSkinning False` (no answer from the console) then the save reloaded: **no change** (owner).
- Console `show skeletalmeshes`: had no visible effect (the hands stayed drawn), so it says nothing about the leaf's kind.
- What is different about pass 1 on ME2: Halcyon's SFR runs the game's whole viewport Draw a second time for the right eye
  (`src/halcyon/le2/calcview_hook.cpp`, "run Draw a SECOND time (pass 1, +halfEye) = the whole frame", `SfrReplayDrawSEH`).
  Anything the engine does once per Draw (a buffer swap, a per-frame update, a frame counter) happens twice a frame there;
  ME1 replays the first eye's draw calls instead (sharePass 5) and has no such report. **The next suspect.**

## 5c. The oracle: a scripted reproduction instead of the owner's verdicts

1. A save at the place: `mevr save 990` at the owner's spot in the first hallway (a manual save in the current career,
   never over an existing file), or the owner's own save there.
2. Fake headset (skill `sequel-run`): load it, replay the owner's snapshot pose with the Quest 3's eyes (`make-look-recording.py
   --yaw/--pitch` from the snapshot's head orientation, `--eye-fovs -54,40,44,-55,-40,54,44,-55 --ipd 0.0628`, `replay.ps1
   -Loop -Fovs`), snapshot.
3. The oracle: align the eyes per tile and mark where the right eye is darker than any left-eye match (the scratch script
   `rightonly.py` of this note's session: 24 px tiles at 1088 wide, a horizontal search of 150-380 px; the jamb's tiles are
   the reproduction). It must flag the jamb before any lever is judged; if the fake headset never shows it, the owner's
   live game with request files (snapshot + settings, no verdicts) is the fallback.
4. Then each lever alone, judged by the oracle: `perEyeViewState=0`, `ue3QueryWait=0`, `umbraNeverHide=0` (control), stereo
   mode 1 (control); the lever that removes the jamb's flag names the cause.

## 5d. The cause and the fix: the lights' scissor rects, off the eye's frustum (2026-11-30, fake headset)

**It was never culling.** Reproduced on the fake headset from the owner's `Save_0002` (the first hallway, `BioA_ProCer_110`)
with the Quest 3's eyes (`make-look-recording.py --yaw -60 --eye-fovs -54,40,44,-55,-40,54,44,-55 --ipd 0.0628`,
`replay.ps1 -Loop -Fovs`) and `show particles`, `show fog`, `show lensflares` off for clean images: in the right eye the
far room's wall next to the door's left jamb is **drawn but unlit**, a band with a perfectly vertical edge; the left eye
shows it lit. In the mist the unlit band reads as a grey panel or a shadow (sections 5b's "door leaf" was this band).

What the scripted runs showed (the oracle: both eyes aligned on the far room, the band's mean brightness left minus right;
+66 = the band, about +14 = none, the rest is the eyes' own difference there):

| Run | Oracle |
|---|---|
| Quest 3 eyes, defaults | +66, every snapshot, at head yaws -60, -80, -100 (not tied to the view's edge) |
| The null driver's symmetric eyes (replay without `-Fovs`) | both eyes alike: it needs the off-centre frusta |
| `ue3QueryWait=0`, `umbraNeverHide=0`, `umbraQueryWait=0`, `umbraShareResults=0`, `umbraEyeMatrix=0`, `perEyeViewState=0` (each alone, the switch confirmed in the log) | +66: no visibility lever touches it |
| **`scissorToEye=1`** (the fix) | **+14**; `=0` in the same launch +66, `=1` again +14 |

**Cause.** The engine clips each dynamic light (and projected shadow) to a scissor rect: the light's screen bounds, worked
out on the CPU's matrices. In life-size mode 2 those keep the symmetric window (here +-54 x +-57 deg) while the eye's
image is drawn through its own frustum (the right eye: 40 deg left, 54 right). A direction at tangent t is the window's
column (t / tanWin + 1) / 2 but the eye's column (t - tanL) / (tanR - tanL): for the right eye every rect lands too far
right and 20% too narrow, worst at the image's left; for the left eye the mirror image. The light is cut off short of its
real extent: an unlit band with a straight edge, on opposite sides in the two eyes (report 2's "each eye drops the opposite
door panel", report 1's black boxes, the flicker with head motion as bands move). The same class as ME1's Umbra queries,
its sun sprite and ME3's lens flares (section 4), and the same rects research/37 met in ME1's replay (its second eye takes
whole-viewport rects, 4b07c02). The engine sets 22.5 rects a frame in the eyes' renders at this spot; 17.6 are not whole.

**Fix (`[Performance] scissorToEye`, default 1 on LE2 and LE3, 0 on LE1 where nothing calls it):**
- `core/vr/WindowRect.hpp` (`window_rect::Widen`): a rect on the window becomes the union of itself and its place in the
  eye's image (linear in the tangent, a pixel of margin, inside the viewport). The union never shrinks a rect, so a rect
  the engine did work out for the eye cannot be cut.
- `src/halcyon/MevrMetricView.h` `g_written[pass]`: the frustum `ApplyEyeFrustum` wrote for each pass and the CPU's window
  (invalid while a pass renders on the window: modes 0 and 1, a lowered latch).
- `MevrSeams::EyeScissorRects` (`plugin/RenderLevers.cpp` `WidenEyeScissor`): only inside an eye's scene render (render
  0 or 1, no capture), only in the eye's own viewport (the render target's size).
- **The hook is inline on the real `ID3D11DeviceContext::RSSetScissorRects`** (`MhRSSetScissorRects` in
  `src/halcyon/le2/d3d_capture.cpp` and `le3/`, MinHook, as the draws and the depth clear are): the game's RHI never goes
  through the patched vtable slot, so Halcyon's vtable hook of it saw no call (the first build of the fix did nothing).
- The levers line: `scissor rects: N sets a frame in all, in the eyes' renders M rects a frame, K widened onto the eye's
  frustum (scissorToEye), ...`; one `scissorToEye: pass P rect ... widened to ...` line at the first.

Checked: the oracle above; the full frames at head yaws 0, -60, -100 with mist and flares back on (both eyes alike, no
artefact); build-trilogy, build-mono, 98 of 98 tests. **Not checked:** the owner's headset; ME2 again after the frame rule changed for ME3
(below; on ME2 the bound viewport was the target's size at every rect, so nothing changes there); ME2's title sequence flickering in the left eye (not looked at: it may
be another thing); the frame time (rects only grow, a few lights draw over more pixels). **[verify] ME1:** its first eye
in mode 2 (`oneDrawWindow = 0`) draws the engine's own rects through its own frustum too; no report, not looked at.

### ME3: Shepard's cabin, the same cause, seen as a horizontal cut (2026-11-30, fake headset)

The owner: "face the door and possibly pitch the headset down, you'll see a horizontal shadow". Run on the fake headset
(`-Game LE3 -RendererPreview`, the owner's `Save_0091`, pawn in `BioP_Nor` at the cabin, the Quest 3's eyes, head yaw -70):

- At the runner's default eye size (3072x2216) nothing showed and `scissorToEye` changed nothing visible. **At the owner's
  size, `MELE3VR.ini` `RenderW=2288 RenderH=2448` (`prep.ps1 -PreviewRenderSize 2288x2448`), it reproduces**: with
  `scissorToEye=0` the lamp over the model ships' display is cut along a straight horizontal line (the wall above the
  line black), in both eyes; with `1` the wall is lit whole. Vertical this time: the CPU's window is far taller than the
  eye's frustum at that size, so rects land too low. A run must use the owner's render size, not the runner's default.
- The judge: the same pose with the lever off and on, per eye, `|on - off|` (the scratch `onoff.py`); a still pose changes
  only where the lever acts (and where fish swim).
- **ME3 sets a light's rect while the shadow map it has just drawn is still bound** (a 1024x1024 viewport; 7 to 10 of the
  rects a frame; they differ by 2-3 px between the passes, as screen bounds do). The first build of the fix skipped those
  as "another viewport"; `WidenEyeScissor` now takes the eye's image (the render's target size) as the rects' frame
  whatever viewport is bound, and falls back to the bound viewport only when the target's size was not read.

- **At the door itself, nothing found** (the owner asked for Shepard closer to it): the pawn moved to 2.5 m in front of
  the cabin door (`mevr instances SFXGame.SFXPawn_Player`, `mevr setloc 2 -141 3632 1010`; the door is
  `biod_nor_100cabin` `SFXDoor_2` at -200 3875 900, from `mevr instances SFXGame.SFXDoor`), head yaw -50 for the door,
  pitches 0, -25, -45: no straight-edged band in either eye, and `scissorToEye` 0 against 1 changes nothing there. Whether
  the lamp over the display was the owner's "horizontal shadow" is not confirmed; a headset snapshot of it would settle it.

`umbraNeverHide` (5b) stays as a lever, **off by default again** on both sequels: it was aimed at the wrong cause and
costs draws. Wrong turns of this note, for the record: 5b's "the left eye drops a door leaf" and the stale-pose idea.

The scratch oracle (`oracle.py`: far-room alignment by a horizontal shift search at 1088 wide over columns 130-260, rows
190-300; the band at columns 60-108, rows 215-310 of the right eye) is specific to this pose; the method generalises.

## 6. Not this bug, noted on the way

- Report `2026-11-29-193916-LE2` ("a black box around my eyesight ... can't see anything in my peripheral", talking to
  Jacob) is the 3D cinema screen's frame or vignette, a different system (docs/systems/cinema-screen.md). Unexamined.
- Steam and heat haze can show genuinely wrong depth in VR through screen-space distortion (research/30 9.4: `[DISTFIX]`
  assumes a centred window, wrong in mode 2). Report 2's steam was not that; keep it in mind if a distortion effect is
  ever reported.
