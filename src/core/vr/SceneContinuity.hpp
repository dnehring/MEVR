// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ConversationWorld.hpp"

#include <cstdint>
#include <optional>
#include <string>

// Continuity in first-person scenes (lane POSE1, 2026-11-29; the owner, of Jacob on Lazarus: "characters would almost have discrete
// animation frames and they wouldn't transition", "Jacob was standing still, and then a next animation frame where it's as if he
// was walking backward and then stood up back to his position"; and "Ideally I want a robust fix"). The flat game hides each
// re-stage behind its camera cut; from the player's place every cut and every new line's start pose was a pop. Two rules, both
// game-independent (the sequels' adapter in game/SequelConversationWorld, ME1's free to take them):
//
// 1. The property (the live audit's `pose-jump`): no drawn body part of a scene's person moves faster than a body could, except a
//    real walk. Per tick: the body's facing (the pawn's yaw), its place (flat), and its pelvis and head against the pawn (the mesh's
//    component space); each judged against max(a floor, a speed times the tick), so a slow frame's honest motion is never a jump.
// 2. The facing (the sequels' worldTurn = roles): a facing the scene sets at once (a cut's re-stage, a line's SetFacing key) is never
//    drawn at once. Within worldTurnKeepDeg of the facing drawn it is dropped (they keep what they were doing); one that would turn
//    someone engaged with the player away from him past what the look-at chain covers is held (ME1's rule); any other becomes a turn
//    at a natural rate (ME1's eased turn, cw::TurnStepDeg at worldTurnDegPerS), so they still end up facing where the director meant.
//    A turn the game makes gradually is its own and followed. ME1's re-face for the player (cw::StepAttention: past
//    worldTurnComfortDeg for worldTurnDwellS, to worldTurnSettleDeg) and its way home after worldTurnHomeS run on top.
// The pose between those (a line's start pose, a gesture's pop) is core/ik/Inertial's.
namespace mevr::vr::conversation_world {

// ---- The property: what moved too fast in one tick -------------------------------------------------------------------------------
struct MotionLimits {
    double turnDegPerS = 240.0;    // a person turns on the spot at most this fast (a quick turn about 180-270 deg/s)
    double minTurnDeg = 15.0;      // ... and a tick's turn under this is never a jump
    double placeUnitsPerS = 300.0; // a person's place (flat): a brisk walk is 140-200 units/s
    double minPlaceUnits = 8.0;
    double boneUnitsPerS = 300.0;  // the pelvis and the head against the pawn (component space)
    double minBoneUnits = 8.0;     // the brief's 8 cm
    double maxDtS = 0.12;          // a longer tick (a hitch, a pause) is not judged
};
struct MotionSample {
    double yawDeg = 0.0;
    Vec3 place;                    // world, units
    bool hasPelvis = false;
    Vec3 pelvis;                   // component space
    bool hasHead = false;
    Vec3 head;
};
enum MotionPart : std::uint8_t { kMotionYaw = 1, kMotionPlace = 2, kMotionPelvis = 4, kMotionHead = 8 };
struct MotionJump {
    bool judged = false;
    std::uint8_t parts = 0;        // MotionPart bits that moved too fast
    double yawDeg = 0.0;           // this tick's change of each (judged or not)
    double placeUnits = 0.0;
    double pelvisUnits = 0.0;
    double headUnits = 0.0;
    bool Any() const { return parts != 0; }
};
// `walking`: a real walk moves the place (ours, the circle's, a matinee's track): the place and the facing are not judged then
// (a walk turns too); the bones always are.
MotionJump JudgeMotion(MotionSample const& before, MotionSample const& now, double dtS, bool walking, MotionLimits const& limits = {});
// "yaw 74 deg", "pelvis 12 cm, head 15 cm": what jumped, in the audit's words.
std::string Describe(MotionJump const& jump);

// ---- The camera's cheats (the owner's yes of 2026-11-29 to drop them) ----------------------------------------------------------
// Many of the director's re-stages at a cut exist only to frame its camera: the person turned a little toward the lens and
// nudged on the spot. From the player's place such a turn is a twitch that means nothing. A re-stage is a cheat when its new
// facing points toward the director's camera of the new shot by `gainDeg` more than the old facing did, its place moves at most
// `placeUnits`, and it turns no more toward the one the person attends to (else it is a real turn to someone).
struct CheatLimits {
    bool on = true;                // [Cinematics] worldCameraCheats = drop (1) | keep (0)
    double gainDeg = 10.0;         // worldCheatGainDeg
    double placeUnits = 60.0;      // worldCheatPlaceM (0.6)
    double partnerGainDeg = 10.0;  // a turn this much more toward the partner is a real one
};
struct CheatFacts {
    double oldYawDeg = 0.0;        // the facing drawn before
    double newYawDeg = 0.0;        // the scene's new facing
    double cameraBearingDeg = 0.0; // from the person to the director's camera
    double placeUnits = 0.0;       // how far its placement with it would move it (0: a facing alone)
    std::optional<double> partnerBearingDeg;  // from the person to whom it attends (the speaker, the one spoken to)
};
struct CheatVerdict {
    bool cheat = false;
    double oldOffDeg = 0.0;        // the old facing off the camera
    double newOffDeg = 0.0;        // the new facing off the camera
    double partnerGainDeg = 0.0;   // how much more the new facing points at the partner (negative: less)
};
CheatVerdict JudgeCameraCheat(CheatFacts const& facts, CheatLimits const& limits = {});

// ---- The facing --------------------------------------------------------------------------------------------------------------------
struct FacingLimits {
    double turnDegPerS = 60.0;     // ME1's worldTurnDegPerS: a turn of ours at most this fast (eased: slower near its end)
    double keepDeg = 10.0;         // worldTurnKeepDeg: a facing set at once within this of the one drawn is dropped
    bool hold = true;              // ME1's: a facing set at once that turns someone engaged with the player away from him is held
    AttentionLimits attention{80.0, 40.0, 1.0};  // ME1's worldTurnComfortDeg, worldTurnSettleDeg, worldTurnDwellS
    double homeS = 3.0;            // ME1's worldTurnHomeS (negative: it stays turned)
    CheatLimits cheat;             // the camera's cheats dropped
    // A real re-stage's new facing carried out where the player can't see it (the owner's yes of 2026-11-29): at once while the
    // person is out of the player's view; seen, it waits up to `outOfSightWaitS` for that (worldRestageWaitS; 0: no wait) and then
    // turns in view at turnDegPerS.
    double outOfSightWaitS = 3.0;
};
enum class FacingEvent : std::uint8_t { None, Followed, Kept, Held, Eased, Reface, Home, Cheat, Deferred, Unseen };
char const* Name(FacingEvent event);
struct FacingState {
    bool have = false;
    double shownYaw = 0.0;         // the facing drawn
    std::optional<double> goal;    // a scene's facing being turned to
    std::optional<double> homeYaw; // the facing before a re-face for the player
    bool away = false;
    double engagedS = -1e9;        // the last time it attended to the player
    AttentionState attention;
    std::optional<double> pending; // a real re-stage's facing waiting for the person to be out of the player's sight
    double pendingSinceS = 0.0;
};
struct FacingFacts {
    double actualYawDeg = 0.0;     // the pawn's facing now (the game's: the scene's last word)
    double dtS = 0.0;
    double nowS = 0.0;
    bool own = false;              // a real walk turns it (ours, the circle's, a track's): the body is the walk's
    bool ignoreGradual = false;    // do not adopt small per-tick pawn yaw drift as "the game's own turn" (e.g. stage-once held on another node)
    // The bearing from the person to the player's drawn eyes, given only while it attends to the player and its body may re-face
    // for him (one of the pair, near, not seated, not where the stage composed Shepard: cw::MayReface).
    std::optional<double> playerBearingDeg;
    // The camera's cheats: the bearing to the director's camera of this shot, the placement's move that came with the facing (0: a
    // facing alone), the bearing to whom it attends (anyone: the speaker, the one spoken to).
    std::optional<double> cameraBearingDeg;
    double placeAskUnits = 0.0;
    std::optional<double> partnerBearingDeg;
    // Out of the player's sight now (outside his view's cone with a margin, or behind him); nullopt: not known (no view).
    std::optional<bool> outOfSight;
};
struct FacingStep {
    double yawDeg = 0.0;           // the facing to draw
    std::optional<double> goalYawDeg;  // the target yaw of a turn in progress (re-face, home, eased)
    bool write = false;            // it differs from the game's (write it, and the pawn's desired rotation)
    FacingEvent event = FacingEvent::None;
    double sceneTurnDeg = 0.0;     // a facing set at once: how far from the one drawn
    CheatVerdict cheat;            // the cheat test of a facing set at once (when the camera's bearing was given)
    double waitedS = 0.0;          // Unseen or a wait's end (Eased after a wait): how long it waited
    bool timedOut = false;         // ... and the wait ran out (turned in view)
};
FacingStep StepSceneFacing(FacingState& state, FacingFacts const& facts, FacingLimits const& limits = {});

// ---- A game's placement drawn at a body's pace (lane ME1CONT, 2026-11-30; ME1's adapter, game/ConversationContinuityLe1.inc) -------
// ME1's keep-in-place accepts a small placement the game repeats (cw::Insists, up to 1 m) and lets one under its jump threshold
// (30 units) through: each drawn in one tick, a pop by the property. Seen by the player, such a placement is drawn as a glide toward
// it at a walking pace (`unitsPerS`), arriving within `arriveUnits`; out of his sight it is taken at once. One glide per person: a
// newer placement replaces the goal. The pace is flat (the height follows in proportion: a floor's rise comes with the step).
struct PlaceGlideLimits {
    double unitsPerS = 140.0;   // ME1's worldMoveSpeedMS: a walk
    double arriveUnits = 2.0;
};
struct PlaceGlide {
    bool on = false;
    Vec3 goal;
};
struct PlaceGlideStep {
    Vec3 place;            // where to draw the person now
    bool atOnce = false;   // taken at once (out of the player's sight)
    bool arrived = false;  // the glide ended on its goal this step
};
// `shown`: the place drawn last; `goal`: a new placement of the game's (nullopt: none this tick, the glide goes on); `outOfSight`:
// the person can't be seen now.
PlaceGlideStep StepPlaceGlide(PlaceGlide& state, Vec3 const& shown, std::optional<Vec3> const& goal, bool outOfSight, double dtS,
    PlaceGlideLimits const& limits = {});

// Whether a point in the head's own frame (OpenXR's: -Z forward, metres or units alike) is within `coneDeg` of where the head faces
// (the out-of-sight test of the re-stages: game/SequelContinuity.inc's OutOfSight, ME1's adapter).
bool InViewCone(Vec3 const& inHead, double coneDeg);

} // namespace mevr::vr::conversation_world
