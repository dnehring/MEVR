// SPDX-License-Identifier: MIT
#include "engine/ScenePose.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Rigid.hpp"
#include "engine/Skeleton.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <deque>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

namespace mevr::engine::scene_pose {
namespace {

constexpr int kMaxBones = 512;
constexpr std::uint64_t kStaleMs = 1000;  // a request not renewed for this long draws nothing (a load, a stalled mod)

std::array<std::atomic<ue3::Object const*>, kMaxPeople> gWanted{};
std::atomic<bool> gBroken{false};
std::atomic<DWORD> gPublishThread{0};
ik::inertial::Settings gSettings;
ik::inertial::RootLockLimits gRootLock;
bool gWalkInHold = false;  // Request::walkInHold (lane STAGE1)
bool gWalkInChoose = false;  // Request::walkInChoose (research/110)
bool gStepOnSpot = false;    // Request::stepOnSpot (research/110 section 12: the lock A/B only)
std::uint64_t gPublishedMs = 0;
std::uint64_t gFirstPublishMs = 0;
std::uint64_t gRejected = 0;
double gQpcPerSecond = 0.0;

struct Entry {
    int boneCount = 0;
    std::uint64_t firstKey = 0;      // bone 0's name: another skeleton under the same component starts over
    std::vector<int> parents;
    std::vector<std::uint8_t> blended;
    std::vector<std::uint8_t> judged;   // the pop test's bones: the blended ones but the IK helpers (LHIK, RHIK: they jump by design)
    std::vector<std::string> names;
    int pelvis = -1;
    ik::inertial::State state;
    ik::inertial::RootLock lock;
    LARGE_INTEGER last{};
    PersonStats stats;
    bool haveRaw = false;   // the animation's own pelvis last call (before the root lock): its raw jump at a pop
    ik::Vec3 rawPelvis;
    // The walk-in under the lock (lane STAGE1): the feet (their drawn places last call, component space), the pose drawn last call
    // (component space: a hold's pose), the pose held while the lock holds (Request::walkInHold), and whether the last call held.
    int leftFoot = -1;
    int rightFoot = -1;
    bool haveFeet = false;
    ik::Vec3 lastLeftFoot, lastRightFoot;
    std::vector<ik::Transform> lastDrawn;
    std::vector<ik::Transform> held;
    bool holding = false;
    double holdS = 0.0;       // this hold so far
    double holdStillS = 0.0;  // ... the animation's pelvis no longer walking
    bool holdDone = false;    // this lock's hold has ended (one hold per lock)
    // The walk-in under the lock (research/110): its number, where it started and ends, its progress, and the way chosen for it.
    std::uint64_t walkSerial = 0;
    ik::Vec3 walkStart;
    ik::Vec3 walkAnchor;
    double walkStartUnits = 0.0;
    double walkNowUnits = 0.0;
    double walkProgress = 0.0;
    double walkS = 0.0;
    std::uint64_t chosenFor = 0;
    WalkIn chosen = WalkIn::Lock;
    // The on-the-spot guard (research/110 section 12, ik::inertial::StepSpotGuard), and the drawn pose from just before the legs
    // began stepping in place (what the guard holds: no step shown); whether this hold was counted.
    ik::inertial::SpotGuard guard;
    bool wasInPlace = false;
    std::vector<ik::Transform> beforeWalk;
    bool guardCounted = false;
    bool haveRawFeet = false;      // the animation's own feet last call (before the lock): a step or a sway
    ik::Vec3 rawLeftFoot, rawRightFoot;
    double guardHeldS = 0.0;       // the guard's hold under way: how long, the pelvis's path, the fastest foot (its log line)
    double guardPelvisUnits = 0.0;
    double guardFootMax = 0.0;
    ik::Affine lastToWorld;        // the component's local-to-world last call: the lock's anchor kept in the world as it turns
    bool haveToWorld = false;
};

// The way the walk under the lock takes now: the adapter's for this walk, else the request's default.
WalkIn WayNow(Entry const& e) {
    if (!e.lock.locked) return WalkIn::Lock;
    if (e.chosenFor != 0 && e.chosenFor == e.walkSerial) return e.chosen;
    if (gWalkInChoose) return WalkIn::Stand;
    return gWalkInHold ? WalkIn::Hold : WalkIn::Lock;
}
// Game thread only. Made on first use (no static initializer: a game that never publishes, ME1, links none of this file).
std::unordered_map<ue3::Object const*, Entry>& Entries() {
    static std::unordered_map<ue3::Object const*, Entry> entries;
    return entries;
}
std::deque<Absorbed>& AbsorbedQueue() {
    static std::deque<Absorbed> queue;
    return queue;
}
void NoteAbsorbed(Absorbed a) {
    std::deque<Absorbed>& q = AbsorbedQueue();
    q.push_back(std::move(a));
    while (q.size() > kMaxAbsorbed) q.pop_front();
}

bool ReadGuarded(ue3::Object* mesh, skeleton::BoneAtom* out, int capacity, int* count, ik::Affine* outToWorld) {
    __try {
        std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(mesh);
        int const n = static_cast<int>(bases.size());
        if (n <= 0 || n > capacity) return false;
        for (int i = 0; i < n; ++i) out[i] = bases[static_cast<std::size_t>(i)];
        *count = n;
        *outToWorld = skeleton::LocalToWorld(mesh);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true);
        return false;
    }
}

bool WriteGuarded(ue3::Object* mesh, skeleton::BoneAtom const* atoms, int n) {
    __try {
        std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(mesh);
        if (static_cast<int>(bases.size()) != n) return false;
        for (int i = 0; i < n; ++i) bases[static_cast<std::size_t>(i)] = atoms[i];
        write_journal::Wrote("ScenePose.bones", bases.data(), static_cast<std::size_t>(n) * sizeof(skeleton::BoneAtom));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true);
        return false;
    }
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The skeleton's parents and which bones are blended: all but those below the head (the face: its own local motion, the lip sync,
// on the blended head). False if the skeleton can't be read or its parents don't come before their children.
bool Bind(ue3::Object* mesh, Entry& e) {
    int const count = skeleton::RefBoneCount(mesh);
    if (count <= 0 || count > kMaxBones) return false;
    std::uint64_t const key = skeleton::RefBoneKey(mesh, 0);
    if (e.boneCount == count && e.firstKey == key && !e.parents.empty()) return true;
    auto const skel = skeleton::ReadRefSkeleton(mesh);
    if (!skel || static_cast<int>(skel->names.size()) != count || static_cast<int>(skel->parents.size()) != count) return false;
    for (int i = 0; i < count; ++i) {
        if (skel->parents[static_cast<std::size_t>(i)] >= i) return false;  // (UE3's order: parents first)
    }
    e.boneCount = count;
    e.firstKey = key;
    e.parents = skel->parents;
    e.names = skel->names;
    e.blended.assign(static_cast<std::size_t>(count), 1);
    e.judged.assign(static_cast<std::size_t>(count), 1);
    e.pelvis = -1;
    e.leftFoot = -1;
    e.rightFoot = -1;
    int head = -1;
    for (int i = 0; i < count; ++i) {
        std::string const n = Lower(skel->names[static_cast<std::size_t>(i)]);
        if (head < 0 && n == "head") head = i;
        if (e.pelvis < 0 && n == "pelvis") e.pelvis = i;
        if (e.leftFoot < 0 && (n == "leftankle" || n == "leftfoot")) e.leftFoot = i;  // (the ME rigs' foot is the ankle)
        if (e.rightFoot < 0 && (n == "rightankle" || n == "rightfoot")) e.rightFoot = i;
        // The helpers, which jump by design and carry no skin of their own: the IK targets (LHIK, RHIK), the IK poles (*-Swivel:
        // LeftShoulder-Swivel jumped 134 cm with nothing drawn moving), the root's God and Camera.
        bool const helper = (n.size() >= 2 && n.compare(n.size() - 2, 2, "ik") == 0) || n.find("swivel") != std::string::npos || n == "god" ||
            n == "camera";
        if (helper) e.judged[static_cast<std::size_t>(i)] = 0;
    }
    e.lock = {};
    e.haveRaw = false;
    e.haveFeet = false;
    e.lastDrawn.clear();
    e.held.clear();
    e.holding = false;
    e.holdDone = false;
    e.guard = {};
    e.wasInPlace = false;
    e.beforeWalk.clear();
    e.guardCounted = false;
    e.haveRawFeet = false;
    e.haveToWorld = false;
    e.walkSerial = 0;
    e.chosenFor = 0;
    int face = 0;
    if (head >= 0) {
        std::vector<std::uint8_t> under(static_cast<std::size_t>(count), 0);
        for (int i = head + 1; i < count; ++i) {
            int const p = e.parents[static_cast<std::size_t>(i)];
            if (p == head || (p >= 0 && under[static_cast<std::size_t>(p)] != 0)) {
                under[static_cast<std::size_t>(i)] = 1;
                e.blended[static_cast<std::size_t>(i)] = 0;
                ++face;
            }
        }
    }
    ik::inertial::Reset(e.state);
    e.stats.bones = count;
    e.stats.face = face;
    log::Info("scene pose: {:#x}'s skeleton bound: {} bones, {} of them the face's (below {}), left to the animation",
        reinterpret_cast<std::uintptr_t>(mesh), count, face, head >= 0 ? skel->names[static_cast<std::size_t>(head)] : std::string("no head bone"));
    return true;
}

double SecondsSincePublish() {
    return gFirstPublishMs != 0 ? static_cast<double>(GetTickCount64() - gFirstPublishMs) / 1000.0 : 0.0;
}

} // namespace

