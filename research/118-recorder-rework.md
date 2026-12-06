<!-- SPDX-License-Identifier: MIT -->
# 118. The draw recorder and replay rework: where its 1.8 ms goes and how to cut it

2026-12-04. Question (the owner, after research/111): how could the recorder rework be done? This note is the plan. It
covers One Draw (`[Performance] sharePass = 5`): the first eye renders while `plugin/DrawReplay.cpp` records every
immediate-context call of the tail, and the second eye is a replay of that recording. research/111 measured our host's
own code at about 17% of the render thread at the Presidium spot, about 1.8 ms a frame, the largest cost that doesn't
touch the picture. Nothing here is built yet. Each stage below says what to change, in which function, what it should
save, how to check the picture, and how to measure it.

## The numbers this plan starts from

**Where:** the Presidium spot from research/111: John02_89 through the career's quicksave slot, then
`mevr setloc 5984 -1859 298`. The world was paused under the Quest 3 look loop at 90 Hz, on a private build of `ab0149b5`.

**The stacks:** `%LOCALAPPDATA%\MEVR\perf\2026-12-04_18-30-58-stacks.txt`, 11,038 samples over 11.1 ms frames, so
1% of the samples is about 0.11 ms a frame. Each sample is charged to its innermost `DrawReplay.cpp` line by
`python -I tools/replay-stack-lines.py <stacks.txt> <the run's LE1MEVR.asi>`.

**The stream, a frame** (the levers line and the stream's own census line, `draw replay: stream 0 has ...`):
- 25,589 calls recorded per first eye, 6,068 KB, 1,087 draws, 226 substitutions (188 of them TVP matrices);
- 3.9 new references a frame out of 1,423 held;
- 214 large maps not copied;
- 399 re-hooks per 797 frames.

**The census of one 34,718-entry tail** (1,492 draws, 9.1 MB), op by op:

| Op | Count | Per draw |
|---|---|---|
| SetShaderResources | 5,320 | 3.6 |
| SetSamplers | 5,304 | 3.6 |
| SetShader | 5,254 | 3.5 |
| UpdateSubresource | 3,465 | 2.3 |
| SetConstantBuffers | 3,465 | 2.3 |
| IASetVertexBuffers | 3,380 | 2.3 |
| IASetPrimitiveTopology | 1,496 | 1.0 |
| IASetIndexBuffer | 1,492 | 1.0 |
| RSSetState | 1,483 | 1.0 |
| IASetInputLayout | 1,048 | 0.7 |
| OMSetBlendState | 580 | 0.4 |
| Map, Unmap | 214 each | |
| everything else | under 100 each | |

That is 23 calls per draw. The tail begins with `SetShader` five times per draw: the RHI sets all five stages every draw,
the null hull, domain and geometry shaders included. Every `UpdateSubresource` is followed by a `SetConstantBuffers` of the
same buffer, which is UE3's D3D11 RHI committing a constant buffer from its shadow memory. The bytes are almost all those
uploads: 9.1 MB over 3,465 uploads is about 2.6 KB each.

**The samples by line** (the base run; "self" is our code; any other column is the module our line called into):

| First eye (recording) | Share | Second eye (replay) | Share |
|---|---|---|---|
| `Hold` 602/606/609, self | 2.66% | `UpdateSubresource` re-uploads, driver + d3d11 (Issue 2463 via our hook 1034) | 5.81% |
| `RecordUpdate` 805 memcpy (VCRUNTIME140) | 1.48% | state sets in d3d11 (Issue 2329 CB/SRV/samplers 1.88, 2341 input layout 0.76, 2357 VB 0.43, 2370 IB 0.36, 2336 shaders 0.31, 2553 RTs 0.14) | 3.88% |
| `Reserve` 583/585/586/593, self | 1.48% | the replay loop and `Issue`'s own code (2315, 2317, 2328, 2657; `Replay` 3048/3049/3060/3078; `Cursor::Next`) | 2.2% |
| the hooks' own code (`DrawIndexedHook` 905/908 1.1, `UpdateSubresourceHook` 0.5, `SetConstantBuffersHook` 0.5) | 2.1% | our own hooks, passed through by the replay's calls (`DrawIndexedHook` 908 0.98, `UpdateSubresourceHook` 0.4) | 1.4% |
| `Lookup` 758 0.36, `InfoOf` 408 0.17 | 0.53% | `Issue` 2436/2455's `std::vector` (ntdll heap) 0.34, `ScreenNoteUpload` 2190 0.29, `InfoOf` 0.16 | 0.79% |
| **the recorder's own, about** | **8.3% (0.9 ms)** | **the replay's, about** | **14% (1.5 ms)** |

In the first eye, d3d11 and the driver under our hooks (`UpdateSubresourceHook` 1034 into nvwgf2umx 3.09%, `DrawIndexedHook`
908 into d3d11 1.40%) are the engine's own calls passing through. They are not ours and are left out above. In the second
eye, everything is ours, because the replay *is* the second eye's submission (it stands in for an engine render of about
9.8 ms). Its driver time can only fall by issuing fewer calls or cheaper ones.

