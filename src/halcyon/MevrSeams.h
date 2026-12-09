// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// MEVR (ME VR Attempt) addition, GPL-3.0: the ONE seam vocabulary between Halcyon's renderers (src/halcyon/le1, le2, le3)
// and our host (src/plugin). Every seam all three renderers share is declared here once, with one signature; each
// renderer tree calls it as MevrSeams::X and each game's host implements it (one host ASI links exactly one renderer, so
// there is one definition per ASI). A seam only one renderer has stays in that tree's own mevr_bridge.h, behind a
// capability bit of plugin/Renderer.hpp (mevr::host::renderer::Capabilities()).
//
// Declared without the OpenXR SDK's headers (Halcyon's xr_types.h defines the same names): handles cross as void*.
// No native game object crosses this seam. research/trilogy-seams.md says how to add one; docs/trilogy-parity-ledger.md
// "Seams" lists which renderer calls which.
//
// Rules for a seam here:
//  - one signature for all three games; a renderer passes null, 0 or -1 for what it doesn't have (each says which);
//  - the thread is part of the contract (said per function);
//  - a renderer that doesn't call a seam yet is named at it ("not called by LE1"): the host of that game need not
//    define it, and the matching capability bit is false there.

#include <Windows.h>
#include <Xinput.h>

#include <cstdint>

struct ID3D11DeviceContext;
struct ID3D11DepthStencilView;   // the depth layer's seams (group 4)
struct ID3D11Texture2D;

namespace MevrSeams
{
// =====================================================================================================================
// Data
// =====================================================================================================================

// What the renderer knows about the frame it is submitting (its RunFrame, Present thread), for our layers. One struct for
// all three renderers: a renderer leaves what it doesn't have at the default, and the valid flags say what is filled.
struct OverlayFrame
{
    void* session = nullptr;    // XrSession
    void* appSpace = nullptr;   // XrSpace: Halcyon's recentered LOCAL app space (the projection layer's)
    void* viewSpace = nullptr;  // XrSpace: VIEW (head-locked quads)
    ID3D11DeviceContext* context = nullptr;   // the game's immediate context
    bool worldFrame = false;    // this frame submits the head-tracked world (the projection layer), not a flat panel
    bool menuOpen = false;      // Halcyon's own (Insert) menu is open
    bool stereo = false;        // the stereo mode whose eyes carry no HUD while the HUD panel takes it (LE1: Stereo 2
                                // is the active VR mode; ME2/ME3: SFR)
    int gameMode = -1;          // the engine's game mode as the renderer reads it (the game's own numbers), -1 unreadable

    // The head at the frame's display time in appSpace (the located views: their mean position, the left eye's
    // orientation), when headValid.
    bool headValid = false;
    float headOrientation[4] = {0.0f, 0.0f, 0.0f, 1.0f};   // xyzw
    float headPosition[3] = {};                            // eye centre, metres

