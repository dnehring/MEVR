// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <cstdint>
#include <optional>
#include <utility>

// The spectator camera / streamer view (research/49): a 16:9 first-person picture of the VR experience for streaming
// and recording, shown in the game's desktop window in place of Halcyon's one-eye mirror.
//
// Two sources share the host compositor (plugin/Spectator):
//   - eyes (default for camera = head, 2026-12-12): reprojects the already-rendered left and right VR eyes into 16:9
//     (combining both eyes' horizontal FOV with smooth vertical-preserving framing and horizon/damped stabilization,
//     compositing our quad layers over it and passing 3D cinema screen cutscenes straight through at full quality) —
//     always genuine first person across all vehicles and modes, full post-processing, near-zero FPS cost;
//   - capture (camera = free for console `at`/`follow`, or [Spectator] source = capture): a SceneCapture2DActor with a
//     16:9 render target managed by game/Spectator.
// This file is what mod and host share, plus the camera's math: engine-agnostic, unit-tested (tests/Main.cpp TestSpectator).
namespace mevr::vr::spectator {

// ---- Settings ([Spectator] in settings.ini, parsed by the mod) ------------------------------------------------------
enum Camera : std::int32_t {
    kHead = 0,  // the player's first-person view
    kFree = 1,  // a pose set from the console (`mevr spectator at`, `follow`): a replay filmed from outside
};

enum Source : std::int32_t {
    kEyes = 0,     // GPU eye-view mirror: reprojected from the submitted VR eyes (default; no 3rd scene render)
    kCapture = 1,  // SceneCapture2D 3rd render (automatic for camera = free, or [Spectator] source = capture)
};

enum ViewFraming : std::int32_t {
    kViewFull = 0,   // full binocular horizontal + smooth cubic vertical extension (center 1:1, straight verticals)
    kViewWide = 1,   // full binocular horizontal, pure rectilinear 16:9 (biased to the headset's vertical centre)
    kViewTight = 2,  // narrower 90 deg horizontal rectilinear 16:9 (wider stabilization margin)
};

enum Stabilize : std::int32_t {
    kStabOff = 0,     // raw head orientation (no roll leveling or smoothing)
    kStabGentle = 1,  // horizon roll leveling + light damping (~0.08 s) + small border-free margin
    kStabStrong = 2,  // horizon roll leveling + calmer damping (~0.16 s) + wider border-free margin
};

struct Settings {
    bool enabled = false;      // enabled: off by default; off it costs nothing (no actor, no render, no composite)
    Source source = kEyes;     // source = eyes (default, 2026-12-12) | capture (SceneCapture2D 3rd render)
    ViewFraming view = kViewFull;      // view = full (default) | wide | tight (eye-mirror 16:9 framing)
    Stabilize stabilize = kStabGentle; // stabilize = off | gentle (default) | strong (eye-mirror stabilization)
    int width = 1920;          // width, height: the output / render target (16:9 is expected; 3840x2160 allowed)
    int height = 1080;
    float fovDeg = 85.0f;      // fovDeg: the horizontal field of view, degrees (a number; or `auto`, below)
    bool fovAuto = true;       // fovDeg = auto (the default since 2026-11-23, the owner: "the full FOV of the player"): the
                               // headset's whole horizontal field, both eyes' outer edges (AutoFovDeg); fovDeg until known
    float fovMaxDeg = 120.0f;  // fovMaxDeg: auto's cap (a rectilinear 16:9 picture past it stretches its edges)
    float presentHz = 60.0f;   // presentHz: while the window shows the picture, it is presented at about this rate
                               // instead of Halcyon's mirror throttle (mirrorPresentEvery); 0 keeps Halcyon's
    Camera camera = kHead;     // camera = head | free
    float smoothS = 0.25f;     // smoothS: the head camera's critically damped follow time (0: the head exactly)
    bool floatTarget = false;  // format = rgba8 (the game's own display-ready SDR pass) | float (FloatRGB, linear)
    float rate = 150.0f;       // rate: SceneCaptureComponent.FrameRate (a re-pointed capture renders every frame anyway)
    float captureHz = 60.0f;   // captureHz: the capture is re-pointed (and its FrameRate set) at most this often, so the
                               // engine renders it only as often as the window shows it; 0 = every game tick (ME3: 30)
    bool queryWait = true;     // queryWait: 0 (ME2's default since 2026-11-23, research/49; ME1's capture has no query): while the capture
                               // runs, neither Umbra's resolve nor the second eye render waits for an occlusion query's GPU
                               // result (an unready one counts as visible: more drawn, never less). With the capture in the
                               // frame ME2's render thread spun 7 ms a frame there (71 fps; 87 without). 1 keeps the game's
                               // waits ([Performance] umbraQueryWait, ue3QueryWait)
    bool postProcess = true;   // post: the player's post-process chain on the capture
    float nearUnits = 10.0f;   // near: the near plane, game units (the player's own is 10)
    float farUnits = 0.0f;     // far: 0 = the engine's
    bool mirror = true;        // mirror: the desktop window shows the composited picture instead of one eye
    bool layers = true;        // layers: our quad layers (HUD panel, reticle, sights, ...) composited in
    bool viewActor = true;     // viewActor: the head camera's capture sees what the eyes see (the probe's view actor
                               // set to the pawn: the head hidden, bOnlyOwnerSee parts shown)
    bool hideHead = true;      // hideHead: the head camera hides the pawn's head meshes when the view actor can't be set
};

// EPixelFormat (Engine.Texture's enum, LE1): the two the capture may use (research/47: execCreate takes 2, 3 and 9).
inline constexpr std::int32_t kPixelFormatA8R8G8B8 = 2;
inline constexpr std::int32_t kPixelFormatFloatRGB = 9;

// ---- The camera's field ---------------------------------------------------------------------------------------------
// tan of half the horizontal field; the vertical one from the picture's aspect (a symmetric frustum).
float TanHalfX(float fovDeg);
float TanHalfY(float fovDeg, int width, int height);
// The same as an OpenXR FOV (angleLeft negative, angleDown negative), for the host's composite (core/vr/LayerComposite).
XrFovf Fov(float fovDeg, int width, int height);
// `fovDeg = auto`: the headset's horizontal field as one symmetric camera at the head sees it, the wider of the left
// eye's outer half (-angleLeft) and the right eye's (angleRight), doubled, in degrees, within 40..maxDeg. Nothing for
// angles that aren't a real eye's (not finite, an outer half at or under 0, or past 85 degrees).
std::optional<float> AutoFovDeg(XrFovf const& left, XrFovf const& right, float maxDeg);
// The field the capture renders with: auto's when it is asked for and known, else fovDeg.
float EffectiveFovDeg(Settings const& settings, std::optional<float> autoDeg);

// ---- The eyes' fields (host: noted from each frame's projection layer; the mod reads them, HostServices v47) ------
void NoteEyeFovs(XrFovf const& left, XrFovf const& right);
// The last noted pair, if noted within `maxAgeMs`.
std::optional<std::pair<XrFovf, XrFovf>> EyeFovs(std::uint64_t maxAgeMs = 2000);

// ---- The window's rate (host) -------------------------------------------------------------------------------------
// Whether this Present (at `nowUs`) goes to the window, for about `hz` a second out of any faster Present stream: each
// Present adds the time since the last one times hz to a credit, and one is shown whenever the credit reaches 1 (a 90 Hz
// stream at 60 shows two of three; credit capped at 2, so a hitch doesn't burst). The first always shows; `hz` <= 0
// always says yes (the caller keeps Halcyon's throttle then).
struct PresentPace {
    std::uint64_t lastUs = 0;
    double credit = 0.0;
};
bool PresentDue(PresentPace& pace, std::uint64_t nowUs, float hz);

// ---- The head camera's follow ---------------------------------------------------------------------------------------
// A critically damped spring on the position and the orientation (Game Programming Gems 4's smoothing, the one
// Unity calls SmoothDamp): no overshoot, settles within a few `smoothS`. The first Step snaps to the target.
struct Follow {
    bool valid = false;
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};
    XrVector3f velocity{0.0f, 0.0f, 0.0f};         // m/s
    XrVector3f angularVelocity{0.0f, 0.0f, 0.0f};  // rad/s, a rotation vector in the pose's parent frame
};
void Snap(Follow& follow, XrPosef const& target);
// `dtS` clamped to 0..0.25 s; `smoothS` <= 0 snaps.
void Step(Follow& follow, XrPosef const& target, float dtS, float smoothS);

