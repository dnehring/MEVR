// SPDX-License-Identifier: MIT
#include "engine/ClipPose.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/Stance.hpp"
#include "core/ik/TwoHand.hpp"
#include "engine/Skeleton.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mevr::engine::clip_pose {
namespace {

constexpr int kMaxBones = 512;

std::atomic<ue3::Object const*> gWanted{nullptr};
std::atomic<DWORD> gPublishThread{0};
ue3::Object* gBody = nullptr;
std::shared_ptr<ik::clip::Clip const> gClip;
double gRate = 1.0;
double gSeconds = 0.0;
double gTimeScale = 1.0;
// The blend into a new clip (Play): from the clip before on the same body (gFromClip, its time and each new bone's index in it),
// else from the game's own animation; weight by smoothstep over kBlendS.
constexpr double kBlendS = 0.4;
std::shared_ptr<ik::clip::Clip const> gFromClip;
double gFromSeconds = 0.0;
std::vector<int> gFromIndex;
double gBlendLeft = 0.0;
// Release: the clip's weight fading to the game's pose over kBlendS, then Stop.
bool gReleasing = false;
double gReleaseLeft = 0.0;
LARGE_INTEGER gLastCall{};
std::atomic<bool> gBroken{false};
Stats gStats;

Stance gStance;

struct Binding {
    int boneCount = 0;
    std::vector<int> parents;
    std::vector<int> mapped;   // per clip bone: the mesh's index
    int root = -1;
    // The stance (SetStance): per clip bone whether it plays, the mesh's bones kept on the game's rotation, the turned bones.
    bool stanced = false;
    std::vector<char> played;
    std::vector<int> keep;
    int turn = -1;
    int twist = -1;
    int alignFrom[2] = {-1, -1};
    int alignTo[2] = {-1, -1};
    int chest = -1;
    std::vector<ik::stance::Arm> arms;
    int gripAnchor = -1;
};
std::unordered_map<ue3::Object const*, Binding> gBindings;  // per body component

bool ReadGuarded(ue3::Object* mesh, skeleton::BoneAtom* out, int capacity, int* count) {
    __try {
        std::span<skeleton::BoneAtom> const bases = skeleton::SpaceBases(mesh);
        int const n = static_cast<int>(bases.size());
        if (n <= 0 || n > capacity) {
            return false;
        }
        for (int i = 0; i < n; ++i) {
            out[i] = bases[static_cast<std::size_t>(i)];
        }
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
        if (static_cast<int>(bases.size()) != n) {
            return false;
        }
        for (int i = 0; i < n; ++i) {
            bases[static_cast<std::size_t>(i)] = atoms[i];
        }
        write_journal::Wrote("ClipPose.bones", bases.data(), static_cast<std::size_t>(n) * sizeof(skeleton::BoneAtom));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true);
        return false;
    }
}

