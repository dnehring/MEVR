---
name: author-neural-character-textures
description: Author and validate optional character face or outfit textures from neural-rendering references on existing game UVs. Use for repeatable character appearance passes, cross-game continuity, and game-asset-pipeline handoff.
---

# Author neural character textures

Preserve the character's rig, facial animation and existing materials. Convert selected appearance detail into local texture edits that work with neural rendering disabled during gameplay.

1. Resolve the actor drawn in the scene, including its material instances, texture exports, UVs and patch-package copies. Inventory head, scalp, eyes, lash opacity, mouth and outfit slots separately. Record package and object paths, hashes, map formats and packed channels.
2. [Frame the posed actor](references/portrait-framing.md) in the desktop game client. Anchor camera height and gaze to the actor's eyes, verify the active view, and inspect a proof frame before taking a burst. Reapply the recorded shot after reloading for a matched comparison. Lock exposure and lighting, capture lossless donor and control frames, and record the actual donor frame, model, settings, pose and hashes. Review individual frames when a setting is intermittent.
3. Build a UV correspondence pass from the target mesh. Register a live donor using visible landmarks, or render matching color and UV passes offline. For a shared atlas, check triangle coverage and corresponding facial landmarks, then preserve the receiving map's alpha and material channels. Reproject where UVs differ. Keep a displayed UV grid out of the control and donor captures.
4. Measure stock, the verified donor and the current bake in the same framed face crop. Measure color and fine detail separately. If old hue patches remain, inspect registration, patch coverage and the chroma retained from the receiving skin. Filter fine detail by local contrast and put reusable relief in the normal map. Mask fabric, mouth opening, eyes, lashes and hairline before transferring skin detail. Evaluate eyelash opacity and sclera in their own slots.
5. Verify a baked face with runtime neural rendering off, a held-out light, and speech or blinks. Match the actual outfit at the geometry-paired neck seam and compare the material response across a light change. Read back the cooked maps and verify the active runtime binding. Provide a reversible native-gameplay preview and mark staged wardrobe or actor swaps as staging-only.

Read [the pipeline handoff](references/pipeline.md) when using the asset manifest, generating a supplemental swatch, or running the Mass Effect tools.
