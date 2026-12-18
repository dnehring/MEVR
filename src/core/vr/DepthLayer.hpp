// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Per-eye depth submitted with the world's projection layer (XR_KHR_composition_layer_depth; research/78). The
// game-independent part, unit-tested in tests/DepthLayerTests.cpp: which frames may carry depth, the depth range in
// metres from the engine's own projection, and the checks a snapshot runs on what was submitted. The host module is
// src/plugin/DepthLayer.cpp, over each game's capture: plugin/DepthCaptureLe1.cpp (ME1's one-Draw frames) and
// plugin/DepthCaptureSequel.cpp (the sequels' two engine renders, research/80).
//
// The spec's model (XrCompositionLayerDepthInfoKHR): minDepth and maxDepth are the window-space depths of the near and
// far frustum planes, nearZ and farZ their positive distances in metres, (0, +infinity]; a reversed mapping (nearer =
// larger value) is nearZ > farZ. Here nearZ is always "the distance at minDepth" and farZ "the distance at maxDepth",
// so the same two numbers describe every mapping: forward (near at 0), reversed (near at 1), finite or infinite.
namespace mevr::vr::depth_layer {

// ---- The range, from the engine's projection ---------------------------------------------------------------------
// UE3's matrices are row-major with row vectors (v x M), the view's forward distance z in game units, so a view-space
// point's window depth (viewport depth 0..1) is d(z) = (P[10] z + P[14]) / (P[11] z + P[15]). A perspective has
// P[15] = 0, so d(z) = A + B / z with A = P[10] / P[11] and B = P[14] / P[11]:
//   forward, infinite far, exact:                     A = 1, B = -near  -> d = 1 - near / z
//   forward, infinite far, UE3's FPerspectiveMatrix (MinZ == MaxZ): A = 1 - e, B = -near (1 - e), e = Z_PRECISION:
//     depth 0 at the near plane, a at infinity, never 1 (LE1 in gameplay, 2026-11-21: P[10] 0.999, P[14] -9.99)
//   reversed, infinite far (the "inverted Z" form):  A = 0, B = near   -> d = near / z (or A = e > 0: e at infinity)
//   finite planes either way: A, B from both planes.
// The depth at infinity is A: when it lies inside (0, 1) the frustum ends there (infinity at depth A), not at 0 or 1.
// Which one LE1 uses is read from the live matrix each frame, never assumed.
struct Terms {
    float p10 = 0.0f, p11 = 1.0f, p14 = 0.0f, p15 = 0.0f;
};
Terms TermsOf(float const projection[16]);

struct Range {
    bool valid = false;
    std::string why;            // when not valid
    bool reversed = false;      // nearer points have larger depth values
    bool infinite = false;      // one of the planes is at infinity (nearZ or farZ is +inf)
    double nearZ = 0.0;         // metres at minDepth (may be +inf)
    double farZ = 0.0;          // metres at maxDepth (may be +inf)
    float minDepth = 0.0f;
    float maxDepth = 1.0f;
    // The engine's window depths at the two ends (minDepth's and maxDepth's for the exact range). Submittable rescales
    // the submitted depth onto [0, 1] (the resample pass writes (d - rawMin) / (rawMax - rawMin)), so a runtime that reads
    // only nearZ and farZ (VDXR's projection terms) still gets the right distances; the exact range keeps the engine's.
    float rawMin = 0.0f;
    float rawMax = 1.0f;
    double nearPlaneM = 0.0;    // the frustum's near plane: the smaller of the two distances
    double a = 0.0, b = 0.0;    // d = a + b / z, z in game units (for the round trip)
};
// `unitsPerMeter`: game units per real metre as rendered (life-size stereo: the eye distance in units over the
// runtime's eye distance in metres; 100 at life size with no extra depth).
Range FromProjection(Terms const& t, double unitsPerMeter);

// What goes into XrCompositionLayerDepthInfoKHR. `infiniteStandInM` > 0 replaces an infinite plane by that distance:
// the spec allows +infinity, but a runtime that turns nearZ and farZ into a projection (Virtual Desktop's VDXR:
// Projection23 = farZ nearZ / (nearZ - farZ)) makes inf/inf = NaN of it. 0 keeps +infinity.
Range Submittable(Range const& exact, double infiniteStandInM);

// The window depth the engine writes for a point `distanceM` metres ahead (forward distance).
double DepthOfDistance(Range const& exact, double unitsPerMeter, double distanceM);
// The submitted window depth for the engine's window depth `engineDepth` (Submittable's rescale; the identity for the
// exact range), clamped to [minDepth, maxDepth] as the pass's saturate does.
double SubmittedDepth(Range const& submitted, double engineDepth);
// The distance a runtime reads back from a window depth under the submitted range (the spec's model:
// D = nearZ farZ / (farZ + d' (nearZ - farZ)), d' = (d - minDepth) / (maxDepth - minDepth); either plane may be +inf).
double DistanceOfDepth(Range const& submitted, double depth);

// The self-check: points from just past the near plane to 100 m, through the engine's mapping and back through the
// submitted range. `worstRelError` the largest |D' - D| / D; ok when under `tolerance`.
struct RoundTrip {
    bool ok = false;
    double worstRelError = 0.0;
    double worstAtM = 0.0;
    int points = 0;
};
RoundTrip Check(Range const& exact, Range const& submitted, double unitsPerMeter, double tolerance = 0.02);

// Where an eye's depth comes from (the resample pass's constant; section "The image" below).
enum class Source : std::uint32_t { Compose = 0, FinalOnly = 1, WorldOnly = 2 };

// ---- Which frames carry depth --------------------------------------------------------------------------------------
// Only plain gameplay with the world rendered from the tracked eyes: the projection layer is the world's, the pair is
// this frame's life-size Stereo 2 render, both eyes' depth was captured in this frame's render, and nothing moves the
// view on its own (a recenter, a teleport, a dip from black). Never the 3D cinema screen, the flat panels, the front
// end, the galaxy map, the world UI's held views, a held or black frame. The first failing reason wins.
enum class Why : int {
    Submitted = 0,
    Off,                // [Stereo] submitDepth = 0
    NoExtension,        // the runtime doesn't list XR_KHR_composition_layer_depth (or the instance lacks it)
    NotWorldLayer,      // no world projection layer this frame (a flat panel, the cinema screen, nothing rendered)
    HeadLost,           // no located views
    NotStereo2,         // not Halcyon's Stereo 2 (the only mode whose eyes are separate renders)
    NotLifeSize,        // the pair isn't life-size (upstream's convergence shift moves the image off its depth)
    HeldPair,           // the colour is a held (older) pair: its depth is gone
    NotGameplay,        // a game mode other than on foot
    MenuOpen,           // a menu over the game
    HeldView,           // the world UI, the galaxy map or a reserved projection: the view isn't the eyes'
    Fading,             // a dip from black is up
    ViewJumped,         // the declared eyes jumped (a recenter, a teleport): a few frames without
    DeclarationRepaired,// the renderer replaced a broken declared view
    ThreadChanged,      // the Present moved to another thread (a level load restarts the game's rendering thread)
    ThreadMismatch,     // a tap ran on another thread than this frame's Present
    NoDepthSource,      // this frame's render left no depth for both eyes (not sharePass 5, a failed replay...)
    SizeMismatch,       // the depth isn't the colour source's size, or the eyes' images differ
    BadRange,           // the projection gives no usable range
    NoSwapchain,        // the depth swapchain couldn't be made (the runtime's limit, a format)
    kCount
};
char const* Describe(Why why);

struct Facts {
    bool enabled = false;
    bool extension = false;
    bool worldLayer = false;
    bool headValid = false;
    bool stereo2 = false;
    bool lifeSize = false;
    bool pairFresh = false;
    bool gameplay = false;
    bool menuOpen = false;
    bool heldView = false;
    bool fading = false;
    bool viewJumped = false;
    bool declarationRepaired = false;
    bool threadChanged = false;
    bool threadMismatch = false;
    bool depthBothEyes = false;
    bool sizesMatch = false;
    bool rangeValid = false;
    bool swapchain = false;
};
Why Decide(Facts const& f);

// Whether the next frame's taps may copy anything (research/78 section 6.1): this frame's facts with what only the copies
// or a single frame decide assumed good (the head, a fresh pair, no dip, jump, repair or thread change, the depth, the
// sizes). So the front end, a flat panel, the cinema screen, a menu, another game mode, a range that isn't usable (it is
// read every frame without copies: a usable one lets the next frame copy) or a swapchain that can't be made copy
// nothing; `f.swapchain` is "exists or may be made now".
bool MayCapture(Facts f);

// ---- The thread (research/78 section 6.2) ---------------------------------------------------------------------------
// The taps (inside the eye render) and the submit (the Present callback's end) run on the game's rendering thread, which
// changes: UE3 stops and starts it around a level load (2026-11-21: 19232 at the front end, 41776 from the load into
// gameplay on). So nothing is pinned: a tap may capture only on the thread the last submit ran on; the submit says
// whether the Present moved (Changed: the frame's captures and the history are dropped, the module carries on) or a tap
// of this frame ran elsewhere (Mismatch: this frame carries no depth).
struct ThreadFollow {
    std::uint32_t present = 0;   // the thread the last submit ran on (0: none yet)
    std::uint32_t frame = 0;     // this frame's first tap's thread (0: no tap yet)
    bool mixed = false;          // this frame's taps ran on two threads
    std::uint64_t changes = 0, mismatches = 0;
    // A tap on thread `id`: true when it may capture.
    bool Tap(std::uint32_t id);
    enum class Verdict { First, Same, Changed, Mismatch };
    // The frame's submit on thread `id`; ends the frame.
    Verdict Submit(std::uint32_t id);
};

// ---- Which copy feeds an eye (research/78 section 3.1) ----------------------------------------------------------------
// `depthSource = auto` composes the foreground over the world's depth copied before the scene depth's clear number
// `worldClear`; a tail with fewer scene clears (the front end's one) has no such copy, and the render's end alone is
// the eye's depth. `final` never takes the world copy.
// `worldClear` <= 0: the world is copied when the foreground pass begins (run 3's rule), not at a clear: NoWorldCopy.
// ForegroundDrewNothing, NoForegroundClear: the sequels' (ChooseSequelSource below).
enum class SourceWhy : int { Setting = 0, WorldCopied, TooFewClears, CopyFailed, NoWorldCopy, ForegroundDrewNothing, NoForegroundClear };
struct SourceChoice {
    Source source = Source::FinalOnly;
    SourceWhy why = SourceWhy::Setting;
    bool operator==(SourceChoice const& other) const noexcept {
        return source == other.source && why == other.why;
    }
};
SourceChoice ChooseSource(Source setting, int sceneClears, int worldClear, bool worldCopied);
// The replay's world copy (research/78 run 4): the first eye copies when its foreground pass begins, `foregroundMark`
// draws into its tail; the foreground's depth clear comes right after that point, before the foreground's first draw.
// So the replay copies at its first event (a depth clear or a draw, before it runs) with `drawsSoFar` at or past the
// mark: at the replayed clear, not at the draw after it (run 4 copied after the clear: flat 1.0).
bool ReplayWorldCopyDue(int drawsSoFar, int foregroundMark, bool copied);
char const* Describe(SourceWhy why);
// Whether the scene depth's clear number `clear` (1-based) takes the world copy: never for `final`, only at `worldClear`.
bool TakesWorldCopy(Source setting, int clear, int worldClear);

// ---- The sequels' eye renders (research/80 sections 3.3-3.4) -------------------------------------------------------------
// ME2 and ME3 render each eye with the engine's own scene render (two a Present, no replay): each render's world depth is
// copied when its foreground pass begins and, only where needed, the depth at its end. The end is needed when the foreground
// pass didn't clear the depth (`foregroundCleared` false: nothing trampled the world, so the end is the whole depth) or drew
// after its clear (`foregroundDraws` > 0: the foreground's own depth over the cleared value); never for `world`, always for
// `final` (which takes no world copy).
bool TakesWorldCopyAtForeground(Source setting);
bool FinalCopyNeeded(Source setting, bool foregroundCleared, std::uint32_t foregroundDraws);
// Which of a sequel render's copies feeds its eye (`usable` false: none does, the eye has no depth).
struct SequelChoice {
    bool usable = false;
    SourceChoice choice;
};
SequelChoice ChooseSequelSource(Source setting, bool worldCopied, bool finalCopied, bool foregroundCleared);

// The scene depth against the colour it goes with (research/80 section 4.3): the resample maps the colour source's whole
// size onto the eye and reads the depth from its top left, so a depth texture at least the colour's size fits (ME3 saw a
// scene depth taller than the backbuffer); a multisampled one never does (CopyResource can't take it into ours).
bool SourceFits(std::uint32_t depthWidth, std::uint32_t depthHeight, std::uint32_t colourWidth, std::uint32_t colourHeight,
                std::uint32_t samples);

// Which of a Present's engine renders is which eye (research/80 section 3.4). Halcyon decides the left eye by when it
// snapshots the backbuffer (ME2: at a late pass opening, ME3: at the first scene clear after pass 0 composited), not by the
// render's index: ME2's party missions render an extra pass between the eyes, pass 1 can be a no-op and the renderer may
// retry it. So the depth follows the colour: each eye render takes one of three slots (never the latched left nor the last
// completed one), its end marks it completed, the left colour's snapshot latches the last completed slot as the left eye's,
// and the submit takes the last slot completed after the latch as the right eye's, only if the snapshot is the one the
// frame's left colour came from (its sequence). The submit ends the frame: the next one starts with nothing latched.
struct PairLatch {
    static constexpr int kSlots = 3;
    int left = -1;                     // the latched left slot (-1: none this frame)
    std::uint64_t leftSequence = 0;    // the snapshot that latched it
    int right = -1;                    // the last slot completed after the latch
    int lastCompleted = -1;
    int lastBegun = -1;
    // A new eye render: its slot.
    int Begin();
    void Completed(int slot);
    // The left colour was taken (Halcyon's snapshot number `sequence`): left = the last completed slot (-1 if none yet).
    void LeftTaken(std::uint64_t sequence);
    struct Pair {
        bool valid = false;
        int left = -1, right = -1;
        // Why not, when not valid: 0 valid, 1 no left latched, 2 no render completed after it, 3 another snapshot's
        enum class Why : int { Valid = 0, NoLeft, NoRight, SequenceMismatch } why = Why::NoLeft;
    };
    Pair PeekPair(std::uint64_t sequence) const;  // SR reads the pair before the eye copies
    // The frame's submit, its left colour from snapshot `sequence`: the pair, and the latch cleared for the next frame.
    Pair Submit(std::uint64_t sequence);
};

// The declared eyes' pose from frame to frame: a jump past `maxM` or `maxDeg` (the eyes' centre and the left eye's
// orientation, app space) holds depth off for `holdFrames` frames, so a recenter or a teleport never reprojects across
// the change. Step returns true while held. Reset when the projection layer isn't the world's.
struct JumpGuard {
    float maxM = 0.25f;
    float maxDeg = 25.0f;
    int holdFrames = 5;
    bool have = false;
    float position[3] = {};
    float orientation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    int held = 0;
    bool Step(float const centre[3], float const quat[4]);
    void Reset() { have = false; held = 0; }
};

// ---- The image ---------------------------------------------------------------------------------------------------
// The eye blit maps the whole render onto the whole eye image (CopyTextureToEyeFullFrame, FSR or bilinear); the depth
// takes the nearest source texel of the same map: destination pixel x (centre x + 0.5) reads source texel
// floor((x + 0.5) srcSize / dstSize). Point sampling, never a blend of depths: a blend across an edge invents a
// surface in between that the colour doesn't have.
int SourceTexel(int dst, int dstSize, int srcSize);

// The eye's depth from the two snapshots of its render (research/78 "Where each eye's depth comes from"): the world's
// depth before the foreground pass cleared it, and the depth at the render's end. Where the foreground drew (the final
// value isn't the foreground clear's), the foreground's; elsewhere the world's.
float Compose(float world, float final, float foregroundClear);

// The GPU pass that does both (HLSL source: "VSMain" vs_5_0, a full-screen triangle; "PSMain" ps_5_0, SV_Depth only).
// t0 the world snapshot, t1 the final one (Texture2D<float>: R24_UNORM_X8, R32_FLOAT or R32_FLOAT_X8X24 views), b0 the
// constants below; drawn into one eye's depth slice with depth writes on and the test ALWAYS. Integer texel math, so the
// GPU picks exactly SourceTexel's texel (tests/DepthLayerTests.cpp runs it on WARP against the CPU rules).
char const* ResampleShader();
struct ResampleConstants {
    std::uint32_t srcWidth = 0, srcHeight = 0, dstWidth = 0, dstHeight = 0;
    float foregroundClear = 0.0f;
    std::uint32_t source = 0;   // Source
    float depthMin = 0.0f;      // the written depth is saturate((d - depthMin) * depthScale): Range::rawMin
    float depthScale = 1.0f;    // 1 / (rawMax - rawMin)
};
// The pass's rescale on the CPU, in the shader's float arithmetic.
float Rescale(float depth, float depthMin, float depthScale);
static_assert(sizeof(ResampleConstants) == 32, "a constant buffer's size is a multiple of 16");

// ---- Snapshots -----------------------------------------------------------------------------------------------------
// A depth image's grey: near bright, far dark, log scale from 0.1 m (255) to 1000 m (16); infinity and the cleared
// far plane black.
std::uint8_t Shade(double distanceM);

// How well the depth's edges sit on the colour's (both the same size, row after row): depth edges are neighbours whose
// distances differ by more than 15% (log), colour edges the luminance gradient; the score of a shift (dx, dy) is the
// mean colour gradient at the depth edges moved by it, over the image's mean gradient. Aligned images score highest at
// (0, 0); `dx` > 0 means the colour's edges sit right of the depth's. Distances in metres (+inf allowed), luma 0..1.
struct Alignment {
    bool valid = false;
    int dx = 0, dy = 0;
    double scoreAtZero = 0.0;
    double bestScore = 0.0;
    int depthEdges = 0;
};
Alignment EdgeAlignment(std::vector<float> const& distanceM, std::vector<float> const& luma, int width, int height,
                        int maxShift = 3);

} // namespace mevr::vr::depth_layer
