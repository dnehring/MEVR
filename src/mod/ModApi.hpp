// SPDX-License-Identifier: MIT
#pragma once

// ABI between the host ASI (stable, loaded by LEBinkProxy) and the mod, which is either linked
// into the host (monolithic release build) or a separate DLL the host hot-reloads (dev build).

#include <cstddef>
#include <cstdint>
#include <optional>

struct IDXGISwapChain;
struct XrFovf;  // <openxr/openxr.h> (HostServices v47 eyeFovs)

// Since research/34 stage 4 the engine and loader pointers here are our own types (ue3::Object and ue3::Function,
// loader::spi::Interface) instead of LExSDKv2's UObject, UFunction and ISharedProxyInterface: the same pointers,
// passed the same way, so the ABI (and kHostServicesVersion) didn't change.
namespace mevr::loader::spi {
class Interface;
}
namespace mevr::ue3 {
struct Object;
struct Function;
}

namespace mevr {

namespace vr::calibration {
struct HostState;
}
namespace vr::controllers {
struct State;
}
namespace vr::host_view {
struct State;
}
namespace vr::aim_ray {
struct Ray;
}
namespace vr::floor {
struct State;
}
namespace vr::floor_lock {
struct PawnSample;
}
namespace vr::sights {
struct Sight;
}
namespace vr::scope_capture {
struct Capture;
}
namespace vr::interact {
struct Label;
}
namespace vr::hud_pieces {
struct Pieces;
}
namespace vr::mako_controls {
struct View;
}
namespace vr::skycar_seat { struct Frame; }
namespace vr::spectator {
struct Frame;
}
namespace vr::galaxy_map {
struct View;
}
namespace vr::galaxy_holo {
struct Scene;
}
namespace vr::world_ui {
struct State;
}
namespace vr::power_wheel {
struct View;
struct LockView;
}
namespace vr::squad_menu::wheel {
struct Panel;
}
namespace vr::squad_place {
struct View;
}
namespace vr::squad_power_wheel {
struct View;
}
namespace vr::conversation_world {
struct State;
}
namespace vr::voice {
struct Line;
struct State;
}
namespace vr::thespian {
struct Panel;
}
namespace vr::traversal {
struct Cue;
struct Presentation;
}
namespace vr::vfx {
struct DashEvent;
struct HandEvent;
struct ShellPoint;
struct ArmShellHeader;
}
namespace vr::vfx::bolt {
struct Event;
}
namespace vr::scene_capture {
struct BlankedTarget;
}
namespace vr::pad_policy {
struct Policy;
}

// Fields are only ever appended: a mod reads the fields of every version up to the host's (and
// its own), so a newer mod still runs on an older host, without what the older host lacks.
//
// Version 3 is ambiguous: two branches each shipped a v3 host with a different layout after
// `controllers`. The controller-aim branch had {view, setHandAim}; the review-fix branch (commit
// f95d01d) had {u32 controllerStateSize, setProcessEventCallback}. Version 4 is their merge. So a
// mod reads nothing past `controllers` from a v3 host: `view` and `setHandAim` only from v4 on.
inline constexpr int kHostServicesVersion = 59;

// HostServices::mainMenu's bits (v16).
inline constexpr std::uint32_t kMainMenuOpen = 1u;   // our main menu is open
inline constexpr std::uint32_t kMainMenuPause = 2u;  // and the player wants the game paused while it is
// The omni-tool's rail is shown (research/57, 2026-11-04; no version change: an older mod ignores the bit, an older host never
// sets it). Set whether or not the main menu is open; the mod puts the game's omni-tool on Shepard's arm for it.
inline constexpr std::uint32_t kOmniRailOpen = 4u;

using ProcessEventCallback = void (*)(ue3::Object* context, ue3::Function* function, void* parms, void* result);

struct HostServices {
    int version = kHostServicesVersion;
    // Null in the monolithic build, where host and mod share one log.
    void (*log)(char const* level, char const* message) = nullptr;
    // Non-null when the host runs the VR renderer itself (LE1: Halcyon's): the mod then does no
    // VR output, head tracking or XInput hooking of its own. Returns the latest motion controller
    // sample, published by the host's frame loop.
    void (*controllers)(vr::controllers::State* out) = nullptr;

    // Version 4: from here through setProcessEventCallback. (The two v3 layouts each had some of
    // these, not all at these offsets: from a v2 or v3 host the mod reads none of them and runs
    // without them.)
    // The host renderer's latest view, relative to the game camera (core/vr/HostView.hpp): what
    // maps the controllers into the world. Non-null with `controllers`.
    void (*view)(vr::host_view::State* out) = nullptr;
    // The mod aims weapons with the right controller (game/HandAim) or has stopped. While it
    // does and the right controller is tracked, the host's renderer stops aiming with the head
    // (Halcyon's on-foot combat head aim). The host forgets it when it unloads the mod.
    void (*setHandAim)(bool on) = nullptr;

    // sizeof(vr::controllers::State) and sizeof(vr::host_view::State) as the host was built: a
    // mod rebuilt against a changed State must not read the host's (hot reload only replaces the
    // mod).
    std::uint32_t controllerStateSize = 0;
    std::uint32_t viewStateSize = 0;
    // The host's UObject::ProcessEvent hook (installed at attach, never removed) runs this after
    // the original. Clearing it waits (bounded) for in-flight calls; if one doesn't leave in time,
    // the host keeps the mod DLL loaded. No wait once the process is exiting.
    void (*setProcessEventCallback)(ProcessEventCallback callback) = nullptr;

    // Version 5.
    // True once the process has begun exiting (the host's ExitProcess hook): shutdown must not
    // wait for other threads, which may never run again. The host won't unload the DLL then.
    bool (*processExiting)() = nullptr;
    // The mod's shutdown couldn't make unloading safe: a hook it couldn't remove, or a call still
    // inside one when it gave up waiting. The host then pins the DLL instead of freeing it.
    void (*keepLoaded)(char const* reason) = nullptr;