// Quaternion helpers the follow and the mod share (OpenXR xyzw; a * b applies b first).
XrQuaternionf Multiply(XrQuaternionf const& a, XrQuaternionf const& b);
XrQuaternionf Conjugate(XrQuaternionf const& q);
XrQuaternionf Normalize(XrQuaternionf const& q);
XrVector3f Rotate(XrQuaternionf const& q, XrVector3f const& v);
// The rotation vector (axis times angle, radians, angle in [0, pi]) of q, and back.
XrVector3f Log(XrQuaternionf const& q);
XrQuaternionf Exp(XrVector3f const& rotationVector);
// The angle between two orientations, radians.
float AngleBetween(XrQuaternionf const& a, XrQuaternionf const& b);
// Normalized shortest-arc midpoint between two orientations (for canted per-eye poses).
XrQuaternionf MidpointOrientation(XrQuaternionf const& a, XrQuaternionf const& b);
// Projects an eye's asymmetric FOV into a common head frame (eyeToHead = Conjugate(head) * eye), returning
// the inscribed angular bounds in head tangent space (bit-identical to eyeFov when eyeToHead is identity).
XrFovf ProjectFovIntoFrame(XrFovf const& eyeFov, XrQuaternionf const& eyeToHead);

// ---- The eye-view streamer mirror (2026-12-12, research/49) ---------------------------------------------------------
// Projection plan for mapping both rendered VR eyes into a 16:9 desktop frame:
//   tx = ndcX * tanHalfX
//   ty = yCenter + tanHalfY * VerticalStretch(ndcY, verticalCurve)
// VerticalStretch(y, k) = y * (1 + k * y^2) keeps slope 1 at the centre (no squashed faces or circles) and straight
// vertical lines while smoothly pulling the headset's upper and lower vertical view into 16:9.
struct EyePlan {
    bool valid = false;
    float tanHalfX = 1.0f;
    float tanHalfY = 0.5625f;
    float yCenter = 0.0f;
    float verticalCurve = 0.0f;
    float envTanL = -1.0f;  // binocular envelope in head tangent space (what left+right together cover)
    float envTanR = 1.0f;
    float envTanD = -1.0f;
    float envTanU = 1.0f;
    float hFovDeg = 90.0f;
    float vFovDeg = 58.7f;
};
float VerticalStretch(float ndcY, float verticalCurve);
float VerticalUnstretch(float stretched, float verticalCurve);
EyePlan PlanEyeView(XrFovf const& left, XrFovf const& right, int width, int height, ViewFraming framing, Stabilize stab);