    // Each eye this frame (the runtime's views, app space), when eyesValid. Projection poses can instead be centred or
    // taken from frame history. eyeOrientation is filled by LE1 only (eyeOrientationValid).
    bool eyesValid = false;
    bool eyeOrientationValid = false;
    float eyeOrientation[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    float eyePosition[2][3] = {};

    // The world layer's views as submitted (each eye's swapchain, rect, pose and FOV), when projectionValid.
    bool projectionValid = false;
    void* projectionSwapchain[2] = {nullptr, nullptr};   // XrSwapchain
    int projectionRect[2][4] = {};                       // x, y, width, height (pixels)
    float projectionOrientation[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    float projectionPosition[2][3] = {};
    float projectionFov[2][4] = {};                      // angleLeft, angleRight, angleUp, angleDown (radians)

    // ---- Filled by LE1's renderer only so far (the sequels leave the defaults) ----
    float floatWhiteScale = 1.0f;  // for a float (scRGB) HUD panel: the multiplier that maps SDR white to 1.0
    // research/39: the head-look arm the submitted pair was rendered with (0 unknown): which Draw it came from, and so
    // which pose the scope's scene capture rendered.
    std::uint64_t pairArm = 0;
    // The 3D cinema screen (research/52 "Cross-eyed") where the RENDERER composes it (LE1's xr_session.cpp): where it
    // stands this frame, so the game's UI can go on a layer of its own just in front of it. The sequels' screen is
    // composed by the host (CineScreenLayers), which keeps this itself. screenActive false: no screen this frame.
    bool screenActive = false;
    void* screenSpace = nullptr;                       // XrSpace of the pose: the app space, or VIEW while head-locked
    bool screenHeadLocked = false;
    float screenOrientation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float screenPosition[3] = {};
    float screenWidthM = 0.0f, screenHeightM = 0.0f;
    float screenCrop = 0.0f;                           // each eye's dropped share of its image's width
    float screenRows[2] = {0.0f, 1.0f};                // the shown band's rows, fractions of the eye image's height
};

// The 3D cinema screen where the HOST composes it (CineScreenLayers): the eyes as located and each eye's image.
struct CineScreenFrame
{
    void* session = nullptr;     // XrSession
    void* appSpace = nullptr;    // XrSpace: the LOCAL app space the views were located in
    void* viewSpace = nullptr;   // XrSpace: VIEW
    ID3D11DeviceContext* context = nullptr;
    bool conversation = false;   // semantic conversation (else cutscene)
    bool stereoSource = true;    // false: identical fallback image, never manufacture disparity with opposite crops
    bool headValid = false;
    float eyeOrientation[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    float eyePosition[2][3] = {};
    float eyeFov[2][4] = {};     // angleLeft, angleRight, angleUp, angleDown (radians)
    void* eyeSwapchain[2] = {nullptr, nullptr};   // XrSwapchain: pass 0 (left) in [0], pass 1 (right) in [1]
    unsigned eyeWidth = 0;
    unsigned eyeHeight = 0;
};

// Which flat panel PlacePanel places. The values are plugin/WorldPanels' Kind's.
enum class PanelKind : int
{
    ByGameMode = -1,    // the host picks the kind from OverlayFrame::gameMode (ME2/ME3: one native panel for every mode)
    InsertMenu = 0,     // Halcyon's own menu (its own slot)
    GameMenu = 1,       // the flat screen: the game's menus
    GalaxyMap = 2,
    Conversation = 3,
    Cutscene = 4,       // cutscenes and movies
};

// Where a flat panel's quad goes.
struct PanelPose
{
    bool placed = false;                               // false: the host has no place for it, the renderer's own stands
                                                       // (nothing below is meaningful)
    void* space = nullptr;                             // XrSpace to submit the quad in
    float orientation[4] = {0.0f, 0.0f, 0.0f, 1.0f};   // xyzw, in `space`
    float position[3] = {0.0f, 0.0f, 0.0f};            // metres, in `space`
    bool headLocked = true;                            // `space` is VIEW (upstream's placement)
    float widthM = 0.0f, heightM = 0.0f;               // the size to submit: the renderer's, or the host's (the galaxy table)
    bool nativeMap = false;                            // the panel is the game's galaxy map or orbit image with a ready
                                                       // image: a separately captured full-frame UI follows this placement
};

// =====================================================================================================================
// 1. Session and frame
// =====================================================================================================================

// The statically linked OpenXR loader's xrGetInstanceProcAddr (upstream loads openxr_loader.dll, which our ASI doesn't
// ship). Our controller actions must come from the same loader instance. Any thread, before the instance exists.
void* StaticXrGetInstanceProcAddr() noexcept;

// The session functions are resolved; each argument is the address of the renderer's function-pointer slot. We may replace
// a slot with a wrapper that calls the real function (plugin/TestLoop: the snapshots' image copies, the frame's layers, the
// head recorded or replayed; plugin/PerfProbe: the wait, begin and end of each frame, where the host has the probe).
// A renderer passes nullptr for a slot it doesn't route through a pointer (LE3: waitSwapchainImage, waitFrame, beginFrame).
void WrapSessionFunctions(void** acquireSwapchainImage, void** waitSwapchainImage, void** releaseSwapchainImage,
    void** waitFrame, void** beginFrame, void** endFrame, void** locateViews) noexcept;

// The session and its spaces exist (before xrBeginSession): create and attach our controller actions. XrInstance,
// XrSession. The renderer's XR thread.
void OnSessionCreated(void* instance, void* session) noexcept;

// The session stopped, was lost or is exiting (after xrEndSession, or when frames no longer run): our quads' swapchains,
// the HUD panel's redirect and the published view go. Present thread.
void OnSessionStopped() noexcept;

// After a successful xrBeginFrame (Present thread): sync the controller actions and publish their state, with poses
// located in `space` (Halcyon's LOCAL app space, re-origined at recenter: the head pose's space).
void OnFrameBegun(void* session, void* space, std::int64_t predictedDisplayTime) noexcept;

// The LOCAL app space was re-origined at the head: recenter counters, the HUD panel straight ahead again, world-locked
// panels placed afresh. Present thread.
void OnRecentered() noexcept;

// The OpenXR runtime this process uses is SteamVR's: XR_RUNTIME_JSON if set (our [Debug] openxrRuntime, the fake
// headset), else the machine's active runtime. Any thread. Not called by LE1.
bool XrRuntimeIsSteamVr() noexcept;

// The host's own ExitProcess hook (plugin/Entry.cpp) is in, under the renderer's [EXITKILL] hook, and ends the process
// itself (TerminateProcess) after its exit line: the kept locks' summary and crash::NoteProcessExit (a fault from then on
// is the quit's). The renderer's hook then hands it the call instead of terminating first. Any thread. Not called by LE1
// (its renderer installs no such hook).
bool HostEndsProcess() noexcept;

// =====================================================================================================================
// 2. View
// =====================================================================================================================

// Present thread, once per frame after the view for the next game frame is set up (head look, view offset): how that view
// relates to the game camera, so our mod can map the controllers into the world (hand aim, arm IK).
// `worldView`: a head-tracked 3D view (head valid, no menu, not the flat screen).
// `lookYawUU`/`lookPitchUU`: the renderer's head look in Unreal rotator units, its own signs (yaw + when the view turns
// left, pitch + up), 0 while head look is off.
// `headOrientation` xyzw and `headPosition` metres: the roll-removed head the view is built for, in the LOCAL app space.
// Offsets: the view offset along the game camera's right/up/forward, in UE units; `unitsPerMeter` the view's movement
// per metre of head movement. `floorWorld`: ordinary gameplay on foot (no cinematic), where the floor lock may apply.
void OnViewBuilt(bool worldView, bool headLook, bool headAim, int lookYawUU, int lookPitchUU,
    float const headOrientation[4], float const headPosition[3], float offsetRightUU, float offsetUpUU,
    float offsetForwardUU, float unitsPerMeter, bool floorWorld) noexcept;

// Game thread, for each pass's scene view before the lean moves the camera: the floor lock (plugin/FloorLock).
// `rawCameraZ` the camera's height (-PreViewTranslation.Z), `rightZ`/`upZ`/`forwardZ` the camera axes' Z;
// `right`/`up`/`forward` the lean in UE units, which it may replace with the view the mod was told about. Returns the
// height to add (UE units), 0 where it doesn't apply. `replay`: the renderer's second pass, which reuses the first's.
float FloorViewTranslation(bool replay, float rawCameraZ, float rightZ, float upZ, float forwardZ, float* right, float* up,
    float* forward) noexcept;

// The renderer's recenter, before it creates the new app space (Present thread): `head` is the head's orientation in the
// never-moved base space (xyzw), `orientation` holds upstream's yaw-only re-origin orientation. Left as it is (bit for
// bit) unless the base space is badly tilted (core/vr/Recenter: rolled past 90 degrees, or tilted past the renderer's
// recenterTiltDeg for 1.5 s), when it becomes the head's full orientation. `automatic`: the renderer's own first recenter
// when tracking starts (never corrected). OnRecentered confirms it took.
void RecenterOrientation(float const head[4], bool automatic, float orientation[4]) noexcept;

// The constant eye (research/38 B, ME1's [Hands] constantEye and crouchDrop): Present thread, where the renderer writes a
// standing on-foot camera mode's first-person Offset (LE2/LE3 engine_probe.cpp FpApplyOffset). The game's camera is the hook
// bone + HookOffset - Offset (turned by the view), so one Offset for every mode puts the eye wherever each mode's HookOffset
// does: ME3's Combat mode hooks (-30, 20, 90) against Explore's (0, 0, 120), and its renderer's one Offset put the eye 0.7 m
// behind Shepard's head as soon as a weapon was drawn; ME2's moved it 7 cm. The rule (core/vr/CombatStance): the explore eye
// is the Explore mode's HookOffset minus the renderer's explore Offset, and a standing mode's Offset is its own HookOffset
// minus that eye. `modeClass` the mode's class name ("SFXCameraMode_Combat"), `hookOffset` its HookOffset (read by the
// renderer next to its Offset), `exploreOffset` the renderer's Offset for its explore state; `offset` in: the renderer's
// Offset for this mode, out: the constant eye's. True when it was replaced (false: off, a crouch mode, a mode not standing on
// foot, an implausible hook). Not called by LE1: its head_aim.cpp asks MevrBridge::ConstantFpEye (the same rule, its reads).
bool ConstantFpEye(char const* modeClass, float const hookOffset[3], float const exploreOffset[3], float offset[3]) noexcept;

// ---- Life-size (metric) stereo (plugin/MetricStereo over core/vr/MetricStereo; research/30, "The sequels" section 9) ----
// Halcyon's stereo renders both passes from the head centre +- a half eye along the body's right, with one symmetric FOV,
// and shifts each finished image by a convergence at submit. Life-size: each pass renders from its eye's real place (the
// runtime's views, at the view's own units per metre), no convergence shift, and, where no screen-space UI is in the eye
// images, through that eye's own off-centre frustum. LE1: sfr2Metric (ModernBaseline pins it); ME2 and ME3: always,
// unless LifeSizeStereo() says otherwise. Moved here from LE1's mevr_bridge.h unchanged, with `windowHoldsEyes`.
struct StereoPlanInput
{
    bool metric = false;            // life-size stereo on (LE1: sfr2Metric)
    bool eyeFrustum = false;        // each eye's own frustum wanted (LE1: sfr2MetricEyeFrustum)
    bool sfr2Active = false;        // the two-pass stereo renders the world this frame (not a flat screen)
    bool headValid = false;
    bool viewFollowsHead = true;    // head look on: the rendered view turns with the head
    bool uiInEyes = true;           // the game's screen-space UI would land in the eye images (no HUD panel)
    bool fovOverride = false;       // the renderer's render FOV override is on (its FOV fill, not the flat screen)
    bool swapEyes = false;          // the renderer's swap: pass 0 renders the right eye (upstream only)
    // The renderer's symmetric window holds both eyes' own frusta (core/vr/MetricStereo WindowHolds): mode 2 only then.
    // LE1's window is the eyes' union by construction (left at true); the sequels' is aspect-derived (research/30 9.2).
    bool windowHoldsEyes = true;
    float eyeOrientation[2][4] = {{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};   // the runtime's views
    float eyePosition[2][3] = {};                                                         // (app space, metres)
    float eyeFov[2][4] = {};                                                              // left, right, up, down
    float viewOrientation[4] = {0.0f, 0.0f, 0.0f, 1.0f};   // the roll-removed head the view is built for
    float fillH = 1.0f, fillV = 1.0f;                      // the FOV fill applied to the eyes' angles
    float unitsPerMeter = 50.0f;                           // the view's scale (the lean's units per metre)
    float depth = 1.0f;                                    // the extra depth (LE1: sfr2MetricDepth x the cine separation)
    // The CPU projection the render last used (radians; 0 = none seen yet): the culling window, which must hold each eye's
    // own frustum in mode 2 (logged with the plan, warned when it doesn't).
    float cpuHalfH = 0.0f, cpuHalfV = 0.0f;
    // A cinematic on the 3D cinema screen (CineScreenWanted, research/52) where the plan sets its cameras (LE1): mode 1
    // whatever `metric`, the two passes from parallel cameras on the director's camera. The sequels keep their own
    // (CineScreenHalfSeparationUU) and pass false.
    bool screen = false;
};
struct StereoPlan
{
    int mode = 0;                   // 0 upstream, 1 life-size (symmetric window), 2 life-size (each eye's own frustum)
    int pass0Eye = 0;               // the eye render pass 0 is for (pass 1: the other)
    float passOffsetUU[2][3] = {};  // per pass: camera right, up, forward from the lean's eye centre
    float passTerms[2][4] = {};     // per pass, mode 2: p0, p5, p8, p9 (UE3's off-centre terms, w = z)
    float passTan[2][4] = {};       // per pass, mode 2: the frustum's left, right, up, down tangents
    float ipdM = 0.0f;              // the runtime's eye distance
    float ipdUU = 0.0f;             // as rendered
    // The 3D cinema screen (mode 1, research/52 "Cross-eyed"): the tangent of the lens half angle the offsets were planned
    // for, and the largest one planned. The render hook scales the offsets to the lens of the frame it draws. 0: as planned.
    float lensTan = 0.0f;
    float lensTanMax = 0.0f;
};
// Present thread, once per frame with the view offset: the plan for the next game frame's passes ([MEVR-STEREO] lines).
void PlanStereo(const StereoPlanInput& in, StereoPlan* out) noexcept;
// Present thread, with the projection views: what this frame submits. `mode`: what the pair was rendered with (0
// upstream's, also a flat screen). Declared poses (position xyz, orientation xyzw) and FOVs per eye.
void NoteStereoSubmit(int mode, float const declaredPosition[2][3], float const declaredOrientation[2][4],
    float const declaredFov[2][4]) noexcept;
// Any thread, read once: life-size stereo is the sequels' only configuration (the owner, 2026-11-16: "It should always
// be life sized stereo for all games"; ME1's ModernBaseline pins sfr2Metric). Bit 0 set: life-size (the default). 0 only
// with `[Debug] upstreamStereo = 1` in ASI\<GAME>MEVR.ini: the renderer's upstream stereo, for a before/after
// measurement. Bit 1 (the default with bit 0; `[Debug] stereoWindowCoversEyes = 0` clears it): the renderer's window
// widened by one uniform factor until it holds both eyes' frusta, as its Meta-runtime path does and as ME1's union
// window is, so each eye renders its own frustum (mode 2). Bit 2 (off by default; `[Stereo] windowEyes = 1`, with bit 1):
// the window is the eyes' union, each axis on its own, instead of the renderer's side-by-side aspect scaled up (which
// overshoots the eyes' height: research/30 section 9.6). A development build also reads
// %LOCALAPPDATA%\MEVR\stereo.measure (`[Stereo] mode = upstream | nocover`, `window = eyes | aspect`) for runs whose ini
// must stay exact. Not called by LE1.
int LifeSizeStereo() noexcept;

// =====================================================================================================================
// 3. Eye image. Not called by LE1: its blit keeps its fill rectangle, atlas halves and HDR scale, and reaches the same
//    colour correction and upscale through its own EyeColour* / EyeUpscale seams (research/27 "One eye-image pipeline").
// =====================================================================================================================

// Present thread, when the renderer makes the swapchains its eye copies go into, for a renderer that makes them at the
// picture's size (sourceWidth x sourceHeight: the backbuffer): the size to make them instead, given what the runtime
// recommends per eye (0, 0 if unknown). With [Upscale] method = fsr and a picture smaller than the recommendation the
// answer is larger than the picture and CopyIntoImage scales it up (FSR 1, as LE1's blit does into its headset-sized
// eyes); otherwise it is the picture's size. The renderer must use the answer for the swapchain, its imageRect and any
// shift it passes to CopyIntoImage in pixels.
// Per-process safety limit, read once before the sequel renderer allocates its eye images.
unsigned SequelEyeDimensionLimit() noexcept;
void LimitSequelEyeSize(unsigned& width, unsigned& height) noexcept;
void LimitSequelGameSize(unsigned& width, unsigned& height) noexcept;
void EyeImageSize(std::uint32_t sourceWidth, std::uint32_t sourceHeight, std::uint32_t recommendedWidth,
    std::uint32_t recommendedHeight, std::uint32_t* width, std::uint32_t* height) noexcept;

// Present thread: `source` (an ID3D11Texture2D) is about to be copied into eye `eye`'s image (0 left, 1 right). A
// snapshot armed now saves it too (plugin/TestLoop).
void OnEyeSource(int eye, void* source) noexcept;

// Present thread, in place of CopyResource(image, source) into an eye's or the flat panel's image (ID3D11DeviceContext,
// ID3D11Texture2D): owns the complete validated raw-copy or shader-conversion operation. True means issued; false is
// failure, never permission for a raw-copy fallback. `shiftX`: the stereo convergence shift in pixels. `eye`: 0 left,
// 1 right, -1 the flat panel (the colour correction's dither pattern is per eye).
bool CopyIntoImage(void* context, void* image, void* source, int shiftX, int eye) noexcept;

// Right after the copy into eye `eye`'s image `image` (swapchain index `index`), before its release. `acquired` and
// `waited`: the XrResults of its acquire and wait (0 success; a failed one means no copy and `image` null), counted
// and logged. A renderer that only reports successful copies passes 0, 0.
void OnEyeCopied(int eye, void* image, std::uint32_t index, int acquired, int waited) noexcept;

// The eye's image was released (`published`: it goes out with this frame). Receipt only: no released-image access.
void OnEyeReleased(int eye, bool published) noexcept;

// For each DXGI factory the game makes (an IDXGIFactory*): our hook on the first output's IDXGIOutput6::GetDesc1, where
// the game asks whether the display is HDR ([Colour] hdrDisplay). The thread that created the factory.
void OnFactory(void* factory) noexcept;

// =====================================================================================================================
// 4. Composition
// =====================================================================================================================

// Present thread, every frame right before xrEndFrame, after the renderer's own layers are made (also flat and menu
// frames): our layers (XrCompositionLayerBaseHeader-compatible: quads, and where said a projection layer), up to
// `capacity` into `layersOut`, drawn over the renderer's world and panels. Returns how many. Also arms the HUD panel's
// redirect for the next frame.
unsigned OverlayLayers(OverlayFrame const& frame, void const** layersOut, unsigned capacity) noexcept;

// The streamer view (research/49; plugin/Spectator; every game since 2026-11-23). Present thread, in the renderer's
// Present hook. SpectatorPresent, before the renderer's own mirror throttle ([MIRRORTHROTTLE]): -1 the throttle applies
// (the spectator doesn't own the window, or its presentHz is 0), 0 skip this Present, 1 present it: the window shows
// the spectator's picture at about [Spectator] presentHz. SpectatorMirror, right before the real Present: the picture
// into the backbuffer (`swapChain`: IDXGISwapChain*), in place of the eye mirror, when it owns the window; it draws
// through the context, so a renderer that marks the backbuffer dirty in its draw hooks puts its flag back around it.
// Not called by LE1: its PresentHook calls its own MevrBridge::SpectatorPresent and SpectatorMirror (the same host code).
int SpectatorPresent() noexcept;
void SpectatorMirror(void* swapChain) noexcept;

// Render thread, from the renderer's draw hooks: one of the game's UI draws of a stereo world frame. `draw(user)`
// re-issues the game's draw; it is called with our HUD panel bound while the panel is armed (plugin/HudPanel), only once
// the left eye is captured (`afterLeftEye`; earlier ones are counted). `textBatch`: the draw is a text batch (false where
// the renderer can't tell). True if the draw went to the panel: the caller skips its own.
// Not called by LE1: its draw hooks drive the panel through its own HudPanel* seams (src/halcyon/le1/mevr_bridge.h).
bool HudPanelDraw(ID3D11DeviceContext* context, void (*draw)(void*), void* user, bool textBatch, bool afterLeftEye) noexcept;

// Present thread, each frame a conversation (`conversation`) or cutscene is decided: whether it goes on the 3D cinema
// screen ([Cinematics] in ASI\<GAME>MEVR.ini; plugin/CineScreen).
bool CineScreenWanted(bool conversation) noexcept;

// Present thread: [Cinematics] fullRate: the 3D cinema screen runs at the headset's rate, not the renderer's cinematic cap.
bool CineScreenFullRate() noexcept;

// Present thread, once per present where a stereo pair goes into the eye images (research/85, the footage at half rate): the pair's
// two sources, the renderer's count of new game frames, and whether the 3D screen shows this present. While a remote shot is on
// the screen with [Cinematics] remoteRate = half, *left and *right become held copies refreshed from every second new frame
// (plugin/FootageHold; borrowed: the caller releases its own sources as before). Otherwise untouched.
void FootageSources(ID3D11DeviceContext* context, ID3D11Texture2D** left, ID3D11Texture2D** right, std::uint64_t frameSerial,
                    bool screenUp) noexcept;

// Present thread, at the stereo submit while the screen is up: the screen's layers in submit order (the floor and
// horizon's projection layer, then the left and right eyes' quads), at most `capacity` into `layersOut`; 0 if it can't be
// shown (the caller then submits its projection layer as before). The screen's place is kept for this frame's
// OverlayLayers (the game's UI on its own layer in front of it).
// Not called by LE1: its xr_session.cpp composes the screen itself (CineScreenQuadsNow, CinemaBackdropLayer, PlacePanel).
unsigned CineScreenLayers(CineScreenFrame const& frame, void const** layersOut, unsigned capacity) noexcept;

// The front end on one presentation (research/56, T18; plugin/PresentationHold, rules core/vr/PresentationHold): from
// start-up until the first load from the menus or the first gameplay, the title and its menus on the 3D cinema screen
// ([Cinematics] frontEnd, ME1's default 1), the boot before the title and every movie flat, the load from the menus the flat
// panel from its first frame, and no plain VR between them. Present thread, every frame before the renderer's presentation
// decision. `gameMode`: the game's own number as the renderer reads it (-1 unreadable); the host maps it to ME1's rules by
// the game's adapter (engine/GameAdapter.hpp). True while this frame is the front end's.
// Not called by LE1: its xr_session.cpp calls the same functions by their LE1 names (MELEVR::MevrBridge::FrontEndHold ...).
bool FrontEndHold(int gameMode) noexcept;
// After FrontEndHold: the front end goes on the 3D cinema screen (the setting, before the first load from the menus).
bool FrontEndOnScreen() noexcept;
// After FrontEndHold: the start-up's boot before the title (its unreadable mode, the logos' movie): flat, as a movie.
bool FrontEndBeforeTitle() noexcept;
// Each frame, after the decision: `plainVr` this frame's decision is plain VR (the world filling the view). True: show the
// previous presentation instead (plain VR after another view waits 100 ms, so a blip of a gameplay mode between two other
// views never puts the world in the view). `worldUi`: an authorized hand-over to a screen of ours (accepted at once).
bool HoldPlainVr(bool plainVr, int gameMode, bool worldUi) noexcept;
// Each frame, before the renderer decides from its movie signal: `movie` that signal (a load's movie or a prerendered one),
// `gameMode` the game's own number. True: show this frame as the movie (its flat panel) although it no longer is one: the
// sequels' loads end in a cinematic mode for 0.3 s (ME2's, the picture black), kept as the load until it has lasted 0.5 s
// (core/vr/PresentationHold's LoadTail). Not called by LE1 (its loads have no such tail).
bool HoldLoadTail(bool movie, int gameMode) noexcept;

// ---- Per-eye depth with the world's projection layer (plugin/DepthLayer.cpp, core/vr/DepthLayer; research/78 for LE1,
// research/80 for the sequels). Moved here from LE1's mevr_bridge.h when ME2 took it (2026-11-21), with captureSequence.
// A development spike, off by default ([Stereo] submitDepth = 1, file-only; [Stereo.LE2] for one game). Instance creation:
// whether to enable XR_KHR_composition_layer_depth (the runtime lists it and the setting is on), then whether the instance
// has it. LE1 and LE2 call these; LE3 not yet (renderer::Caps::depthLayer).
bool DepthLayerWanted() noexcept;
void DepthLayerInstance(bool enabled) noexcept;
// On and the instance has the extension (the seam site then also hands over the pair's colour images).
bool DepthLayerActive() noexcept;
// What the frame's end knows (after the world layer's views are final: validated, and on the sequels after the runtime's
// FOV crop).
struct DepthLayerFrame
{
    void* session = nullptr;                // XrSession
    ID3D11DeviceContext* context = nullptr;
    bool worldLayer = false;                // the world's projection layer (proj) is among this frame's layers
    bool headValid = false;
    bool stereo2 = false;                   // the stereo pair fed the eyes (LE1: Stereo 2's sfrPairSubmitted; the sequels: SFR's)
    int metricMode = 0;                     // that pair's render record: 0 upstream, 1 or 2 life-size
    int pass0Eye = 0;                       // the eye pass 0 was rendered for
    bool pairFresh = false;                 // a new pair this Present (not a held one)
    bool alternateEye = false;              // ME2's AFW hybrid frame (research/78 "AFW with DLSS"): its second render is the
                                            // near pass, so nothing is submitted, but the next frame's captures go on
    int gameMode = -1;
    bool menuOpen = false;                  // the renderer's own menu (ours is asked on the host side)
    bool heldView = false;                  // the world UI's reserved clean views (LE1)
    bool fading = false;                    // the transition fade's layer is up
    bool declarationRepaired = false;       // [XRVALIDATE] replaced a declared view (LE1)
    ID3D11Texture2D* colour[2] = {};        // the pair's pass 0 and pass 1 images (what the eye copy took), may be null
    unsigned eyeWidth[2] = {}, eyeHeight[2] = {};   // the colour swapchains' images
    // The sequels use the left-eye snapshot sequence for the depth pair latch. LE1 uses the published
    // stereo pair sequence only while collecting temporal guides.
    std::uint64_t captureSequence = 0;
    // LE1 temporal diagnostic: verify the published colour pair and the metric latch used for submission.
    std::uint64_t worldIdentity = 0;
    bool exactMetricLatch = false;
    float forwardUv[2][2] = {{.5f,.5f},{.5f,.5f}}; // fixed fovea centre, indexed by render pass
};
bool TemporalGuidesWanted() noexcept;
#if defined(MEVR_STEREO_NGX)
bool StereoDlssWanted() noexcept;
bool StereoDlssNeedsPrewarm() noexcept;
void StereoDlssStopped() noexcept;
void StereoDlssPrewarm(ID3D11DeviceContext* context, void* session, ID3D11Texture2D* source,
                       unsigned eyeWidth, unsigned eyeHeight) noexcept;
void StereoDlssTiming(ID3D11DeviceContext* context, unsigned point) noexcept;
bool StereoDlssPair(const DepthLayerFrame& frame, ID3D11Texture2D* outputByPass[2]) noexcept;
#endif
void TemporalRasterOffset(float ndc[2]) noexcept;
// Present thread, every Present before xrEndFrame: `views` the projection layer's two XrCompositionLayerProjectionView.
// On a frame core/vr/DepthLayer allows, each gets an XrCompositionLayerDepthInfoKHR chained on its next (the structures
// live until the next call). It also ends the frame's depth capture.
void DepthLayerSubmit(const DepthLayerFrame& frame, void* views) noexcept;
// Render thread, first in the renderer's ClearDepthStencilView hook, before the real clear: one depth clear (the sequels'
// eye renders' depth layer finds the scene depth by it, research/80 section 3.2). One atomic load while the layer is off.
// Not called by LE1 (its plugin/DrawReplay taps the clears).
void SceneDepthClear(ID3D11DeviceContext* context, ID3D11DepthStencilView* view, unsigned flags, float depth) noexcept;
// Render thread, right after the renderer snapshots the backbuffer as the stereo pair's first eye (`sequence` its new
// snapshot count, g_sfrPass0Caps): the depth's pair latch takes the last completed eye render as that eye's
// (research/80 section 3.4). One atomic load while the layer is off. Not called by LE1.
void FirstEyeColourCaptured(ID3D11DeviceContext* context, std::uint64_t sequence) noexcept;

// ---- The power VFX (plugin/Vfx.cpp, research/86 section 9.7, T59) ---------------------------------------------------
// Present thread, right after a world eye's colour went into its swapchain image (before the image is released): the power
// VFX drawn into it, as the eye sees them with the pose and FOV the image is submitted with (`pose`: position x, y, z then
// orientation x, y, z, w; `fov`: left, right, up, down in radians; the projection layer's space). Only for the head-tracked
// stereo pair's eyes (not the flat panel, the cinema screen or a menu). Returns at once while no effect runs. Called by every
// renderer: LE2's and LE3's after each eye's copy, LE1's at its submit for the eyes EyeEffectsWanted held (research/86 9.12).
void EyeEffects(ID3D11DeviceContext* context, int eye, ID3D11Texture2D* image, const float pose[7], const float fov[4]) noexcept;
// Present thread, each Stereo 2 frame of a renderer that fills its eyes before it knows the pose they are declared with (LE1's:
// its pose tag is chosen after the copies): whether a power effect may draw (on, and a dash or the biotic hand fresh), so the pair's two
// images stay acquired until the submit has their pose and FOV for EyeEffects. Its first call reads the settings and starts the
// shaders' compile (as EyeEffects' first call does). A few atomic reads while no effect runs.
bool EyeEffectsWanted() noexcept;

// Game thread, the view hook's eye translation (next to FloorViewTranslation): the player's move through a power that carries
// them (Biotic Charge's dash; research/86 section 9.11): `out` the offset in world units to add to the game's camera at `camera`
// (world units; -PreViewTranslation before our changes), so the view sweeps to where the game will put the pawn just before it
// does. `replay`: the frame's second pass, which gets the first's answer. Zero while nothing moves. Called by LE2's renderer.
void ViewMoveOffset(bool replay, const float camera[3], float out[3]) noexcept;

// Present thread, the frame's last layer: this frame's view (0 the world, 1 the 3D cinema screen, 2 a cinematic on the
// flat panel, 3 another flat panel, -1 none submitted); a head-locked black quad (an XrCompositionLayerQuad*) to submit
// last, or null (plugin/TransitionFade).
void const* TransitionFadeLayer(void* session, void* viewSpace, ID3D11DeviceContext* context, int view) noexcept;

// Present thread, each frame a flat panel's quad is about to be submitted: where it goes. `frame`: at least session,
// appSpace, viewSpace, gameMode, menuOpen and the head (headValid, headOrientation, headPosition). `viewPosition`: where
// the renderer puts it head-locked (VIEW space, oriented like VIEW). `widthM`/`heightM`: the renderer's size for it (0 if
// it has none yet). `imageReady`: the panel's image exists this frame. The answer's `placed` false: the renderer's own
// placement and size stand; else submit at the pose, in its space, with its size.
// LE1 (plugin/WorldPanels): fixed in the app space where the panel appeared, or VIEW and `viewPosition` unchanged with
// worldLockedPanels off; always placed, the size the renderer's.
// ME2: only the galaxy map and orbit image on the table ([Galaxy] nativeTable); called every frame, also without a panel
// (imageReady false), so the table's state follows the mode.
// ME3: every native panel through WorldPanels by its game mode, the galaxy map and orbit image on the table.
PanelPose PlacePanel(PanelKind kind, OverlayFrame const& frame, float const viewPosition[3], float widthM, float heightM,
    bool imageReady) noexcept;

// One of the game's screens stands on the wrist or in the room (plugin/WorldUi, the mod's game/WorldUi; plugin/MenusLe2),
// or is being opened (the mod reserved it): the GUI mode `mode` (ME2's 7, ME3's 9) is then not flat (the renderer's menu
// presentation stays out: the world in stereo behind the screen, its UI on our HUD panel), as LE1's
// MevrBridge::WorldUiOwnership in xr_session.cpp's decision. Any thread. Not called by LE1 (its WorldUiOwnership seams).
// Moved here from ME2's mevr_bridge.h when ME3 took it (2026-11-16; ME2's name forwards).
bool WorldUiOwnsGui(int mode) noexcept;

// Game thread, the renderer's CalcSceneView detour, around the primary local player's main view build (each stereo pass's):
// while one of the game's screens of ours stands in its GUI mode and the mod sends Shepard's view on foot (game/WorldUi's
// held view), the host puts that view into the player camera's POV for this one build, so the eyes stay where the player
// stands while the GUI mode's own camera (ME3's third-person one) keeps serving the game. True: held, call WorldViewHoldEnd
// right after the build (it puts the camera's own view back). plugin/WorldUi's HoldViewBegin/End, one for every game.
// Not called by LE1: its GalaxyViewSwapBegin/End (src/halcyon/le1/mevr_bridge.h) has the same contract and calls the same
// hold for its world UI (and also holds the galaxy map in the CIC and conversations in the world). LE2 calls it in the
// galaxy map's modes and its held opening and closing cinematic (calcview_hook.cpp).
// The galaxy map open over the CIC's projector holds the view at Shepard's the same way, first (plugin/GalaxyHologram's
// HoldViewBegin: the mod's galaxy scene with its render hold, game/GalaxyProjector), as LE1's GalaxyViewSwapBegin.
bool WorldViewHoldBegin() noexcept;
void WorldViewHoldEnd() noexcept;
// Any thread: the galaxy map is open over the CIC's projector in game mode `mode` (the mod's galaxy scene fresh, in the world:
// game/GalaxyProjector, ME1's research/51 section 8.1): the map's modes are then no flat presentation (the room in stereo, the
// game's map as a stereo window on the projector, its UI on our panel there). LE1's MevrBridge::GalaxyHeld is the same rule.
// The map's opening and closing cinematics are held the same way (the mod publishes the table unsuspended then: game/
// GalaxyProjectorFlow's bridge). ME3's d3d_capture.cpp presentation decision and me2_xr.cpp's cinematic one; ME2's d3d_capture.cpp
// GetMenuMode, me2_xr.cpp's cinematic decision, calcview_hook.cpp's and engine_probe.cpp's held view.
bool GalaxyOwnsPresentation(int mode) noexcept;
// Any thread: whether the hold above is in force for game mode `mode` (a screen of ours up in it, the mod's held view fresh):
// 0 no; 1 held for a screen on the wrist (arm IK keeps the body under the view: the renderer keeps its first person's mesh
// hides as they are, Shepard's head hidden at the held eyes); 2 held for a screen standing in the room (the game poses Shepard
// for the screen, e.g. both hands on the War Terminal, which put his arm and shoulder in front of the held eyes: the renderer
// hides his body as well as his head). Not called by LE1 nor LE2 yet.
int WorldViewHeld(int mode) noexcept;
// Any thread: the mod shows the current conversation in the world, first person (ME1's research/59 and 69; on ME3 the slice of
// T49 the owner asked for 2026-11-19: vr::conversation_world::State fresh with holdRender): no cinematic presentation, the view
// held at the player's place by WorldViewHoldBegin, Shepard's head hidden (WorldViewHeld 1). ME3's me2_xr.cpp cinematic
// decision. LE1's is MevrBridge::ConversationInWorld.
bool ConversationInWorld() noexcept;
// Any thread: ... or one beginning this instant in the game's conversation mode `gameMode` (the renderer reads the mode a tick
// before the mod's state can say so; the mod arms it on foot: vr::conversation_world::Armed, LE1's ConversationWorldOrComing),
// so the opening is never a frame of the 3D screen. Only for the conversation mode: a cutscene's first frames stay its own.
bool ConversationWorldOrComing(int gameMode) noexcept;
// Any thread: a conversation shown in the world ended this instant (LE1's ConversationHandover, research/69 item 38): a GUI
// screen the game opens now keeps the world's presentation for its first frames instead of the flat panel.
bool ConversationHandover() noexcept;
// Present thread, each frame the renderer decides its first-person hides in gameplay (ME3's engine_probe.cpp): true while
// Shepard's body and head are hidden from the eyes for one of the game's own actions, whatever the first-person state says:
// a roll (the owner, 2026-11-18, "Yes for now"; vr::HidesBodyForAction: SFXCameraMode_Roll, or a blend into or out of it).
// `fromClass`/`toClass`: the blend's endpoints when `modeClass` is SFXCameraMode_Interpolate (else empty). [Hands]
// rollHidesBody = 0 turns it off. Not called by LE1 nor LE2 (no roll camera).
bool HideBodyForAction(char const* modeClass, char const* fromClass, char const* toClass) noexcept;
// Present thread, right after the renderer wrote a blend's destination mode (SFXCameraMode_Interpolate's To) whose Offset was
// `before`: the blend stored the destination's place relative to its source once, from the Offset it had then (a mode the
// renderer hadn't written yet: the game's third-person one), so the view would jump that far and slide back over the blend.
// This corrects the stored LocationOffset by the destination's own move (vr::combat_stance::BlendLocationOffset, ME1's rule).
// ME3 (lane BETA13, T34: each knockback's SFXCameraMode_HitReaction is a new object, so its first blend always had it); ME2
// prewarms every mode instead; LE1's head_aim.cpp asks MevrBridge::InterpolateDestinationWritten (the same rule, its reads).
// [Hands] blendFix = 0 turns it off. True when corrected.
bool InterpolateDestinationWritten(void* interpolateMode, void* toMode, float const before[3]) noexcept;
// Present thread, once a frame before the eye images are filled: true while an opening of ours is reserved and its screen not
// yet shown on our panel (plugin/WorldUi's clean-eye guard, research/57): the renderer then keeps the last clean eyes (no copy
// into the eye images, the last released images submitted with their own tags), so neither the GUI mode's own camera nor its
// UI in the eyes shows for the frame or two the opening takes. LE1's MevrBridge::WorldUiHoldFrame is the same function (its
// xr_session.cpp keeps its name); ME3's me2_xr.cpp SFR pair. Not called by LE2 yet.
bool WorldUiHoldFrame(int mode) noexcept;
// Present thread, once a frame where the renderer decides its presentation: true while one of the game's screens of ours stands
// in the GUI mode `mode` showing its squad member in the game's UI world (the squad record's Shepard, the loadout, the armour
// locker; plugin/UiWorldFigure's sequel adapter, research/57 section 12). The game renders that world as its frame from its own
// camera while the screen asks for it. The renderer then renders as for its flat menu presentation (one view from the game's
// own camera, no head look: a picture, not a window that swims) but shows no flat panel: it keeps the last clean eyes (no copy
// into the eye images, the last released images submitted with their own tags: the level held around the screen), sends the
// screen's UI draws to our HUD panel (HudPanelDraw) and hands its frame to WorldUiFigureFrame. Not called by LE1 (its figure is
// a scene capture of ours, plugin/UiWorldFigure.cpp).
bool WorldUiFigure(int mode) noexcept;
// Present thread, each frame WorldUiFigure holds, before OverlayLayers: the frame the game rendered (ID3D11Texture2D: the
// backbuffer, the UI world without the screen's UI), copied for the picture our panel draws behind that UI.
void WorldUiFigureFrame(ID3D11DeviceContext* context, ID3D11Texture2D* frame) noexcept;

// =====================================================================================================================
// 5. Input and threads
// =====================================================================================================================

// From the renderer's XInput hooks, right after the real read: merges the motion controllers into pad 0 (Touch -> Xbox
// mapping, plugin/PadMerge) before the renderer's own pad handling (menu block, move-follows-head). Any thread.
DWORD MergeMotionControllers(DWORD index, XINPUT_STATE* state, DWORD result) noexcept;

// The key is down and a window of the game is in front: a hotkey typed in another program (Discord, a browser) must
// not recenter, switch profiles or open the menu. Every key poll of the renderer goes through it. Any thread.
bool KeyDown(int vk) noexcept;

// The renderer's menu key went down (`ownMenuOpen`: its own menu is open). True if our main menu took it (opened or
// closed; plugin/MainMenu): the renderer does nothing. False: the renderer toggles its own menu as upstream (the key with
// Ctrl or Shift held, or while its menu is open). Present thread.
bool OnMenuKey(bool ownMenuOpen) noexcept;

// Our main menu is open (plugin/MainMenu): the renderer keeps the game's mouse and keyboard from it, as for its own
// menu. Any thread.
bool MainMenuOpen() noexcept;

// UnrealScript runs on the game thread only (research/36): the VM keeps its state in process-wide globals, so a script
// call from the Present thread races the game thread's script. True on the engine tick's thread.
bool OnGameThread() noexcept;

// Off the game thread: queues `function` on `object` with a copy of its `size`-byte parameter block for the start of the
// next engine tick, where it runs if both are still in GObjects. `size` kFunctionParmsSize: the host reads the size from
// the function itself (its ParmsSize). True if queued. Results and out parameters are never filled in: setters only.
constexpr std::uint32_t kFunctionParmsSize = 0xFFFFFFFFu;
bool QueueProcessEvent(void* object, void* function, void const* params, std::uint32_t size) noexcept;

// =====================================================================================================================
// 6. Frame-breakdown probe (plugin/PerfProbe, research/22). Optional: a renderer calls these only where its host has
//    the probe (capability perfSeams); each costs one atomic load while no capture runs. The probe's wait, begin and end
//    of each frame come through WrapSessionFunctions' slots.
//    Not called by LE1: its tree has the same steps as MELEVR::MevrBridge::PerfPresentScope, PerfPass0Captured, PerfPoint
//    and the g_perfDraws counter (src/halcyon/le1/mevr_bridge.h) until they move here.
// =====================================================================================================================

// Render thread: the renderer's Present hook, as its first and its last action. `context`: the game's immediate context,
// for GPU timestamps (may be nullptr).
void PerfPresentBegin(ID3D11DeviceContext* context) noexcept;
void PerfPresentEnd(ID3D11DeviceContext* context) noexcept;
// The pair as a scope: the first line of a Present hook with several returns.
struct PerfPresentScope
{
    explicit PerfPresentScope(ID3D11DeviceContext* c) noexcept : context(c) { PerfPresentBegin(c); }
    ~PerfPresentScope() { PerfPresentEnd(context); }
    PerfPresentScope(const PerfPresentScope&) = delete;
    PerfPresentScope& operator=(const PerfPresentScope&) = delete;
    ID3D11DeviceContext* context;
};
// Render thread: right after the stereo frame's first eye is captured (LE1's PerfPass0Captured).
void PerfFirstEyeCaptured(ID3D11DeviceContext* context) noexcept;
// Render thread, in each of the renderer's immediate-context draw hooks: one draw call (LE1's ++g_perfDraws).
void PerfDraw() noexcept;
// Game thread, in the stereo branch of the renderer's CalcSceneView detour: true while each stereo pass is to render
// through a scene view state of its own, false while both go through the game's one state ([Performance]
// perEyeViewState; its default is the game's, plugin/RenderLeversTable: the sequels 1, their SFR's own behaviour;
// research/sequel-render-levers.md "Performance research"). Defined by plugin/RenderLevers in the LE2 and LE3 hosts.
// Not called by LE1: its tree asks MELEVR::MevrBridge::PerEyeViewState, the same lever.
bool PerEyeViewState() noexcept;
// Render thread, in the renderer's RSSetScissorRects hook, before the call goes on: inside an eye's scene render in the
// life-size stereo's mode 2, each rect (left, top, right, bottom: `count` x 4 longs, a D3D11_RECT array) is widened in
// place to hold its place in the eye's own image; the engine works its scissor rects (lights, projected shadows) out on
// the CPU's symmetric window, off the eye's frustum (core/vr/WindowRect, research/102 section 5d; [Performance]
// scissorToEye). vp*: the context's current viewport. True when a rect changed. Defined by plugin/RenderLevers.
bool EyeScissorRects(float vpX, float vpY, float vpW, float vpH, unsigned count, long* rects) noexcept;

// =====================================================================================================================
// 7. Frame pacing (plugin/QuestPacing, research/22 "A Quest stuck at half rate after a load"; docs/trilogy-plan.md T10): the
//    renderer's frame loop and the streamed-Meta cadence watch, ME1's module. All on the Present thread, in RunFrame.
//    Not called by LE1: its tree calls the same functions under MELEVR::MevrBridge's names (EarlyFrameWait, FullFrameLoop,
//    QuestPacing*; src/halcyon/le1/mevr_bridge.h) until they move here unchanged.
// =====================================================================================================================

// Once the session's functions are resolved: the instance, the loader's xrGetInstanceProcAddr, and whether
// XR_FB_display_refresh_rate and XR_EXT_performance_settings were enabled on the instance (the recovery's only actuators).
void QuestPacingInit(void* instance, void* getProc, bool refreshEnabled, bool performanceEnabled) noexcept;
// At the end of RunFrame, after xrEndFrame: whether to call xrWaitFrame for the next frame now, before the game renders it
// (the early wait), instead of at the next Present; the next RunFrame then begins the frame it waited for. [Performance]
// earlyFrameWait: auto waits early except for a streamed Meta headset, which keeps the renderers' own late wait (ME1's auto, on
// the sequels since the owner's answer to docs/trilogy-plan.md question 21, 2026-11-28); 1 or 0 forces it. Re-read once a second.
bool EarlyFrameWait() noexcept;
// [Performance] frameLoop = full: wait for AND begin the next frame there (overrides EarlyFrameWait). Default halcyon.
bool FullFrameLoop() noexcept;
// Whether the cadence watch measures (pacingRecovery's actions are on: a streamed Meta headset by default): the renderer
// reads the world's identity for it only then.
bool QuestPacingEnabled() noexcept;
// Around the next frame's xrWaitFrame/xrBeginFrame at RunFrame's end (true before them, false after): the probe and the
// work measure count those calls to the next frame.
void QuestPacingNextFrame(bool next) noexcept;
// Right after xrEndFrame, every submitted frame: the session and its state (XrSessionState), whether the frame was held on
// purpose or isn't the player's world (`capped`: a deliberate half rate, a flat panel or 3D screen, menus, cinematics, no
// world or pawn; its evidence never counts), the world's identity (0 unknown: the per-level recovery budget), the frame
// state's predictedDisplayPeriod, shouldRender and predictedDisplayTime, the layer count and xrEndFrame's XrResult.
void QuestPacingFrame(void* session, int state, bool capped, std::uint64_t level,
    std::int64_t period, bool shouldRender, std::int64_t prediction, unsigned layers, int result) noexcept;
// The session's STOPPING, before xrEndSession: a temporary refresh rate or performance hint put back, the watch suspended.
void QuestPacingStopped() noexcept;

// ---------------------------------------------------------------------------------------------------------------------
// Room left for one-Draw stereo ([Performance] sharePass = 5, research/37) on a sequel: LE1's seams for it are
// MELEVR::MevrBridge::g_oneDrawStereo, RecordPass1View / FindPass1View, StereoFrameActive and the draw recorder's
// Record* calls (src/halcyon/le1/mevr_bridge.h). A second renderer that takes them moves those declarations here
// unchanged (capability oneDraw), so both trees call one name.
// ---------------------------------------------------------------------------------------------------------------------
}