    // Version 6.
    // The weapon's aim ray (core/vr/AimRay.hpp), each tick: the host's renderer draws the reticle
    // along it. sizeof(vr::aim_ray::Ray) as the host was built; the mod only calls setAimRay when
    // it matches. Non-null with `controllers`.
    std::uint32_t aimRaySize = 0;
    void (*setAimRay)(vr::aim_ray::Ray const* ray) = nullptr;

    // Version 7.
    // The two-handed grip (game/support_grip), each tick: the left hand's distance from the held
    // gun's foregrip (meters; negative: no gun to hold), the acquire and release distances, and
    // gamepad::Options flags (kFlagLeftTrigger: the left trigger is the game's LT; kFlagSupportAims:
    // the grip holds LT). The host's pad mapping (gamepad::UpdateSupportGrip) takes hold on a new
    // left-grip squeeze within `acquire`: LT instead of LB, until the grip opens or the hand leaves
    // `release`. Forgotten (no grip, LT from the trigger) when not called for 250 ms. Non-null with
    // `controllers`.
    void (*setSupportGrip)(float distanceMeters, float acquireMeters, float releaseMeters, std::uint32_t flags) = nullptr;
    // Whether the pad mapping holds the support grip now.
    bool (*supportGripHeld)() = nullptr;

    // Version 8.
    // The test loop (plugin/TestLoop): while statusWanted() is true (a snapshot is being taken), the
    // mod passes a JSON object with its state (arm IK, hand aim, the weapon, the support grip) each
    // tick; the snapshot's JSON carries it as "mod". Non-null with `controllers`.
    bool (*statusWanted)() = nullptr;
    void (*setStatus)(char const* json) = nullptr;

    // Version 9: the body holsters (game/holsters, research/19).
    // A vibration on one controller (0 left, 1 right) for `seconds` at `amplitude` (0..1), applied
    // on the host's next frame (a newer request for the same hand replaces a pending one). Any
    // thread. Non-null with `controllers`.
    void (*hapticPulse)(int hand, float seconds, float amplitude) = nullptr;
    // The pad mapping's right grip (setSupportGrip's gamepad::kFlagRightGripFree): the number of
    // squeezes it kept from the game (no RB, because they began at a holster) shifted up one bit, and
    // in bit 0 whether the current squeeze is one (gamepad::RightGripReport). Squeezes while Halcyon's
    // menu is open never count. Non-null with `controllers`.
    std::uint32_t (*rightGripFree)() = nullptr;

    // Version 10: the grip holds the gun, contact haptics, the floor (research/19).
    // sizeof(HostServices) as the host was built: the mod reads a v10+ field only if the host's struct
    // reaches past it (HostHas in mod/Mod.cpp), so a later host that appends more stays readable and
    // an earlier v10 build can't be over-read.
    std::uint32_t servicesSize = 0;
    // setSupportGrip's flags also take gamepad::kFlagRightGripHolds and the RB source
    // (gamepad::kRbSourceMask): a host older than v10 ignores them, so the mod mustn't make the right
    // grip "hold the gun" there (RB would stay on it).
    // A pulse at a frequency (Hz; 0 = the runtime's choice), like hapticPulse.
    void (*hapticPulseHz)(int hand, float seconds, float amplitude, float frequencyHz) = nullptr;
    // A continuous vibration at `amplitude` (0 stops it) and `frequencyHz`, for `seconds` from now
    // (at most 0.5): the mod asks again each tick to keep it going, so it stops by itself within that
    // if the mod stalls or unloads. Pulses interrupt it and it resumes after them (core/vr/Haptics).
    void (*hapticContinuous)(int hand, float amplitude, float frequencyHz, float seconds) = nullptr;
    // The head's height above the floor (core/vr/Floor.hpp), the latest frame's; the mod reads it only
    // if floorStateSize matches its own sizeof(vr::floor::State).
    std::uint32_t floorStateSize = 0;
    void (*floor)(vr::floor::State* out) = nullptr;

    // Version 11: the squad weapon menu (game/squad_weapons, docs/squad-weapons-design.md). Our drawn menu was removed on
    // 2026-11-18 (the owner: the left trigger is only ever the game's own wheel); its two fields stay as retired slots so
    // the later fields keep their offsets: the host serves 0 and nullptr, and the mod reads neither. (Its pad flag, bit 6
    // of setSupportGrip's flags, is retired too: never reuse it.)
    std::uint32_t retiredSquadMenuSize = 0;
    void (*retiredSetSquadMenu)(void const* view) = nullptr;
    // The pad mapping's left grip (gamepad::LeftGripReport): the count of squeezes that began away from
    // the gun's foregrip (not the support grip) shifted up one bit, and in bit 0 whether the current
    // squeeze is one. Squeezes while Halcyon's menu is open aren't counted.
    std::uint32_t (*leftGripAway)() = nullptr;

    // Version 12: the game's own weapon wheel at the hand ([Squad] style = native,
    // docs/squad-weapons-design.md "Native wheel").
    // setSupportGrip's flags also take gamepad::kFlagNativeWheel, kFlagWheelPressA and the wheel stick
    // (kWheelStickMask): while the flag is set the left grip holds the game's wheel open, one stick steers
    // it, A queues (plus the mod's own A), the rest is kept from the game until released.
    // The wheel panel's settings (core/vr/SquadMenu.hpp, squad_menu::wheel::Panel), each tick: while the
    // game's weapon or power wheel is up, the host shows its part of the UI on a panel of its own at a hand
    // (cut out of the HUD panel). The mod calls it only if wheelPanelSize matches its sizeof(Panel).
    std::uint32_t wheelPanelSize = 0;
    void (*setWheelPanel)(vr::squad_menu::wheel::Panel const* panel) = nullptr;

