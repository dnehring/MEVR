// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Inertial.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mevr::ue3 {
struct Object;
}

// A scene's people never pop (lane POSE1, 2026-11-29; core/ik/Inertial): the body meshes of the people of a conversation held in
// the world, each composed by the engine and then, right after (engine/BonePose's UpdateSkelPose hook calls AfterPose for a
// published mesh, before the hair stage, which then reacts to the drawn pose), drawn through the inertial blend: where a bone moved
// faster than a body could since the last pose (a cut's re-stage, a new line's start pose, a gesture's pop), from the pose drawn
// last plus an offset that decays, critically damped, over Request::settings.blendS. The face's bones (everything below the head
// bone) keep the animation's own local transforms, so the lip sync never lags. Checked on every call: the mesh by address, its
// skeleton's bone count, the request's age; inside SEH (an access violation stops the stage for good); journalled
// ("ScenePose.bones"). Every game; game thread; mod side. The sequels publish it (game/SequelConversationWorld); ME1 may later.
namespace mevr::engine::scene_pose {

inline constexpr int kMaxPeople = 12;

struct Request {
    std::vector<ue3::Object*> meshes;  // the people's body SkeletalMeshComponents, at most kMaxPeople
    ik::inertial::Settings settings;
    // The root lock (ik::inertial::StepRootLock), before the blend: a line's animation that starts the body metres off its pawn
    // (the pelvis jumping) is drawn where the person stood until the animation's pelvis is back.
    ik::inertial::RootLockLimits rootLock;
    // While the root lock holds (lane STAGE1, an A/B for the owner: [Cinematics] worldPoseWalkIn = lock | hold): false draws the
    // line's walk-in on the spot, shifted back (the legs stepping where the person stands); true holds the body as it was drawn
    // when the lock began (the face's bones still the animation's, so the lip sync goes on) and lets the blend carry it into the
    // animation's pose once the walk-in has arrived: the walk is skipped, never walked on the spot.
    bool walkInHold = false;
    // Each walk-in's way chosen by the scene's adapter (worldPoseWalkIn = walk, research/110: cw::JudgeWalkIn) through Choose; until it
    // chooses (its next tick), or for a body it never chooses for, the body stands held until the walk arrives (WalkIn::Stand).
    // Overrides walkInHold.
    bool walkInChoose = false;
    // The guard (research/110 section 12): under the lock, a body whose animation walks while the body goes nowhere in the world (the
    // pawn not carried with the walk) is held still, whatever the way (but Release) and whoever chose it, so the legs never step on
    // the spot. True only for the lock A/B (worldPoseWalkIn = lock, the canary walkin-on-spot): the legs step there as before.
    bool stepOnSpot = false;
};

// What the pose does with a walk-in (the root lock's span): Lock pins the body where the person stands (a pose off the pawn that
// stays put; a walking one is held by the guard unless Request::stepOnSpot); Hold holds the body as drawn at its start for at most
// 2 s (walkInHold); Stand holds it until the walk arrives; Release lets the lock go (the walk plays as the game made it, its jump
// absorbed by the blend); Carry is Lock while the adapter moves the pawn along the way in step with the walk (the legs step, the
// pawn travels; a carry that stalls is held by the guard).
enum class WalkIn : std::uint8_t { Lock, Hold, Stand, Release, Carry };
char const* Name(WalkIn way);

// The walk-in under way (or the last one) of a published mesh, component space (flat: z 0): where its pelvis started and ends (the
// lock's anchor), how far it still is from there, the progress (0 at the start, 1 there, never back), its time, its way. Game thread.
struct WalkView {
    std::uint64_t serial = 0;   // the lock's number for this mesh (Choose names it)
    bool locked = false;        // the walk still under way
    ik::Vec3 start;             // the pelvis where the walk started
    ik::Vec3 anchor;            // ... where it ends (the person's place before the jump)
    double startUnits = 0.0;    // start to anchor
    double nowUnits = 0.0;      // the pelvis now to the anchor
    double progress = 0.0;
    double walkS = 0.0;
    WalkIn way = WalkIn::Lock;
    bool chosen = false;        // Choose named this walk
};
std::optional<WalkView> Walk(ue3::Object const* mesh);
// The way for walk `serial` of this mesh from its next pose on; false when that walk isn't the mesh's latest.
bool Choose(ue3::Object const* mesh, std::uint64_t serial, WalkIn way);
// Game thread: from the next call on; Clear stops the stage (every pose the engine's again at once: a blend under way is dropped).
void Publish(Request request);
void Clear();
// Whether the hook should call AfterPose for this component (cheap: an atomic list).
bool Wants(ue3::Object const* component);
// engine/BonePose's hook, right after the engine's UpdateSkelPose for a component Wants() named.
void AfterPose(ue3::Object* component, float deltaTime);

struct PersonStats {
    ue3::Object* mesh = nullptr;
    int bones = 0;
    int face = 0;                   // bones left out of the blend (below the head)
    std::uint64_t calls = 0;
    std::uint64_t written = 0;      // calls that drew a blended pose
    std::uint64_t pops = 0;
    int lastPopBone = -1;
    std::string lastPopName;        // the bone's name
    double lastPopUnits = 0.0;
    double lastPopDeg = 0.0;
    double lastPopAtS = -1.0;       // seconds since the stage was published
    double maxOffsetUnits = 0.0;    // since ResetPeriod
    double maxOffsetDeg = 0.0;
    std::string maxOffsetBone;      // the bone of the largest rotation offset
    double microsTotal = 0.0;       // the stage's own time (read, blend, write), summed
    double microsMax = 0.0;
    double maxBlendS = 0.0;         // the longest blend time chosen (stretched for a big pop)
    std::uint64_t refused = 0;      // pops too wide to blend (no body moves so: a ragdoll, a broken machine, a teleport)
    double maxRefusedUnits = 0.0;
    std::uint64_t locks = 0;        // root locks (a line's start that put the body off its pawn)
    double maxLockUnits = 0.0;      // the largest shift back
    double lockTurnDeg = 0.0;       // how far the component turned while the lock held (the held body turned in place)
    std::uint64_t lockedPoses = 0;  // poses drawn shifted back
    char const* lastReject = nullptr;
    // The walk-in under the root lock (lane STAGE1): how long the lock held, how far the drawn feet moved meanwhile (component space,
    // flat: the legs stepping on the spot under `lock`, still under `hold`), and the hold's ends (the blend into the animation's pose).
    double lockedS = 0.0;
    double lockFootUnits = 0.0;
    std::uint64_t heldPoses = 0;    // poses drawn held (Request::walkInHold)
    std::uint64_t holdReleases = 0;
    double maxHoldGapUnits = 0.0;   // the widest gap a hold's end left to the blend
    // The walk-in's ways (research/110): the seconds the legs stepped on the spot (Lock with the animation's pelvis walking: the bug
    // the owner saw, 2026-12-03), and the drawn feet's travel meanwhile; the seconds stood (Stand) and carried (Carry); the locks let go
    // (Release).
    // On the spot: the lock held, the animation's pelvis walking and the body not travelling with it in the world, drawn so (not held),
    // whatever the way; 0 under the guard but for Request::stepOnSpot.
    double onSpotS = 0.0;
    double onSpotFootUnits = 0.0;
    double standS = 0.0;
    double carryS = 0.0;
    std::uint64_t walkReleases = 0;
    // The guard (Request::stepOnSpot false): the times it held a body whose legs would have stepped on the spot, and the seconds it held
    // one that no way held (Lock: a walk not yet judged; Carry: a carry that stalled; Stand past its 20 s).
    std::uint64_t guards = 0;
    double guardS = 0.0;
};
struct Stats {
    std::vector<PersonStats> people;
    std::uint64_t rejected = 0;
    bool broken = false;
};
Stats GetStats();
void ResetPeriod();
// The walk-ins' pose over every published person (both adapters' end lines and audit fields, research/110): seconds and the feet's
// travel on the spot, seconds stood and carried, locks let go, and the guard's holds.
struct WalkInTotals {
    double onSpotS = 0.0;
    double onSpotFootUnits = 0.0;
    double standS = 0.0;
    double carryS = 0.0;
    std::uint64_t releases = 0;
    std::uint64_t guards = 0;
    double guardS = 0.0;
};
WalkInTotals WalkInSums();

// What the stage absorbed (lane CENSUS1, research/103: the raw offsets tools/pose-census.py's `calibrate` compares with the census,
// through the trail ring): each root lock's start (the pelvis's horizontal jump it held back), each blend's start (its pop: the bone,
// how far it moved, the pelvis's own jump, the widest gap, the blend time chosen) and each pop too wide to blend. Game thread; at
// most kMaxAbsorbed waiting (the oldest dropped); Clear drops them.
struct Absorbed {
    ue3::Object* mesh = nullptr;
    std::uint64_t ms = 0;          // GetTickCount64
    char const* kind = "";         // "root lock", "pose blend", "refused"
    double pelvisUnits = 0.0;      // the pelvis's raw jump this pose (a root lock's: the horizontal shift it held back)
    double boneUnits = 0.0;        // the pop's bone: how far it moved (component space)
    double boneDeg = 0.0;          // ... how far its local rotation turned
    std::string bone;
    double gapUnits = 0.0;         // the widest gap between the pose drawn and the game's new one
    double blendS = 0.0;           // the blend's time chosen
};
inline constexpr std::size_t kMaxAbsorbed = 256;
std::vector<Absorbed> TakeAbsorbed();

} // namespace mevr::engine::scene_pose