**Already done, so not in this plan:**
- The stream grows without zero-filling. `Bytes` replaced `std::vector` (research/37, experiment 9). research/111's Next
  item 1 asked for this; it was already there.
- The substitution scans only constant uploads of up to 512 bytes (`kSubstituteMaxBytes`, experiment 9). The 1-4 KB
  per-draw buffers carry only the view origin, which the replay may keep.
- Hold's generation set (2026-10-26) and no holds for immutable state objects (`Holds(op)`).
- Recording from the tail mark only (`t_armed`).
- research/37 2026-10-25 already named the next cut: "fewer entries (redundant state calls filtered at record time), not
  cheaper ones". The stack above agrees.

**Tried and worse** (research/111, 2026-12-04): Hold with a multiplicative hash and a 1024-entry recent cache. The hash
spread the lookups over the 256 KB index, losing the locality of `p >> 4`. Keep `p >> 4`.

## Stage 0: counters first, no behaviour change

Before building stages 2 and 3, put numbers on what they would remove. Add these to the levers line's `draw replay:`
part (`RenderLevers.cpp` builds it from `draw_replay::TakeStats()`; add the fields to `struct Stats` in
`DrawReplay.hpp`):

1. **Bytes by op**, and a size histogram of constant uploads with the bytes in each bin: up to 512 B, 513 B to 4 KB, and
   over 4 KB. Count in `RecordUpdate` and `UnmapHook`. This says how many bytes stage 3 could move.
2. **A dry run of stage 2's tracker:** run the state shadow described in stage 2 inside the hooks, but record everything as
   now. Count, per op, the calls the tracker *would* elide, then report the elided fraction per op and overall.
3. **Hold's traffic:** calls a frame and how many found the pointer already stamped this frame.
4. **The device's capabilities**, logged once at attach:
   - `QueryInterface(ID3D11DeviceContext1)` on `gContext` (core/d3d11/Blit.cpp already does this on the same device, so the
     11.1 runtime is there);
   - `CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS)`: `ConstantBufferOffsetting`, `ConstantBufferPartialUpdate`,
     `MapNoOverwriteOnDynamicConstantBuffer`.

One run at the spot answers all four (the procedure is at the end). Stage 2 is worth building at an elided fraction of
about 25% or more. Stage 3 is worth building if the uploads over 512 B carry most of the bytes and offsetting is TRUE.

## Stage 1: cheap local cuts (about 0.1-0.2 ms, the picture can't change)

Each item is a few lines and needs no setting.

