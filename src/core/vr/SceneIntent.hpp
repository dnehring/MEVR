// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ConversationWorld.hpp"

#include <cstdint>
#include <optional>
#include <span>

// The scene-intent model (research/117, 2026-12-04): one account, shared by the mod's adapters and the offline predictor
// (tools/scene-predict), of what a first-person scene means each person to do toward the player, so the judge, the live rules and
// the forecast stop growing one-off exceptions. The owner asked for "a better model system instead of these one-off patches", one
// that lets most of this run offline. Three questions, each answered once:
//   - who can turn their body (Mobility): someone standing re-faces for the player by the attention rule (cw::StepAttention);
//     someone seated (cw::MayReface's head rule), lying (dead or knocked down) or kept to the scene's facing (ME1's staged scenes, ME3's
//     stunt actors, an actor that is not a pawn) never does, and the face reaches only as far as the neck takes it;
//   - whom a look is owed to (LookOwedToPlayer, AddressesAnother in core/vr/StageOnce): the speaker and the one spoken to, unless the
//     scene faces them to another of its people (Udina before the Council), and a bystander only within its glance;
//   - where its face will end up (ExpectedFaceOffDeg): the body after the attention rule (it turns when the player is past comfortDeg
//     and stops settleDeg off), then the neck's reach, fitted to 5,879 recorded looks at the player (2026-11-15 to 12-04's stance
//     records: a face rests about 10 degrees off where it looks and follows the body's bearing about 85 degrees past it; a body that
//     can't turn and stands past about 120 degrees off the player gives scene_audit's face-off-you, FACE_OFF_DEG 35).
// ForecastLook puts the three together for one person and one line; the predictor calls it per speaker, the adapters' audit uses the
// same rules (LookOwedToPlayer) so what the forecast says and what the judge counts are one rule. Tests: tests/SceneIntentTests.cpp.
namespace mevr::vr::conversation_world {

enum class Mobility : std::uint8_t {
    Standing,  // turns its body for the player (the attention rule)
    Seated,    // its head under seatedHeadUnits above its place: the chair keeps its facing (cw::MayReface)
    Lying,     // its head under lyingHeadUnits (below its place): on the floor, nothing turns (scene_audit LYING_HEAD_UNITS)
    Fixed,     // the scene keeps its facing: ME1's staged scenes, ME3's stunt actors, an actor that is not a pawn
};
char const* Name(Mobility mobility);

struct MobilityLimits {
    double seatedHeadUnits = 62.0;  // cw::MayReface's seated rule: 55 units in a chair, 70-82 standing
    double lyingHeadUnits = -30.0;  // scene_audit.py LYING_HEAD_UNITS
};
// `headAboveUnits`: its head bone's height above its own place (nullopt: unknown, offline without a pose: standing unless `walks`
// is false, the census's word for a seated person); `fixedFacing`: the scene keeps its facing (see Mobility::Fixed).
Mobility MobilityOf(std::optional<double> headAboveUnits, bool fixedFacing, bool walks = true, MobilityLimits const& limits = {});
inline bool TurnsBody(Mobility mobility) { return mobility == Mobility::Standing; }
// Who the conversational circle may walk (research/117 "who moves": the predictor's circle walked everyone the game leaves where
// it stands): only someone standing; a seat, the floor or a scene that keeps its facing (an ME3 stunt actor: "no pawn to move")
// keeps the place too.
inline bool JoinsCircle(Mobility mobility) { return mobility == Mobility::Standing; }

// Only controls attention supplied by the mod. A look supplied by the scene always survives.
enum class AttentionReason : std::uint8_t { Lying, OtherAddressee, Remote, Held, Bystander, Composed, Free };
struct AttentionPlan {
    AttentionReason reason;
    bool owed;     // what the audit expects at this angle
    bool canTurn;  // permission, never an instruction to pivot
};
AttentionPlan PlanAttention(Mobility mobility, bool bystander, bool addressesAnother, double offDeg,
    double distanceUnits, bool allowReface, double glanceDeg = 70.0);
RoleAttention AttendToPlayer(RoleState& state, Role role, std::uint64_t who, std::optional<double> off,
    AttentionPlan plan, RoleLimits const& limits);

// Gameplay overrides the generic AttentionLimits defaults. Keep the forecast on the same values.
inline constexpr float kRoleComfortDeg = 80.0f;
inline constexpr float kRoleSettleDeg = 40.0f;
inline constexpr float kRoleRangeM = 4.0f;
inline bool InRefaceRange(double distanceUnits, double withinUnits = kRoleRangeM * 100.0) {
    return distanceUnits > 20.0 && distanceUnits <= withinUnits;
}

struct FaceLimits {
    double comfortDeg = kRoleComfortDeg;
    double settleDeg = kRoleSettleDeg;
    double neckReachDeg = 85.0;   // the face follows the body's bearing this far past the body (fitted, see above)
    double restDeg = 10.0;        // where a face on its target rests (the records' median off a target in front of the body)
    double faceOffDeg = 35.0;     // scene_audit FACE_OFF_DEG: a face meant for the player this far off his eyes is a finding
    double behindDeg = 120.0;     // scene_audit BEHIND_DEG: a speaker this far from where the player faces is behind him
    double behindNearUnits = 150.0;  // ... unless this near his eyes, where a bearing means nothing (research/117: all 29 of ME3's
                                     // plays with it were the owner 0.4-1.4 m away; scene_audit BEHIND_NEAR_UNITS)
};

// The body's bearing off the player once the attention rule had its say: `offDeg` its bearing off him in the scene's facing;
// `turnsForPlayer` the rule turns it for him at all (it can turn, the look is owed to him, the player is not where the stage
// composed Shepard: cw::MayReface).
double SettledBodyOffDeg(double offDeg, bool turnsForPlayer, FaceLimits const& limits = {});
// Where its face ends up off the player's eyes (degrees, >= restDeg).
double ExpectedFaceOffDeg(double offDeg, bool turnsForPlayer, FaceLimits const& limits = {});

// One person in one line, as the scene places it.
struct IntentPerson {
    Vec3 at;
    double sceneYawDeg = 0.0;          // the facing the scene gives it
    Mobility mobility = Mobility::Standing;
    bool bystander = false;            // neither the line's speaker nor the one spoken to
};
struct LookForecast {
    bool addressesAnother = false;  // the scene faces it to another of its people (no look owed to the player)
    bool owed = false;              // a look at the player is owed (LookOwedToPlayer)
    bool turns = false;             // the body re-faces for the player
    double bodyOffDeg = 0.0;        // its body's bearing off the player's eyes, after the attention rule
    double faceOffDeg = 0.0;        // its face's, after the neck
    bool faceOff = false;           // owed, and the face ends past faceOffDeg: scene_audit's face-off-you
};
// `eyes`: the player's eyes; `playerAt`: every place that counts as the player's (his eyes and Shepard's mark: AddressesAnother);
// `others`: the scene's other people (not the player, not this one); `playerOnMark`: he stands where the stage composed Shepard (the
// composition is the stage's: no re-face, cw::MayReface).
LookForecast ForecastLook(IntentPerson const& person, Vec3 const& eyes, std::span<Vec3 const> playerAt, std::span<Vec3 const> others,
    bool playerOnMark, FaceLimits const& limits = {});

// Whether a speaker stands behind the player: its bearing from his eyes more than behindDeg off where his body faces, and it
// farther than behindNearUnits (flat). The adapters' audits (speaker-behind) and the predictor ask this; scene_audit.py is its twin.
bool SpeakerBehind(Vec3 const& eyes, double playerYawDeg, Vec3 const& speakerAt, FaceLimits const& limits = {});

} // namespace mevr::vr::conversation_world
