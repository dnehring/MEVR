<!-- SPDX-License-Identifier: MIT -->
# Squadmate portrait studies

The presets cover Ashley in LE1, Liara in LE1–LE3, and Kaidan in LE1–LE3. They use 75% as the initial donor strength and zero as the control. The scripts keep the game installation untouched. They extract the existing assets, build a paired offline experiment, or ingest reviewed game captures, then produce optional preview packages in the work folder.

Kaidan's Horizon fixture uses `BioFace_Kaidan` on the shared male head. Extraction reads that morph's LOD 0 positions and checks the vertex count. The fixture requires Kaidan to be the Virmire survivor. Ashley's face geometry samples a repeating U tile, so her bake wraps U back onto the existing atlas. The other fixture names in `squadmates.jsonc` identify the intended scenes for future game validation. Verify the actual actor and its active material before promoting a texture replacement.

## Offline route

Use Python with NumPy and Pillow, the local Legendary Explorer rig build, Blender, and the existing CUDA neural-rendering environment and HT weights. Set the paths to the tools already installed on the workstation.

```powershell
python tools/portrait-study/squadmate-study.py plan
python tools/portrait-study/squadmate-study.py extract all --install $game --rig $rig
python tools/portrait-study/squadmate-study.py render ashley-le1 --blender $blender
python tools/portrait-study/squadmate-study.py infer ashley-le1 --nr-python $nrPython --weights $weights
python tools/portrait-study/squadmate-study.py bake ashley-le1
python tools/portrait-study/squadmate-study.py package ashley-le1 --install $game --rig $rig
```

`--work-root` goes before the subcommand. Use a fresh work root for repeated extractions or alternate renders. The stock folders contain the head geometry, material inventory, and actual map exports, including scalp, packed masks and specular maps where applicable. Synthetic light pairs are useful for rejecting camera-dependent highlights and testing UV correspondence. The Blender material approximates the runtime shader, so confirm pigmentation and highlights in the game. The conservative default skin regions cover the forehead and cheeks. Inspect those regions in each atlas before increasing coverage. Pass `--regions` with revised UV ellipses as `[center_u, center_v, radius_u, radius_v]` in top-origin UV coordinates.

The offline bake takes details that agree across the two lighting groups while preserving the atlas alpha and the pixels outside its mask. Review the staged material with the existing `reduce-sheen.py`, `lip-detail.py`, `skin-continuity.py` and `feather-hairline.py` when the material shows one of those problems. Those passes depend on the specific donor and maps. The initial preview packages replace the face diffuse only, check the imported pixels and include a matching local TOC copy for each packaged variant.

## Reviewed in-game capture

Set up a private desktop fixture with the actual actor, a fixed eye-level camera, a clear view of the face, stable lighting, and the same expression or dialogue beat between runs. Verify the camera following a save reload. LE2 has the existing `desktop-camera.ps1` readback helper. LE1 and LE3 require their own verified camera receipt. `desktop-burst.ps1` reads that receipt and the current game's Encore state. It requires the existing game-run lock, captures only while the game owns the foreground, and records hashes and nearby successful evaluation logs.

If the LE2 idle pose points down, `desktop-gaze.ps1` assigns the exact pawn a temporary `BioLookAtTarget` through the game's own look-at controller. Set the camera height from the posed eye bones after the controller settles. Calibrate the gaze independently of camera height. For the Shadow Broker stronghold, Liara's lens is at `(12352, -79.5, -334.4)` with yaw `180`, pitch `0` and horizontal FOV `42`. The fixed look target at `(12352, -79.5, -292)` compensates for the authored idle tilt. Compare rendered camera and eye positions after reload and inspect a proof frame before each burst. Use `desktop-gaze.ps1 -Holder $holder -Release` when leaving the fixture. The stronghold's directional blue lighting is useful for proving the pose and capture. Choose a more neutral in-game light for judging pigmentation or how much microdetail the bake can recover.

On the RTX 4090 desktop setup, Encore logged evaluations with `nrPlacement = after-sr`, `nrWithoutGameDlss = true` and `dlssWithoutGameDlss = false`. Its Post-SR capture lab waited for runtime and driver identities, and Final image reported that neural input was unavailable. For the stronghold appearance, the persistent map `BioP_Exp1Lvl5.pcc` owns the face texture export used by the streamed scene.