    // Version 13: gun sights (core/vr/Sights.hpp, game/sights, research/21).
    // The sight on the held gun, each tick (kind None: no sight): the host draws a red dot or holographic
    // reticle to the eye looking through it, or a scope's magnified picture at its eyepiece. The mod calls
    // it only if sightSize matches its own sizeof(vr::sights::Sight).
    std::uint32_t sightSize = 0;
    void (*setSight)(vr::sights::Sight const* sight) = nullptr;
    // What the host showed in its latest frame (vr::sights::View bits: which eye looks through the sight,
    // whether a scope's picture is up); 0 when nothing or stale. The mod's aimed fire for scoped shots.
    std::uint32_t (*sightView)() = nullptr;

    // Version 14: physical melee and grenades (game/throwables, research/20). No new fields:
    // setSupportGrip's flags also take gamepad::kFlagNoMeleeButton and kFlagNoGrenadeButton (B and X
    // kept from the game on foot); a v13 or older host ignores them, so the buttons stay.
    // Since 2026-11-07 kFlagHandPowerWheel reserves X (including legacy RB remaps) while the hand wheel
    // is enabled on foot, independently of kFlagPowerWheel, which owns the left controls only while OPEN.

    // Version 15: the guided calibration (plugin/Calibration, game/body_calibration, research/25).
    // The host's state (core/vr/Calibration.hpp, vr::calibration::HostState), each tick: kCalibrating while the
    // sequence runs (the mod stands down: no holsters, grenades, melee, squad trigger, support grip or physical
    // crouch; the host also publishes the controllers hidden then, so an older mod stands down too), the current
    // controller type's [Calibration.<key>] section key, and a count of saves (re-read [Calibration] when it
    // changes). The mod calls it only if calibrationStateSize matches its own sizeof(HostState).
    std::uint32_t calibrationStateSize = 0;
    void (*calibration)(vr::calibration::HostState* out) = nullptr;

    // Version 16: our VR main menu (plugin/MainMenu, research/28). kMainMenuOpen while it's open (the host also
    // publishes the controllers hidden then, as during the calibration, so an older mod stands down too), plus
    // kMainMenuPause when the player wants the game paused meanwhile ([Menu] pause): the mod pauses it the way the
    // game's own weapon wheel does (WorldInfo.PauseGame), on foot or in the Mako, and unpauses it when the menu closes.
    // Any thread.
    std::uint32_t (*mainMenu)() = nullptr;

    // Version 17: comfort (game/comfort, plugin/Vignette, research/31).
    // setSupportGrip's flags also take gamepad::kFlagModTurns (the game sees no right-stick X from the motion
    // controllers: the mod turns the player itself, snap or smooth) and gamepad::kFlagHandWalk (the motion controllers'
    // left stick is turned so its forward is the left controller's yaw). A v16 or older host ignores them, so the mod
    // leaves turning to the game there.
    // The comfort vignette, each tick: how dark the view's edges should be now (0 none .. 1 black); the host fades
    // toward it over 0.15 s and draws it as a head-locked layer. Forgotten (faded out) when not called for 250 ms.
    // Any thread.
    void (*setVignette)(float amount) = nullptr;

    // Version 18: crash breadcrumbs (plugin/CrashBreadcrumbs, research/36). Any thread, a few stores each; the host
    // writes them out (with its last ProcessEvent dispatches) if the process crashes.
    // After the mod writes engine memory: a tag (a string literal: its text is copied, its pointer only compared), the
    // address, how many bytes, and the first 8 of them (core/WriteJournal.hpp). Repeats of a recent tag and address fold
    // into one entry.
    void (*recordWrite)(char const* tag, void const* address, std::uint32_t size, std::uint64_t value) = nullptr;
    // Around each of the mod's CallFunction post-handlers (engine/CallFunction): begin returns the token for end.
    std::uint64_t (*beginScriptCall)(ue3::Function* function, ue3::Object* object) = nullptr;
    void (*endScriptCall)(std::uint64_t token) = nullptr;

    // Version 19: our main menu's Game menu and Holster buttons (research/28 "The game's menus", game/GameMenuRequest).
    // The request the menu's last button press left (vr::game_menu::Action: 0 none, 1 the game's pause menu, 2 holster),
    // cleared by the call; the mod polls it each game tick and calls the game's own function on the game thread (the
    // active game mode's ShowMenuGui, SFXGameModeDefault.TryHolster) once the menu's pause is lifted. Any thread. A v18
    // or older host has no such buttons' request to give (its menu pressed Start or Back on the pad itself).
    std::uint32_t (*takeGameMenuRequest)() = nullptr;

    // Version 20: the scope's real zoomed render (game/ScopeCapture, plugin/ScopeCaptureSource, research/39).
    // The mod's scene capture, each tick (core/vr/ScopeCapture.hpp, vr::scope_capture::Capture: its render target's
    // FTextureResource, size, format and the pose it renders from): while it's kCapturing and fresh, the host's scope
    // picture samples it instead of the other eye's copy. The mod calls it only if scopeCaptureSize matches its own
    // sizeof(Capture); with a v19 or older host it never spawns a capture. Any thread.
    std::uint32_t scopeCaptureSize = 0;
    void (*setScopeCapture)(vr::scope_capture::Capture const* capture) = nullptr;

    // Version 21: the interaction prompt at the object (game/Interact, plugin/HalcyonOverlays, research/40).
    // The mod's label each tick (core/vr/InteractLabel.hpp, vr::interact::Label: whether to show it, where the selected
    // object is in tracking space, its size, the HUD band by hand): while it's visible and fresh the host cuts the
    // game's target status widget out of the HUD panel and shows it at the object. The mod calls it only if
    // interactLabelSize matches its own sizeof(Label). Any thread.
    std::uint32_t interactLabelSize = 0;
    void (*setInteractLabel)(vr::interact::Label const* label) = nullptr;

