// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/FrameProbe.hpp"
#include "core/vr/MotionCapture.hpp"

#include <array>

#include <cstdint>
#include <string>

struct ID3D11DeviceContext;

namespace mevr::hook {
class Context;
}

// Render-thread levers and accounting for VR performance (research/22, "What else can go"): ME1's, as one module in
// all three games' hosts (research/sequel-render-levers.md "Shared module"). Each lever takes its native addresses from
// the current game's rows of engine/Addresses.hpp, by name, and its object layouts from plugin/RenderLeversTable.hpp;
// on a game that lacks a lever's rows or whose layout isn't verified, that lever stands down with one log line and its
// setting stays the game's own. What it asks of the renderer (a stereo frame, the pass-1 view record, the one-Draw
// switch) is plugin/RenderLeversSeams.hpp: LE1's Halcyon seams, and "no such seam yet" on the sequels. The addresses
// in the text below are LE1's.
//
// Hooks the scene render (Halcyon's SceneRenderB, FSceneRenderer::Render, 0x76EE20) to count and time the
// scene renders of each frame (between Presents), and the Umbra commander's command() (0x8C34C0, BioWare's side
// of the occlusion resolve) to time the resolve's parts per render (instances, occluder flush and queries, query
// results) and to switch its wait for query results off. Live switches in [Performance] of ASI\LE1MEVR.ini,
// read once a second on the game thread:
//   umbraQueryWait = 1 the game's own: the resolve spins for a needed query result until "10 ms" after its start
//                      (a float stamp of 2 s precision: the wait is anything up to a second when it happens)
//                    0 never waits: an unready query counts as visible (a few more draws, no stall)
//   pCoresOnly   = 1   the game's threads only on the CPU's performance cores (hybrid CPUs, e.g. the 12900K's
//                      P-cores); 0 leaves the affinity as the game had it
//   sharePass    = 1   EXPERIMENTAL (research/32, lever 1): a frame's second scene render (Stereo 2's second
//                      eye) runs on the first one's renderer: its deletion (0x4ED700) is held back, the second
//                      render's view matrices are copied into it, and SceneRenderB's Umbra branch after
//                      InitViews runs again (pre-pass included), so the second eye does no visibility of its
//                      own. Only between compatible renders (same scene, target, flags, view states, rects);
//                      an exception turns it off for the session. 0 = the game's own
//                  2   EXPERIMENTAL (research/32, lever 4): as 1, but the second render re-issues the first one's
//                      recorded D3D11 calls with the view's bytes substituted (plugin/DrawReplay) instead of
//                      running the engine's passes again; a frame whose recording can't be replayed, or a failure
//                      (then for the session), runs as 1. The eye diff (eyediff.request, tools/eye-diff.ps1)
//                      compares one frame's two streams and reports what the substitution misses.
// (Hooks: the scene render, the renderer's deleting destructor, the depth pre-pass, the DPG light targets (the
// replay's mark); with sharePass = 2 or a diff wanted, the immediate context's vtable.)
// Log lines start with "render levers:": the settings on change, and every 10 s the scene renders per frame,
// each render's average time by its place in the frame with its Umbra resolve's parts, and the draw replay's counts.
namespace mevr::host::render_levers {

// At attach (exe version checked): installs the hooks this game's table has. False if the scene render's or the Umbra
// commander's address is in the table but didn't resolve or hook (the levers are then off).
bool Install(hook::Context& init);

// Game thread, every engine tick: re-reads the switches once a second, applies the affinity, logs.
void Tick();

// Render thread, at the end of each Present, with the game's immediate context (may be null): closes the frame's
// render count; attaches the draw recorder when a lever wants it.
void OnPresentEnd(ID3D11DeviceContext* context);

// {"umbraQueryWait": N, "pCoresOnly": N, "sharePass": N, ..., "hooked": bool}, for the perf probe's JSON.
std::string SettingsJson();

// [Performance] perEyeViewState: Halcyon renders each Stereo 2 eye through its own scene view state in gameplay
// (MevrBridge::PerEyeViewState; research/32).
bool PerEyeViewState();
// [Performance] oneDrawWindow (research/37): with one Draw a frame (sharePass = 5) each eye renders on its own frustum
// (0, the default since 2026-11-07: sharper, no pixels rendered outside the eye's sub-rectangle, but an object wholly
// inside the other eye's outer wedge can stay occluded) or both on the symmetric window (1: the default until then; in
// the owner's QA whole meshes (a floor piece, the arms and gun after a look up and back) dropped out frame by frame on
// it, in both eyes, and stayed with the eye's own frustum).
bool OneDrawWindow();
// The frame's second eye is a replay of the first eye's recorded draws ([Performance] sharePass 2, 3 or 5 on a game
// whose table and renderer have the lever; false wherever sharePass stands down). What depends on the replay's known
// gaps asks this (HostServices v43: game/SystemSettings' LightEnvironmentShadows rule). Any thread.
bool SecondEyeIsReplay();

// How long since the game last presented a frame and since a presented frame had a scene render in it (the world
// drawn). A loading screen presents without a scene; a load that never ends stays so (the 2026-11-19/20 ME3 hangs:
// tools/game-watch.ps1 reads this from testloop.status). -1: never seen, or (msSinceScene) the scene render isn't
// hooked on this game. Any thread.
struct WorldDrawnClock {
    bool counted = false;          // the scene render is hooked and counted on this game
    std::int64_t msSincePresent = -1;
    std::int64_t msSinceScene = -1;
};
WorldDrawnClock WorldDrawn();

// research/78 (the per-eye depth layer): one Draw's eye renders (sharePass = 5), on the render thread. `phase` 0: the first
// eye's render has finished (its depth final, the second eye's replay about to begin); 1: the replay has finished; 2: it
// failed (the frame has no second eye); 3: the first eye's foreground pass begins (inside its recording, which is
// suspended for the tap; `projection` null). `projection`: the first eye's FSceneView projection matrix (16 floats, row-major,
// row vectors, as the engine holds it; both eyes share its depth terms). One tap; null removes it.
// view is the actual first or synthesized replay transform for a successful finish (phases 0 and 1).
using EyeRenderTap = void (*)(int phase, float const* projection, vr::motion_capture::View const* view, float const* jitterNdc);
void SetEyeRenderTap(EyeRenderTap tap);

// research/80 (the depth layer on the sequels, which render each eye with the engine's own scene render, no replay): the
// "depth taps" group, hooked at attach only where sharePass stands down and [Stereo] submitDepth = 1 (with it off nothing
// new is hooked): the foreground pass and the scene render's finish, tapped for every eye render (not a capture: a render
// into another target, or a foreground or finish of another renderer than the eye render's, which is how a scene capture
// nested inside an eye render shows: ME3's galaxy map). Render thread, inside the eye render. Phases: Begin (the render
// begins, before its passes), ForegroundBegins (the foreground pass begins: the world's depth is whole), ForegroundEnds
// (`foregroundDraws`: the draws the foreground pass made, its depth clear included in its span), End (after the finish;
// `projection`: the render's first view's projection matrix, 16 floats row-major as the engine holds it, null if
// unreadable). `renderIndex`: the render's place among the Present's scene renders (never map 1 to the right eye).
enum class RenderPhase : int { Begin = 0, ForegroundBegins = 1, ForegroundEnds = 2, End = 3 };
using RenderDepthTap = void (*)(RenderPhase phase, int renderIndex, void* renderer, float const* projection,
                                std::uint32_t foregroundDraws);
void SetRenderDepthTap(RenderDepthTap tap);
// During the sequel render's end tap, capture the sole rendered camera for a motion snapshot.
bool ReadRenderMotionView(void* renderer, vr::motion_capture::View& out) noexcept;
// Whether the depth taps are hooked on this game (the group's rows, layout and the setting).
bool DepthTapsHooked();
// This thread is inside an eye render (not a capture), and that render's index. Render thread.
bool CurrentEyeRender(int* renderIndex);
// Since the last call: foreground passes and finishes inside an eye render whose renderer wasn't the eye render's (a nested
// capture, or ME2's renderer pointer differing from the scene render's [verify]): not tapped.
std::uint64_t TakeDepthTapsOtherRenderer();
// The occlusion counters the frame probe reads at a frame's points (core/vr/FrameProbe OcclusionCounter; research/125 7h):
// monotonic, wrapping. Any thread.
void ProbeCounters(std::array<std::uint32_t, vr::frame_probe::kOcclusionCounterCount>& out) noexcept;

} // namespace mevr::host::render_levers