void Publish(Request request) {
    gPublishThread.store(GetCurrentThreadId(), std::memory_order_release);
    if (gQpcPerSecond == 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        gQpcPerSecond = static_cast<double>(f.QuadPart);
    }
    gSettings = request.settings;
    gRootLock = request.rootLock;
    gWalkInHold = request.walkInHold;
    gWalkInChoose = request.walkInChoose;
    gStepOnSpot = request.stepOnSpot;
    gPublishedMs = GetTickCount64();
    if (gFirstPublishMs == 0) gFirstPublishMs = gPublishedMs;
    if (request.meshes.size() > static_cast<std::size_t>(kMaxPeople)) request.meshes.resize(kMaxPeople);
    // Meshes no longer published lose their state (a blend never resumes from a stale pose).
    for (auto it = Entries().begin(); it != Entries().end();) {
        bool const kept = std::find(request.meshes.begin(), request.meshes.end(), it->first) != request.meshes.end();
        it = kept ? std::next(it) : Entries().erase(it);
    }
    bool const broken = gBroken.load();
    for (int i = 0; i < kMaxPeople; ++i) {
        ue3::Object const* const mesh = !broken && i < static_cast<int>(request.meshes.size()) ? request.meshes[static_cast<std::size_t>(i)] : nullptr;
        gWanted[static_cast<std::size_t>(i)].store(mesh, std::memory_order_release);
        if (mesh != nullptr && Entries().find(mesh) == Entries().end()) {
            Entry e;
            e.stats.mesh = const_cast<ue3::Object*>(mesh);
            Entries().emplace(mesh, std::move(e));
        }
    }
}