1. **`Issue`'s copies of the original bytes** (lines 2436 and 2455: `std::vector<std::uint8_t> const original(data, data +
   a->dataSize)`): a heap allocation per small constant upload. The size is at most `kSubstituteMaxBytes` there, so use
   `std::uint8_t original[kSubstituteMaxBytes]` and memcpy into it. `ScreenBeforeDraw` (line 2267) has the same pattern
   with no size bound: give it one reused render-thread buffer.
2. **The thread-locals the replay reads per entry.** `t_shadowSub`, `t_screen`, `t_constantRestore` and `t_stateInfo` are
   `thread_local` objects with dynamic initializers (unordered_maps, vectors). **[verify]** MSVC guards each access of such
   an object with an on-demand initialization check; look in the disassembly or at the line samples after the change. In
   `Replay` and `Issue`, take a reference once per replay (`auto& shadowSub = t_shadowSub;`) and pass it down. Better still,
   since everything here runs on the render thread, make them plain namespace-scope objects with a comment saying so (as
   `gBuffers` and `gShadows` already are).
3. **`ScreenNoteUpload`'s map** (line 2181/2189, `t_screen.uploads[a->resource]`, an `unordered_map` insert per constant
   upload while the screen fix is on): use a 256-slot open-addressed table keyed by `p >> 4`, cleared at `ScreenBegin`.
4. **One lookup per resource, not two.** `RecordUpdate` calls `Lookup` (the `gBuffers` unordered_map) and then `Hold` (the
   held index), and `MapHook`/`UnmapHook` do the same. Put the `BufferInfo` into the held entry (`HeldEntry` gains
   `BufferInfo info; std::uint32_t infoFrame;`), so one `p >> 4` probe answers both. `gBuffers` is per frame because
   pointers can be reused after a release; the held set already covers that, because a pointer it holds can't be freed and
   reused while held.

Check: the eye diff and the picture diff (at the end) must show nothing; the levers line's counts must be unchanged.

## Stage 2: record fewer entries (redundant state elision; about 0.3-0.5 ms, stage 0 says 0.4-0.6)

*Built 2026-12-04 behind `[Performance] replayElide` (0 by default): "Built: stage 2" below says where it differs from
this plan.*

**What:** a shadow of the state the *recording* has set since the tail mark. A hook that would record a set equal to
what the shadow already holds records nothing, and the call still goes to the driver as now. The first eye's stream to the
GPU is untouched. Only the replay's copy loses the repeats, and it reaches the same state because it replays the same
earlier entries.

**Per elided entry, it saves:**
- the recording: the hook's `Reserve` and header store (stores into a 6-9 MB stream are cache misses), plus `Hold` for
  SRV/CB/VB/IB pointers;
- the replay: one `Issue` dispatch, one d3d11 call and its driver work.

At a 40% elided fraction that is about 40% of 5% (first eye) plus 40% of 6% (the replay), about 0.45 ms.

**The shadow** (namespace scope, render thread; a new small header `plugin/ReplayStateShadow.hpp` keeps it unit-testable in
`mevr-tests`):
- per stage (6): constant buffers [14], SRVs [the first 32; a slot above 32 is never elided], samplers [16], the shader;
- IA: input layout, vertex buffers [16] (pointer, stride and offset), index buffer (pointer, format, offset), topology;
- RS: the state; OM: blend (pointer, factor, mask), depth-stencil (pointer, reference).

Every slot carries a `known` flag. Viewports, scissor rects, render targets and UAVs are never elided: the eye scissor
and the right-half shift rewrite them during the replay (`Issue` `RSSetViewports`/`RSSetScissorRects`/`OMSetRenderTargets`),
and they are rare (fewer than 100 a frame).

**Becoming unknown** (the rules that keep this correct; each is a test case):
1. At the tail mark (`MarkTail`) and at `Stream::Clear`, everything.
2. At `OMSetRenderTargets`, `OMSetRenderTargetsAndUnorderedAccessViews` and `CSSetUnorderedAccessViews`, every SRV slot of
   every stage. The runtime's hazard tracking unbinds an SRV whose resource becomes an output. A set after that is real
   even when the pointer matches the shadow, because the runtime cleared the slot.
3. While recording is suspended (`t_recording = nullptr`: `TapDraw`, `TapDepthClear`, `MapHook`'s shadow `CopyResource`,
   `ComputeCall`), everything — unless the suspended code provably binds nothing. **[verify]** `DepthCaptureLe1`'s
   `DepthDrawTap` (`CensusDraw`, `CopyWorld`) and the depth clear tap only copy and read; if so, they keep the shadow.
4. At any Halcyon seam call (`Note*`, the calls our hooks didn't see), everything.
5. At `ClearState`, `ExecuteCommandList` and `SwapDeviceContextState`, everything (core/d3d11/Blit.cpp and StereoDlss
   swap context states; they run at Present, outside the tail, but the rule costs nothing).

**Constant buffers:** a `SetConstantBuffers` of the same buffer after an `UpdateSubresource` to it is redundant by D3D11's
rules, because a binding is a reference and the draw reads the new contents. So the 3,465 rebinds after each upload are
elision candidates. **[verify]** with the eye diff: the replay must equal the engine's second eye to the floor.

**Where it goes in the code:**
- `RecordPointers` (SetConstantBuffers, SetShaderResources, SetSamplers, SetShader, IASetInputLayout, the RS/OM states);
- `IASetVertexBuffersHook`, `IASetIndexBufferHook`, `IASetPrimitiveTopologyHook`, `OMSetBlendStateHook`,
  `OMSetDepthStencilStateHook`, `RSSetStateHook`.

Ask the shadow first. If it answers "same", skip `Reserve`/`Hold` and count `elided[op]`. Partial overlap (a 4-slot set
where 3 slots are the same) is recorded whole: the simple rule.

**The setting:** `[Performance] replayElide` (0 off, 1 on), read like `otherEyeWedge` in `RenderLevers.cpp`'s readInt
block, and passed to `draw_replay` at the frame boundary, never mid-tail. It is off until measured; its default is the
owner's call (memory: perf defaults need a yes).

**Optional later** (a separate key; only after stage 2 holds up in the headset): elide the engine's own redundant calls in
the first eye too, by not passing them to d3d11. That takes the first eye's d3d11 runtime cost for the repeats, but it
changes the engine's own stream, so it needs the full picture check and a row in the parity ledger.

## Stage 3: the replay's constants from one arena (about 0.3-0.4 ms; needs D3D11.1 offsetting)

**What:** today the replay re-sends every constant upload: 3,465 `UpdateSubresource` calls of about 2.6 KB each, 5.8% of
the samples (the driver copies each one into its own memory). Instead, put the bytes of every replayed constant upload into
one large DYNAMIC constant buffer (the arena) with a single map, and bind ranges of it with
`ID3D11DeviceContext1::VSSetConstantBuffers1` (and the PS/GS/HS/DS/CS forms), with `FirstConstant` and `NumConstants`. The
driver then gets one bulk write and cheap binds instead of thousands of uploads.

**Bonus:** the replay no longer writes the engine's own constant buffers, so for arena uploads the restore
(`NoteConstantUpload`/`RestoreConstants`, the 2026-11-06 fix for buffers left holding the second eye's matrices) has
nothing to put back. That bug class can't occur for them.

**Variant A (build this):** a pre-pass at the replay's start.
1. `Map(arena, WRITE_DISCARD)` once.
2. Walk the tail, tracking the PS state as `ScreenNoteState` does. For each constant upload (`UpdateSubresource` kind 1,
   `Unmap` kind 1 with data):
   - apply the substitution (`gSubstitution.Apply`, for uploads of up to 512 B);
   - apply the screen fix for the uploads a screen shader's draw will read (`ScreenBeforeDraw`'s logic, run ahead: the
     pre-pass knows which PS and which CBs each draw has);
   - copy the final bytes to the arena at the next 256-byte boundary;
   - note `(entry ordinal → arena offset, size)` in a side vector.
3. Unmap.

**In the replay loop:**
- a kind-1 upload issues nothing; it only sets `current[B] = (offset, size)` for its buffer B;
- every `SetConstantBuffers` translates each buffer through `current` and issues `*SetConstantBuffers1` with the arena and
  the ranges. A buffer with no upload in the tail binds as itself, through a second call with null offset arrays, since
  D3D11.1 can't mix the two in one call;
- if B is bound somewhere when its new upload comes, rebind those slots. The RHI always rebinds after an upload (the
  census's strict pairs), but the general case costs one check.

**The arena:**
- One `ID3D11Buffer`: `D3D11_USAGE_DYNAMIC`, `D3D11_BIND_CONSTANT_BUFFER`, `D3D11_CPU_ACCESS_WRITE`. D3D11.1 allows a
  constant buffer larger than the 64 KB a shader can see.
- Start at 16 MB. When a frame's pre-pass doesn't fit, that frame replays the old way and the arena grows at the next frame
  boundary.
- Ranges follow D3D11.1's rule: `FirstConstant` and `NumConstants` are multiples of 16 constants (256 bytes) and at most
  4096 constants. Round each upload up to 256 B (about 9.5 MB for the census's tail).
- A plain buffer created on the game's device, released at detach (not `plugin/Swapchains`, which is for XR swapchains).

**Kept on the old path:**
- kind 0 (vertex or index data through UpdateSubresource; the replay must write those buffers);
- uploads over 64 KB (none seen);
- any frame where the pre-pass failed;
- the whole replay when stage 0 says offsetting is FALSE.

**Expected:** the replay's 5.8% (0.64 ms) becomes the pre-pass's single copy of about 6-9 MB into write-combined memory
(about 0.25 ms at 25-35 GB/s), plus 3,465 cheap binds instead of rebinding plus uploading. Time the pre-pass with `__rdtsc`
as `gMapCopyTicks` does and put it in the levers line.

**Variant B (only if A pays and the copy shows in the samples):** write the arena during the recording instead (the arena
mapped across the first eye's render, which is legal while nothing binds it), and keep the CPU copy only for uploads of up
to 512 B and for the screen fix's buffers. That removes the recording's own 1.48% memcpy too, but needs the screen fix's
patches applied into a second small arena.

**[verify] before building:**
- (Checked 2026-12-04: `src/halcyon/le1/d3d_capture.cpp` hooks no `*SetConstantBuffers1` slot, so the replay's binds
  reach the driver without passing Halcyon's hooks.)
- The depth tap and the query tap read no bound constant buffers during the replay.
- The NVIDIA driver's cost for a 16 MB `WRITE_DISCARD` a frame (renaming); measure it.

**The setting:** `[Performance] replayArena` (0/1), off until measured, as for stage 2.

## Stage 4: the replay skips our own hook layer (about 0.1-0.15 ms)

`Issue` calls `Live(slot)`, the context's vtable entry now. That entry is our own hook (for the draws, an inline detour on
whichever d3d11 variant the vtable holds), which tests `t_recording`, bumps `t_viaOurs` and calls the next layer. In the
replay nothing records, so that layer is pure cost: `DrawIndexedHook` 908 self 0.8% plus 0.18% copies, and
`UpdateSubresourceHook` 0.4%.

Call the layer below directly:
- for a vtable-hooked slot, `gNext[slot]`;
- for a variant-hooked draw, `gNextV[slot][v]`, where `v` is the variant whose `gVariantTarget[slot][v]` equals the
  vtable's entry now (a 3-entry compare per draw, or cached per replay).

Keep `Live` for the calls our hooks must see: the RS state, viewport and scissor calls the eye scissor tracks (`OurCall`
already marks them) and `OMSetRenderTargets`.

**[verify]** that Halcyon's seams below ours (`Note*`) do nothing for a call while nothing records. If a seam acts on
every call, the direct call must set `t_viaOurs` as the hook does.

## Not doing

- **A worker thread with a deferred context for the replay.** The replay is on the critical path right after the first
  eye, so the render thread would wait for it anyway. (This note first said the device is SINGLETHREADED, as CLAUDE.md
  does; stage 0's caps line read creation flags 0x0 on 2026-12-04, i.e. without `D3D11_CREATE_DEVICE_SINGLETHREADED`.
  **[verify]** whether the game, Halcyon or our host creates the device, and whether deferred contexts work on it,
  before relying on either claim.)
- **Hold's hash** (tried, worse; above). Hold's cost falls with stage 1.4 and stage 2 instead.
- **Substituting inside the large buffers**, or scanning every constant chunk (research/37, experiment 9: it cost more
  than the re-issue).

## Expected total

| Stage | Saves | Risk |
|---|---|---|
| 1 | 0.1-0.2 ms | none to the picture |
| 2 | 0.3-0.5 ms (stage 0's dry run decides) | the invalidation rules |
| 3 | 0.3-0.4 ms | the D3D11.1 path; driver behaviour |
| 4 | 0.1-0.15 ms | Halcyon's seams |

Together that is about 0.8-1.2 ms of the 1.8, on a render thread research/111 found on a knife edge at the Presidium. Build
in order 0, 1, 2, 4, 3: each one measured before the next, and stage 3 last because it is the largest change.

## Results: stages 0 and 1 (2026-12-04, 19:58-20:20)

Built in `9250c453` (stage 0's counters, census and caps line; stage 1's cuts), plus a hash change for the screen fix's
upload table (below). Three short runs at the Presidium spot, each under the run lock for about 5 minutes, launch to
release (sessions `2026-12-04_19-58-26-stage01`, `..._20-09-50-stage01b` (stopped at once: the session's settings file had
no `[Performance.LE1]` section for the run script's helper), `..._20-13-20-stage01c`).

**Stage 0's census** (`draw replay: the tail's census`, 20:02:22, one tail):
- 43,190 entries, 10,186 KB. `UpdateSubresource` is 9,342 KB of it (3,871 uploads). The next five ops together are
  about 600 KB.