// Horizon roll-leveling and border-free rotational stabilization for the eye-view mirror.
struct EyeStabilizer {
    Follow follow;
};
struct StabilizedView {
    XrQuaternionf orientation{0.0f, 0.0f, 0.0f, 1.0f};  // stabilized camera orientation in app space
    XrQuaternionf delta{0.0f, 0.0f, 0.0f, 1.0f};        // Conjugate(head) * orientation: maps camera ray -> head ray
    float clampedFraction = 1.0f;                       // 1.0 when un-clamped; < 1.0 when pulled in to avoid black edges
};
void Reset(EyeStabilizer& stabilizer);
XrQuaternionf LevelHorizon(XrQuaternionf const& orientation, float maxRollDeg);
StabilizedView StepEyeStabilizer(EyeStabilizer& stabilizer, XrQuaternionf const& headOrientation,
    float dtS, Stabilize stab, EyePlan const& plan);

// ---- What the mod publishes each tick (mod -> host, HostServices::setSpectator) ------------------------------------
enum State : std::int32_t {
    kOff = 0,        // no streamer view (setting off, no player in capture mode, a failure): window keeps Halcyon's mirror
    kCapturing = 1,  // SceneCapture2D enabled and pointed this tick (free-cam or source = capture)
    kEyeMirror = 2,  // GPU eye-view mirror: the host reprojects the submitted VR eyes + quad layers (no 3rd render)
};

struct Frame {
    std::uint32_t size = sizeof(Frame);  // the mod's struct size: the host ignores a mismatch
    std::int32_t state = kOff;
    std::int32_t camera = kHead;
    std::int32_t pixelFormat = 0;      // EPixelFormat of the render target (kCapturing)
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint64_t resource = 0;        // the render target's FTextureResource* (UTexture.Resource): engine memory
    std::uint64_t generation = 0;      // changes whenever `resource` may have (a new render target)
    std::uint32_t enabledTicks = 0;    // ticks since it was enabled (its first renders aren't there yet)
    float tanHalfX = 0.0f;             // the frustum's half-angle tangents (symmetric, kCapturing)
    float tanHalfY = 0.0f;
    XrPosef pose{{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}};  // tracking space: where it renders from (looks -Z)
    std::uint32_t flags = 0;           // kFlag* below
    std::uint64_t sequence = 0;        // set by Publish
    std::uint64_t timeMs = 0;          // GetTickCount64 at Publish
    std::uint64_t target = 0;          // the render target (UTextureRenderTarget2D*) as the capture's probe holds it: the host
                                       // gives that capture no Umbra query (research/49, 2026-11-07)
    float presentHz = 0.0f;            // Settings::presentHz (2026-11-23): the window's rate while it shows the picture
    float fovDeg = 0.0f;               // the field the capture renders with (for the host's log and snapshot)
    std::int32_t viewFraming = kViewFull;   // Settings::view (kEyeMirror, 2026-12-12)
    std::int32_t stabilize = kStabGentle;   // Settings::stabilize (kEyeMirror, 2026-12-12)
};
inline constexpr std::uint32_t kFlagMirror = 1u;  // the desktop window shows the picture
inline constexpr std::uint32_t kFlagLayers = 2u;  // our quad layers are composited in
inline constexpr std::uint32_t kFlagNoQueryWait = 4u;  // Settings::queryWait off: no occlusion query wait while capturing
// Host: whether the occlusion query waits are skipped for the spectator now (a capturing, fresh publish with the flag).
bool NoQueryWaitNow();

// Any thread. Keeps the last kHistory publishes for BySequence (as core/vr/ScopeCapture).
inline constexpr int kHistory = 32;
void Publish(Frame const& frame);
// The latest, its state forced to kOff when older than `maxAgeMs` or published by a mod with another size.
Frame Latest(std::uint64_t maxAgeMs = 250);
std::optional<Frame> BySequence(std::uint64_t sequence);
std::uint64_t LatestSequence();
void Reset();
std::uint64_t Resets();
// Which publish a Draw renders the capture with (host; research/39 section 5): the publish current when the Draw's
// main pass latched its pair arm.
void NoteDrawArm(std::uint64_t arm);
std::optional<std::uint64_t> SequenceForArm(std::uint64_t arm);

} // namespace mevr::vr::spectator
