# Skycab door card fit study, 2026-12-11

Generate from a clean scene with Blender 5.2. No taxi model is loaded by this generator.

    blender -b --factory-startup --python-exit-code 1 -P tools/cockpit/skycar/door_cards.py -- <empty-output-directory>

The output doors.glb contains both inner doors, jambs, pulls and thresholds in taxi component space.
Do not apply the lab offset twice. The top rail terminates below the existing upper frame.
The deliberate jamb gap is 8 mm at the front. The cards currently travel with the cabin.

## Development package check

Use the own-interior parts-build tool from the Skycab integration work, separate from the legacy chase builder.
The material builder now uses these linear Specular_Stack green inputs to Finish in PartsPackage.cs.
Retain the existing black reflection map, zero cube add and zero lamp intensity for these surfaces.
The Blender roughness settings model the intent only. The game uses the vehicle material parent.

| Slot | sRGB | Linear specular | Grain seed | Grain strength |
|---|---|---:|---:|---:|
| Graphite | 40 42 46 | 0.025 | 31 | 2 |
| Leather | 60 60 63 | 0.035 | 41 | 3 |
| Satin | 72 72 75 | 0.085 | 23 | 2 |

    mevr-skycar parts-build doors.glb nearfield <stock-chase-file> <private-output>/BIOG_MEVR_Skycab.pcc

Only leather.srgb is needed in nearfield/finishes.json. Readback on the stock Lair baseline returned
1,368 triangles, 1,446 vertices and three sections. The material parent is an import from the player installation.
Do not install this door-only test file over the cockpit. It uses the same package name.

## Remaining integration checks

- The v022 exporter merges the door geometry with --parts --door-cards. In the game,
  evaluate shared material changes on the dial barrels, trim and hub. Keep the existing dashboard and console fit.
- The Blender preview hides portions of the old lining by position for inspection. Never use that selection in game.
  Regenerate the stock face mask for both doors and check the jamb, seat edge, floor and exterior from both eyes under lean.
- Verify the complete payload provenance, near-plane clipping, HUD legibility, transient highlights in motion and frame time.
  Check install, repair and removal through MEVR Setup before release.
