// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/GameMenuRequest.hpp"

#include <openxr/openxr.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The game's full-screen screens in the room (research/53). LE1's screens are Scaleform movies the game opens in its GUI mode
// (EGameModes 7), each a tag in its GUI library (BioSFManager.HandlerLibrary: "shop", "Inventory", "Loot"...); the open ones are
// SFXGameModeGUI.StackedGuis, top last. Halcyon shows mode 7 on its flat panel, the world gone. Instead, while one of these
// screens is up the mod (game/WorldUi) publishes which one and what it belongs to (the vendor's shop actor...), the host keeps
// the world in stereo as on foot (Halcyon's live-world-GUI branch) and shows the game's own UI on a panel standing in the room
// where it opened, between the player and that thing, its dark parts see-through like a hologram; a controller's ray on it is
// the game's mouse. This file: the shared, engine-agnostic part (unit-tested, tests/Main.cpp TestWorldUi).
namespace mevr::vr::world_ui {

// The screens we put in the room, by their library tag. None: a tag we leave to Halcyon (the front end: the main menu, character
// creation, credits, splash, intro text; the HUD's own movies; the galaxy map's, which has its own, research/51).
enum class Screen : std::uint8_t {
    None = 0,
    Shop,
    Loot,
    Inventory,
    XMods,
    CharacterRecord,
    Specialization,
    Journal,
    Codex,
    Map,
    PartySelect,
    MenuBrowser,
    Options,
    Save,
    Load,
    MessageBox,
    Achievement,
    AdditionalContent,
    SkillGame,   // the bypass minigame (game mode 10)
    DesignerUI,  // designer minigames over the world (Quasar, the Hanoi puzzle, the laser, the toxin cure, the bomb disarm)
    GameOver,
    // ME3's own (FromMe3Tag; ME1 and ME2 never name them): the War Terminal's War Assets (the War Room's console, research/
    // le3-native-gui.md "The game's screens on ME3").
    WarAssets,
#if !defined(MEVR_GAME_LE1)
    // The sequels' own (their GUI libraries, research/le2-menus.md "The sequels' own screens"; ME1 names none of them, so ME1's
    // build keeps its table): ME2's and ME3's choice screen (BioSFHandler_PCChoiceGUI: ME2's research terminal, weapon lockers
    // and stores, the bonus power; the mission's completion), and ME3's terminals (the private terminal, its mail, the
    // Normandy's elevator). Both stand in the room toward what was used, as ME1's shop by its vendor.
    ChoiceGUI,
    Terminal,
#endif
    Count
};
// Case-insensitive; ME1's and ME2's tags (never an ME3-only screen). ME2's own screens map to ME1's where ME1 has one (its
// AreaMap is ME1's Map, its hacking and bypass minigames ME1's SkillGame), else to the sequels' ChoiceGUI.
Screen FromTag(std::string_view tag);
// ME3's movie tags (SFXGUIInteraction.MovieTag_*, SFXGUIMovie.nmTag): ME1's screen where ME1 has it (ME3's squad record is ME1's
// character record, its AreaMap ME1's map, its Store ME1's shop, its WeaponSelect ME1's equipment, its Accomplishments ME1's
// achievements), else ME3's own (WarAssets, the terminals). Only game/WorldUi's ME3 adapter and the ini on ME3 ask.
Screen FromMe3Tag(std::string_view tag);
char const* Name(Screen screen);       // its library tag ("None" for None)
inline constexpr std::uint32_t Bit(Screen screen) { return 1u << static_cast<unsigned>(screen); }
static_assert(static_cast<unsigned>(Screen::Count) <= 32, "Screen bits fit Settings::screens");

// Presentation permission only: never a drawable State. No clock/platform dependency, so lifetime and matching are tested.
class Opening {
public:
    static constexpr std::uint64_t kTimeoutMs = 500;
    bool Begin(std::uint32_t request, Screen screen, game_menu::Origin origin, std::uint64_t nowMs);
    bool Cancel(std::uint32_t request);  // 0: unload/replacement; stale cancellations cannot cancel a newer request
    bool Expire(std::uint64_t nowMs);
    bool Pending() const { return request_ != 0; }
    bool Eligible(int mode) const;  // pending, and the game in its GUI mode (GuiMode)
    bool Matches(std::uint32_t request, std::uint32_t visibleScreens) const;
    std::uint32_t Request() const { return request_; }
    Screen Expected() const { return screen_; }
    game_menu::Origin Source() const { return origin_; }
private:
    std::uint32_t request_ = 0;
    Screen screen_ = Screen::None;
    game_menu::Origin origin_ = game_menu::Origin::Menu;
    std::uint64_t sinceMs_ = 0;
};

// Related personal panels retain an explicit rail opening until that GUI stretch ends. A use never inherits rail provenance.
bool RailPanel(Screen screen);
bool UseAnchor(game_menu::Origin origin);
class OpeningSource {
public:
    void Begin(Screen expected, game_menu::Origin origin) { expected_ = expected; origin_ = origin; }
    void Clear() { expected_ = Screen::None; origin_ = game_menu::Origin::Menu; }
    // Classifying an empty/related stack is separate from the presentation reservation's deadline.
    game_menu::Origin Observe(int mode, Screen base, std::uint32_t visibleScreens);
private:
    Screen expected_ = Screen::None;
    game_menu::Origin origin_ = game_menu::Origin::Menu;
};

// ---- Settings ([WorldUi] in <GAME>MEVR.ini, parsed by the mod) --------------------------------------------------------
struct Settings {
    bool on = true;            // on: the game's screens stand in the room (0: Halcyon's flat panel, the world gone)
    float widthM = 1.20f;      // widthM: the screen's shown part, that wide
    float distanceM = 0.95f;   // distanceM: that far ahead of the eyes when it opens (toward what it belongs to)
    float belowM = 0.50f;      // belowM: its centre below the eyes (a counter's height: the vendor's face stays clear above it)
    float backdrop = 0.80f;    // backdrop: its dark parts' opacity (the room shows through the rest); 1 opaque
    // screens: which ones (bits of Screen; the ini lists their tags), all by default (the user, 2026-11-04: every flat screen in
    // the room). The equipment, XMods and character record's squad member lives in the game's UI world: `figure` below.
    std::uint32_t screens = 0xFFFFFFFFu;
    // wrist: the screens projected from the left wrist instead, Shepard's omni-tool (the bypass minigame by default; the user,
    // 2026-11-04; Fallout 4 VR's Pip-Boy, wrist or projected, and Half-Life: Alyx's multitool holograms set the pattern:
    // research/53 section 6). Without a tracked left controller when it opens, the screen stands in the room.
    // Since 2026-11-04 (research/57, the user: "the entire menu system available via omni-tool"): every personal screen too,
    // the ones the omni-tool's rail opens and the main wheel's (options, save, load); a screen a use opened (a locker's
    // equipment) still stands by what was used (OnWrist). The shop, loot and the rest stay in the room.
    std::uint32_t wristScreens = Bit(Screen::SkillGame) | Bit(Screen::Inventory) | Bit(Screen::XMods) | Bit(Screen::CharacterRecord) |
        Bit(Screen::Specialization) | Bit(Screen::Journal) | Bit(Screen::Codex) | Bit(Screen::Map) | Bit(Screen::MenuBrowser) |
        Bit(Screen::Options) | Bit(Screen::Save) | Bit(Screen::Load);
    float wristWidthM = 0.30f;   // wristWidthM: the bypass minigame's width (its frame alone)
    // wristMenuWidthM: every other screen's on the wrist (the whole 16:9 stage). 0.70 since 2026-11-05 (the user: "can we make
    // them larger on the wrist display?"; it was 0.55); our menu's Comfort > Game screens > Omni-tool screen size.
    float wristMenuWidthM = 0.70f;
    float wristAboveM = 0.10f;   // wristAboveM: its bottom edge above the wrist as the eyes see it (the fan of light in the gap;
                                 // 0.10 clears the omni-tool's gauntlet, measured 2026-11-04, 0.06 covered its top)
    float wristTowardM = 0.0f;   // wristTowardM: moved that far from the wrist toward the eyes (level; < 0 away)
    bool wristFollow = true;     // wristFollow: it rides on the wrist (0: it stays where it was projected, the hand free)
    bool wristBeam = true;       // wristBeam: a faint fan of light from the wrist to its bottom edge
    // omniTool: while a wrist screen is up, Shepard's left forearm wears the game's own omni-tool (the orange holographic
    // gauntlet and the hand's display, BIOG_V_T_Omni_Tool_Z; the user, 2026-11-04: "core Mass Effect with the omni-tool").
    // Mod only (game/OmniTool).
    bool omniTool = true;
    // figure: the equipment, XMods and squad screens' squad member (the game's UI world through its own camera, research/57
    // section 7) behind the screen, as the flat game shows it; figureOpacity its opacity (0: the backdrop's). Mod and host.
    bool figure = true;
    float figureOpacity = 0.0f;
};
// The screens whose squad member stands in the game's UI world (the figure). On the sequels the same three: ME3's squad record
// (CharacterRecord), its weapon bench and loadout (WeaponSelect: Inventory) and both sequels' armour locker (Personalization:
// Inventory, as ME1's lockers open its equipment).
inline constexpr bool ShowsFigure(Screen screen) {
    return screen == Screen::Inventory || screen == Screen::XMods || screen == Screen::CharacterRecord;
}
// Screens whose Flash movie draws no full backdrop of its own (in the flat game the UI world sat behind them without a squad
// member): composite a clean dark Mass Effect glass window behind the shown part, matching Equipment/Squad's clean window.
inline constexpr bool NeedsWindowBackdrop(Screen screen) {
    return screen == Screen::Shop;
}
// Integer box-filter downscale factor for the HUD / world-UI panel swapchain: full native 1:1 up to kNativePanelMaxPx on the
// longest side so cropped game screens (shop, equipment, squad, journal) stay crisp in VR, downscaling 4K+ panels by 2x..4x.
inline constexpr std::uint32_t kNativePanelMaxPx = 2880;
std::uint32_t PanelScaleFactor(std::uint32_t width, std::uint32_t height);
// State::figure: what stands behind the screen's UI. ME1: our scene capture of the UI world (research/57 section 7). The
// sequels: the game's own render of its UI world (the screen keeps asking for it; the renderer holds the eyes on the level and
// hands the host its frame: research/57 section 12, MevrSeams::WorldUiFigure).
inline constexpr std::uint8_t kFigureCapture = 1;
inline constexpr std::uint8_t kFigureGameRender = 2;

// Landing may open PartySelect before any on-foot camera exists in the destination.
// Its Flash portraits can stand in the room over the destination's live camera. On the sequels a figure screen the game renders
// itself (`gameRendersFigure`: the mission's loadout right after its squad selection, ME3's BioP_SPDish 2026-11-28) too: its
// picture is the game's own frame and the eyes keep the last clean pair, so no view on foot is needed (research/57 section 12).
inline constexpr bool CanPlaceWithView(Screen screen, bool haveFootView, bool gameRendersFigure = false) {
    return haveFootView || screen == Screen::PartySelect || (gameRendersFigure && ShowsFigure(screen));
}

// Where a screen stands.
enum class Placement : std::uint8_t {
    Room = 0,       // in the room where it opened (Place)
    Wrist = 1,      // projected from the left wrist, riding on it (WristPlace each frame)
    WristOnce = 2,  // projected from the left wrist where it was when it opened, then fixed in the room
};

// ---- What the mod publishes (HostServices v27 setWorldUi) -------------------------------------------------------------
struct State {
    std::uint8_t active = 0;      // a screen of ours is up: the host shows it in the room
    std::uint8_t screen = 0;      // Screen
    std::uint8_t anchored = 0;    // anchor holds the place of what it belongs to
    // The bypass puzzle is being played (its handler's m_bGameActive, from the manual override on; 2026-11-05, in what was a pad
    // byte: the size is unchanged): the host keeps the game pointer off its screen (any mouse motion turns its marker without
    // end) and shows the omni-tool's d-pad beside it (research/53 section 6.3). An older host ignores it.
    std::uint8_t puzzle = 0;
    std::uint32_t opening = 0;    // counts the screens opened: a new one is placed again
    float anchor[3] = {};         // tracking space, metres (OpenXR axes)
    float widthM = 0.0f;
    float distanceM = 0.0f;
    float belowM = 0.0f;
    float backdrop = 0.0f;
    float stageCrop[4] = {0.0f, 0.0f, 1.0f, 1.0f};  // the part of the movie's stage shown: u0, v0, u1, v1 (stage UV)
    char tag[24] = {};            // the screen's library tag (logs)
    // The view held at Shepard's at render time (the shop's camera moves to a backdrop stage of its own, research/53): the host
    // swaps these into the player camera's POV around the main view's CalcSceneView (Halcyon's [MEVR] seam, as the galaxy map's
    // hold does), and the game keeps its own camera for everything else.
    std::uint8_t holdRender = 0;
    std::uint8_t holdPad[3] = {};
    float holdLocation[3] = {};
    std::int32_t holdRotation[3] = {};
    float holdFov = 0.0f;
    std::uint64_t povLocationAddress = 0;
    std::uint64_t povRotationAddress = 0;
    std::uint64_t povFovAddress = 0;
    std::uint64_t sequence = 0;   // set by Publish
    std::uint64_t timeMs = 0;     // GetTickCount64 when published (set by Publish)
    // Where it stands (the State grew 2026-11-04: the mod sends only to a host whose worldUiSize is this size).
    std::uint8_t placement = 0;   // Placement
    std::uint8_t beam = 0;        // the wrist's fan of light
    // The game's opening titles are up (ME3's OpenGUI screen OpeningTitles, 2026-12-03, research/109 section 2): the renderer
    // shows the frame on the 3D cinema screen as it shows the title's (cinematic text over a scene, never drawn into each eye
    // of the world). In what was a pad byte (the size is unchanged; an older host ignores it); also sent without a screen.
    std::uint8_t titles = 0;
    std::uint8_t placementPad[1] = {};
    float wristWidthM = 0.0f;
    float wristAboveM = 0.0f;
    float wristTowardM = 0.0f;
    // The projector (grew 2026-11-04 again): the omni-tool's display on Shepard's left arm as rendered (game/OmniTool), tracking
    // space; the host projects from it instead of the controller's wrist (the arm-length calibration can leave the hand short).
    float emitter[3] = {};
    std::uint8_t emitterValid = 0;
    std::uint8_t emitterPad[3] = {};
    // The figure (grew 2026-11-05, research/57 section 7): the equipment and squad screens' squad member stands in the game's UI
    // world, which the game renders only while a screen is full screen. A scene capture of ours (game/UiWorldFigure) looks through
    // the UI world's camera; the host renders that one capture with the UI world's scene (plugin/UiWorldFigure, in the capture
    // loop's hook) and draws its picture behind the game's UI, over the 16:9 stage, at figureOpacity.
    // Its picture is ready to show (kFigureCapture: the fields below are sent from the capture's first tick), or the game renders
    // its UI world itself and the host shows that frame (kFigureGameRender, the sequels: only figureOpacity below is sent).
    std::uint8_t figure = 0;
    std::uint8_t figurePad[3] = {};
    std::uint16_t figureWidth = 0;    // its render target, pixels
    std::uint16_t figureHeight = 0;
    std::int32_t figureFormat = 0;    // EPixelFormat
    float figureOpacity = 0.0f;
    std::uint64_t figureResource = 0; // the render target's FTextureResource* (engine memory)
    std::uint64_t figureTarget = 0;   // the render target (UTextureRenderTarget2D*), as the capture's probe holds it
    std::uint64_t levelWorld = 0;     // the level's UWorld (the eye renders' scene is its Scene: the host finds the field)
    std::uint64_t uiWorld = 0;        // the UI world's UWorld (BioUIWorld.m_pWorld)
    std::uint32_t openingRequest = 0; // v34: matches the separately reserved opening, 0 for game/use openings
    std::uint32_t visibleScreens = 0;
    std::uint64_t omniOnMs = 0;   // game-thread power-up start; also sent without a screen (size-gated)
};

void Publish(State const& state);
void Forget();
// The game modes (SFXGameModeManager.EGameModes; every game's table: engine/GameAdapter.hpp's GameMode) the screens stand in:
// the GUI mode, 7 on ME1 and ME2, 9 on ME3 (whose 7 is a conversation and 10 a movie), and ME1's bypass minigame, 10 (ME2's 10
// is the planet scan, ME3 has none). An opening is reserved in a play mode, before its call changes the mode: on foot, the
// vehicle, the power and weapon wheels, the squad command (0..4 on ME1 and ME2), ME3's Atlas and injured Shepard too (0..6).
// The game comes from MEVR_GAME_LE1/2/3 (every target that compiles this file; ME1's numbers without one: the tests).
#if defined(MEVR_GAME_LE3)
inline constexpr std::uint8_t kGuiMode = 9;
inline constexpr int kLastPlayMode = 6;
#else
inline constexpr std::uint8_t kGuiMode = 7;
inline constexpr int kLastPlayMode = 4;
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
inline constexpr bool kHasMinigameMode = false;
#else
inline constexpr bool kHasMinigameMode = true;
#endif
inline constexpr std::uint8_t kMinigameMode = 10; // ME1's GameMode_Minigame (the bypass minigame)
inline constexpr bool GuiMode(int mode) { return mode == kGuiMode; }
inline constexpr bool ScreenMode(int mode) { return mode == kGuiMode || (kHasMinigameMode && mode == kMinigameMode); }
inline constexpr bool PlayMode(int mode) { return mode >= 0 && mode <= kLastPlayMode; }
// A play mode whose screens may hold the view remembered on foot: Shepard stands where it was remembered (on foot, the wheels,
// the squad command; the vehicle has its own guard, game/WorldUi's cockpit, ME1's Mako). ME3's Atlas (2) and injured Shepard (6)
// are play modes but not on foot: the view on foot was remembered anywhere earlier in the level, so a screen opened from them
// holds nothing and keeps the native panel, as one opened before any view on foot.
#if defined(MEVR_GAME_LE3)
inline constexpr bool FootViewMode(int mode) { return PlayMode(mode) && mode != 2 && mode != 6; }
static_assert(FootViewMode(0) && FootViewMode(3) && FootViewMode(4) && FootViewMode(5) && !FootViewMode(2) && !FootViewMode(6) &&
    !FootViewMode(9), "ME3: on foot and its wheels and squad command hold the view on foot; the Atlas and injured Shepard don't");
#else
inline constexpr bool FootViewMode(int mode) { return PlayMode(mode); }
#endif
// The latest state if published within maxAgeMs and active; else nullopt.
std::optional<State> Latest(std::uint64_t maxAgeMs);
// The omni-tool's display (State::emitter) if published within maxAgeMs, active or not: with no screen up the mod publishes an
// inactive state carrying only it while the omni-tool's rail stands alone on the wrist (research/57; an older host's Latest
// ignores such a state).
std::optional<XrVector3f> LatestEmitter(std::uint64_t maxAgeMs);
// Includes emitter-only publications. Zero means the gauntlet is off or unavailable.
std::uint64_t LatestOmniOnMs(std::uint64_t maxAgeMs);
// State::titles if published within maxAgeMs, active or not (the mod sends it in the inactive state too).
bool LatestTitles(std::uint64_t maxAgeMs);

// ---- The math ---------------------------------------------------------------------------------------------------------
struct Rect {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 1.0f;
    float v1 = 1.0f;
};
inline constexpr float kStageAspect = 16.0f / 9.0f;  // LE1's movies are authored 16:9 (the shop's stage: rows 537..1855 of 2392)
// The movie's stage inside a window of that size, in window UV: the largest box of `aspect` centred in it (letterboxed or
// pillarboxed, as Scaleform's show-all scaling puts it).
Rect Stage(float windowWidth, float windowHeight, float aspect = kStageAspect);
// A part of the stage (stage UV) in window UV.
Rect InWindow(Rect const& stage, Rect const& part);
// The part of the stage each screen shows by default: its content without the empty sides (stage UV).
Rect DefaultCrop(Screen screen);
// The part shown when it's projected from the wrist: tighter where the screen is a small box on its stage (the minigame). The host
// picks it when the screen goes on the wrist; the mod's stageCrop is the room's.
Rect WristCrop(Screen screen);
// Whether a screen goes on the wrist (research/57): listed in wristScreens, and not one a use opened (`anchored`: it belongs to
// something in the world, a locker's equipment, which keeps standing by it); the bypass minigame (the omni-tool's own) always.
bool OnWrist(Settings const& settings, Screen screen, bool anchored, game_menu::Origin origin = game_menu::Origin::Menu);
// Its width there: the bypass minigame's frame (wristWidthM) or a whole 16:9 stage (wristMenuWidthM).
float WristWidth(Settings const& settings, Screen screen);
// "SkillGame, Inventory, ..." (the ini's form), "none" for no bits.
std::string ScreenList(std::uint32_t bits);
// The width the screen's shown part stands at in the room: `widthM` ([WorldUi] widthM) is the whole stage's for a screen that
// keeps the stage's scale (loot: a narrow frame on an empty stage keeps its size, the empty sides gone), else its crop's.
float RoomWidth(Screen screen, float widthM);
// How far below eye level a screen's centre stands in the room: the shop is taller than a 16:9 stage (0.91 m at widthM 1.20),
// so at the default 0.50 m counter drop its bottom (Buyback, Back, item base) fell past -45 deg; capped to keep the whole
// window comfortably in view.
float RoomBelowM(Screen screen, float belowM);

struct Panel {
    XrPosef pose{};  // its centre; it faces +Z (toward the eyes)
    float widthM = 0.0f;
    float heightM = 0.0f;
};
// Where a screen stands when it opens: `distanceM` ahead of the eyes, toward the anchor when there is one (and then never
// closer to it than kNearAnchorM, nor nearer the eyes than kNearestM), else straight ahead (the head's flat forward); its centre
// `belowM` below the eyes; facing the eyes (its X level); `heightOverWidth` its shape. nullopt for a width that can't be.
inline constexpr float kNearAnchorM = 0.35f;
inline constexpr float kNearestM = 0.55f;
std::optional<Panel> Place(XrVector3f const& eyes, XrVector3f const& headForward, std::optional<XrVector3f> anchor, float widthM,
    float distanceM, float belowM, float heightOverWidth);
// How far from the eyes Place stands it (the same rule).
float PlaceDistance(XrVector3f const& eyes, std::optional<XrVector3f> anchor, float distanceM);
// In the Mako's cockpit (research/47 "The cockpit by itself"; the extraction's "Return to Normandy?", research/48 section 27):
// a screen goes toward the cockpit's HUD anchor (`panelAnchor`, the anchor Place is given: straight out of the cockpit), its
// centre kCockpitUpDeg above the eyes' level, at kCockpitScale of the angular size it has on foot (`widthM` at `distanceM`) at
// the distance Place gives it there. Our quads draw over the world, so the dialog must stay inside the windshield's clear
// glass: +10 degrees from the eyes in its middle (the light hanging under the extraction pod) to -6 (the bar over the console),
// measured in the snapshot of 2026-11-05 08:04:03 (the eye is the cockpit's, whoever sits in it). The message box's dialog is
// 18.1 degrees tall at the on-foot size (+8.9 to -9.2 about the stage's centre), 15.4 at 0.85, so it fits centred at +2. At the
// HUD anchor's own height (0.30 m up at 1.60 m, so 0.30 m up at 0.95 m: 17.5 degrees) it covered the pod (07:57:03).
inline constexpr float kCockpitUpDeg = 2.0f;
inline constexpr float kCockpitScale = 0.85f;
struct CockpitPlacement {
    float belowM = 0.0f;
    float widthM = 0.0f;
};
CockpitPlacement InCockpit(XrVector3f const& eyes, XrVector3f const& panelAnchor, float widthM, float distanceM);
// The whole window on the shown panel's plane, for a panel that shows `part` of it (window UV): the quad the game pointer maps
// to the window's pixels.
Panel WholeWindow(Panel const& shown, Rect const& part);

// ---- Projected from the wrist (the omni-tool; research/53 section 6) ---------------------------------------------------
// Facing the eyes (its X level), its bottom edge's middle `aboveM` above the wrist (moved `towardM` toward the eyes, level) along
// its own up: across the line of sight, so the eyes see the gap between the wrist and the screen, never the wrist through the
// screen (a gap straight up hid the wrist behind a screen tilted to face eyes above it: snapshot 2026-11-04 11:00:52). Never
// nearer the eyes than WristNearest(widthM): kWristNearestM, and far enough that it looks at most kWristMaxWidthDeg wide (the
// equipment screen, 0.55 m, stood 0.34 m from the eyes from a raised wrist, 77 degrees, its left edge outside the view:
// snapshot 2026-11-04 23:05:10); pushed out along the line of sight. nullopt for a width that can't be.
inline constexpr float kWristNearestM = 0.25f;
inline constexpr float kWristMaxWidthDeg = 60.0f;
float WristNearest(float widthM);
std::optional<Panel> WristPlace(XrVector3f const& eyes, XrVector3f const& wrist, float widthM, float aboveM, float towardM,
    float heightOverWidth);
// It unfolds out of the wrist when it opens: over kUnfoldS its height grows from nothing and its width from kUnfoldWidth, eased
// out, its bottom edge where it stays. `seconds` since it opened; past kUnfoldS the panel as it is.
inline constexpr float kUnfoldS = 0.18f;
inline constexpr float kUnfoldWidth = 0.6f;
Panel Unfold(Panel const& panel, float seconds);
// The fan of light from the emitter (the wrist) to the panel's bottom edge: a quad in their plane, its top edge on that edge, its
// bottom at the emitter (BeamPixels narrows to a point there). nullopt when the emitter is (nearly) on that edge or the fan
// would be seen edge on along the edge.
struct Beam {
    XrPosef pose{};
    float widthM = 0.0f;
    float heightM = 0.0f;
};
std::optional<Beam> BeamTo(XrVector3f const& emitter, Panel const& panel);
// The fan's picture, `size` x `size` RGBA8 (R in the low byte) for an sRGB texture, row 0 the panel's edge: the panel's width at the
// top narrowing to kBeamApex at the bottom, brightest at the emitter (alpha kBeamNear) fading to kBeamFar at the panel, soft sides.
// Premultiplied in linear light: each colour byte is the sRGB encoding of (the colour, linear) x alpha, alpha linear, so the GPU's
// decode gives what the compositor blends (premultiplying the encoded values darkened what was behind it: 2026-11-04 11:09:53).
// The colour is given sRGB-encoded.
inline constexpr float kBeamApex = 0.04f;  // of the width
inline constexpr float kBeamNear = 0.30f;
inline constexpr float kBeamFar = 0.05f;
std::vector<std::uint32_t> BeamPixels(int size, float red, float green, float blue, float luminance = 1.0f);

} // namespace mevr::vr::world_ui