    // Version 22: HUD pieces on the body (game/HudPieces, plugin/HalcyonOverlays, research/41). The mod's pieces each
    // tick (core/vr/HudPieces.hpp, vr::hud_pieces::Pieces: whether a gun is drawn on foot and where its weapon panel
    // goes in tracking space): while fresh and visible the host cuts the game's weapon panel out of the HUD panel and
    // shows it on the gun. The wrist piece (the player's status at the left grip) needs nothing from the mod. The mod
    // calls it only if hudPiecesSize matches its own sizeof(Pieces). Any thread.
    std::uint32_t hudPiecesSize = 0;
    void (*setHudPieces)(vr::hud_pieces::Pieces const* pieces) = nullptr;

    // Version 23: physical Mako controls (game/MakoControls, plugin/HalcyonOverlays, research/46). The lever and the stick
    // to draw, each tick (core/vr/MakoControls.hpp, vr::mako_controls::View: where they sit in tracking space, the lever's
    // position, the steering, a hand in reach or holding); null forgets them. setSupportGrip's flags also take
    // gamepad::kFlagMakoDrive, kFlagMakoLever and kFlagMakoStick; a v22 or older host ignores them, so the mod stands the
    // controls down there. The mod publishes only if makoControlsSize matches its own sizeof(View). Any thread.
    std::uint32_t makoControlsSize = 0;
    void (*setMakoControls)(vr::mako_controls::View const* view) = nullptr;

    // Version 24: the spectator camera (game/Spectator, plugin/Spectator, research/49). The mod's scene capture each tick
    // (core/vr/Spectator.hpp, vr::spectator::Frame: its render target's FTextureResource, size, format, the camera's pose and
    // field): while it's kCapturing and fresh, the host composites the frame's quad layers over it and shows it in the
    // desktop window instead of Halcyon's mirror. Null forgets it. The mod publishes only if spectatorSize matches its own
    // sizeof(Frame); with a v23 or older host it never spawns the capture. Any thread.
    std::uint32_t spectatorSize = 0;
    void (*setSpectator)(vr::spectator::Frame const* frame) = nullptr;

    // Version 25: the galaxy map as a hologram (game/GalaxyMap, research/51). While the game is in its galaxy mode the mod
    // publishes the units per metre that show the map's centre `distanceM` ahead (core/vr/GalaxyMap.hpp, vr::galaxy_map::View);
    // while it's active and fresh, Halcyon's galaxy branch renders the map in stereo at that scale instead of on its flat
    // panel, and the game pointer points the game's mouse at it. Null forgets it. The mod publishes only if galaxyMapSize
    // matches its sizeof(View). Any thread.
    std::uint32_t galaxyMapSize = 0;
    void (*setGalaxyMap)(vr::galaxy_map::View const* view) = nullptr;

    // Version 26: the galaxy map as a hologram we draw (research/51 section 8; core/vr/GalaxyHologram). The mod sends the open
    // map's level each tick (its selectable objects, the selection, the game camera, the table's settings); the host draws it on
    // a table in front of the player and posts a pick (an object's id) when a controller points at one and its trigger goes
    // down; the mod takes it (true and the id) and makes the game select and open that object. Null forgets the scene. The mod
    // sends only if galaxyHologramSize matches its sizeof(Scene). Any thread.
    std::uint32_t galaxyHologramSize = 0;
    void (*setGalaxyHologram)(vr::galaxy_holo::Scene const* scene) = nullptr;
    bool (*takeGalaxyPick)(std::uint32_t* id) = nullptr;

    // Version 27: the game's full-screen screens in the room (game/WorldUi, research/53; core/vr/WorldUi). While one of ours
    // is up in the game's GUI mode (the shop, the inventory...), the mod sends which one, what it belongs to (the vendor's
    // shop actor, in tracking space) and the [WorldUi] settings each tick; while it's active and fresh, Halcyon renders the
    // world in stereo as on foot and the host shows the game's UI on a panel standing in the room, the game pointer on it.
    // Null forgets it. The mod sends only if worldUiSize matches its sizeof(State). Any thread.
    std::uint32_t worldUiSize = 0;
    void (*setWorldUi)(vr::world_ui::State const* state) = nullptr;

    // Version 28: the power wheel at the left hand (game/PowerWheel, plugin/PowerWheel, research/55; core/vr/PowerWheel). While
    // it's open the mod sends what to draw each tick (the player's powers, the pick, where it stands in tracking space, the
    // hand's offset) and once with open = 0 when it closes; the host draws it while it's open and fresh (250 ms). Null forgets
    // it. setSupportGrip's flags also take gamepad::kFlagPowerWheel (the left hand's controls kept from the game while it's
    // open); a v27 or older host ignores it, and the mod then keeps the wheel closed. The mod sends only if powerWheelSize
    // matches its sizeof(View). Any thread.
    std::uint32_t powerWheelSize = 0;
    void (*setPowerWheel)(vr::power_wheel::View const* view) = nullptr;

    // Version 29: the power lock's marker (game/PowerWheel's lock and push, research/55 section 4; core/vr/PowerWheel's
    // LockView). Each tick the mod sends where the hostile the left hand's ray has locked stands (its chest, tracking space; or
    // where a place power would land), the equipped power's icon and readiness; the host draws brackets there while it's active
    // and fresh (250 ms), facing the eyes, a constant angular size. Null forgets it. The lock and the push work without it (no
    // marker). The mod sends only if powerLockSize matches its sizeof(LockView). Any thread.
    std::uint32_t powerLockSize = 0;
    void (*setPowerLock)(vr::power_wheel::LockView const* view) = nullptr;

    // Version 30: the game pointer's input as the game's own GUI events (research/57 section 6, core/vr/GuiEvents). While the
    // pointer (a fingertip or a ray) is on one of the game's menus (a flat menu or a game screen in the room or on the wrist; not
    // the galaxy map) the host answers GetCursorPos with its point and queues BIOGUI events (6 the mouse's motion, 50/52 the left
    // button and its release, 28/29 the wheel); the mod takes up to `capacity` each tick (the number taken, oldest first) and
    // calls SFXGameModeBase.GuiKey for them on the active game mode: exact, at once, no real input. A host whose events nobody
    // took for a second gives the game real input instead (SendInput). Any thread.
    std::uint32_t (*takeGuiEvents)(std::uint8_t* events, std::uint32_t capacity) = nullptr;