Binding const* Bind(ue3::Object* body) {
    int const count = skeleton::RefBoneCount(body);
    auto it = gBindings.find(body);
    if (it != gBindings.end() && it->second.boneCount == count) {
        return &it->second;  // one body played at a time; cleared by a Play of other bones or on another body
    }
    auto const skel = skeleton::ReadRefSkeleton(body);
    if (!skel || count <= 0 || static_cast<int>(skel->names.size()) != count || count > kMaxBones) {
        return nullptr;
    }
    Binding b;
    b.boneCount = count;
    b.parents = skel->parents;
    std::unordered_map<std::string, int> index;
    for (int i = 0; i < count; ++i) {
        index.emplace(skel->names[static_cast<std::size_t>(i)], i);
    }
    for (std::string const& name : gClip->bones) {
        auto const found = index.find(name);
        b.mapped.push_back(found != index.end() ? found->second : -1);
    }
    auto const root = index.find("Root");
    b.root = root != index.end() ? root->second : -1;
    b.stanced = !gStance.play.empty() || !gStance.keep.empty() || !gStance.turnBone.empty();
    for (std::string const& name : gClip->bones) {
        b.played.push_back(gStance.play.empty() || std::find(gStance.play.begin(), gStance.play.end(), name) != gStance.play.end());
    }
    for (std::string const& name : gStance.keep) {
        if (auto const found = index.find(name); found != index.end()) b.keep.push_back(found->second);
    }
    auto const indexOf = [&](std::string const& name) {
        auto const found = index.find(name);
        return found != index.end() ? found->second : -1;
    };
    b.turn = gStance.turnBone.empty() ? -1 : indexOf(gStance.turnBone);
    b.twist = gStance.twistBone.empty() ? -1 : indexOf(gStance.twistBone);
    for (int s = 0; s < 2; ++s) {
        b.alignFrom[s] = gStance.alignFrom[s].empty() ? -1 : indexOf(gStance.alignFrom[s]);
        b.alignTo[s] = gStance.alignTo[s].empty() ? -1 : indexOf(gStance.alignTo[s]);
        ik::stance::Arm const arm{indexOf(gStance.arms[s][0]), indexOf(gStance.arms[s][1]), indexOf(gStance.arms[s][2])};
        if (arm.shoulder >= 0 && arm.elbow >= 0 && arm.wrist >= 0) b.arms.push_back(arm);
    }
    b.chest = gStance.chestBone.empty() ? -1 : indexOf(gStance.chestBone);
    b.gripAnchor = gStance.gripAnchor.empty() ? -1 : indexOf(gStance.gripAnchor);
    if (b.stanced) {
        bool const aligned = b.alignFrom[0] >= 0 && b.alignFrom[1] >= 0 && b.alignTo[0] >= 0 && b.alignTo[1] >= 0;
        log::Info("clip pose: stance: {} of the clip's bones play, {} of {} kept on the game's aim, turn {} ({:+.0f} deg{}), twist {} ({:.2f})",
            std::count(b.played.begin(), b.played.end(), char{1}), b.keep.size(), gStance.keep.size(),
            b.turn >= 0 ? gStance.turnBone : std::string("none"), gStance.turnDeg,
            aligned ? std::format(" from {}-{} laid on the game's {}-{}", gStance.alignFrom[0], gStance.alignFrom[1], gStance.alignTo[0],
                                  gStance.alignTo[1])
                    : std::string(gStance.alignFrom[0].empty() ? "" : "; alignment bones missing: from the pawn's facing"),
            b.twist >= 0 ? gStance.twistBone : std::string("none"), gStance.twistShare);
    }
    int const found = static_cast<int>(std::count_if(b.mapped.begin(), b.mapped.end(), [](int i) { return i >= 0; }));
    log::Info("clip pose: {} of the clip's {} bones found on {:#x}'s skeleton ({} bones){}", found, b.mapped.size(),
        reinterpret_cast<std::uintptr_t>(body), count, b.root < 0 ? "; no Root bone" : "");
    return &gBindings.insert_or_assign(body, std::move(b)).first->second;
}

double Smoothstep(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

} // namespace

void Play(ue3::Object* body, std::shared_ptr<ik::clip::Clip const> clip, double rate, double startSeconds) {
    gPublishThread.store(GetCurrentThreadId(), std::memory_order_release);
    // A new clip blends in over kBlendS from what the body showed: the clip playing before on the same body, else the game's
    // own animation. A clip that started at once snapped the whole pose in one frame, and the hair simulation took the head's
    // jump as a kick (the owner, 2026-11-19: the hair "re-triggers" when the animation restarts). A clip half faded out
    // (Release) shows mostly the game's pose: from there.
    bool const fromClip = !gReleasing || Smoothstep(gReleaseLeft / kBlendS) >= 0.5;
    if (body != nullptr && body == gBody && gClip != nullptr && clip != nullptr && fromClip) {
        gFromClip = gClip;
        gFromSeconds = gSeconds;
        gFromIndex.assign(clip->bones.size(), -1);
        for (std::size_t k = 0; k < clip->bones.size(); ++k) {
            auto const found = std::find(gFromClip->bones.begin(), gFromClip->bones.end(), clip->bones[k]);
            if (found != gFromClip->bones.end()) gFromIndex[k] = static_cast<int>(found - gFromClip->bones.begin());
        }
    } else {
        gFromClip.reset();
        gFromIndex.clear();
    }
    gBlendLeft = kBlendS;
    gReleasing = false;
    gReleaseLeft = 0.0;
    // The binding maps the clip's bones onto the body's: kept across a switch between clips of one retarget (the movement
    // driver's runs), rebuilt for another body or other bones.
    if (body != gBody || gClip == nullptr || clip == nullptr || gClip->bones != clip->bones) {
        gBindings.clear();
    }
    gBody = body;
    gClip = std::move(clip);
    gRate = rate;
    gSeconds = std::isfinite(startSeconds) ? startSeconds : 0.0;
    gLastCall = {};
    gStats = {};
    gStats.body = body;
    gStats.clip = gClip != nullptr ? gClip->name : std::string();
    gWanted.store(body != nullptr && gClip != nullptr && !gBroken.load() ? body : nullptr);
}

void SetTimeScale(double scale) {
    gTimeScale = std::clamp(scale, 0.0, 4.0);
}

void Seek(double seconds, double rate) {
    gSeconds = seconds;
    gRate = rate;
    gStats.seconds = seconds;
}

void Stop() {
    gWanted.store(nullptr);
    gBody = nullptr;
    gClip.reset();
    gFromClip.reset();
    gBlendLeft = 0.0;
    gReleasing = false;
    gReleaseLeft = 0.0;
    gStance = {};
    gBindings.clear();
}

