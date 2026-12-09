---
type: Gotcha
title: The d3d11 context hooks hear every device in the process, Virtual Desktop's compositor among them
description: Halcyon's context hooks sit on d3d11.dll's own functions and the immediate contexts' shared vtable, so another device's calls (Virtual Desktop's runtime composing its eyes on its own thread) ran through the game's UI test and the HUD redirect; the eyes differed, the headset froze, textures failed and the heap broke.
tags: [d3d11, hooks, virtual-desktop, hud-panel, crash]
status: stable
timestamp: 2026-12-08T23:30:00Z
generated: { by: claude-code/opus-5.5, at: 2026-12-08T23:30:00Z }
bitten: [2026-12-08]
---

# Symptom

On Virtual Desktop (Quest 3), seconds into gameplay:

- "the left and right eyes saw something different, then the game paused the draw" (the owner, 2026-12-08). The game ran
  on behind a frozen headset picture.
- The mod's log: `[MEVR-HUD] UI draw to the HUD panel: ... target 2688x2880 fmt=91`, `HUD panel texture 2688x2880 fmt=91`,
  then `overlays: HUD panel texture 2688x2880 format 91 failed; the HUD stays in the frame` with gigabytes of video memory
  free.
- Or a crash: `blit: copy texture 3488x1960 R8G8B8A8_UNORM failed`, then `0xC0000374` (heap corruption) in ntdll.
- Reported earlier as "Virtual Desktop freezes with DLSS" and blamed on the depth layer (research/78, 21:06 session).

# Cause

The context hooks (src/halcyon/le1|le2|le3/d3d_capture.cpp) patch d3d11.dll's functions with MinHook and the immediate
contexts' vtable, which every immediate context in the process shares. Virtual Desktop's OpenXR runtime
(`VirtualDesktop.LibOVRRT64_1.dll`) composes each eye on its own device into 2688x2880 B8G8R8A8_UNORM_SRGB targets, and
those calls ran through Halcyon's bookkeeping. ME2's `IsUiDrawNow` tests the recorded bound target, which every caller
writes, and the HUD redirect reads the context's real one. So a Virtual Desktop draw passed as the game's UI whenever the
game's thread had bound its backbuffer in between. `hud_panel::Target` then made the panel texture on Virtual Desktop's
device, from Virtual Desktop's thread, while the game's render thread used the same ComPtrs. The result was textures of
one device bound on another, failed creations, a race on reference counts and heap corruption.

# Check

- Halcyon's log: `[ME2DISC] OMSetRenderTargets ... caller=VirtualDesktop.LibOVRRT64_1.dll+...` (any module that isn't the
  game, d3d11, dxgi or an overlay drawing into the backbuffer).
- The mod's log: a `HUD panel texture` or `UI draw` line with a target that isn't the backbuffer's size.
- Since the fix: `[MEVR-CTX] calls on another device context than the game's: ... from <module+rva>` once per context.

# Fix in place

Every context hook starts with `if (MevrForeignContext(ctx, _ReturnAddress())) { original(...); return; }`. Only the game's
immediate context (the swap chain device's, recorded before the hooks go in: `g_mevrGameImmediate` on the sequels, ME1's
`g_gameContext`) is Halcyon's. Any other context's call goes straight to d3d11, untouched. A new context hook gets the same
first line. Code reached from a hook must not take a context's device as the game's (`context->GetDevice()`): ask whether
the context is the game's first.

# Citations

[1] [research/78, "Virtual Desktop's draws taken for the game's"](../../../research/78-metric-stereo-multiview.md).
[2] The owner's sessions on 2026-12-08 at 21:06, 22:01 (crash) and 22:37 (freeze), against 21:22 and 21:59 (held).