    // Version 31: voice orders (research/54; plugin/Voice over MEVR-Voice.dll, game/Voice; core/vr/Voice.hpp). The host owns
    // the microphone and the recognizer; the mod's radio gesture tells it to listen (setVoiceListen; the host also listens
    // while [Voice] key is held), takes the transcript's lines as they update (takeVoiceLine: partials while the player speaks,
    // the final one after the release) and parses and dispatches them; voiceState says whether the recognizer is loaded,
    // listening, the microphone's level and the device; setVoiceKeyterms biases the recognizer toward the squadmates' and
    // powers' names; voiceCommand is the developer channel ("wav <path>", "listen <s>", "keyterms <a,b>", "stop"). The mod
    // uses them only if the sizes match its sizeof(Line) / sizeof(State). Any thread.
    std::uint32_t voiceLineSize = 0;
    std::uint32_t voiceStateSize = 0;
    void (*setVoiceListen)(int on) = nullptr;
    bool (*takeVoiceLine)(vr::voice::Line* out) = nullptr;
    void (*voiceState)(vr::voice::State* out) = nullptr;
    void (*setVoiceKeyterms)(char const* terms) = nullptr;
    void (*voiceCommand)(char const* line) = nullptr;
    // The model tier (plugin/VoiceModel, core/voice/Llm; still v31): what the rules leave open goes to a small language model
    // under a per-scene grammar. The mod asks with the prompt's prefix (the rules and the roster, cached by the host), the
    // scene block ending in the answer's cue, and the GBNF grammar (core/voice/Grammar); the id comes back (0: no model), a
    // newer request replaces one not yet answered; the answer (action lines, "none", or empty on an error) is taken once, with
    // the time it took. Any thread.
    std::uint32_t (*askVoiceModel)(char const* prefix, char const* rest, char const* gbnf) = nullptr;
    bool (*takeVoiceModelAnswer)(std::uint32_t* id, char* text, std::uint32_t capacity, std::uint32_t* ms) = nullptr;

    // Version 32: squad placement by an arc (game/SquadPlace, core/vr/SquadPlace's View; 2026-11-05). While the right B is held on
    // foot the mod sends the arc from the right hand each tick (its points in tracking space, where it lands, on floor or not,
    // "on me", who it's for) and once with active = 0 when it ends; the host draws it in a projection layer of its own while
    // active and fresh (250 ms; plugin/SquadPlaceDraw). Null forgets it. The order itself is the mod's; without a v32 host it
    // still works, undrawn. The mod sends only if squadPlaceSize matches its sizeof(View). Any thread.
    std::uint32_t squadPlaceSize = 0;
    void (*setSquadPlace)(vr::squad_place::View const* view) = nullptr;

    // Version 33: conversations in the world, first person (game/ConversationWorld, core/vr/ConversationWorld's State,
    // research/59; 2026-11-06). While a conversation (game mode 5) is shown in the world ([Cinematics] conversations = world) the
    // mod sends each tick the view held at Shepard's (the POV's addresses, as the world screens do), where the speaker's subtitle
    // goes and whether the dialogue wheel is up; null when it ends. While active and fresh the host shows the conversation as on
    // foot (head tracked, both eyes, no 3D screen), swaps the held view into the main view's CalcSceneView, and cuts the
    // conversation movie's subtitle and wheel out of the HUD panel (plugin/ConversationWorld). The mod sends only if
    // conversationWorldSize matches its sizeof(State). Any thread.
    std::uint32_t conversationWorldSize = 0;
    void (*setConversationWorld)(vr::conversation_world::State const* state) = nullptr;
    // Version 34: explicit menu request provenance and bounded world-UI opening permission (research/57).
    // Request value: core/vr/GameMenuRequest Encode; the old v19 callback keeps returning a bare Action.
    std::uint32_t (*takeGameUiRequest)() = nullptr;
    // Game thread, immediately before Show*Gui. screen = 0 cancels that request (request = 0 cancels all).
    void (*reserveWorldUi)(std::uint32_t request, std::uint32_t screen, std::uint32_t origin) = nullptr;
    void (*logWorldUiStats)() = nullptr;  // existing game-thread heartbeat
    // Version 35: hand-reticle suppression, fresh only while XR gameplay frames run.
    bool (*hideScreenReticle)() = nullptr;
    // Version 36: floor lock's game-thread cylinder/camera sample; host_view::State also appended.
    // Host and mod must deploy together (viewStateSize and floorLockSampleSize are checked).
    // PawnSample also carries seated play + its standing reference (2026-11-07); the size gate rejects older payloads.
    std::uint32_t floorLockSampleSize = 0;
    void (*setFloorLockSample)(vr::floor_lock::PawnSample const* sample) = nullptr;
    // Version 37: native blur guard is installed and has seen no unknown proxies. Any thread.
    // False (or an older host) retains the mod's menu-return settings workaround.
    bool (*motionBlurProtected)() = nullptr;
    // Version 38: volatile camera diagnostics for calibration. No settings-file write; any thread.
    void (*publishCameraOffset)(double forward, double right, double up) = nullptr;
    // Version 39: Thespian mode's panel (research/70 section 8 step 5): the reply rows, the lit words and the microphone's
    // mark, each game tick while a dialogue wheel is spoken (shown = 0 once after). Host and mod deploy together (the size).
    std::uint32_t thespianPanelSize = 0;
    void (*setThespian)(vr::thespian::Panel const* panel) = nullptr;
    // Version 40: traversal's cue and blink (core/vr/Traversal's Cue, research/le2-traversal.md; 2026-11-14): while the game admits a vault
    // or climb from where the player stands the mod sends each tick where its label goes (tracking space), and while a move runs the
    // blink's darkness; the host draws them (plugin/TraversalCue; LE2's host only so far). Stale after 300 ms. The mod sends only if
    // traversalCueSize matches its sizeof(Cue). Any thread.
    std::uint32_t traversalCueSize = 0;
    void (*setTraversal)(vr::traversal::Cue const* cue) = nullptr;