void SetStance(Stance stance) {
    gStance = std::move(stance);
    gBindings.clear();  // the binding holds the stance's bones
}

void Release() {
    if (gClip == nullptr || gReleasing) {
        return;
    }
    gReleasing = true;
    gReleaseLeft = kBlendS;
}

void SetRate(double rate) {
    if (std::isfinite(rate)) {
        gRate = rate;
    }
}

bool Wants(ue3::Object const* component) {
    return component != nullptr && gWanted.load(std::memory_order_relaxed) == component;
}

void AfterPose(ue3::Object* component, float deltaTime) {
    if (GetCurrentThreadId() != gPublishThread.load(std::memory_order_acquire) ||
        component != gBody || gClip == nullptr || gBroken.load()) {
        return;
    }
    ++gStats.calls;
    // The step: the engine's, else the clock's (a component the engine updates without a delta).
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    double dt = deltaTime;
    if (!(dt > 0.0f) && gLastCall.QuadPart != 0) {
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        dt = static_cast<double>(now.QuadPart - gLastCall.QuadPart) / static_cast<double>(freq.QuadPart);
    }
    gLastCall = now;
    double const advance = std::clamp(dt, 0.0, 0.1) * gRate * gTimeScale;
    gSeconds += advance;
    gStats.seconds = gSeconds;
    // The blend's weight: smoothstep over kBlendS of the clip's own time (slowed with it); a release fades it back out.
    double weight = 1.0;
    if (gBlendLeft > 0.0) {
        gBlendLeft = std::max(0.0, gBlendLeft - std::clamp(dt, 0.0, 0.1) * gTimeScale);
        weight = Smoothstep(1.0 - gBlendLeft / kBlendS);
    }
    if (gReleasing) {
        gReleaseLeft = std::max(0.0, gReleaseLeft - std::clamp(dt, 0.0, 0.1) * gTimeScale);
        if (gReleaseLeft <= 0.0) {
            Stop();  // faded out: the game's pose as it composed it
            return;
        }
        weight *= Smoothstep(gReleaseLeft / kBlendS);
        gFromClip.reset();  // fading to the game's pose, not to a clip before
    }

    Binding const* const binding = Bind(component);
    if (binding == nullptr || binding->root < 0) {
        gStats.lastReject = "the body's skeleton can't be read, or has no Root";
        return;
    }
    gStats.mappedFound = static_cast<int>(std::count_if(binding->mapped.begin(), binding->mapped.end(), [](int i) { return i >= 0; }));
    if (gStats.mappedFound != static_cast<int>(binding->mapped.size())) {
        gStats.lastReject = "the body lacks some of the clip's bones";
        return;
    }
    thread_local std::array<skeleton::BoneAtom, kMaxBones> atoms;
    int count = 0;
    if (!ReadGuarded(component, atoms.data(), kMaxBones, &count) || count != binding->boneCount) {
        gStats.lastReject = "the pose can't be read (not composed yet, or another bone count)";
        return;
    }
    thread_local std::vector<ik::Transform> world;
    thread_local std::vector<ik::Transform> local;
    world.resize(static_cast<std::size_t>(count));
    local.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        world[static_cast<std::size_t>(i)] = skeleton::ToTransform(atoms[static_cast<std::size_t>(i)]);
    }
    for (int i = 0; i < count; ++i) {
        int const p = binding->parents[static_cast<std::size_t>(i)];
        local[static_cast<std::size_t>(i)] = p >= 0 ? ik::Relative(world[static_cast<std::size_t>(i)], world[static_cast<std::size_t>(p)])
                                                    : world[static_cast<std::size_t>(i)];
    }
    ik::clip::Sample sample = ik::clip::At(*gClip, gSeconds);
    std::optional<ik::clip::Sample> from;
    if (weight < 1.0 && gFromClip != nullptr) {
        // The clip before kept at this one's point of the stride while it fades (both feet land together), else run on.
        gFromSeconds = gFromClip->HasPhase() && gClip->HasPhase()
            ? ik::clip::SecondsAtPhase(*gFromClip, ik::clip::GaitPhase(*gClip, gSeconds)) : gFromSeconds + advance;
        from = ik::clip::At(*gFromClip, gFromSeconds);
    }
    for (std::size_t k = 0; k < binding->mapped.size() && k < sample.locals.size(); ++k) {
        if (binding->stanced && !binding->played[k]) {
            continue;  // the game's (a stance's upper body)
        }
        int const mappedBone = binding->mapped[k];
        if (mappedBone < 0 || mappedBone >= count) {
            continue;
        }
        ik::Quat& bone = local[static_cast<std::size_t>(mappedBone)].rotation;
        if (weight < 1.0) {
            // From the clip before (the same bone by name), else the game's own pose of it.
            int const f = from && k < gFromIndex.size() ? gFromIndex[k] : -1;
            ik::Quat const base = f >= 0 && static_cast<std::size_t>(f) < from->locals.size()
                ? from->locals[static_cast<std::size_t>(f)]
                : bone;
            bone = ik::Slerp(base, sample.locals[k], weight);
        } else {
            bone = sample.locals[k];
        }
    }
    if (weight < 1.0) {
        // The root's sway and height likewise: from the clip before, else none of the clip's (the game's place and height).
        std::size_t const r = static_cast<std::size_t>(binding->root);
        ik::Vec3 const base = from ? from->root : ik::Vec3{0.0, 0.0, world[r].translation.z};
        sample.root = base + (sample.root - base) * weight;
    }
    // The root: the game's place plus the clip's sway, at the clip's height (the bob), in component space.
    {
        std::size_t const r = static_cast<std::size_t>(binding->root);
        gStats.rootBefore = world[r].translation;
        if (!binding->mapped.empty() && binding->mapped.front() >= 0 && binding->mapped.front() < count) {
            gStats.pelvisBefore = world[static_cast<std::size_t>(binding->mapped.front())].translation;
        }
        ik::Transform rootWorld = world[r];
        rootWorld.translation = {world[r].translation.x + sample.root.x, world[r].translation.y + sample.root.y, sample.root.z};
        int const p = binding->parents[r];
        local[r] = p >= 0 ? ik::Relative(rootWorld, world[static_cast<std::size_t>(p)]) : rootWorld;
        gStats.rootAfter = rootWorld.translation;
    }
    if (binding->stanced) {
        // The stance: the upper body on the game's rotation, the hips turned by the clip's weight (faded with it): from the
        // clip's hips laid on the game's shoulders when aligned (a first pass finds where the clip's hips lie).
        thread_local std::vector<ik::Transform> composed;
        double align = 0.0;
        if (binding->alignFrom[0] >= 0 && binding->alignFrom[1] >= 0 && binding->alignTo[0] >= 0 && binding->alignTo[1] >= 0) {
            ik::stance::Compose(world, binding->parents, local, binding->keep, {}, composed);
            align = ik::stance::YawBetween(composed, binding->alignFrom[0], binding->alignFrom[1], world, binding->alignTo[0],
                binding->alignTo[1]);
        }
        double const turn = (align + gStance.turnDeg * (3.14159265358979323846 / 180.0)) * weight;
        ik::stance::Turn turns[] = {{binding->turn, turn}, {binding->twist, turn * gStance.twistShare}, {-1, 0.0}};
        // The chest laid on the game's shoulders (a pass with the hips turned finds where the clip's lie), then the arms put
        // back on the game's gun from there (a pass with the chest turned).
        if (binding->chest >= 0 && binding->alignTo[0] >= 0 && binding->alignTo[1] >= 0) {
            ik::stance::Compose(world, binding->parents, local, binding->keep, turns, composed);
            turns[2] = {binding->chest, weight * ik::stance::YawBetween(composed, binding->alignTo[0], binding->alignTo[1], world,
                                                                          binding->alignTo[0], binding->alignTo[1])};
        }
        thread_local std::vector<ik::stance::Override> set;
        set.clear();
        gStats.gripMiss = 0.0;
        if (!binding->arms.empty()) {
            ik::stance::Compose(world, binding->parents, local, binding->keep, turns, composed);
            gStats.gripMiss = ik::stance::Grip(world, composed, binding->arms, binding->gripAnchor, set);
        }
        ik::stance::Compose(world, binding->parents, local, binding->keep, turns, composed, set);
        gStats.turnDeg = turn * 180.0 / 3.14159265358979323846;
        gStats.chestTurnDeg = turns[2].radians * 180.0 / 3.14159265358979323846;
        for (int i = 0; i < count; ++i) {
            atoms[static_cast<std::size_t>(i)] = skeleton::ToAtom(composed[static_cast<std::size_t>(i)]);
        }
    } else {
        for (int i = 0; i < count; ++i) {
            int const p = binding->parents[static_cast<std::size_t>(i)];
            world[static_cast<std::size_t>(i)] = p >= 0 ? ik::Compose(local[static_cast<std::size_t>(i)], world[static_cast<std::size_t>(p)])
                                                        : local[static_cast<std::size_t>(i)];
            atoms[static_cast<std::size_t>(i)] = skeleton::ToAtom(world[static_cast<std::size_t>(i)]);
        }
    }
    if (WriteGuarded(component, atoms.data(), count)) {
        ++gStats.written;
        gStats.lastReject = nullptr;
    } else {
        gStats.lastReject = "the pose can't be written";
    }
}

Stats GetStats() {
    Stats s = gStats;
    s.broken = gBroken.load();
    s.releasing = gReleasing;
    s.rate = gRate;
    return s;
}

} // namespace mevr::engine::clip_pose
