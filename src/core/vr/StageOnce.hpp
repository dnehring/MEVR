// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ConversationWorld.hpp"

#include <cstdint>
#include <span>

// Stage once (lane STAGE1, 2026-11-30): in a first-person conversation held in the world each person gets one place for the whole
// conversation. The sequels' director re-stages people onto other stage nodes at its cuts and lines (the continuity census,
// research/103: 1,040 such re-stages in ME2's scenes shown in the world); the flat game hides each behind its cut, the player's
// place sees every one, as a turn toward a place the person never reaches or a person put somewhere else. The owner's rules: "always
// prefer the prior movements to make the movements more fluid ... remove jumps if it means they end up in a similar location", and
// "Ideally I want a robust fix" (a rule, no per-scene list). So a re-stage is judged where the person stands:
//   - the same node (the stage asking again within keepUnits of its last ask): a re-aim, left to the facing rules (SceneContinuity);
//   - a shuffle: the new node within similarUnits of the person's home (where the scene first had it, moved only by a real move)
//     with no wall or closed door between, wherever it lies (a step near the space's edge is no way out of it), or farther but inside
//     the conversation's space for a squadmate: dropped. The person keeps its place and its facing, and the stage's facings for that
//     node (a place it doesn't stand at) are dropped after it (FacingForAnotherPlace);
//   - a real move: past a wall, or farther than similarUnits and out of the space (anyone) or far (not the squad): the scene really
//     sends the person somewhere. The adapter carries it
//     out with lane POSE1's re-stage rule: put there while out of the player's sight, else walked there with the game's AI after a
//     wait, never on a way that passes the player (WalkPassesPlayer).
// The space is where the conversation's people stand as it opens (SpaceOf: their centre and the farthest of them), moved with the
// conversation when the circle follows a walk-and-talk; never the player's place, so the player's own walk changes nothing.
// Game-independent (the sequels' adapter game/SequelContinuity.inc; ME1 has no re-stage onto another node: research/103 4.3);
// tools/stage-once-plan.py is the same rule over the census, offline. Tests: tests/StageOnceTests.cpp.
namespace mevr::vr::conversation_world {

struct StageOnceLimits {
    bool on = true;                 // [Cinematics] worldStageOnce
    double keepUnits = 50.0;        // worldRestageKeepM: an ask this near the last is the same node; a node this near home is home
    double similarUnits = 200.0;    // worldStageOnceSimilarM: a node within this of the person's home is a similar location
    double marginUnits = 150.0;     // worldStageOnceMarginM: the space's edge past its farthest person
    double minRadiusUnits = 200.0;  // the space's radius at least this
    bool farMoves = true;           // a node past similarUnits is a real move (false for the squad: its formation is the player's)
    double targetDeg = 30.0;        // worldStageOnceTargetDeg: a facing of another place points at whoever is within this of its ray
};

// The conversation's space: the centre of where its people stand as it opens and the farthest of them from it (flat). `have` false
// with fewer than two places.
struct StageSpace {
    bool have = false;
    Vec3 centre;
    double radiusUnits = 0.0;
    int people = 0;
};
StageSpace SpaceOf(std::span<Vec3 const> places);
// The space moved by `shift` (the conversation's walk-and-talk: the circle's centre since the space was made).
StageSpace Moved(StageSpace space, Vec3 const& shift);
// Past this from the centre is out of the space: the radius (at least minRadiusUnits) plus the margin.
double SpaceEdge(StageSpace const& space, StageOnceLimits const& limits);

enum class Restage : std::uint8_t { Same, Shuffle, Real };
enum class RestageWhy : std::uint8_t { SameNode, Home, Similar, Far, OutOfSpace, Blocked };
char const* Name(Restage kind);
char const* Name(RestageWhy why);

struct RestageFacts {
    Vec3 home;            // where the scene first had the person (its node at the opening), moved only by a real move
    Vec3 stageAt;         // the stage's last ask for it (its node before this one)
    Vec3 to;              // the stage's ask now
    StageSpace space;     // the conversation's space now (have false: no space test)
    bool blocked = false; // a wall or a closed door between where it stands and `to` (the game's trace)
};
struct RestageVerdict {
    Restage kind = Restage::Same;
    RestageWhy why = RestageWhy::SameNode;
    double stageMoveUnits = 0.0;    // the stage's own move: its last ask to this one
    double homeUnits = 0.0;         // from the person's home to this ask
    double fromCentreUnits = -1.0;  // from the space's centre (-1: no space)
};
RestageVerdict JudgeRestage(RestageFacts const& facts, StageOnceLimits const& limits = {});

// A facing the scene sets while its last ask for the person is a node away from where the person stands (more than keepUnits, flat):
// the facing of another place (stage once drops it; the look-at chain and ME1's re-face for the player still turn the person).
bool FacingForAnotherPlace(Vec3 const& standsAt, Vec3 const& stageAt, StageOnceLimits const& limits = {});

// Whom a facing the stage sets on its node points at: the index of the candidate (the scene's people, the player) nearest its ray
// from `from` at `yawDeg`, within `maxDeg` and between 0.3 m and `reachUnits` (15 m; flat), else -1. Stage once faces that one from where the person
// stands (a dropped re-stage keeps its intent: Miranda turned to Shepard's mark from a node she never went to, faced to the player).
int PointedAt(Vec3 const& from, double yawDeg, std::span<Vec3 const> candidates, double maxDeg, double reachUnits = 1500.0);

// Whom the scene composed someone to address (the owner, 2026-12-04: Udina before the Council "is supposed to talk to the council
// instead of me"). The game names the player the listener of most lines (ME1's default), so the stage's own facing decides: true when
// `sceneYawDeg` from `from` points at one of `others` (PointedAt within `maxDeg`, up to `reachUnits`: the Council on its
// platforms 16.5 m from Udina) and every place of the player (`playerAt`: Shepard's
// mark, the drawn eyes) lies more than `awayDeg` off it. Such a person's look is not the player's: no re-face for him, and the audit's
// face-off-you leaves it (tools/scene_audit.py addresses_another, its twin).
bool AddressesAnother(Vec3 const& from, double sceneYawDeg, std::span<Vec3 const> playerAt, std::span<Vec3 const> others,
    double maxDeg = 30.0, double awayDeg = 60.0, double reachUnits = 3000.0);

// Whether a look at the player is owed to him (the audit's `meant`, judged by face-off-you): the speaker's or the one spoken to; one
// whose body is held (`bodyHeld`: a bystander's, or someone the scene holds in the director's pose, the circle unable to walk it:
// seated, a stunt actor, off the ground, on a matinee's track; the owner, 2026-12-11, Thane and Samara) only where its head reaches
// him with its body as the scene composed it (within `glanceDeg` of the body's facing: its body never turns, ME1's worldGlanceDeg);
// never one whose stage faces it to another (AddressesAnother), and never one past `reachUnits` from the player's eyes
// (`distanceUnits`, flat; 2026-12-04: the Illusive Man's pawn in his own set 283 m from the player, who sees his hologram in the QEC
// room, profre_illusive_d). (scene_audit.py owed_look, holds_pose.)
bool LookOwedToPlayer(bool bodyHeld, double playerOffBodyDeg, bool addressesAnother, double distanceUnits = 0.0, double glanceDeg = 70.0,
    double reachUnits = 3000.0);

// Whether a walk straight from `from` to `to` passes the player: within `clearUnits` (flat) of the drawn eyes or of where the player's
// own walk takes him in `aheadS` (`walkVelocity` units/s; zero standing). A real move never walks that way.
bool WalkPassesPlayer(Vec3 const& from, Vec3 const& to, Vec3 const& eyes, Vec3 const& walkVelocity, double clearUnits,
    double aheadS = 1.0);

// The scene's stage-once tally (the end line, the summary).
struct StageOnceTally {
    unsigned asks = 0, same = 0, shuffles = 0, home = 0, real = 0, distant = 0, outOfSpace = 0, blocked = 0;  // (never `far`: Windows.h)
    unsigned facingsDropped = 0;     // facings for another place pointing at nobody: dropped
    unsigned facingsRetargeted = 0;  // ... pointing at someone (or the player): faced from where the person stands
    unsigned realUnseen = 0, realWalked = 0, realWaitedForWay = 0;
    void Count(RestageVerdict const& v);
};

} // namespace mevr::vr::conversation_world