    // v41: native traversal's authored-yaw cancellation. The game may apply camera correction only
    // after the matching host accepts this exact publication. Null explicitly clears it. A missing
    // callback or mismatched size leaves the native view unchanged; cue support alone is insufficient.
    std::uint32_t traversalPresentationSize = 0;
    bool (*setTraversalPresentation)(vr::traversal::Presentation const* presentation) = nullptr;

    // v42: fresh spoken-reply input admission from the presentation owner. True also
    // covers missing/stale tracking or context; it does not mean the main menu is open.
    // Any thread. LE3 requires this capability before accepting a spoken selection.
    bool (*thespianInputBlocked)() = nullptr;

    // v43: the frame's second eye is a replay of the first eye's recorded draws (plugin/RenderLevers: sharePass 2, 3 or
    // 5 on a game whose table and renderer have the lever). The replay's workarounds ask this instead of reading the
    // file themselves (game/SystemSettings' LightEnvironmentShadows rule: the sequels have no replay, whatever their
    // file says). False on a host without a replay. Any thread.
    bool (*secondEyeIsReplay)() = nullptr;

    // v44: what our menu's game entries can do now (core/vr/GameMenuRequest's Offers bits; research/28 "Leave"): the mod says it
    // each game tick, the host shows such an entry only while the word is under a second old. kOfferLeave: the level's own way
    // out (SFXGameModeBase.LeaveWorld) would act here (ME2 and ME3: on foot, out of combat, an armed SFXSeqEvt_LeaveWorld
    // loaded). An older mod never says it and an older host has no field: the entry stays hidden, no deploy-together rule.
    // Any thread.
    void (*setGameMenuOffers)(std::uint32_t offers) = nullptr;

    // v45: the power VFX's dash (core/vr/VfxDash's DashEvent; research/86 section 9.7, T59). While the player's Biotic Charge
    // runs the mod sends each game tick its clock, where it starts and lands and the player's arms (tracking space); once with
    // active = 0 when it ends. The host draws the kit into each eye while the event is under 250 ms old, running its clock on
    // between ticks. The mod sends only if vfxSize matches its sizeof(DashEvent). Null forgets it. Any thread.
    std::uint32_t vfxSize = 0;
    void (*setVfx)(vr::vfx::DashEvent const* event) = nullptr;

    // v46: the biotic hand (core/vr/VfxDash's HandEvent; research/88 section 7): with the Biotics tile equipped the mod sends
    // each game tick the left hand's glow, flare and the wrist's ring (biotics::StepLook) and where the hand is drawn (tracking
    // space); the host draws it into each eye with the dash's renderer while under 250 ms old. The mod sends only if
    // vfxHandSize matches its sizeof(HandEvent). Null forgets it. Any thread.
    std::uint32_t vfxHandSize = 0;
    void (*setVfxHand)(vr::vfx::HandEvent const* hand) = nullptr;

    // v47: both eyes' fields as the last frame submitted them (XrFovf: left eye, right eye; core/vr/Spectator NoteEyeFovs), for
    // the streamer view's full field ([Spectator] fovDeg = auto, 2026-11-23). False while none is known (no frame in 2 s). Any
    // thread.
    bool (*eyeFovs)(XrFovf* leftRight) = nullptr;

    // v48: the power VFX's bolt (core/vr/VfxBolt's Event; research/86 section 10.7, T59): while a bolt power the player cast runs
    // (Throw, Pull, Warp; Lift, Singularity, Lash and Flare as their nearest kind) the mod sends each game tick its clock, the drawn
    // left palm, the game's projectile when it is seen and the target (tracking space); once with active = 0 when it ends. The host
    // keeps two by serial and draws them into each eye with the dash's renderer while under 250 ms old. The mod sends only if
    // vfxBoltSize matches its sizeof(bolt::Event). Null forgets them. Any thread.
    std::uint32_t vfxBoltSize = 0;
    void (*setVfxBolt)(vr::vfx::bolt::Event const* event) = nullptr;

    // v49: the gun in either hand (core/vr/Handedness, game/GunHand; research/89): each game tick the mod says whether the gun is
    // in the player's left hand. While that wish is fresh (handedness::kWishFreshMs) the host publishes the controllers in role
    // order (the gun hand as `right`, the sticks and the menu button on their own controllers, State::gunInLeft set), and the
    // mod's vibrations for a role go to that role's controller. Any thread.
    void (*setGunHand)(int gunInLeft) = nullptr;

    // v50: the LE2 Skycar's chassis and moving steering grips, sampled on the game thread.
    bool (*readSkycarSeat)(vr::skycar_seat::Frame*) = nullptr;

    // v51: the squad's power wheel at the right hand (core/vr/SquadPowerWheel's View; game/SquadPowerWheel, the owner 2026-12-01):
    // while it's open the mod sends it each game tick (the squadmates' powers down its two sides, the lit one, where it stands);
    // the host draws it with the power wheel's look on squad placement's canvas, and says closed once it's 250 ms old. The mod
    // sends only if squadPowerWheelSize matches its sizeof(View). Any thread.
    std::uint32_t squadPowerWheelSize = 0;
    void (*setSquadPowerWheel)(vr::squad_power_wheel::View const* view) = nullptr;

    // v52: the biotic arm's shell (core/vr/VfxDash's ArmShellHeader and ShellPoint; research/106 sections 9 and 10): while the probe
    // draws it with our renderer (`mevr armfx shell on ... vfx|skin`) the mod sends each game tick the shell posed on the drawn body
    // (points, outward normals, parts, places along the arm; then the plate lines' vertices; tracking space) and what to draw of it
    // (the fit check's dots or the biotic skin's layers); the host draws it into each eye with the dash's renderer while under
    // 250 ms old. The mod sends only if armShellPointSize matches its sizeof(ShellPoint) (the header carries its own size). Null or
    // no points forgets it. Any thread.
    std::uint32_t armShellPointSize = 0;
    void (*setArmShell)(vr::vfx::ArmShellHeader const* header, vr::vfx::ShellPoint const* points, std::uint32_t count) = nullptr;

