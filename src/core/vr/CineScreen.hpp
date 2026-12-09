// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>

// Conversations and cutscenes on a 3D cinema screen (research/52): instead of the director's camera filling the view
// (Halcyon's VR cine) or one flat image (its flat screen), both Stereo 2 passes render the shot as the game frames it (its
// native projection), from two cameras side by side on the director's camera, and each eye sees its own render on the
// same screen fixed in the room. The camera moves stay inside the frame; the picture has depth.
//
// Depth is set the way stereo films set it. The two cameras are parallel, so the scene at infinity lands on the screen
// plane and everything nearer would come out of it. Each eye therefore drops a sliver of its image on opposite sides (the
// left eye its left edge, the right eye its right edge: horizontal image translation), which pushes the whole picture back
// so infinity sits behind the screen with an on-screen disparity of `depth` (a fraction of the screen's width), and the
// cameras' distance is chosen per frame from the shot's own field of view so that the scene `convergeM` away lands on the
// screen plane: a close-up's narrow lens gets a narrow baseline, so cuts don't change the depth budget. Infinity's
// disparity is capped below the viewer's eye distance, so the eyes never diverge.
//
// Engine-agnostic and unit-tested (tests/Main.cpp TestCineScreen); the host's side is src/plugin/CineScreen.cpp and
// Halcyon's [MEVR] cine-screen seams in xr_session.cpp.
namespace mevr::vr::cine_screen {

// ---- Settings ([Cinematics] in ASI\LE1MEVR.ini, read by the host) ---------------------------------------------------
struct Settings {
    bool conversations = true;   // conversations: on the 3D screen while Halcyon's VR conversations are on
    bool cutscenes = true;       // cutscenes: the same for cutscenes (prerendered movies stay on the flat screen)
    bool frontEnd = true;        // frontEnd: the start-up's front end (the title, its main menu) on the 3D screen, whatever
                                 // `cutscenes` says; 0: the flat panel (research/56)
    // The owner's first headset trial (PS VR2, 59 mm eyes, 2026-11-06) of the fake-headset defaults (3.0 m wide at 2.6 m, 60
    // degrees; depth 1.5%: the far scene 0.99 degrees behind, its two images 77% of the eye distance apart): "a little
    // cross-eyed", the characters "physically large", "maybe even a little bit farther out". Now 45 degrees across, the angle
    // the game renders a typical shot at (people at the shot's own size), and the far scene 0.47 degrees behind.
    float distanceM = 3.5f;      // distanceM: how far ahead the screen stands when a scene starts
    float widthM = 2.9f;         // widthM: the screen's width
    float depth = 0.010f;        // depth: infinity's disparity, a fraction of the screen's width (0 = flat, at the screen)
    float convergeM = 0.8f;      // convergeM: the scene distance that lands on the screen plane (metres of the scene). LE1's
                                 // close-ups put the camera ~0.85 m from a face: at 2.5 m one came 1.9 degrees out of the
                                 // screen, at 1.2 m 0.5 (research/52, measured). 0.8 since 2026-11-12 ("Cross-eyed"): an
                                 // over-the-shoulder shot's foreground head came 1.33 degrees out at 1.2, cut by the frame
    float aspect = 16.0f / 9.0f; // aspect: the screen's shape (width / height): the eye image's middle band of that shape, the
                                 // director's 16:9 frame (UE3's lens is horizontal: a taller render only adds sky and floor);
                                 // 0 = the whole, nearly square image (the owner in the PS VR2, 2026-11-06: "more cinematic")
    bool fullRate = true;        // fullRate: the screen at the headset's own rate; 0: Halcyon's cinematic cap (cineFpsCap: half the
                                 // display rate, chosen for full-VR cutscenes on a 120 Hz headset, where half is the 60 the
                                 // cutscenes were made for; at 90 Hz it is 45, every picture shown twice, and the hold read as
                                 // ~30 ms of CPU frame time: the owner, 2026-11-06, "the cpu timing explodes")
    bool remoteHalfRate = true;  // remoteRate = half | full: a remote shot (footage filmed where the player is not, the mod's word:
                                 // conversation_world::Footage) shows each game frame twice, like a transmission (the owner's
                                 // request, 2026-11-22; research/85); the rest of the screen's content at fullRate's rate
    bool backdrop = true;        // backdrop: a floor and a horizon around the screen (plugin/CinemaBackdrop; the owner: "a better
                                 // sense of location so I don't get tunnel visioned and partially motion sick"); 0: the dark
    float backdropBrightness = 1.0f;  // backdropBrightness: 1 the default dimness, 0..3
    float fadeS = 0.35f;              // fadeS: the dip from black when the view changes between the world and a cinematic
                                      // (core/vr/TransitionFade; 0 off, at most 2 s)
    // The game's UI (the dialogue wheel, subtitles, the title's menus) is drawn identically in both eye renders, so the crop put it
    // at the far depth, behind the faces and shoulders it is drawn over (research/52 "Cross-eyed"). uiLayer: it goes to a layer of
    // its own instead (the HUD panel), `uiForwardM` in front of the screen, the same size to the eye; 0: in the eye images.
    bool uiLayer = true;
    float uiForwardM = 0.5f;          // uiForwardM: how far in front of the screen the UI stands, 0..1.5 m
};

inline constexpr float kMinDistanceM = 1.0f;
inline constexpr float kMaxDistanceM = 10.0f;
inline constexpr float kMinWidthM = 1.0f;
inline constexpr float kMaxWidthM = 12.0f;
inline constexpr float kMaxDepth = 0.05f;
inline constexpr float kMinAspect = 1.0f;   // a non-zero aspect below this is taken as 1 (square), above kMaxAspect as that
inline constexpr float kMaxAspect = 3.0f;
// The widest lens the cameras' distance is planned for (half angle, radians: 80 degrees across). LE1's cinematic shots measured
// 24-67 degrees; the first frame of a conversation still reports the gameplay window (the headset's 123 degrees), which set the
// cameras 6.5 units apart for that frame (the owner, cross-eyed at a conversation's start, 2026-11-06).
inline constexpr float kMaxLensHalfH = 0.6981317f;
inline constexpr float kMaxUiForwardM = 1.5f;
inline constexpr float kMinConvergeM = 0.5f;
inline constexpr float kMaxConvergeM = 20.0f;
inline constexpr float kDefaultIpdM = 0.064f;
// The scene's own scale: Shepard's skeleton is about 100 units per metre (research/30), whatever Halcyon's lean gain makes
// the view's scale. `convergeM` is a distance in the scene.
inline constexpr float kSceneUnitsPerMeter = 100.0f;
// Infinity's on-screen disparity stays under this share of the viewer's eye distance.
inline constexpr float kDivergenceShare = 0.8f;

// Every value inside its range (a non-finite one takes the default).
Settings Clamped(Settings const& s);

// [Cinematics] uiAtScreenDepth is a menu override. Unset values use uiForwardM as before. Explicit Off restores the
// configured positive offset, or the stock offset if uiForwardM already puts the UI on the screen plane.
float ResolveUiForwardM(float configuredM, float atScreenDepth = -1.0f);

// The largest depth a screen `widthM` wide allows for eyes `ipdM` apart (0 or less: kDefaultIpdM): infinity's disparity on
// the screen stays under kDivergenceShare of the eye distance.
float MaxDepth(float widthM, float ipdM);

// The share of its image's width each eye drops so that infinity's disparity is `depth` of the width shown: the shown part
// is (1 - c) wide and the two parts are c apart, so c / (1 - c) = depth.
float CropFraction(float depth);

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
};
struct EyeRects {
    Rect left, right;
};
// The part of each eye's image (`width` x `height` pixels) the screen shows: the left eye drops its left `crop`, the right
// eye its right `crop`; both the same size; with `aspect` > 0 only the middle band of rows that makes the shown part that
// shape (none when the image is already wider).
EyeRects Rects(int width, int height, float crop, float aspect = 0.0f);

