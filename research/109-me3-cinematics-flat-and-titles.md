<!-- SPDX-License-Identifier: MIT -->
# 109. ME3: cutscenes flat on the 3D screen, and the opening titles in a black column

Status: cause 1 fixed and **verified on ME3 on the fake headset** (2026-12-03 14:34-14:41, "Verified" below; ME2
checked unchanged the same day); cause 2 measured, fix designed, not written (paused: the owner, not high priority).

## The reports

The owner, 2026-12-02 in ME3's prologue (career `John_12_Vanguard_021226_*`, from a new game):

1. "The very intro scene ... black text which kind of overlays, and it just kind of hangs awkwardly in the center of the
   display."
2. "We don't have really 3D stereoscopic cutscenes. It's just flat, unlike the other two games."

The owner's snapshot `%LOCALAPPDATA%\MEVR\snapshots\2026-12-02_23-57-28-113-*` (both sticks tapped) shows item 1. The
owner's session's logs and its crash at 00:08 (a separate bug, below) are kept in
`%LOCALAPPDATA%\MEVR\crash-kept\20261203-0008-LE3\` (local, not committed).

## 1. Cutscenes and conversations flat: the left eye is never captured

**Symptom in the logs.** The 3D screen comes up (`LE3MEVR.log`: `cine screen: a cutscene on the 3D screen ... the cameras
0.32 units apart`), both passes render (`[SFRHEALTH] replays=N calcViews=2N`), but `ME3PassiveDxgiProbe.log` says
`captures=0 ... <-- NO CAPTURES: left eye falling back to live frame` every 5 s for the whole scene, and `[STALEEYE] capture
stalled -> both eyes live frame`. Both eyes get the same picture: a flat screen. In the owner's session, 35 such windows
(23:57:53 to the trial conversation and the cutscene after it). Before that, the walk to the hearing and the elevator
conversation (23:57:49 to 23:59:34) sat in `[PRESENTATION] submit=SOURCE_WAIT` (stereo wanted, no fresh pair) and were
shown on the flat panel (`world panels: cutscene/movie appeared ... quad at -1.40 m`).

**The measurement** (fake headset, `sequel-run`, `prep.ps1 -Diagnostics`, the owner's `ChapterSave.pcsav`, 2026-12-03
00:17-00:21): reproduced from the first cutscene on the screen (00:19:37). `[SFRCLEAR]` before it: `clears=20518
sceneSized=20518`; in it: **`clears=0`** every window. The depth-clear hook (`MhClearDepthStencilView`,
`src/halcyon/le3/d3d_capture.cpp`) is not called at all; the renderer stays in SFR (mode 4); a probe for rejected depth
sizes (`[CINEREJECT]`, below) logged nothing. The left-eye capture is keyed to that clear (`SfrMaybeCapturePass0AtClear`:
the first scene-sized clear after pass 0's backbuffer write), so it never fires.

**Cause (strong inference, matches ME1's history).** These cinematic cameras letterbox (`Engine.Camera.
bConstrainAspectRatio`). A constrained view renders into a band of the target, and UE3 then clears with a drawn quad
instead of `ClearDepthStencilView`. ME1 hit the same and fixed it at the source: `[NOLETTERBOX]` in
`src/halcyon/le1/render_hook.cpp` (`HookFViewportClientDraw` clears the flag before Draw, on the game thread, whenever a
cinematic is in VR or on the screen; `xr_session.cpp` `SetCineUnconstrain`). Its comment assumed "LE2/LE3 cine cameras
never letterbox": ME3's prologue's do. The sequels clear the flag only inside a held first-person conversation
(`game/SequelConversationWorld.cpp`, `OnUpdateCamera`, after its `gC.on && gC.placed || gMomentHeld` early return).

Not confirmed directly: the flag's value during the scene (the `getall Camera bConstrainAspectRatio` read was lost when
the run's game closed). First check when resuming.

**The fix (committed 2026-12-03 with this note; the same change built in build-trilogy, not run).** In `game/SequelConversationWorld.cpp`
`OnUpdateCamera`, move the letterbox clear above the early return, so it runs on the player's camera every update in
every sequel cinematic (ME1's rule: the cinematics' one supported configuration is the 3D screen, which crops to its
16:9 band itself, `[Cinematics] aspect`):

```cpp
void OnUpdateCamera(ue3::Object* camera, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    ue3::Object* const controller = player::Controller();
    if (camera == nullptr || controller == nullptr || player::CameraOwner(camera) != controller) return;
    // ME1's [NOLETTERBOX] (halcyon/le1 render_hook.cpp), every cinematic: a letterboxed camera renders into a band of the
    // target, and UE3 then clears depth with a drawn quad instead of ClearDepthStencilView, so the renderer's left-eye
    // capture (keyed to the scene's depth clear) never fires and both eyes show one picture (research/109).
    if (gConstrainAspect.ReadBool(camera).value_or(false) && gConstrainAspect.WriteBool(camera, false)) {
        write_journal::Wrote("ConversationWorld.noLetterbox", camera, 4);
        if (gLetterboxClears++ == 0) {
            log::Info("conversation world: the camera's letterbox (Camera.bConstrainAspectRatio) cleared each update: "
                      "cinematics render the full frame, so the renderer's left eye is captured (ME1's rule)");
        }
    }
    if (!(gC.on && gC.placed) && !gMomentHeld) return;
    RideBase(player::Pawn(controller));
    // ... the rest as before, with the old letterbox block (after the fade-to-black read) removed.
```

The module ticks on every sequel whatever `[Cinematics] conversations` says (`Mod.cpp`, `sequel_conversation_world::Tick`
under `MEVR_GAME_LE2 || MEVR_GAME_LE3`), and `TryStartup` hooks `Engine.Camera.UpdateCamera` (kEveryGame) then. ME2 is
touched too: its cinematics were reported fine, so a letterbox there should be rare; check one ME2 cutscene for the log
line and unchanged stereo.

**The probe (optional, not committed)**, `src/halcyon/le3/d3d_capture.cpp`, `SfrMaybeCapturePass0AtClear`, just
before `dtex->Release()`: while `GetVrCineActive() || GetCinematic()`, one `[CINEREJECT]` line per unique depth size
(at least 256x256) the scene-size tests reject, with its sample count, format and both flags. It logged nothing in the
run above (no clears at all), so it only helps if a scene clears into an unexpected size.

**Verify** (one stretch, `sequel-run`, ~10 min): `prep.ps1 -Game LE3 -RendererPreview -Diagnostics`, launch, `load.ps1
-Save <career>\ChapterSave.pcsav` (the save lands in the prologue; `load.ps1` reports failure because it ends at a
conversation, game mode 7: expected). About 1.5 min after the load, the first cutscene on the screen. Pass:
`[SFRCLEAR] clears>0` and no `NO CAPTURES` in it, `[STALEEYE] capture resumed`, the `letterbox ... cleared` line once,
and a snapshot whose two eyes differ (`tools/cine-screen-check.py`). Then one ME2 cutscene for no change.

**Verified** (2026-12-03 14:34-14:41, the recipe above on the installed `build-trilogy` with `714d633e`; session
`%LOCALAPPDATA%\MEVR\sessions\20261203-143427-667-LE3-cine`, restored with 0 differences). The letterbox line came once, at
the first cutscene's first frame (14:36:50.369; `cine screen: a cutscene on the 3D screen ... 22.9-degree lens` 0.3 s
later), which confirms the cameras letterbox. From then on every `[SFRHEALTH]` window had `captures` equal to `replays`
(about 500-700 per 5 s) through the cutscene and the conversation after it; **no `NO CAPTURES` line** in the whole run
(the failing run: `captures=0` in every window). Four snapshots in the conversation, `cine-screen-check.py all --since
14:39`: disparity +0.19 to +0.44 degrees (nearest, farthest), nothing in front of the screen, the UI never behind the scene;
the left eye shows the scene on the screen with the wheel in its band. `[SFRCLEAR]` printed nothing in this run (not a
failure: the captures are the measure).

**ME2 unchanged** (2026-12-03 14:57-14:59, session `...\20261203-145715-589-LE2-cine`, restored with 0 differences):
research/le2-cinema.md's recipe (Save 4, `mevr activate 0 0` on `BioD_ProFre_050Shuttle`'s `SFXSeqAct_StartConversation_1`,
replayed A every 1.2 s into the cutscene after it). ME2's shuttle camera letterboxes too: the line came at the
conversation's first frame. Both kinds stayed on the 3D screen in stereo (`cine-screen-check.py all --since 14:58`):
the conversation +0.28 to +0.37 degrees with the wheel in its band, the cutscene's first frame (near black) +0.46. The
cutscene's second frame, a bright washed-out shot of the shuttle (bloom), measured one patch -1.65 degrees at the edge:
read as the matcher on a low-texture frame, not a change (ME2's renderer draws both eyes itself, Stereo 2, with no capture
to lose); worth a glance in the headset if a cutscene ever crosses the eyes.

## 2. The opening titles: a black column with clipped text

**What happens.** After the load into the prologue, the game opens the Scaleform screen `OpeningTitles` (LE3MEVR.log
`world ui: the game's open panels: OpeningTitles (focus)`) over a live scene, in game mode 8 or 9 with an SFX gameplay
camera (`[PRESENTATION] GAMEPLAY_STEREO enter: no owner (gameplayCam 1, inputOwned 1)`). The renderer's cinematic test
(`src/halcyon/le3/me2_xr.cpp`, `cine`/`vrEligible`/`mevrScreen`) rejects it (gm 8 without an animated camera, or gm 9 =
"the galaxy map", a flat source; and `!gameplayCam` fails), so it presents gameplay stereo: the world around the player,
and the titles' movie drawn into each eye's near-square image. Its black backdrop covers a centre column and the lines
run off both sides of it (the owner's snapshot).

**Fix designed (not written).** The titles are cinematic content: put them on the 3D cinema screen, the UI layer in
front, as ME3's title screen already is (the front-end path `GetMevrFrontEnd() == 2 && sfrMode` in `me2_xr.cpp`, which
needs no live cinematic camera). The renderer needs to know the screen is open: the mod sees it (`game/WorldUi.cpp`,
the panel census), the host does not. Options, smallest first:

1. A name the mod's world UI already publishes to the host (check `world_ui::State` / `Ownership`): if the open panel's
   tag reaches the host without a HostServices change, a seam `MevrSeams::TitlesOnScreen()` (plugin/Seams.cpp, every
   game) that `me2_xr.cpp` ORs into `mevrScreen` the way the front end does.
2. Otherwise a HostServices field (a version bump: host and mod must match, memory "host-mod-match").

Check `OpeningTitles` exists only at the prologue (game-data-census) and whether ME2 has the same screen.

## Also seen: the owner's crash at 00:08 (not investigated)

`crash-breadcrumbs.txt` 2026-12-03 00:08:55: access violation reading 0xB0 at `MassEffect3.exe+0xA8BB55` on the game
thread, our frame `LE3MEVR.asi+0x436B94` in the stack (installed build `e9ae7204`), the last write `HandAim.fire start
(CF result)` 76 ms before. Files and the ASI kept in `%LOCALAPPDATA%\MEVR\crash-kept\20261203-0008-LE3\`; the skill
`crash-triage` resolves the frame with that build's PDB (the play-latest worktree's `build-mono`, if still at e9ae7204).