void Clear() {
    for (auto& w : gWanted) w.store(nullptr, std::memory_order_release);
    Entries().clear();
    AbsorbedQueue().clear();
    gFirstPublishMs = 0;
}

std::vector<Absorbed> TakeAbsorbed() {
    std::deque<Absorbed>& q = AbsorbedQueue();
    std::vector<Absorbed> out(std::make_move_iterator(q.begin()), std::make_move_iterator(q.end()));
    q.clear();
    return out;
}

bool Wants(ue3::Object const* component) {
    if (component == nullptr) return false;
    for (auto const& w : gWanted) {
        if (w.load(std::memory_order_relaxed) == component) return true;
    }
    return false;
}

void AfterPose(ue3::Object* component, float /*deltaTime*/) {
    if (gBroken.load() || GetCurrentThreadId() != gPublishThread.load(std::memory_order_acquire)) return;
    std::uint64_t const nowMs = GetTickCount64();
    if (nowMs >= gPublishedMs && nowMs - gPublishedMs > kStaleMs) return;
    auto const found = Entries().find(component);
    if (found == Entries().end()) return;
    Entry& e = found->second;
    LARGE_INTEGER start;
    QueryPerformanceCounter(&start);
    ++e.stats.calls;
    if (!Bind(component, e)) {
        e.stats.lastReject = "the skeleton can't be read";
        ++gRejected;
        return;
    }
    thread_local std::array<skeleton::BoneAtom, kMaxBones> atoms{};
    thread_local std::vector<ik::Transform> pose;
    int count = 0;
    ik::Affine toWorld;
    if (!ReadGuarded(component, atoms.data(), kMaxBones, &count, &toWorld) || count != e.boneCount) {
        e.stats.lastReject = "the pose can't be read (not composed yet, or another bone count)";
        ++gRejected;
        return;
    }
    pose.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) pose[static_cast<std::size_t>(i)] = skeleton::ToTransform(atoms[static_cast<std::size_t>(i)]);
    double const dt = e.last.QuadPart != 0 && gQpcPerSecond > 0.0
        ? static_cast<double>(start.QuadPart - e.last.QuadPart) / gQpcPerSecond
        : 1.0;  // the first call only records (Advance primes)
    e.last = start;
    // The root lock first (a line's start pose metres off the pawn drawn where the person stood), then the blend of what is left.
    double const stepS = dt < 0.002 ? 0.0 : dt;  // (two calls in the same frame, a forced update, are the same frame)
    double rawJump = 0.0;  // the animation's pelvis against its last call (what a pop absorbed: research/103's calibration)
    double rawFlatSpeed = 0.0;  // ... its flat speed (units/s): the walk-in still walking (lane STAGE1's hold)
    if (e.pelvis >= 0 && e.pelvis < count) {
        ik::Vec3 const raw = pose[static_cast<std::size_t>(e.pelvis)].translation;
        if (e.haveRaw && stepS > 0.0) {
            rawJump = ik::Length(raw - e.rawPelvis);
            rawFlatSpeed = std::hypot(raw.x - e.rawPelvis.x, raw.y - e.rawPelvis.y) / stepS;
        }
        e.rawPelvis = raw;
        e.haveRaw = true;
    }
    double rawFootSpeed = 0.0;  // the animation's faster foot (flat, component space): a step, where a sway keeps both planted
    if (e.leftFoot >= 0 && e.rightFoot >= 0 && e.leftFoot < count && e.rightFoot < count) {
        ik::Vec3 const l = pose[static_cast<std::size_t>(e.leftFoot)].translation;
        ik::Vec3 const r = pose[static_cast<std::size_t>(e.rightFoot)].translation;
        if (e.haveRawFeet && stepS > 0.0) {
            rawFootSpeed = std::max(std::hypot(l.x - e.rawLeftFoot.x, l.y - e.rawLeftFoot.y),
                               std::hypot(r.x - e.rawRightFoot.x, r.y - e.rawRightFoot.y)) / stepS;
        }
        e.rawLeftFoot = l;
        e.rawRightFoot = r;
        e.haveRawFeet = true;
    }
    constexpr double kWalkingUnitsPerS = 15.0;
    WalkIn way = WalkIn::Lock;
    if (e.pelvis >= 0 && e.pelvis < count) {
        ik::Vec3 const raw = pose[static_cast<std::size_t>(e.pelvis)].translation;
        ik::Vec3 const flat{raw.x, raw.y, 0.0};
        // A held body turns where it stands: the anchor kept where it is in the world as the component turns (the owner's report of
        // 2026-12-10: the debriefing's held Jacob and Miranda swung round their pawns on 6.4 m circles as the pawns turned).
        if (e.lock.locked && e.haveToWorld) {
            ik::Vec3 const was = e.lock.anchor;
            e.lock.anchor = ik::inertial::KeepAnchorOnTurn(e.lock.anchor, e.lastToWorld, toWorld);
            e.walkAnchor = ik::inertial::KeepAnchorOnTurn(e.walkAnchor, e.lastToWorld, toWorld);
            double const r = std::hypot(was.x, was.y);
            if (r > 1.0) {
                double const turned = std::abs(std::remainder(std::atan2(e.lock.anchor.y, e.lock.anchor.x) - std::atan2(was.y, was.x),
                    2.0 * 3.14159265358979323846));
                e.stats.lockTurnDeg += turned * (180.0 / 3.14159265358979323846);
            }
        }
        e.lastToWorld = toWorld;
        e.haveToWorld = true;
        ik::inertial::RootLock const before = e.lock;
        ik::Vec3 shift = ik::inertial::StepRootLock(e.lock, raw, stepS > 0.0 ? stepS : 0.0, gRootLock);
        if (e.lock.locks != before.locks) {
            ++e.stats.locks;
            Absorbed a;
            a.mesh = component;
            a.ms = GetTickCount64();
            a.kind = "root lock";
            a.pelvisUnits = ik::Length(shift);
            a.boneUnits = rawJump;
            a.bone = e.names[static_cast<std::size_t>(e.pelvis)];
            NoteAbsorbed(std::move(a));
            // A new walk (research/110): where it starts and ends, its way the request's default until the adapter chooses.
            e.walkSerial = e.lock.locks;
            e.walkStart = flat;
            e.walkAnchor = e.lock.anchor;
            e.walkStartUnits = ik::Length(flat - e.lock.anchor);
            e.walkProgress = 0.0;
            e.walkS = 0.0;
        }
        if (e.lock.locked) {
            e.walkNowUnits = ik::Length(flat - e.lock.anchor);
            e.walkProgress = std::max(e.walkProgress, e.walkStartUnits > 1.0 ? std::clamp(1.0 - e.walkNowUnits / e.walkStartUnits, 0.0, 1.0) : 1.0);
            e.walkS += stepS;
        }
        way = WayNow(e);
        if (way == WalkIn::Release) {
            // The walk plays as the game made it from here (out of the player's sight: the adapter's rule); the jump to the
            // animation's place is the blend's.
            e.lock.locked = false;
            e.lock.anchor = flat;
            shift = {};
            ++e.stats.walkReleases;
        }
        if (ik::Length(shift) > 0.0) {
            for (ik::Transform& t : pose) t.translation = t.translation + shift;
            ++e.stats.lockedPoses;
            e.stats.maxLockUnits = std::max(e.stats.maxLockUnits, ik::Length(shift));
        }
        if (e.lock.locked && stepS > 0.0) {
            e.stats.lockedS += stepS;
            if (way == WalkIn::Carry) e.stats.carryS += stepS;
        }
    }
    // The guard (research/110 section 12, ik::inertial::StepSpotGuard): legs never step on the spot. A body under the lock whose
    // animation steps (a foot moving, the pelvis walking) while it goes nowhere in the world (the component's origin: a carry or the
    // game moving the pawn is travel) is held still, from the pose drawn just before it began stepping in place, until it travels with
    // its walk, the steps stop, the lock lets go or a way that holds takes over. A sway (the feet planted) is not held. Every way but
    // Release; off only for the lock A/B (Request::stepOnSpot).
    bool const guard = ik::inertial::StepSpotGuard(e.guard, rawFlatSpeed, rawFootSpeed,
        ik::TransformPoint(toWorld, ik::Vec3{}), stepS, e.lock.locked, !gStepOnSpot && way != WalkIn::Release);
    if (e.guard.inPlace && !e.wasInPlace && e.lastDrawn.size() == static_cast<std::size_t>(count)) e.beforeWalk = e.lastDrawn;
    e.wasInPlace = e.guard.inPlace;
    // The walk-in held (Request::walkInHold, lane STAGE1; WalkIn::Stand, research/110; the guard): while the lock holds and the
    // animation's pelvis still walks, the body drawn as it was when the lock began (the face's bones the animation's on it); then the
    // blend carries it into the animation's pose. Hold: at most kHoldMaxS, or once the pelvis stands still. Stand: until the walk has
    // arrived (most of the way and still), at most kStandMaxS. The guard: as above, as long as it lasts.
    constexpr double kHoldMaxS = 2.0;
    constexpr double kStandMaxS = 20.0;
    bool releasedHold = false;
    bool const wayHolds = (way == WalkIn::Hold || way == WalkIn::Stand) && !e.holdDone;
    if ((wayHolds || guard) && e.lock.locked && e.lastDrawn.size() == static_cast<std::size_t>(count)) {
        if (!e.holding) {
            e.holding = true;
            // The guard's hold from the pose just before the animation began walking (no step shown); a way's from the last drawn.
            e.held = !wayHolds && e.beforeWalk.size() == static_cast<std::size_t>(count) ? e.beforeWalk : e.lastDrawn;
            e.holdS = 0.0;
            e.holdStillS = 0.0;
        }
        e.holdS += stepS;
        e.holdStillS = rawFlatSpeed < kWalkingUnitsPerS ? e.holdStillS + stepS : 0.0;
        if (way == WalkIn::Stand) e.stats.standS += stepS;
        if (guard && !wayHolds) e.stats.guardS += stepS;
        if (wayHolds) {
            bool const arrived = way == WalkIn::Stand ? e.walkProgress >= 0.85 && e.holdStillS >= 0.25 : e.holdStillS >= 0.25;
            if (e.holdS > (way == WalkIn::Stand ? kStandMaxS : kHoldMaxS) || arrived) {
                e.holdDone = true;  // (once per lock)
                if (!guard) {
                    e.holding = false;  // the walk-in arrived where it stops (or it is too long to hold): the lock's shifted pose from now
                    releasedHold = true;
                }
            }
        }
    } else if (e.holding) {
        e.holding = false;
        releasedHold = true;
    }
    if (guard && !wayHolds) {
        if (!e.guardCounted) {
            ++e.stats.guards;  // (a hold the guard keeps past a way's: counted once it is the guard's)
            e.guardCounted = true;
            e.guardHeldS = 0.0;
            e.guardPelvisUnits = 0.0;
            e.guardFootMax = 0.0;
        }
        e.guardHeldS += stepS;
        if (rawJump <= gRootLock.jumpUnits) e.guardPelvisUnits += rawFlatSpeed * stepS;
        e.guardFootMax = std::max(e.guardFootMax, rawFootSpeed * stepS <= gRootLock.jumpUnits ? rawFootSpeed : 0.0);
    }
    if (!guard && e.guardCounted) {
        // Each of the guard's holds (the first 20 a body): what it held, so a hold of something that is no walk can be found.
        if (e.stats.guards <= 20) {
            log::Info("scene pose: {:#x}: the guard held {:.2f} s (the pelvis {:.0f} cm/s, a foot at most {:.0f} cm/s); the walk under the "
                      "lock {}: {:.0f}% of {:.0f} cm, {}, {}", reinterpret_cast<std::uintptr_t>(component), e.guardHeldS,
                e.guardHeldS > 0.0 ? e.guardPelvisUnits / e.guardHeldS : 0.0, e.guardFootMax, e.walkSerial, e.walkProgress * 100.0,
                e.walkStartUnits, Name(way), e.lock.locked ? "still locked" : "the lock let go");
        }
        e.guardCounted = false;
    }
    if (!e.lock.locked) e.holdDone = false;
    // On the spot (the audit's walk-on-spot): the legs drawn stepping while the body goes nowhere: never under the guard but for the
    // lock A/B (Request::stepOnSpot).
    bool const onSpot = e.guard.inPlace && !e.holding;
    if (onSpot) e.stats.onSpotS += stepS;
    if (e.holding) {
        thread_local std::vector<ik::Transform> animated;
        animated.assign(pose.begin(), pose.end());
        for (int i = 0; i < count; ++i) {
            std::size_t const u = static_cast<std::size_t>(i);
            int const p = e.parents[u];
            if (e.blended[u] != 0 || p < 0) {
                pose[u] = e.held[u];
            } else {
                pose[u] = ik::Compose(ik::Relative(animated[u], animated[static_cast<std::size_t>(p)]), pose[static_cast<std::size_t>(p)]);
            }
        }
        ++e.stats.heldPoses;
    }
    bool const shifted = e.lock.locked || e.holding;
    ik::inertial::Step const step = ik::inertial::Advance(e.state, pose, e.parents, e.blended, stepS, gSettings, e.judged);
    if (releasedHold) {
        ++e.stats.holdReleases;
        e.stats.maxHoldGapUnits = std::max(e.stats.maxHoldGapUnits, step.gapUnits);
    }
    if (step.popped) e.stats.maxBlendS = std::max(e.stats.maxBlendS, step.blendS);
    if (step.refused) {
        ++e.stats.refused;
        e.stats.maxRefusedUnits = std::max(e.stats.maxRefusedUnits, step.gapUnits);
    }
    if (step.popped || step.refused) {
        Absorbed a;
        a.mesh = component;
        a.ms = GetTickCount64();
        a.kind = step.refused ? "refused" : "pose blend";
        a.pelvisUnits = rawJump;
        a.boneUnits = step.popUnits;
        a.boneDeg = step.popDeg;
        a.bone = step.popBone >= 0 && static_cast<std::size_t>(step.popBone) < e.names.size() ? e.names[static_cast<std::size_t>(step.popBone)]
                                                                                              : std::string();
        a.gapUnits = step.gapUnits;
        a.blendS = step.blendS;
        NoteAbsorbed(std::move(a));
    }
    if (step.popped) {
        ++e.stats.pops;
        e.stats.lastPopBone = step.popBone;
        e.stats.lastPopName = step.popBone >= 0 && static_cast<std::size_t>(step.popBone) < e.names.size()
            ? e.names[static_cast<std::size_t>(step.popBone)] : std::string();
        e.stats.lastPopUnits = step.popUnits;
        e.stats.lastPopDeg = step.popDeg;
        e.stats.lastPopAtS = SecondsSincePublish();
    }
    if (step.wrote || shifted) {
        for (int i = 0; i < count; ++i) atoms[static_cast<std::size_t>(i)] = skeleton::ToAtom(pose[static_cast<std::size_t>(i)]);
        if (WriteGuarded(component, atoms.data(), count)) {
            ++e.stats.written;
            e.stats.lastReject = nullptr;
            e.stats.maxOffsetUnits = std::max(e.stats.maxOffsetUnits, step.offsetUnits);
            if (step.offsetDeg > e.stats.maxOffsetDeg) {
                e.stats.maxOffsetDeg = step.offsetDeg;
                if (step.offsetBone >= 0 && static_cast<std::size_t>(step.offsetBone) < e.names.size()) {
                    e.stats.maxOffsetBone = e.names[static_cast<std::size_t>(step.offsetBone)];
                }
            }
        } else {
            e.stats.lastReject = "the pose can't be written";
            ++gRejected;
        }
    }
    // What was drawn (the hold's pose when one begins), and the drawn feet's flat travel while the lock holds (lane STAGE1: the legs
    // stepping on the spot under the lock, still under a hold).
    e.lastDrawn.assign(pose.begin(), pose.end());
    if (e.leftFoot >= 0 && e.rightFoot >= 0 && e.leftFoot < count && e.rightFoot < count) {
        ik::Vec3 const l = pose[static_cast<std::size_t>(e.leftFoot)].translation;
        ik::Vec3 const r = pose[static_cast<std::size_t>(e.rightFoot)].translation;
        if (e.haveFeet && e.lock.locked && stepS > 0.0) {
            double const feet = std::hypot(l.x - e.lastLeftFoot.x, l.y - e.lastLeftFoot.y) + std::hypot(r.x - e.lastRightFoot.x, r.y - e.lastRightFoot.y);
            e.stats.lockFootUnits += feet;
            if (onSpot) e.stats.onSpotFootUnits += feet;
        }
        e.lastLeftFoot = l;
        e.lastRightFoot = r;
        e.haveFeet = true;
    }
    LARGE_INTEGER end;
    QueryPerformanceCounter(&end);
    double const micros = gQpcPerSecond > 0.0 ? static_cast<double>(end.QuadPart - start.QuadPart) * 1e6 / gQpcPerSecond : 0.0;
    e.stats.microsTotal += micros;
    e.stats.microsMax = std::max(e.stats.microsMax, micros);
}