    // v53: triangles of an engine mesh hidden through its D3D11 index buffer (plugin/IndexEdit; game/SkycarHide, research/130).
    // findIndexBuffer: from the first call on, the host watches the buffers the game creates for an index buffer of `byteWidth`
    // bytes whose initial bytes hash (FNV-1a 64) to `hash`, and returns the newest one met so far (an ID3D11Buffer*, AddRef'd: the
    // caller releases it), else null. Call it early (before the level that loads the mesh) and again when the mesh is wanted.
    // editIndexBuffer: the host does it on the render thread before its next Present (the device is single-threaded: never from
    // the game thread): it writes the original (the creation bytes of a found buffer, else a read-back) with the listed triangles
    // collapsed; no triangles (count 0) puts the original back. `indexSize` is 2 or 4. False if refused (an immutable buffer, not
    // an index buffer). Any thread.
    void* (*findIndexBuffer)(std::uint32_t byteWidth, std::uint64_t hash) = nullptr;
    bool (*editIndexBuffer)(void* buffer, std::uint32_t indexSize, std::uint32_t const* triangles, std::uint32_t count) = nullptr;

    // v54: an engine mesh's faces drawn by a mesh of ours (plugin/IndexEdit; game/SkycarRestyle, research/130 5g).
    // copyVertexBuffer: from the first call on, the host watches for a vertex buffer of `byteWidth` bytes whose initial bytes
    // hash (FNV-1a 64) to `hash`, and copies the newest one's creation bytes into `out` (`byteWidth` bytes; an index buffer
    // findIndexBuffer watches is served too); false while none was met. Call it early, before the level that loads the mesh.
    // armVertexFill: from now on a vertex buffer the game creates whose last `count` records of `stride` bytes each begin with
    // `match`'s `prefix` bytes is created with those replaced by `replace`'s (count * prefix bytes each; the host copies them).
    // The same match armed again updates its replacement. Returns an id, 0 if refused (four armed). vertexFillsDone: how many
    // buffers fill `id` changed. Any thread.
    bool (*copyVertexBuffer)(std::uint32_t byteWidth, std::uint64_t hash, void* out) = nullptr;
    int (*armVertexFill)(std::uint32_t stride, std::uint32_t prefix, std::uint32_t count, void const* match, void const* replace) = nullptr;
    unsigned (*vertexFillsDone)(int id) = nullptr;
    // v55: only the live taxi whose cockpit the mod has attached. Zero on detach.
    void (*setSkycarTaxi)(std::uintptr_t) = nullptr;
    // v56: the local chase provides its own CarControl emitter.
    void (*setSkycarCinematicMenu)(bool) = nullptr;

    // v57: planar reflection captures blanked by [Performance] planarReflections = 0 (game/CaptureHold -> plugin/UiWorldFigure,
    // plugin/RenderLevers): the host skips their Umbra camera query and scene render after clearing their D3D11 texture to black.
    // The mod calls it only if blankedCaptureSize matches its sizeof(BlankedTarget). Null or count 0 clears the list. Any thread.
    std::uint32_t blankedCaptureSize = 0;
    void (*setBlankedCaptures)(vr::scene_capture::BlankedTarget const* list, std::uint32_t count) = nullptr;

    // v58: 64-bit seqlock pad policy (core/vr/PadPolicy.hpp), widening v7 setSupportGrip's exhausted 32-bit flags.
    // The mod calls it when padPolicySize matches sizeof(Policy), falling back to v7 setSupportGrip on older hosts. Any thread.
    std::uint32_t padPolicySize = 0;
    void (*setPadPolicy)(vr::pad_policy::Policy const* policy) = nullptr;

