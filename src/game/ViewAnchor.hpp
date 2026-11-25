// SPDX-License-Identifier: MIT
#pragma once

#include "engine/XrToUnreal.hpp"
#include "core/vr/HostView.hpp"

#include <optional>

// Where tracking space (the head's and the controllers' OpenXR space) sits in the world for the
// view the player is seeing: the one place features that put the player's hands into the world
// (hand aim, arm IK) get that mapping, whichever renderer draws VR.
//   - Our renderer (LE2/LE3, or LE1 without Halcyon): the render path's anchor from
//     game/head_tracking (level, turned by the body yaw; head-tracked VR only).
//   - The host's renderer (LE1: Halcyon's): its published view (core/vr/HostView), placed on the
//     game camera (CameraCache.POV) it was built from: engine::FromCameraView.
// Fails closed: no value without a head-tracked 3D view (menus, flat screen, lost tracking, no
// player camera, a stale host view). The first valid frame is logged once, with a check of the
// game camera against the host renderer's own view.
namespace mevr::game::view_anchor {

// Mod startup: the host renders VR and publishes its view (HostServices v3).
void UseHostView(bool on);
// Game thread.
std::optional<engine::TrackingFrame> Current();
// The mod's own turn (game/comfort, research/31) moved the player controller's yaw by `units` (and the pawn's with
// `pawnTurned`, about its location (pivotX, pivotY)) after this tick's camera update. Until the camera updates again,
// Current() maps the view as it will be then (the game camera turned too), so arm IK poses the hands and the body
// for the frame that shows the turn, and a shot fired before the camera update aims from the turned view. Game
// thread.
void NoteTurn(int units, bool pawnTurned, double pivotX, double pivotY);
// While a game screen is projected from the wrist (game/WorldUi), the view shown is Shepard's on foot, held at render time while
// the game's own camera serves its GUI: Current() returns that frame (recorded on foot) until Hold(nullopt). Game thread.
void Hold(std::optional<engine::TrackingFrame> frame,
    std::optional<vr::host_view::State> floorReference = std::nullopt);
bool Held();
// The held frame's cylinder floor for IK's scale pivot; never teaches a new standing reference during a hold.
vr::host_view::State FloorReference();
#if defined(MEVR_GAME_LE3)
// A gun seat's frame (game/MountedGun, research/le3-mounted-guns.md): the host's latest view on the game camera as Current()
// maps it, though ME3's renderer doesn't call a vehicle's view a world view (me2_xr.cpp MevrPublishView: game mode 0 only, so
// the on-foot modules stand down there). Fresh (250 ms) and not held; nullopt otherwise. Game thread.
std::optional<engine::TrackingFrame> SeatView();
// The body never leaves at a manned gun (game/MountedGun, research/le3-mounted-guns.md section 13): while on, the body pipeline
// (arm IK, the body follow, the body scale, hand contact, the hands' measures) poses Shepard, the gun's driver, in the seat's view
// frame (SeatView: the view written at the gun plus the live head), with the on-foot floor reference `floor` (floor locked at the
// driver's floor) and the on-foot scale kept, as through a held view. Only these Body* accessors see it: Current() stays empty
// in the gun's mode, so the on-foot interaction modules (holsters, throwables, powers...) stay down. Game thread.
// `frame`: the frame for this tick only (the grab's: DriverEnter ran inside the mod's tick, before the seat's view is written, so
// the on-foot frame stands in until the next call), else the live seat view.
void SetGunBody(bool on, vr::host_view::State const& floor = {}, std::optional<engine::TrackingFrame> const& frame = std::nullopt);
bool GunBody();
// The frame the player's body is posed in: the gun body's seat view, else Current().
std::optional<engine::TrackingFrame> BodyFrame();
// Held() for the body pipeline: a held view, or the gun body (its view is written by the mod, not the game's own camera).
bool BodyHeld();
// FloorReference() for the body pipeline: the gun body's floor while it is on.
vr::host_view::State BodyFloorReference();
#else
// ME1 and ME2: no mounted gun, the body pipeline's accessors are the plain ones (their compiled code unchanged).
inline std::optional<engine::TrackingFrame> BodyFrame() { return Current(); }
inline bool BodyHeld() { return Held(); }
inline vr::host_view::State BodyFloorReference() { return FloorReference(); }
inline bool GunBody() { return false; }
#endif
// Heartbeat (host renderer only): what the host's latest view says.
void LogStats();
void Shutdown();

} // namespace mevr::game::view_anchor