- Constant uploads: 405 up to 512 B (94 KB), 3,466 from 512 B to 4 KB (9,006 KB), none larger. **Stage 3's arena would
  carry 99% of the constant bytes**; the substitution's small uploads are 1%.
- **State sets that only repeat the recording's own state since the tail mark: 27,285 of 36,396 (75%), 63% of all the
  tail's entries.** By op:

| Op | Repeats | Of |
|---|---|---|
| SetShader | 6,296 | 7,136 |
| SetSamplers | 6,024 | 6,521 |
| SetShaderResources | 4,053 | 6,532 |
| SetConstantBuffers | 3,823 | 3,871 |
| IASetVertexBuffers | 2,024 | 4,329 |
| IASetPrimitiveTopology | 1,822 | 1,823 |
| RSSetState | 1,484 | 1,813 |
| OMSetBlendState | 792 | 1,060 |
| IASetIndexBuffer | 673 | 1,820 |
| IASetInputLayout | 272 | 1,426 |
| OMSetDepthStencilState | 22 | 65 |

  A second census 20 s later gave the same shares (76%, 64%). So **stage 2 is worth building**, and its saving should be
  near the top of its range or above it (0.4-0.6 ms: about 60% of the recorder's per-entry cost and of the replay's
  state-set driver calls).
