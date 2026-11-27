// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/Rigid.hpp"

#include <array>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The upper body under the headset: the spine bends and twists so the shoulders sit under the
// player's head and face the body's yaw, whatever the animation did with them (a combat stance
// leans and turns them into the gun). The controller decides where things are, never the
// animation (Overlord's rule; its weapon arms are rebased at the view anchor). Works on the same
// whole-skeleton pose as PoseArm (component space, parents first) and moves bones the same way:
// each spine joint turns about its own position and carries everything above it rigidly (neck,
// head, clavicles, arms, props in the hands), so the skinning stays rigid and nothing stretches.
// Our own implementation. Engine-agnostic; tested offline.
namespace mevr::ik {

struct TorsoChain {
    std::vector<int> spine;              // bottom to top, e.g. LowerBack, Chest, Chest1, Chest2
    std::array<int, 2> collars{-1, -1};  // clavicles (left, right): the upper arms' parents; -1 none
};

// From the arm chains: the top of the spine is the nearest common ancestor of both upper arms;
// below it, its ancestors named like a spine (spine, chest, back, torso, abdomen, ...; at most
// six). Each clavicle is the bone between the top of the spine and its upper arm, if there is one
// (named like a collar or clavicle, or not a helper). Nullopt without both arms or a spine.
std::optional<TorsoChain> FindTorsoChain(std::span<std::string const> names, std::span<int const> parents,
    ArmChain const& left, ArmChain const& right);

struct TorsoGoal {
    // Where the reference bones' midpoint should end up (the player's head or eyes), and which
    // bones those are (Shepard's eyes, or his head bone; -1 unused). The upper body turns rigidly
    // about the bottom spine joint, twist first, then the lean that points the reference at the
    // goal (its distance from that joint can't change: the arms take up the rest).
    Vec3 head;
    std::array<int, 2> reference{-1, -1};
    Vec3 forward;  // the wanted facing (made horizontal against the body's up)
    // Limits: how far the spine bends (whole chain, about its bottom joint) and twists.
    double maxBendDegrees = 35.0;
    double maxTwistDegrees = 60.0;
    // The lean's aim kept within this angle of the body's up (degrees, about the bottom spine joint): a body the slide can't
    // bring under the goal (capped at maxBodyShift) leans toward it only this far, never lies back to reach it. 180 or more: no
    // limit (the default; on foot). The head drive's (ik::kHeadDriveTiltDegrees).
    double maxTiltDegrees = 180.0;
    // False: twist only, no lean toward `head`.
    bool lean = true;
    // True: `head` is an offset from the reference's animated position, not a point. First
    // person: the headset's move from where it was recentered, so the lean follows the player's
    // own lean; aiming the eyes at the view itself bent Shepard toward Halcyon's camera, which
    // sits about 44 units from his eyes, and put both shoulders under it.
    bool relative = false;
    // This bone and its subtree keep their animated transforms (-1: none, the default). Unused
    // since research/18: it was set to the (hidden) head in first person on the belief that
    // Halcyon's camera follows the head bone, but LE1's camera hangs off the bone named `Camera`
    // (a child of the root, outside the spine), which the writer never writes
    // (engine::bone_pose::Request::keep). Kept in case the hidden head ever needs pinning.
    int keepBone = -1;
    // The whole body (research/29): this bone and its subtree (an ancestor of the spine that isn't the
    // skeleton's root: LE1's `Root`, which carries the spine and the legs; never `God` or `Camera`, which
    // hang beside it) moves first, rigidly:
    // - with `bodyTurns`, it turns about the body's up through its own position by the part of the facing
    //   turn the spine's twist limit can't take (an explore-mode pawn faces where it runs, up to 180
    //   degrees from the player);
    // - with `bodyMoves`, it slides horizontally (at most `maxBodyShift` units) so the bone sits over
    //   `bodyAt`: where the player's feet are under the view.
    // Then the spine twists and leans as before. -1: the spine alone (the old behaviour).
    int body = -1;
    bool bodyTurns = true;
    bool bodyMoves = false;
    Vec3 bodyAt;
    double maxBodyShift = 0.0;
    // With `bodyMoves`: the whole body lifted by this along its up as well (units). For a body drawn away from its pawn
    // (research/69 "The body stays with the player": the script has Shepard's actor elsewhere, on another floor height).
    double bodyRise = 0.0;
    // The animated floor `bodyRise` assumes (component space, unscaled; NaN: none). The writer (engine/BonePose) takes the
    // pose's own floor's distance from it off the rise when it is past a metre: a pose the animation carries far from its pawn
    // (ME2's cutscenes park the pawn at the world's origin and animate the bones at the scene). Not read by PoseTorso.
    double bodyRiseFloorZ = std::numeric_limits<double>::quiet_NaN();
    // The legs keep the run (research/29, 2026-11-04; core/ik/BodyFollow's LegsFollow). With `legsWeight` above 0 the
    // body's turn goes from the rule above (the part of the facing turn beyond maxTwistDegrees, measured from the
    // animated shoulders) toward `legsTurnDegrees` (measured from `body.forward`, the pawn's facing, where its run
    // animation points) by that weight, the short way round. The spine then twists the rest: up to `legsTwistDegrees`
    // from the legs, plus however far the animation itself turned the shoulders from them. 0: the rule above alone.
    double legsWeight = 0.0;
    double legsTurnDegrees = 0.0;
    double legsTwistDegrees = 60.0;
    // The body's turn the last solve of this mesh gave (TorsoResult::bodyTurnDegrees), or NaN for none. A view turned
    // past 180 degrees from the animated shoulders (the right stick's turn with a pawn that doesn't turn standing: ME3's)
    // is the same direction on either side, but the rule above takes the short side: at the crossing the body jumped
    // twice the spine's twist limit and the twist changed sign (the owner, 2026-11-26: the hands "reset" every few seconds
    // of a turn). With it, of the facing turn and that turn a full circle either way, the one whose body turn is nearest
    // this one is used: the body goes on turning the way it went.
    double lastBodyTurnDegrees = std::numeric_limits<double>::quiet_NaN();
    // Standing still, the feet planted (research/72, 2026-11-14): LE1's idle animation moves the body bone itself (Root, at
    // hip height) 2-3 cm in the mesh's space, up to 16 cm in an idle fidget, with the feet planted. With `bodyMoves` the
    // slide puts that bone at `bodyAt` whatever the animation did, which keeps the hips still and makes the feet slide the
    // other way. With `plantWeight` above 0 the result's `feetCorrection` is how far each foot must go back to stand where
    // the animation planted it: the body bone's animated horizontal offset from `bodyRest` (its place at rest in the
    // mesh's space: the origin for LE1's Root), turned with the body, times the weight, at most `maxPlant` units. The writer
    // moves the ankles by it (bone_pose's Leg::planted). Without `bodyMoves`: nothing (the body sways with its feet).
    double plantWeight = 0.0;
    Vec3 bodyRest;
    double maxPlant = 0.0;
    // The body down to the player's head (research/29 "The eyes inside the body", 2026-11-18). The slide keeps the body at
    // its animated height and the lean keeps the spine's length, so a head lower than the spine reaches from there (a squat
    // or a bend above the game's crouch, a kneel below it) put the player's eyes inside Shepard's neck or chest, under the
    // near plane: the owner's "I could clip and look into my own body". With `crouch` (and `bodyMoves`, an absolute goal)
    // the whole body also moves along its up so the reference reaches the goal: the reference's target is `head` raised
    // by how far it sits above Shepard's own pivot (`neckDown`, the neck model's drop under the eyes, less his `eyes`'
    // height above it), which is where it is when the player stands straight at the body's scale, so standing nothing
    // moves; the move at most `maxDrop` down and `maxRise` up (what the legs allow, LegsRoom: the feet stay on the floor).
    // `crouchLoose` (0..1: the legs keeping the run) leaves the gap within `crouchSlack` alone, the run's own bob. The
    // lean then aims at that target. The legs stand the body on the floor after it (LegUnderBody).
    bool crouch = false;
    bool crouchUp = true;  // false: down only (the writer then gives no maxRise)
    std::array<int, 2> eyes{-1, -1};
    double neckDown = 0.0;
    double maxDrop = 0.0;
    double maxRise = 0.0;
    double crouchSlack = 0.0;
    double crouchLoose = 0.0;
    // The deepest the body may go down for the player's head, whatever the gap (units; CrouchDropLimit; research/29 "A run
    // never lowers the body", 2026-11-18): the gap is measured on the animation's pose of this tick, and a pose that holds
    // Shepard's head higher than his standing one (ME2's run and the steps after it: his shoulders 6-7 units over the idle's,
    // the gap 15-19 cm with the player's eyes at standing height) is not the player crouching. Infinity (or NaN): no limit.
    double crouchMaxDrop = std::numeric_limits<double>::infinity();
    // A seat (research/76 section 12, core/ik/SeatedBody; every game): the whole body (`body`, absolute `head`) stays where the
    // pose has it (the seat's place and height: the base pose's seat frame) and moves only as far as the spine needs to reach
    // the goal from there (seated_body::PlaceHips: within `seatTolerance` of its reach; up to `seatMaxRise` off the seat for a
    // head above it), after the turn (`bodyTurns`) and `bodyRise`. Replaces the slide (`bodyMoves`) and the crouch.
    bool seated = false;
    double seatTolerance = 0.0;
    double seatMaxRise = 0.0;
};

// TorsoGoal::crouchMaxDrop: how far the player's head pivot (`pivotZ`, the goal's `head`) is below where it is when the
// player stands straight at the body's scale (`standingEyesZ`: the floor under the view plus Shepard's standing eye height
// above his floor, scaled as drawn, which is the player's standing eye height; less `neckDown`, the goal's), plus `margin`
// (all along the body's up, component units). That is the gap a standing Shepard's pose would show, so the body never goes
// lower than the player's own head went down. Not finite inputs: infinity (no limit). Never below `margin`.
double CrouchDropLimit(double standingEyesZ, double neckDown, double pivotZ, double margin);

struct TorsoResult {
    bool ok = false;
    char const* error = nullptr;
    Vec3 oldShoulders;     // the shoulders' midpoint, animated
    Vec3 wantedShoulders;  // where the goal puts it
    Vec3 newShoulders;     // where it ended up (short of wanted when a limit held it)
    Vec3 facing;           // the new facing (horizontal, unit)
    double twistDegrees = 0.0;
    double bendDegrees = 0.0;
    bool limited = false;  // a limit held it back
    int bonesWritten = 0;
    int firstBone = -1;    // the lowest bone index written (the body bone when it moved, else the spine's)
    // The whole body (TorsoGoal::body): the turn the facing asked for in all, the part the body took, and
    // its slide (component units; wanted before the limit).
    double wantedTurnDegrees = 0.0;
    double bodyTurnDegrees = 0.0;
    Vec3 bodyShift;
    Vec3 wantedBodyShift;
    bool shiftLimited = false;
    // The feet planted (TorsoGoal::plantWeight): how far the ankles go back (component units), and the body bone's
    // animated horizontal offset from its rest before the weight and the cap (the animation's sway).
    Vec3 feetCorrection;
    double bodySway = 0.0;
    // The body down to the head (TorsoGoal::crouch): its move along the up (units, + up), the gap before the caps and the
    // slack (+: Shepard's head was that much too high for the player's), and whether a cap held it.
    double bodyLift = 0.0;
    double crouchGap = 0.0;
    bool liftLimited = false;
    bool liftByHead = false;  // TorsoGoal::crouchMaxDrop held the drop (the animation's head higher than standing)
    // The legs (TorsoGoal::legsWeight): the turn the standing rule alone would have made, and how far the animation had
    // turned the shoulders from the legs (`body.forward`) before anything moved (a combat stance's turn into the gun).
    double standingTurnDegrees = 0.0;
    double shouldersFromLegsDegrees = 0.0;
    // The hips' facing after the body's turn (horizontal, unit; the body's forward turned by bodyTurnDegrees): where seated legs
    // point. The seat (TorsoGoal::seated): the hips' move along the seat (in bodyShift and wantedBodyShift, flat) and off it
    // (`seatRise`, along the up; not in bodyShift), and how far the goal stayed from the spine's reach after it (units).
    Vec3 hipsFacing;
    double seatRise = 0.0;
    double seatGap = 0.0;
    // The reference point (eyes or head): animated, where the goal wanted it, and where it ended up.
    Vec3 oldReference;
    Vec3 goalReference;
    Vec3 newReference;
};

// Transactional: rewrites the spine, its subtree, or nothing (`error` says why). `left` and
// `right` are the arm chains (their upper arms are the shoulders).
TorsoResult PoseTorso(std::span<Transform> pose, std::span<int const> parents, TorsoChain const& chain,
    ArmChain const& left, ArmChain const& right, BodyFrame const& body, TorsoGoal const& goal);

// A clavicle shrug toward a far hand target: when `wrist` is beyond `reachFraction` of the arm's
// length from the shoulder, the clavicle turns the shoulder toward the target by `fraction` of the
// angle between them as seen from the clavicle, at most `maxDegrees`. Carries its subtree. Returns
// the degrees turned (0: not needed or not possible).
double PoseCollar(std::span<Transform> pose, std::span<int const> parents, int collar, ArmChain const& arm, Vec3 wrist,
    double reachFraction = 0.85, double fraction = 0.5, double maxDegrees = 15.0);

// How far the whole body may go down (`drop`) and up (`rise`) along `up` with both feet staying where the pose has them
// (TorsoGoal::maxDrop, maxRise): each leg's hip to ankle may shorten to `foldFraction` of the leg's length (a deep squat)
// and lengthen to `straightFraction` of it (a straight leg); the lesser of the legs. Units; 0 for a leg that isn't one
// (FindLegChain: hip, knee, ankle) or has no length. A standing leg has (nearly) no rise.
struct LegRoom {
    double drop = 0.0;
    double rise = 0.0;
};
LegRoom LegsRoom(std::span<Transform const> pose, std::span<ArmChain const> legs, Vec3 up, double foldFraction = 0.25,
    double straightFraction = 0.98);

// The leg's two-bone goal (ik::PoseArm on the leg chain) that keeps its foot where it stood after the torso moved the body:
// the ankle back by `ankleMove` (component units: the lift undone, -up * TorsoResult::bodyLift, plus the planted feet's
// TorsoResult::feetCorrection), its rotation as the pose has it (the foot keeps its angle to the floor), the knee bending
// the way it already bends, toward the body's forward if the leg is straight. Nullopt: nothing to move (the leg as
// posed).
std::optional<ArmGoal> LegUnderBody(std::span<Transform const> pose, ArmChain const& leg, Vec3 ankleMove, BodyFrame const& body);

// A fraction of a rotation (the same axis, `fraction` of the angle), for spreading one turn over
// several joints.
Quat Fraction(Quat q, double fraction);

// The signed turn (radians, (-pi, pi]) about `up` from `from` to `to`, both made horizontal against it: PoseTorso's
// sense of a turn (TorsoGoal::legsTurnDegrees, TorsoResult's turns). 0 when either is (nearly) vertical.
double YawBetween(Vec3 from, Vec3 to, Vec3 up);

} // namespace mevr::ik