    // v59: no new member. v52's setArmShell takes the ArmShellHeader with the badges' gestures (core/vr/VfxDash's
    // ArmShellHeader::gesture, the marks beside them; the owner, 2026-12-20) as well as v58's size (vr::vfx::kArmShellHeaderV2,
    // no marks); the mod sends an older host v58's size.
};

using PadPolicyPublish = void (*)(vr::pad_policy::Policy const*);
inline auto PadPolicyPublisher(HostServices const* host) -> PadPolicyPublish {
    return host != nullptr && host->version >= 58 &&
        host->servicesSize >= offsetof(HostServices, setPadPolicy) + sizeof(HostServices::setPadPolicy)
        ? host->setPadPolicy : nullptr;
}

using BlankedCapturesPublish = void (*)(vr::scene_capture::BlankedTarget const*, std::uint32_t);
// The host's v57 blanked-capture publisher, or null from an older host (CaptureHold then keeps its BlackLook fallback only).
inline auto BlankedCapturesPublisher(HostServices const* host) -> BlankedCapturesPublish {
    return host != nullptr && host->version >= 57 &&
        host->servicesSize >= offsetof(HostServices, setBlankedCaptures) + sizeof(HostServices::setBlankedCaptures)
        ? host->setBlankedCaptures : nullptr;
}

using ArmShellPublish = void (*)(vr::vfx::ArmShellHeader const*, vr::vfx::ShellPoint const*, std::uint32_t);
// The host's v52 arm shell publisher, or null from an older host (the probe then draws the game's debug lines only).
inline auto ArmShellPublisher(HostServices const* host) -> ArmShellPublish {
    return host != nullptr && host->version >= 52 &&
        host->servicesSize >= offsetof(HostServices, setArmShell) + sizeof(HostServices::setArmShell)
        ? host->setArmShell : nullptr;
}

// The host's v51 squad power wheel, or null from an older host (the wheel then works undrawn).
inline auto SquadPowerWheelPublisher(HostServices const* host) -> void (*)(vr::squad_power_wheel::View const*) {
    return host != nullptr && host->version >= 51 &&
        host->servicesSize >= offsetof(HostServices, setSquadPowerWheel) + sizeof(HostServices::setSquadPowerWheel)
        ? host->setSquadPowerWheel : nullptr;
}

// The host's v49 gun hand, or null from an older host (the gun then stays in the right hand).
inline auto GunHandPublisher(HostServices const* host) -> void (*)(int) {
    return host != nullptr && host->version >= 49 &&
        host->servicesSize >= offsetof(HostServices, setGunHand) + sizeof(HostServices::setGunHand)
        ? host->setGunHand : nullptr;
}

// The host's v47 eye fields, or null from an older host (the streamer view then renders at [Spectator] fovDeg).
inline auto EyeFovsService(HostServices const* host) -> bool (*)(XrFovf*) {
    return host != nullptr && host->version >= 47 &&
        host->servicesSize >= offsetof(HostServices, eyeFovs) + sizeof(HostServices::eyeFovs)
        ? host->eyeFovs : nullptr;
}

// The host's v48 bolt publisher, or null from an older host (the casts then show only the game's own effects).
inline auto VfxBoltPublisher(HostServices const* host) -> void (*)(vr::vfx::bolt::Event const*) {
    return host != nullptr && host->version >= 48 &&
        host->servicesSize >= offsetof(HostServices, setVfxBolt) + sizeof(HostServices::setVfxBolt)
        ? host->setVfxBolt : nullptr;
}

// The host's v45 dash publisher, or null from an older host (the dash then shows only the game's own effects).
inline auto VfxPublisher(HostServices const* host) -> void (*)(vr::vfx::DashEvent const*) {
    return host != nullptr && host->version >= 45 &&
        host->servicesSize >= offsetof(HostServices, setVfx) + sizeof(HostServices::setVfx)
        ? host->setVfx : nullptr;
}

// The host's v46 biotic hand publisher, or null from an older host (no glow, no ring: the gestures still cast).
inline auto VfxHandPublisher(HostServices const* host) -> void (*)(vr::vfx::HandEvent const*) {
    return host != nullptr && host->version >= 46 &&
        host->servicesSize >= offsetof(HostServices, setVfxHand) + sizeof(HostServices::setVfxHand)
        ? host->setVfxHand : nullptr;
}

// The host's v44 offer publisher, or null from an older host.
inline auto GameMenuOffersPublisher(HostServices const* host) -> void (*)(std::uint32_t) {
    return host != nullptr && host->version >= 44 &&
        host->servicesSize >= offsetof(HostServices, setGameMenuOffers) + sizeof(HostServices::setGameMenuOffers)
        ? host->setGameMenuOffers : nullptr;
}

// The host's answer, or nothing from a host older than v43 (the caller then keeps the rule it had before the service).
inline std::optional<bool> SecondEyeIsReplay(HostServices const* host) {
    if (host == nullptr || host->version < 43 ||
        host->servicesSize < offsetof(HostServices, secondEyeIsReplay) + sizeof(HostServices::secondEyeIsReplay)) {
        return std::nullopt;
    }
    return host->secondEyeIsReplay != nullptr && host->secondEyeIsReplay();
}

inline bool HostBlocksThespian(HostServices const* host) {
    return host == nullptr || host->version < 42 ||
        host->servicesSize < offsetof(HostServices, thespianInputBlocked) + sizeof(HostServices::thespianInputBlocked) ||
        host->thespianInputBlocked == nullptr || host->thespianInputBlocked();
}

inline auto CameraOffsetPublisher(HostServices const* host) -> void (*)(double, double, double) {
    return host != nullptr && host->version >= 38 &&
        host->servicesSize >= offsetof(HostServices, publishCameraOffset) + sizeof(HostServices::publishCameraOffset)
        ? host->publishCameraOffset : nullptr;
}

inline bool HasMotionBlurProtection(HostServices const* host) {
    return host != nullptr && host->version >= 37 &&
        host->servicesSize >= offsetof(HostServices, motionBlurProtected) + sizeof(HostServices::motionBlurProtected) &&
        host->motionBlurProtected != nullptr && host->motionBlurProtected();
}

} // namespace mevr

#if defined(MEVR_MOD_DLL)
#define MEVR_MOD_API extern "C" __declspec(dllexport)
#else
#define MEVR_MOD_API extern "C"
#endif

// Installs the mod's hooks, through the loader's SPI interface (null: the mod's own MinHook; core/Hook). Returning
// false means the mod stays inactive.
MEVR_MOD_API bool MevrModStartup(mevr::loader::spi::Interface* spi, mevr::HostServices const* host);
// Called by the host every UGameEngine::Tick, after the engine's own tick.
MEVR_MOD_API void MevrModTick(float deltaSeconds);
// Render thread, before each IDXGISwapChain::Present. The host guarantees this isn't running
// when MevrModShutdown is called.
MEVR_MOD_API void MevrModOnPresent(IDXGISwapChain* swapChain);
// Optional export for newer hot-reload hosts. Game-thread preflight, before callbacks or
// runtime are detached: false defers teardown while the current generation keeps ticking.
// Success is tentative: if teardown does not follow, normal ticks must remain usable.
// Process exit bypasses this preflight. Older modules without the export retain their ABI.
MEVR_MOD_API bool MevrModPrepareUnload();
// Removes every hook the mod installed and releases its XR/D3D resources. The host calls this
// before unloading the DLL; whatever couldn't be made safe to unload is reported through
// HostServices::keepLoaded, and the host then keeps the DLL loaded.
MEVR_MOD_API void MevrModShutdown();

using MevrModStartupFn = decltype(&MevrModStartup);
using MevrModTickFn = decltype(&MevrModTick);
using MevrModOnPresentFn = decltype(&MevrModOnPresent);
using MevrModShutdownFn = decltype(&MevrModShutdown);
using MevrModPrepareUnloadFn = decltype(&MevrModPrepareUnload);
