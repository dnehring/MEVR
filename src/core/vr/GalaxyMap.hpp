// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>
#include "core/vr/GalaxyHologram.hpp"

#include <cstdint>
#include <optional>

// The galaxy map as a hologram (research/51 stage B): LE1's map is a 3D scene the engine renders from a camera mode of its
// own (BioCameraBehaviorGalaxy), with a Flash layer on top. Instead of Halcyon's flat panel, the map renders in stereo at a
// scale that makes it a table-sized model in front of the player: while the map is up, the stereo's units per metre (the eye
// separation and the head's movement, Halcyon's lean) are those that put the map's centre `distanceM` ahead of the player,
// and the view is raised `belowM` so the model sits below the eyes.
//
// The mod (game/GalaxyMap) measures the map's camera against the map's centre each tick and publishes a View (HostServices
// v25, setGalaxyMap); the host (Halcyon's galaxy branch, the [MEVR] galaxy seams) uses it while the game is in its galaxy
// mode. Pointing: rendered from a camera the game takes to stand at a fixed place in the room, the game's screen is a quad in
// the room through the map's centre (VirtualScreen), so the game pointer (research/42) turns a controller's ray on it into the
// game's own mouse. This file: engine-agnostic and unit-tested (tests/Main.cpp TestGalaxyMap).
namespace mevr::vr::galaxy_map {

// Presentation ownership survives an interruption; rendering and input do not. In particular a
// travel movie (8), conversation (5) or loading read failure must never inherit the CIC camera.
inline constexpr bool TableView(int mode, bool ownsTable, bool suspended) {
    return ownsTable && (mode == 9 || (!suspended && (mode == 0 || mode == 6)));
}

inline constexpr bool RememberTable(int mode) {
    return mode == 5 || mode == 6 || mode == 8 || mode == -1 || mode == 255;
}

// These are Flash controls, not the map's native cross-hair picking. They use the
// same deterministic GuiKey/cursor path as the other game screens (research/57).
inline constexpr bool FlashInteraction(int level, bool travelQuestion) {
    return level == 4 || travelQuestion;
}

// Closing the map is 9 -> 0 -> 6 -> 0. Keep the CIC view across the brief first 0,
// but release at the final 0; bound both waits if the cinematic never starts/ends.
class ClosingHold {
public:
    bool Update(int mode, bool held, std::uint64_t nowMs) {
        if (lastMode_ == 9 && mode != 9 && held) {
            bridgeUntil_ = nowMs + 150;
            cineUntil_ = nowMs + 3000;
            sawCine_ = false;
        }
        lastMode_ = mode;
        if (mode == 6 && nowMs < cineUntil_) {
            sawCine_ = true;
            return true;
        }
        if (mode == 0 && !sawCine_ && nowMs < bridgeUntil_) {
            return true;
        }
        bridgeUntil_ = cineUntil_ = 0;
        return false;
    }

private:
    int lastMode_ = -1;
    bool sawCine_ = false;
    std::uint64_t bridgeUntil_ = 0;
    std::uint64_t cineUntil_ = 0;
};

// The console's use (A at it, or our pick) opens the map, and the map's opening cinematic (6) is held as the map's while the
// use is recent. A use that first plays a pending conversation (Hackett's transmission, 11-13 s) opens the map only after it:
// the window stays open while a conversation (5) begun inside it plays, and runs its 4 s from that conversation's end, so the
// opening after the call is held too and the map's first frame doesn't fall to the flat panel (research/69 "The flash after
// Hackett's call", 2026-11-11). At most 3 minutes from the use itself.
class ConsoleUse {
public:
    static constexpr std::uint64_t kWindowMs = 4000;
    static constexpr std::uint64_t kMaxMs = 180000;
    void Used(std::uint64_t nowMs) { usedMs_ = lastMs_ = nowMs; }
    bool Holds(int mode, std::uint64_t nowMs) {
        if (usedMs_ == 0 || nowMs - usedMs_ >= kMaxMs || nowMs - lastMs_ >= kWindowMs) {
            return false;
        }
        if (mode == 5) {
            lastMs_ = nowMs;  // the conversation the use began: the window runs from its end
        }
        return true;
    }

private:
    std::uint64_t usedMs_ = 0;
    std::uint64_t lastMs_ = 0;
};

// ---- Settings ([Galaxy] in <GAME>MEVR.ini, parsed by the mod) -------------------------------------------------------
struct Settings {
    bool hologram = true;     // hologram: our own hologram of the map (core/vr/GalaxyHologram, research/51 section 8) on a table
                              // in front of the player; 0 = the game's map on Halcyon's flat panel only
    float distanceM = 0.9f;   // (the camera-based experiment's, unused since research/51 section 7)
    float belowM = 0.30f;
    float tableDistanceM = 0.70f;  // tableDistanceM: the table's centre ahead of the head when the map opens
    float tableBelowM = 0.45f;     // tableBelowM: ... and below the eyes
    float tableRadiusM = 0.48f;    // tableRadiusM: the map's rim
    bool inWorld = true;           // inWorld: the hologram stands over the CIC's projector and you use it on foot; while the game
                                   // is in its map mode the view stays in the CIC (the game's own map hidden); 0: the table in
                                   // front of you once the map is open, the game's map as a screen behind it
    float worldRadiusM = 1.40f;    // worldRadiusM: the CIC table's radius
    float worldTiltDeg = 35.0f;    // worldTiltDeg: its far edge raised toward you (read from the console, a few metres away)
    float worldLiftM = 0.0f;       // worldLiftM: its centre above the galaxy map console's use point (about 1 m above the floor)
    bool window = true;            // window: with the map open in the CIC, the game's own map (its 3D scene in stereo, its Flash
                                   // layer) on a window over the table instead of our hologram (research/51 section 8)
    float windowWidthM = 2.0f;     // windowWidthM: that window's width
    float windowDepth = 0.03f;     // windowDepth: infinity's disparity, a share of the window's width (core/vr/CineScreen's depth)
    bool windowRound = true;       // windowRound: the window is a disc with a soft edge, like the projector's own round hologram
                                   // (0: the captures' rectangle)
    bool windowOnHologram = true;  // windowOnHologram: the window lies where the projector's own hologram is, at its tilt and
                                   // size (the map takes its place; 0: upright over the table, windowWidthM wide)
    float windowScale = 0.7f;      // windowScale: on the hologram, the window's size against the projector's hologram, about
                                   // its centre at the same tilt (the owner's QA, 2026-11-07: at 1 its near edge was at the eyes)
    bool onFootHologram = false;   // onFootHologram: our model of the map over the projector on foot (picked with the trigger);
                                   // 0 (default since 2026-11-07, the owner's QA): the game's own projector until the map opens
    float windowBackdrop = 0.8f;   // windowBackdrop: how opaque the map's space (its starfield's black) is, 0..1, as on the full
                                   // screen; below 1 the room shows faintly through it (a hologram); 0: only the bright parts cover
    float windowDropDeg = 14.0f;   // windowDropDeg (ME2, ME3): the window's centre at most this far below the eyes, in degrees of
                                   // the look down to it from where the player stands: raised over a lower projector to ME1's
                                   // look (kMe1WindowDropDeg; the owner, 2026-12-10); 90: on the projector as the game has it
};

// ---- What the mod publishes ------------------------------------------------------------------------------------------
struct View {
    bool active = false;          // the map is up and measured: the host shows it as a hologram
    float unitsPerMeter = 0.0f;   // game units a metre of the room is, while the map is up
    float distanceM = 0.9f;
    float belowM = 0.30f;
    std::uint64_t sequence = 0;   // set by Publish
    std::uint64_t timeMs = 0;     // GetTickCount64 when published (set by Publish)
};

void Publish(View const& view);
void Reset();
// The latest view if one was published within maxAgeMs and is active; else nullopt.
std::optional<View> Latest(std::uint64_t maxAgeMs);

// ---- The math --------------------------------------------------------------------------------------------------------
// The units per metre that put a point `cameraToCentreUnits` ahead of the map's camera at `distanceM` in the room; nullopt for
// a distance that can't be (zero, negative, not finite). Clamped to [kMinUnitsPerMeter, kMaxUnitsPerMeter].
inline constexpr float kMinUnitsPerMeter = 1.0f;
inline constexpr float kMaxUnitsPerMeter = 10000000.0f;
std::optional<float> UnitsPerMeter(float cameraToCentreUnits, float distanceM);

// The game's screen as a quad in the room (tracking space, OpenXR axes: -Z ahead, +Y up), for a view rendered from a camera
// the game takes to stand `belowM` below the tracking origin, looking along -Z, with a symmetric window of tan half angles
// tanHalfX, tanHalfY: the quad through the point `distanceM` ahead, facing the camera, covering the whole window (the
// backbuffer's corners on its corners). A ray's hit on it is the window pixel the game's projection puts that point at.
struct Screen {
    XrPosef pose{};   // its centre; it faces +Z (toward the camera)
    float width = 0.0f;
    float height = 0.0f;
};
// Native galaxy and orbital screens share one table through that transition. The game adapter classifies the mode;
// this placement machine never interprets a game's raw mode numbers (LE3's 9/10 are GUI/movie, not a map).
// Missing tracking/image suppresses submission; leaving the map, recenter or disable resets placement.
class NativeTablePanel {
public:
    std::optional<Screen> Update(bool mapActive, bool enabled, bool ready, XrPosef const& head, float aspect,
        galaxy_holo::TableSettings const& settings);
    void Reset() { placed_ = false; }
private:
    bool placed_ = false;
    XrPosef pose_{};
};
std::optional<Screen> VirtualScreen(float distanceM, float belowM, float tanHalfX, float tanHalfY);

// Where the game's projection puts a point of the room (the same camera): the window's UV (0,0 top left, 1,1 bottom right);
// nullopt behind the camera. VirtualScreen's quad maps its points to the same UV (the test checks it).
std::optional<XrVector2f> ProjectToWindow(XrVector3f const& point, float belowM, float tanHalfX, float tanHalfY);

// ---- The game's map as a window on the projector (game/GalaxyProjector) ----------------------------------------------
// The window's width that shows a disc `diameterM` across on captures of `aspect` (width / height). A round window keeps the
// disc inscribed in its rectangle, so on a wide capture the disc is the window's height: ME2's 16:9 game window showed a 1.51 m
// disc in a 2.64 m window (the owner, 2026-12-03: "just like a small little quadrant"), where LE1's near-square one showed the
// window's whole width. Round: the diameter times the aspect when wider than square; else (or a rectangle) the diameter.
float WindowWidthForDisc(float diameterM, float aspect, bool round);

// ME1's projector hologram's radius (research/51 section 8.1: a half side of 301 units): the window the owner tuned windowScale
// on. The sequels' CIC projector is smaller (ME2's and ME3's: 1.88 m).
inline constexpr float kMe1HologramRadiusM = 3.01f;
// How far ahead of where Shepard stands the window's near edge stays (ME1's windowScale 0.7 at about 3.5 m kept it there; at 1
// its near edge was at the eyes, the owner's QA 2026-11-07).
inline constexpr float kWindowNearEdgeM = 0.6f;
// The sequels' disc radius: ME1's window (kMe1HologramRadiusM x windowScale) on the sequel's smaller projector, reduced so its
// near edge stays kWindowNearEdgeM ahead of the viewer `standOffM` away horizontally from its centre, its plane `tiltRad` off
// level; never smaller than the projector's own radius x windowScale (what it was before). standOffM unknown (0 or less): that.
float SequelDiscRadiusM(float projectorRadiusM, float windowScale, float standOffM, float tiltRad);
// ME1's look down to the map's centre from its console: 0.87 m below the eyes at 3.5 m ahead (research/51 section 8.1), 14 degrees.
inline constexpr float kMe1WindowDropDeg = 14.0f;
// The sequels' projector lies lower (ME2's on the console platform's floor: the map's centre 1.8 m below the eyes at 1.7 m, 47
// degrees, the owner 2026-12-10: "I'm looking down as much... raise it a bit higher up ... like we had in Mass Effect 1"). How far
// to raise the disc's centre (tracking space, metres, +Y up) so it is at most `dropDeg` below the head `horizontalM` away from it:
// 0 when it already is (never lowered), when dropDeg is 90 or more, or for values that aren't finite; at most kMaxDiscLiftM.
inline constexpr float kMaxDiscLiftM = 2.5f;
float SequelDiscLiftM(float discY, float headY, float horizontalM, float dropDeg);

// The distance the map's stereo window converges on (core/vr/CineScreen: that distance lands on the window's plane, nearer comes
// out of it): the map's centre, pulled in to the nearest of `points` in view, so a mass relay the camera flies past never comes
// out crossed (the owner, 2026-12-03: "when I get close to something like the relay, I would get cross-eyed"). Points in the
// map camera's frame (along its view, right, up; game units), in view within its tan half angles plus a margin; an object's
// pivot counts at kConvergeShare of its distance (its mesh reaches nearer). Never below kMinConvergeUU; `centreAlong` 0 or less:
// kDefaultConvergeUU.
struct CameraPoint {
    float along = 0.0f, right = 0.0f, up = 0.0f;
};
inline constexpr float kDefaultConvergeUU = 5000.0f;
inline constexpr float kMinConvergeUU = 100.0f;
inline constexpr float kConvergeShare = 0.8f;
float ConvergeAlong(float centreAlong, CameraPoint const* points, int count, float tanHalfH, float tanHalfV);

} // namespace mevr::vr::galaxy_map
