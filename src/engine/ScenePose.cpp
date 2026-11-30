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
ik::inertial::Settings gSettings;
ik::inertial::RootLockLimits gRootLock;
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
};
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

bool ReadGuarded(ue3::Object* mesh, skeleton::BoneAtom* out, int capacity, int* count) {
    __try {
        std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(mesh);
        int const n = static_cast<int>(bases.size());
        if (n <= 0 || n > capacity) return false;
        for (int i = 0; i < n; ++i) out[i] = bases[static_cast<std::size_t>(i)];
        *count = n;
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
    int head = -1;
    for (int i = 0; i < count; ++i) {
        std::string const n = Lower(skel->names[static_cast<std::size_t>(i)]);
        if (head < 0 && n == "head") head = i;
        if (e.pelvis < 0 && n == "pelvis") e.pelvis = i;
        // The helpers, which jump by design and carry no skin of their own: the IK targets (LHIK, RHIK), the IK poles (*-Swivel:
        // LeftShoulder-Swivel jumped 134 cm with nothing drawn moving), the root's God and Camera.
        bool const helper = (n.size() >= 2 && n.compare(n.size() - 2, 2, "ik") == 0) || n.find("swivel") != std::string::npos || n == "god" ||
            n == "camera";
        if (helper) e.judged[static_cast<std::size_t>(i)] = 0;
    }
    e.lock = {};
    e.haveRaw = false;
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
    if (gQpcPerSecond == 0.0) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        gQpcPerSecond = static_cast<double>(f.QuadPart);
    }
    gSettings = request.settings;
    gRootLock = request.rootLock;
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
    if (gBroken.load() || GetTickCount64() - gPublishedMs > kStaleMs) return;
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
    // (Game thread only: plain statics, no thread_local, so a game that never publishes gets no TLS of this file.)
    static std::array<skeleton::BoneAtom, kMaxBones> atoms{};
    static std::vector<ik::Transform> pose;
    int count = 0;
    if (!ReadGuarded(component, atoms.data(), kMaxBones, &count) || count != e.boneCount) {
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
    if (e.pelvis >= 0 && e.pelvis < count) {
        ik::Vec3 const raw = pose[static_cast<std::size_t>(e.pelvis)].translation;
        if (e.haveRaw && stepS > 0.0) rawJump = ik::Length(raw - e.rawPelvis);
        e.rawPelvis = raw;
        e.haveRaw = true;
    }
    if (e.pelvis >= 0 && e.pelvis < count) {
        ik::inertial::RootLock const before = e.lock;
        ik::Vec3 const shift = ik::inertial::StepRootLock(e.lock, pose[static_cast<std::size_t>(e.pelvis)].translation, stepS > 0.0 ? stepS : 0.0,
            gRootLock);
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
        }
        if (ik::Length(shift) > 0.0) {
            for (ik::Transform& t : pose) t.translation = t.translation + shift;
            ++e.stats.lockedPoses;
            e.stats.maxLockUnits = std::max(e.stats.maxLockUnits, ik::Length(shift));
        }
    }
    bool const shifted = e.lock.locked;
    ik::inertial::Step const step = ik::inertial::Advance(e.state, pose, e.parents, e.blended, stepS, gSettings, e.judged);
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
    LARGE_INTEGER end;
    QueryPerformanceCounter(&end);
    double const micros = gQpcPerSecond > 0.0 ? static_cast<double>(end.QuadPart - start.QuadPart) * 1e6 / gQpcPerSecond : 0.0;
    e.stats.microsTotal += micros;
    e.stats.microsMax = std::max(e.stats.microsMax, micros);
}

Stats GetStats() {
    Stats s;
    s.broken = gBroken.load();
    s.rejected = gRejected;
    for (auto const& [mesh, e] : Entries()) s.people.push_back(e.stats);
    return s;
}

void ResetPeriod() {
    for (auto& [mesh, e] : Entries()) {
        e.stats.maxOffsetUnits = 0.0;
        e.stats.maxOffsetDeg = 0.0;
    }
}

} // namespace mevr::engine::scene_pose