char const* Name(WalkIn way) {
    switch (way) {
        case WalkIn::Lock: return "on the spot";
        case WalkIn::Hold: return "held";
        case WalkIn::Stand: return "stood";
        case WalkIn::Release: return "as made";
        case WalkIn::Carry: return "carried";
    }
    return "?";
}

std::optional<WalkView> Walk(ue3::Object const* mesh) {
    auto const found = Entries().find(mesh);
    if (found == Entries().end() || found->second.walkSerial == 0) return std::nullopt;
    Entry const& e = found->second;
    WalkView v;
    v.serial = e.walkSerial;
    v.locked = e.lock.locked && e.lock.locks == e.walkSerial;
    v.start = e.walkStart;
    v.anchor = e.walkAnchor;
    v.startUnits = e.walkStartUnits;
    v.nowUnits = e.walkNowUnits;
    v.progress = e.walkProgress;
    v.walkS = e.walkS;
    v.way = WayNow(e);
    v.chosen = e.chosenFor != 0 && e.chosenFor == e.walkSerial;
    return v;
}

bool Choose(ue3::Object const* mesh, std::uint64_t serial, WalkIn way) {
    auto const found = Entries().find(mesh);
    if (found == Entries().end() || serial == 0 || found->second.walkSerial != serial) return false;
    found->second.chosenFor = serial;
    found->second.chosen = way;
    return true;
}

Stats GetStats() {
    Stats s;
    s.broken = gBroken.load();
    s.rejected = gRejected;
    for (auto const& [mesh, e] : Entries()) s.people.push_back(e.stats);
    return s;
}

WalkInTotals WalkInSums() {
    WalkInTotals w;
    for (auto const& [mesh, e] : Entries()) {
        w.onSpotS += e.stats.onSpotS;
        w.onSpotFootUnits += e.stats.onSpotFootUnits;
        w.standS += e.stats.standS;
        w.carryS += e.stats.carryS;
        w.releases += e.stats.walkReleases;
        w.guards += e.stats.guards;
        w.guardS += e.stats.guardS;
    }
    return w;
}

void ResetPeriod() {
    for (auto& [mesh, e] : Entries()) {
        e.stats.maxOffsetUnits = 0.0;
        e.stats.maxOffsetDeg = 0.0;
    }
}

} // namespace mevr::engine::scene_pose
