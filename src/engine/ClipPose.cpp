// SPDX-License-Identifier: MIT
#include "engine/ClipPose.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Rigid.hpp"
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

struct Binding {
    int boneCount = 0;
    std::vector<int> parents;
    std::vector<int> mapped;   // per clip bone: the mesh's index
    int root = -1;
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
    gBindings.clear();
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
    if (component != gBody || gClip == nullptr || gBroken.load()) {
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
    for (std::size_t k = 0; k < binding->mapped.size(); ++k) {
        ik::Quat& bone = local[static_cast<std::size_t>(binding->mapped[k])].rotation;
        if (weight < 1.0) {
            // From the clip before (the same bone by name), else the game's own pose of it.
            int const f = from && k < gFromIndex.size() ? gFromIndex[k] : -1;
            ik::Quat const base = f >= 0 ? from->locals[static_cast<std::size_t>(f)] : bone;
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
        gStats.pelvisBefore = world[static_cast<std::size_t>(binding->mapped.front())].translation;
        ik::Transform rootWorld = world[r];
        rootWorld.translation = {world[r].translation.x + sample.root.x, world[r].translation.y + sample.root.y, sample.root.z};
        int const p = binding->parents[r];
        local[r] = p >= 0 ? ik::Relative(rootWorld, world[static_cast<std::size_t>(p)]) : rootWorld;
        gStats.rootAfter = rootWorld.translation;
    }
    for (int i = 0; i < count; ++i) {
        int const p = binding->parents[static_cast<std::size_t>(i)];
        world[static_cast<std::size_t>(i)] = p >= 0 ? ik::Compose(local[static_cast<std::size_t>(i)], world[static_cast<std::size_t>(p)])
                                                    : local[static_cast<std::size_t>(i)];
        atoms[static_cast<std::size_t>(i)] = skeleton::ToAtom(world[static_cast<std::size_t>(i)]);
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