- **The device:** `ID3D11DeviceContext1` yes; constant buffer offsetting 1, partial updates 1, no-overwrite maps of dynamic
  constant buffers 1; feature level 11_0 (0xB000); creation flags 0x0 (see "Not doing"). Stage 3's prerequisites hold.
- **Hold:** about 16,000 lookups a frame, 90% of them a pointer already seen that frame; 3.7-3.9 new references a frame,
  1,200-1,300 held.

**Which hook path recorded varies by launch.** In run 1, every recorded call came through Halcyon's seams (`Note*`; the
levers line said 0 DrawIndexed through our own hooks); in run 3 (and research/111's base) through our own hooks, with 1-3
through the seams. The first eye's line shares are only comparable between runs on the same path; check
`DrawIndexed through our own` in the levers line before comparing.

**Stage 1, by line** (run 3 against research/111's base, both through our own hooks; `tools/replay-stack-lines.py`):

| First eye (the recorder's own) | research/111 | stage 1 |
|---|---|---|
| `Hold` + `Lookup` (now `HoldIndex`) | 2.66% + 0.36% | 2.29% |
| `Reserve` | 1.48% | 0.83% |
| `RecordUpdate`'s memcpy | 1.48% | 1.77% (7 MB a frame here against 6) |
| the hooks' own code (`DrawIndexedHook`, `UpdateSubresourceHook`, `SetConstantBuffersHook`) | 2.1% | 1.6% |

In the replay, `Issue`'s heap vector (0.34%) and `ScreenNoteUpload`'s map insert (0.29%) left the list. The loop and
`Issue`'s own code stayed about the same (about 2.2% against 2.1%). **About 1% of the render thread's samples less in the
recorder, roughly 0.1 ms**, as the plan expected. **Not confirmed by timing:** run 3's probes were disturbed (25 compilers
during the first probe, then GPU spans up to 19 ms while another session's GPU job ran), and run 1's scene drew 5% more
than research/111's base (3,000 draws), so its render work (6.70-7.16 ms) can't be set against 111's (6.1).

**A correction:** after run 1 this note's author blamed a 2% line in `Replay` (3322) on the new upload table's clustering
and changed its hash. That line is the loop's `++issued` (the back edge; the statements around it took about the same
before), not `ScreenNoteUpload`. The multiplicative hash stays (harmless, and the right choice for evenly spaced
pointers), but it fixed nothing.

**Still to do for stages 0 and 1:**
- the picture check: `tools/eye-diff.ps1` at the spot, and the paused two-snapshot diff;
- one clean timing (a quiet machine: no builds, no other GPU work), two 10 s probes and one 10 s stack sample. That is
  enough: the probes agree to a few hundredths of a millisecond, and the stacks carry the answer.

## Built: stage 2 (2026-12-04)

**Where it is:**
- the shadow: `src/core/vr/ReplayStateShadow.hpp` (not `plugin/`: core is what `mevr-tests` links), unit tests in
  `tests/ReplayStateShadowTests.cpp`;
- the recorder: `plugin/DrawReplay.cpp`, `gRecordShadow`, `Eliding`, `RecordSet` (the four per-stage sets) and the IA/OM
  hooks; the forgets in `ElideForget`;
- the key: `RenderLevers.cpp`, next to `otherEyeWedge`; `draw_replay::SetElide` takes effect at the next tail mark;
- the counter: `Stats::elided`, in the levers line as `repeated state sets left out of each recording`;
- the real-D3D11 test: `tests/DrawReplayGpuTests.cpp` `Elision` (WARP; `mevr-draw-replay-tests`): the same frame recorded
  with the key off and on, 9 repeats left out, both replays' pixels equal, including a render target's texture read a
  second time after it was a target again.

**Differences from the plan:**
- `RSSetState` is never left out. The eye scissor rewrites it during the replay (`Issue` calls `EngineSetState`, which
  picks a scissored copy), so a repeat in the recording isn't a repeat in the replay's own state.
- Elision only runs on stream 0 recorded from its tail mark. An eye diff's whole-stream recording (and stream 1, the
  engine's own second render) keeps every set.
- The rules are about the **replay**, not the first eye. The replay issues the recorded sets in order, so a set left out
  is already bound in the replay unless something in the replay changed that slot between the two entries. That settles
  the plan's open rules:
  - rule 3 (code that runs with the recording suspended): the taps, the shadow `CopyResource` and the driver's own
    dispatch never run in the replay, so they can't change its slots. Kept anyway where it costs nothing: a scene
    capture's resume forgets (`ResumeAfterCapture`, a few a frame). The depth taps keep the shadow; they run before every
    draw;
  - rule 4 (Halcyon's `Note*` seams): they carry draws, `UpdateSubresource` and depth clears, never a state set. Nothing to
    forget;
  - rule 5: `ClearState` isn't hooked. A `ClearState` inside the tail would already be missing from the replay, which then
    keeps the state the recording set, so the replay stays consistent with what was recorded. `ExecuteCommandList` is
    recorded as Unsupported, which forgets (and the tail isn't replayed).
- What does change the replay's slots, and so forgets:
  - `OMSetRenderTargets`: the runtime unbinds the new targets' resources from every shader-resource slot (the shader
    resources only);
  - `CSSetUnorderedAccessViews`: a UAV's resource leaves every input slot (everything);
  - the shadow push in `MapHook`: the replay binds the ring buffer's shadow for the entries before it (everything).

## Results: stage 2 (2026-12-04, 20:58-21:12)

**The runs:** two fake-headset runs at the Presidium spot, set up as stages 0 and 1 were (John02's save 89, `mevr setloc
5984 -1859 298`, paused, `mevr fpscap 90`, the base keys of stage01b with `otherEyeWedge = 1`). Each run took 4 paused
snapshots on a still view (`make-look-recording.py ... 10 --yaw 30 --eye-fovs <Quest 3>`) with the key 0, 0, 1, 1. Then,
under the Quest 3 turn loop, it ran 10 s probes with the key 0, 1, 0, 1 and one 10 s stack sample each way. About 4
minutes under the lock each. The scratch script was `stage2-run.ps1`; the builds were private copies of `build/` at
d55f402c, then at 021bf369.

**The eye diff can't check this lever:** an eye diff records the whole stream, and elision is off there by design (see
above). The picture check is the snapshots.

**Picture:** the right eye (the replayed one) and the left eye, off against on, differ in 0.013-0.016% of pixels by more
than 24. That is the same as two snapshots with the same setting (0.013-0.016%, the paused scene's own noise), in both
runs. No replay failed and none fell back to the engine's passes.

**The recording:** in a full turn window the replay re-issued 12,040-16,240 calls instead of 28,454-28,604 (12,262-16,468
left out, 43-58%). The recording's bytes fell only a little (6.7 MB to 6.4 MB a frame): they are mostly the constant
uploads, stage 3's target.

**Run 1 found a stall in the shadow itself.** The recorder's share rose (18.9% to 20.1% of the render thread's samples)
while the replay's fell (19.4% to 16.0%). The rise was one instruction of `Shadow::Pointers`: 169 samples, 3.2%. The
slot assignment `s = {ptrs[i], gen}` was built on the stack with two narrow stores and read back with one 16-byte load,
so every slot of every set waited on store forwarding. 021bf369 writes the fields directly, and only when they change.

**Run 2, with the fix** (the share of the render thread's samples with a DrawReplay.cpp frame, the key off against on,
one launch):

| | off | on |
|---|---|---|
| the recorder's own cost (self, VCRUNTIME140, ntdll) | 9.9% | 8.8% |
| the replay (its own code and the d3d11 calls it makes) | 18.3% | 15.3% |
| all of DrawReplay | 28.5% | 24.5% |

**About 4% of the render thread, roughly 0.4 ms a frame**, inside the plan's 0.3-0.5 ms. The shadow's busiest new address
now has 7 samples. Run 2's hook path was Halcyon's seams (the first eye's d3d11 pass-through barely shows), so its shares
can't be set against run 1's line for line; the off/on pair within each run can.

**The probes don't decide it:**
- run 1: render work 7.00 and 6.74 ms off, 6.54 and 6.70 ms on. GPU 6.79 and 6.68 against 6.41 and 6.43;
- run 2: 6.37 and 6.92 off, 7.09 and 6.47 on. The same setting's two rounds differ by 0.55 ms (light desktop GPU use came
  and went), more than the lever.

The stacks carry the answer. A quieter probe pair would only narrow it.

**Default:** 1 since 2026-12-06 (the owner, who plays with it on). The headset check is the same as the other replay levers: head
turns in a busy place, looking for anything missing or flickering in the right eye.

## How to measure each stage

This is research/111's procedure, which held to within about 0.3 ms between rounds:

1. Lock and backups: `tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you> -Note recorder` (30 min cap; release in a
   `finally`). `tools/fake-headset-session.ps1` doesn't take the lock and refuses while any trilogy game runs.
2. A private build copy, so other sessions' rebuilds can't hot-reload the mod: `CMakeCache.txt` plus
   `Release\LE1MEVR.asi/.pdb`, `LE1MEVR_mod.dll/.pdb`, `MEVR-Voice.dll/.pdb` and `onnxruntime.dll` in a scratch folder, then
   `fake-headset-session.ps1 -BuildDir <copy>`.
3. The spot: John02_89 through the career's quicksave slot, `mevr setloc 5984 -1859 298`, `console.ps1 pause`,
   `mevr fpscap 90`.
4. The look loop with the Quest 3's eyes:
   `python tools/make-look-recording.py <rec> 10 --eye-fovs -54,40,44,-55,-40,54,44,-55`, then
   `tools/replay.ps1 -Path <rec> -Loop -Fovs`.
5. No `cl`, `link` or MSBuild running before each probe. Then `tools/perf-probe.ps1 -Seconds 20` per setting, alternated
   in two rounds (A B A B; the stage's key flips within the launch through `ASI\LE1MEVR.ini`). Compare "busy, without the
   XR waits" and the levers line's per-render ms.
6. `tools/sample-render-thread.ps1 -Seconds 20` per setting, then `python -I tools/replay-stack-lines.py <stacks>
   <the copy's LE1MEVR.asi>`. The stage's target lines must shrink by about the table's share.
7. The picture: `tools/eye-diff.ps1` (the replay against the engine's own second eye), and with the world paused, two
   snapshots per value with `tools/snapshot.ps1` and `python tools/perf-picture-diff.py`. Stages 1-4 should differ in
   0.000% of the pixels beyond the floor: the same bytes reach the same shaders.
8. Before handing a stage to the owner: `tools/build.ps1 -Tree build -Test` and `build-mono`; a line in
   `notes/headset-checklist.md` section 6 for head turns at the Presidium with the stage on.