// The screen's height for a shown part `rects` (its aspect), at `widthM`.
float HeightM(EyeRects const& rects, float widthM);
// An identical-image fallback keeps the planned magnification without manufacturing stereo disparity.
EyeRects MonoSourceRects(EyeRects const& stereo) noexcept;

// The distance between the two cameras (game units) for a render whose horizontal half angle is `halfH` (radians) so that
// the scene `convergeUU` away lands on the screen plane after a crop of `crop`: a point at that distance has a disparity of
// baseline / (2 tan(halfH) convergeUU) of the image's width, which the crop cancels. 0 for a degenerate input; a lens wider
// than kMaxLensHalfH is planned as that (it isn't a director's lens).
float BaselineUU(float crop, float convergeUU, float halfH);

// What a frame uses, from the settings, the headset's eye distance and the render's horizontal half angle.
struct Frame {
    float depth = 0.0f;        // after the divergence cap
    float crop = 0.0f;
    float baselineUU = 0.0f;   // between the cameras: each pass is half of it to its side
    bool depthCapped = false;  // the settings asked for more than MaxDepth
};
Frame Plan(Settings const& s, float ipdM, float unitsPerMeter, float halfH);

// ---- The game's UI on a layer of its own (research/52 "Cross-eyed") -------------------------------------------------
// Where the UI's quad stands: `forwardM` from the screen toward the eyes, along the line from the screen's centre to them, and
// scaled so it covers the same angle as it would on the screen. `screen` and `eyes` in one space (metres). Invalid when the eyes
// are within forwardM + 0.25 m of the screen.
struct UiPlace {
    bool valid = false;
    float position[3] = {0.0f, 0.0f, 0.0f};
    float scale = 1.0f;   // of the screen's width and height
};
UiPlace PlaceUi(float const screen[3], float const eyes[3], float forwardM);

// The part of the UI image (the game's whole window) that the screen shows: the columns the two eyes' crops show on average
// (the left eye drops `crop` of the width on its left, the right eye on its right: the UI, at the same pixel in both, then
// lands on the average), and the shown band's rows `v0`..`v1` (fractions of the height).
struct UiPart {
    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
};
UiPart UiPartShown(float crop, float v0, float v1);

// ---- The footage at half rate (research/85; [Cinematics] remoteRate) ------------------------------------------------
// The screen shows held copies of the eye images while a remote shot is up; they are refreshed from every second new game
// frame, so the picture changes at half the game's rate while the headset, the screen's place and the backdrop keep theirs.
// Per present: `active` (the screen up, a remote shot, remoteRate = half), `fresh` (this present carries a new game frame).
// Step returns true when this present's eye images go into the held copies (the first present after it turns on, then every
// second fresh one); the screen shows the held copies whenever Active().
class FootageHold {
public:
    bool Step(bool active, bool fresh) noexcept;
    bool Active() const noexcept { return active_; }
    std::uint64_t Refreshed() const noexcept { return refreshed_; }
    std::uint64_t Skipped() const noexcept { return skipped_; }
private:
    bool active_ = false;
    bool skipNext_ = false;
    std::uint64_t refreshed_ = 0;
    std::uint64_t skipped_ = 0;
};

} // namespace mevr::vr::cine_screen
