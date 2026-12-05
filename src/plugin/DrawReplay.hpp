// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct ID3D11DeviceContext;
struct ID3D11Resource;
struct ID3D11DepthStencilView;
struct ID3D11Asynchronous;
struct D3D11_BOX;
namespace mevr::hook {
class Context;
}

// research/32, lever 4: the second eye's world passes as a replay of the first eye's D3D11 calls (LE1, Halcyon's
// Stereo 2 in the host; driven by plugin/RenderLevers, [Performance] sharePass = 2).
//
// The first scene render of a frame is recorded as it reaches the game's immediate context (its vtable, patched
// above Halcyon's draw hooks, so the game's own calls are what's recorded). The second render, instead of running the
// engine's passes again on the shared renderer (sharePass = 1), re-issues the recorded tail (from the world DPG's
// light targets on: the depth pre-pass, the passes, the finish) with the view's bytes substituted: every 16-byte
// chunk of a constant-buffer update equal to a first-eye view field that differs between the eyes (a matrix row or
// column, a position) becomes the second eye's. The replay goes through the vtable's next entries, so Halcyon's hooks
// see it as the second eye's rendering (its pass-0 capture keys on the pre-pass's depth clear).
//
// The eye diff (eyediff.request, tools/eye-diff.ps1): one frame recorded both ways (the first render, and the engine
// replay of the second), compared call by call: whether the two streams align, and which bytes of which constant
// buffers differ beyond what the substitution covers. The measurement of lever 4's hypothesis, before the replay is
// trusted. Log lines start with "draw replay:".
namespace mevr::host::draw_replay {

// The view fields that may differ between the eyes (RenderLevers' plain FSceneView ranges), concatenated per view.
struct ViewFields {
    std::vector<std::uint8_t> bytes;  // views x perView
    std::size_t perView = 0;
    int views = 0;
};

// Where, inside a view's captured bytes, the matrices the matrix substitution needs sit (SIZE_MAX: not captured):
// the translated view-projection (what the vertex shaders read), its inverse, and the pre-view translation.
// research/37, experiment 6: the engine folds each eye's pre-view translation into every draw's LocalToWorld, so the
// per-view matrix the shaders read is the same for both eyes and the eye lives in the per-draw constants; the
// replay moves it by replacing that matrix, wherever it is uploaded, with T(pvt2 - pvt1) x TVP2 (the first eye's
// geometry, the second eye's view), and its inverse to match.
struct ViewLayout {
    std::size_t translatedViewProjection = SIZE_MAX, invTranslatedViewProjection = SIZE_MAX, preViewTranslation = SIZE_MAX;
};
void SetViewLayout(ViewLayout const& layout);
// Whether the substitution carries the inverse matrix pair as well (default on; [Performance] replayInverse).
void SetInversePair(bool on);

// research/37, "The right eye's shadows" (2026-11-11): passes that rebuild a position from the depth buffer take one
// CPU-built matrix (ScreenToShadowMatrix, ScreenToWorld) made from the first eye's view, which no substitution key
// matches, so the second eye's character shadows slid with the head. Every pixel shader the game creates is read for
// those constants (its bytecode's reflection; Halcyon's CreatePixelShader hook, a [MEVR] seam), and before a replayed
// draw with such a shader its constant buffer is rewritten with the second eye's version (core/vr/ScreenMatrix), the
// first eye's bytes put back at the replay's end. Any thread; cheap for shaders without them.
void NotePixelShader(void* shader, void const* bytecode, std::size_t size);
// [Performance] replayScreenMatrices (default on).
void SetScreenMatrices(bool on);
// The draws stream `stream` (0 or 1) recorded this frame so far.
unsigned RecordedDraws(int stream);

// Render thread, from a Present, with the game's immediate context: hooks its vtable once Halcyon's draw hooks are
// in (so the recorder sits above them). True once hooked; the hooks then stay for the session (idle cost: one
// thread-local read per call). Call it only when a lever wants the recorder.
// `hooks`: the host's hook context, for the 19 entries an overlay restores to d3d11's own at every Present (every
// draw, clear, copy and dispatch: research/37, experiment 6); those are hooked inline on d3d11's functions instead,
// which nothing rewrites. Null: the vtable only (then taken back at every recording, and lost mid-frame).
bool Attach(ID3D11DeviceContext* context, hook::Context* hooks);
bool Attached();
// The game's immediate context once Attach saw it (null before): the render levers' flush after the first eye.
ID3D11DeviceContext* Context();

// Halcyon's draw hooks report every immediate-context call they see ([MEVR] seams in d3d_capture.cpp, through
// mevr_bridge.h): recorded when the recorder's own hooks didn't see the call (research/37, experiment 6).
void NoteDrawIndexed(ID3D11DeviceContext* c, unsigned indexCount, unsigned startIndex, int baseVertex);
void NoteDraw(ID3D11DeviceContext* c, unsigned vertexCount, unsigned startVertex);
void NoteDrawIndexedInstanced(ID3D11DeviceContext* c, unsigned indexCountPerInstance, unsigned instanceCount,
    unsigned startIndex, int baseVertex, unsigned startInstance);
void NoteDrawInstanced(ID3D11DeviceContext* c, unsigned vertexCountPerInstance, unsigned instanceCount,
    unsigned startVertex, unsigned startInstance);
void NoteDrawAuto(ID3D11DeviceContext* c);
void NoteUpdateSubresource(ID3D11DeviceContext* c, ID3D11Resource* resource, unsigned subresource, D3D11_BOX const* box,
    void const* data, unsigned rowPitch, unsigned depthPitch);
void NoteClearDepthStencilView(ID3D11DeviceContext* c, ID3D11DepthStencilView* view, unsigned flags, float depth,
    unsigned char stencil);

// Render thread. Records this thread's calls on the hooked context into stream 0 (the first eye's whole scene
// render) or 1 (the second eye's engine replay, for the diff). MarkTail: the replay starts here (the world DPG's
// light targets, right before the pre-pass); a stream's first mark counts.
void BeginRecording(int stream);
void EndRecording();
void MarkTail();

// Render thread. A scene capture renders inside the eye's render (research/47): none of its calls may join the eye's
// recording, its world pass may not mark the eye's tail, and the eye's scissor doesn't apply to its target. Suspend when
// a capture starts (nothing recorded, no mark, no scissor), Resume with the same value when it ends.
struct CaptureSuspend {
    void* recording = nullptr;
    void* armed = nullptr;
    bool scissor = false;
    float fraction[4] = {0.0f, 0.0f, 1.0f, 1.0f};
};
CaptureSuspend SuspendForCapture();
void ResumeAfterCapture(CaptureSuspend const& suspended);

// Stream 0's tail can be re-issued: it was marked and holds nothing the replay can't repeat (an unsupported
// call, a large dynamic buffer discarded without a shadow). `why` names what blocks it.
bool TailReplayable(std::string* why);

// Render thread: re-issues stream 0's tail with `first`'s differing view bytes replaced by `second`'s. 0 done; else
// a failure code (logged). The caller wraps it in its engine prologue and epilogue.
// `rightHalf`: the re-issued viewports, scissors and copies that address a target twice as wide as they are (the
// game's side-by-side backbuffer) are moved to its right half: the second eye's place (research/37).
int Replay(ViewFields const& first, ViewFields const& second, bool rightHalf = false);

// Streams 0 and 1 recorded for one frame: writes %LOCALAPPDATA%\MEVR\perf\<stamp>[-tag]-eyediff.txt and logs a
// summary. True if the tail aligned with the engine replay and the substitution covered every differing byte.
bool WriteDiff(ViewFields const& first, ViewFields const& second, std::string const& tag);

// Game thread (TestLoop's eyediff.request): the next paired frame records both ways and reports.
void RequestDiff(std::string const& tag);
bool DiffPending();
std::string TakeDiffTag();

// research/78 (the per-eye depth layer): called right before every depth-clearing ClearDepthStencilView of the first
// eye's recorded tail as it renders (pass 0) and of the tail's replay for the second eye (pass 1), on the render thread,
// with the recording suspended (its own D3D11 calls are never recorded): it may copy the view's texture before the clear
// empties it. One tap; null removes it. Costs nothing without one.
using DepthClearTap = void (*)(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, unsigned flags, float depth, int pass);
void SetDepthClearTap(DepthClearTap tap);
// research/78 run 3: called right before every draw of the first eye's recorded tail (pass 0) and of its replay (pass 1),
// on the render thread, with the recording suspended: the depth layer counts draws per bound depth target and copies the
// world's depth at the replay's draw where the first eye's foreground pass began. One tap; null removes it.
using DepthDrawTap = void (*)(ID3D11DeviceContext* context, int pass);
void SetDepthDrawTap(DepthDrawTap tap);
// research/111 (otherEyeWedge = 2): the replay re-issues the first eye's occlusion boxes for the second eye, against the
// second eye's own depth, but skips their queries' Begin and End. For each one it skips, the tap may answer a query of its
// own: the replay then begins (`begin`) or ends that one in its place, around the same boxes. Render thread. One tap; null
// removes it.
using QueryTap = ID3D11Asynchronous* (*)(ID3D11DeviceContext* context, ID3D11Asynchronous* recorded, bool begin);
void SetQueryTap(QueryTap tap);
// research/118, stage 2 ([Performance] replayElide): leave out of stream 0's tail recording every state set that repeats
// what the recording itself set since the tail mark (the replay already has it bound). Takes effect at the next tail mark.
void SetElide(bool on);

// Render thread, at the end of each Present: frees the frame's streams and the references they hold.
void OnPresentEnd();

// research/37 (the shown columns): a per-eye scissor over the scene draws of a render or a replay. `fraction` is the
// eye's shown region as fractions of the viewport (left, top, right, bottom, 0..1): the engine's own scissor rects
// are intersected with it in the frame of the viewport last set, and set again whenever the viewport changes.
// Off: the engine's own rects are put back. Render thread.
void SetEyeScissor(bool active, float const fraction[4]);
// Around the occlusion query issues (Umbra's, the engine's): the engine's rects pass unchanged while on (the
// queries must see the whole window); a recording notes the toggle so the replay repeats it.
void ScissorExempt(bool on);

// Counters for the render levers' log line (reset each call): replays, their failures, the recorded calls and
// bytes per first eye, the replayed calls, substitutions per replay, frames whose tail wasn't replayable.
struct Stats {
    std::uint64_t replays = 0, failures = 0, recorded = 0, recordedCalls = 0, recordedBytes = 0, replayedCalls = 0,
                  substitutions = 0, notReplayable = 0, replayedDraws = 0, shiftedRects = 0, matrixSubstitutions = 0,
                  rehooks = 0, notedByHalcyon = 0, seenByOurs = 0;
    std::uint64_t matrixHits[4] = {};   // TVP, TVP transposed, inverse, inverse transposed
    std::uint64_t mapsCopied = 0, mapCopyBytes = 0;   // the recording's map copies (research/37: 17 KB a frame)
    double mapCopyMs = 0.0;                           // time copying them into the recording
    std::uint64_t tailDiscardFrames = 0, tailDiscards = 0, mapsSkipped = 0;   // large dynamic buffers: discards inside the tail, maps not copied
    std::uint64_t shadowCopies = 0;   // of those discards, the ones shadowed (a GPU copy each)
    std::uint64_t eyeScissorRects = 0, eyeScissorReissued = 0, eyeScissorExempt = 0, eyeScissorUnchanged = 0;   // the shown-columns scissor
    // The second eye's screen-space matrices: pixel shaders known to take one (shadow, world), draws whose constants
    // were rewritten, draws where the buffer's upload wasn't in the tail (left as the first eye's).
    std::uint64_t screenShaders = 0, screenShadowShaders = 0, screenWorldShaders = 0, screenPatched = 0, screenMissed = 0;
    std::string screenModel;     // the self-check: whether the first eye's ScreenToWorld matches the assumed form
    std::uint64_t held = 0;      // references the recording took this period (first sightings: AddRef)
    std::uint64_t heldSet = 0;   // the held set's size (released when unseen for 60 frames)
    std::uint64_t elided = 0;   // research/118 stage 2: state sets left out of stream 0's tail recordings (repeats)
    std::uint64_t holdCalls = 0, holdRepeats = 0;   // research/118: the holds looked up, and those already seen that frame
    std::string lastBlocker;
};
Stats TakeStats();

// {"attached": bool, "replays": N, "replayFailures": N}
std::string StatsJson();

} // namespace mevr::host::draw_replay