Record a zero-strength burst and a separate 75% burst. Verify the face, pose and any overlay in the saved frames. For visual diagnosis, provide two static rectangles outside the actor and the UI for `review-live-pair.py`. The review JSON names the profile, actor, scene and pose, sets `visually_approved` to true after inspection, and supplies `control_index`, `donor_index` and `static_regions` in `[left, top, right, bottom]` pixels. A desktop sample and a nearby model evaluation do not identify whether the saved frame received neural output. The audit records that limitation and the live bake rejects those samples.

```powershell
.\tools\portrait-study\desktop-burst.ps1 -Game LE2 -Holder $holder -CameraReceipt $camera -Strength 0 -Output $control
.\tools\portrait-study\desktop-burst.ps1 -Game LE2 -Holder $holder -CameraReceipt $camera -Strength 75 -Output $donor
python tools/portrait-study/review-live-pair.py $control $donor $review $pair
```

For a strength comparison with traceable outputs, run the offline model against one exact zero-strength game PNG. `compare-offline-sweep.py` checks the input and output hashes and rejects strengths that fail to increase the measured change in the portrait crop. It keeps the five original full-size images beside the comparison.

```powershell
& $nrPython tools/nr-probe/render-still.py $weights "$control/0022.png" $sweep --neutral-sweep --intensities 25 50 75 100
python tools/portrait-study/compare-offline-sweep.py $control 0022.png $sweep $comparison --crop 758 247 1168 831
```

A future renderer-output capture still needs the profile's stage-to-game landmarks, patch centers, registration bounds, and tolerances from the same format as `miranda-office-frame19.json`. For runtime acceptance, compare the cooked texture with neural rendering disabled under the same camera and a second light, then review blinks and speaking in the intended scene.

## Liara across three games

The preferred donor is the ME3 bake. LE1 and LE2 use earlier layered material stacks including different pigmentation inputs. The transfer applies the ME3 75% donor's detail and a masked chroma blend through geometry-verified regions. Each game retains its original alpha, material stack, and face geometry. The ME3 recipe adds part of the RGB shift that persists across all four authoring views.

```powershell
python tools/portrait-study/squadmate-study.py --work-root $study bake liara-le3
python tools/portrait-study/squadmate-study.py --work-root $study transfer liara-le1 --common-uv
python tools/portrait-study/squadmate-study.py --work-root $study transfer liara-le2 --common-uv
python tools/portrait-study/squadmate-study.py --work-root $study package liara-le1 --candidate "$study/liara-le1/transfer" --variant liara-75 --install $game --rig $rig
python tools/portrait-study/squadmate-study.py --work-root $study package liara-le2 --candidate "$study/liara-le2/transfer" --variant liara-75 --install $game --rig $rig
python tools/portrait-study/squadmate-study.py --work-root $study package liara-le3 --variant liara-75 --install $game --rig $rig
```

`--common-uv` compares both UV triangles and their head-space positions before copying any detail. To reach areas with different triangulation or UV positions, use `--correspondence` with normalized `donor_uv` and `receiver_uv` array pairs, matching index `triangles`, and the exact `donor_surface_sha256` and `receiver_surface_sha256` from the respective `stock/inventory.json` files. Review corresponding features on both stages before using the mapping. Validate the early games' lips, eyes, scalp and asari markings at runtime.

The optional local preview checks the original and cooked atlas for every listed export and updates all replacements that share a TOC together. Apply with the games closed. The installer saves the original files and verifies their hashes before installing. The texture preview runs independently of live neural rendering.

The stronghold frame can inform the overall luminance shift. Use `bake-live.py --offline-pair --appearance` with the hashed sweep and `liara-75-screen-look.json` to measure it. The recipe fixes the control and stage UV hashes and disables projection of local detail from that single light. Run `skin-grade.py` against each stock atlas and its multi-light or ME3 transfer bake. Use the resulting folder as the package candidate. Review the face under a second light before applying the packages.

For the color-only test, `neutral-skin-grade.py` measures separate RGB shifts from the two verified 75% frontal ME3 renders. It applies their agreed color change to the receiving game's diffuse with feathered protection around the lips and eyelids. ME2's `DLC_METR_Patch01` contains an overriding copy of `BioP_Exp1Lvl5.pcc`. Cook both copies and check the live texture format and mip residency before comparing captures. `set-liara-75.ps1 -TargetGame LE2` can install an ME2-only experiment. Each backup is specific to the preview it was taken for.

```powershell
.\tools\portrait-study\set-liara-75.ps1 Apply -GameRoot $game -StudyRoot $study -Backup $backup
.\tools\portrait-study\set-liara-75.ps1 Status -GameRoot $game -Backup $backup
.\tools\portrait-study\set-liara-75.ps1 Restore -GameRoot $game -Backup $backup
```
