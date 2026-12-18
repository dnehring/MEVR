// SPDX-License-Identifier: MIT
#include "engine/SeatPose.hpp"

#include "core/WriteJournal.hpp"
#include "core/ik/SeatedBody.hpp"
#include "engine/Skeleton.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace mevr::engine::seat_pose {
namespace {

constexpr int kMaxBones = 512;
std::atomic<bool> gBroken{false};

bool ReadGuarded(ue3::Object* body, skeleton::BoneAtom* out, int expectedCount) {
    __try {
        auto const atoms = skeleton::SpaceBases(body);
        if (static_cast<int>(atoms.size()) != expectedCount) return false;
        for (int i = 0; i < expectedCount; ++i) out[i] = atoms[static_cast<std::size_t>(i)];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true, std::memory_order_release);
        return false;
    }
}

bool WriteGuarded(ue3::Object* body, skeleton::BoneAtom const* in, int expectedCount, char const* tag) {
    __try {
        auto atoms = skeleton::SpaceBases(body);
        if (static_cast<int>(atoms.size()) != expectedCount) return false;
        for (int i = 0; i < expectedCount; ++i) atoms[static_cast<std::size_t>(i)] = in[i];
        write_journal::Wrote(tag, atoms.data(), atoms.size_bytes());
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gBroken.store(true, std::memory_order_release);
        return false;
    }
}

}  // namespace

bool Bind(Seat& s, ue3::Object* body, ue3::Object* asset, ik::clip::Clip const& clip) {
    s = Seat{};
    auto ref = skeleton::ReadRefSkeleton(body);
    if (!ref || ref->parents.size() < 10 || ref->parents.size() > 512) return false;
    std::vector<int> tracks(ref->names.size(), -1);
    int pelvis = -1;
    for (std::size_t i = 0; i < ref->names.size(); ++i) {
        if (ref->parents[i] >= static_cast<int>(i)) return false;
        auto const it = std::find(clip.bones.begin(), clip.bones.end(), ref->names[i]);
        if (it != clip.bones.end()) tracks[i] = static_cast<int>(it - clip.bones.begin());
        if (ref->names[i] == "Pelvis") pelvis = static_cast<int>(i);
        if (ref->names[i] == "RightIndexFinger2") s.indexTip = static_cast<int>(i);
    }
    if (pelvis < 0) return false;
    s.rightArm = ik::FindArmChain(ref->names, ref->parents, 1);
    for (int side : {0, 1}) s.legs[side] = ik::FindLegChain(ref->names, ref->parents, side);
    s.tracks = std::move(tracks);
    s.pelvis = pelvis;
    s.parents = std::move(ref->parents);
    s.world.resize(s.parents.size());
    s.local.resize(s.parents.size());
    s.asset = asset;
    s.body = body;
    return true;
}

bool Write(Seat& s, ue3::Object* body, ue3::Object* asset, ik::clip::Clip const& clip, double seconds, ik::Vec3 anchor,
    char const* tag, Floor floor) {
    if (gBroken.load(std::memory_order_acquire) || s.body == nullptr || s.body != body || s.asset != asset) return false;
    int const count = static_cast<int>(s.parents.size());
    if (count <= 0 || count > kMaxBones || s.pelvis < 0 || s.pelvis >= count ||
        static_cast<int>(s.world.size()) != count || static_cast<int>(s.local.size()) != count ||
        static_cast<int>(s.tracks.size()) != count) {
        return false;
    }
    thread_local std::array<skeleton::BoneAtom, kMaxBones> atoms{};
    if (!ReadGuarded(body, atoms.data(), count)) return false;
    auto const sample = ik::clip::At(clip, seconds);
    for (int i = 0; i < count; ++i) {
        std::size_t const u = static_cast<std::size_t>(i);
        s.world[u] = skeleton::ToTransform(atoms[u]);
        int const p = s.parents[u];
        s.local[u] = p < 0 ? s.world[u] : ik::Relative(s.world[u], s.world[static_cast<std::size_t>(p)]);
        int const tr = s.tracks[u];
        if (tr >= 0 && static_cast<std::size_t>(tr) < sample.locals.size()) {
            s.local[u].rotation = sample.locals[static_cast<std::size_t>(tr)];
        }
    }
    for (int i = 0; i < count; ++i) {
        std::size_t const u = static_cast<std::size_t>(i);
        int const p = s.parents[u];
        s.world[u] = p < 0 ? s.local[u] : ik::Compose(s.local[u], s.world[static_cast<std::size_t>(p)]);
    }
    auto const shift = anchor - s.world[static_cast<std::size_t>(s.pelvis)].translation;
    for (int i = 0; i < count; ++i) {
        s.world[static_cast<std::size_t>(i)].translation = s.world[static_cast<std::size_t>(i)].translation + shift;
    }
    if (std::isfinite(floor.ankleUp)) {
        ik::BodyFrame const frame;  // +X ahead, +Y right, +Z up: the seat's
        for (int side : {0, 1}) {
            if (!s.legs[side]) continue;
            ik::ArmChain const& chain = *s.legs[side];
            if (chain.upper < 0 || chain.upper >= count || chain.fore < 0 || chain.fore >= count ||
                chain.hand < 0 || chain.hand >= count) {
                continue;
            }
            ik::Vec3 const hip = s.world[static_cast<std::size_t>(chain.upper)].translation;
            ik::seated_body::LegInput in;
            in.hip = hip;
            in.thigh = ik::Length(s.world[static_cast<std::size_t>(chain.fore)].translation - hip);
            in.shin = ik::Length(s.world[static_cast<std::size_t>(chain.hand)].translation -
                                 s.world[static_cast<std::size_t>(chain.fore)].translation);
            in.ankleUp = floor.ankleUp;
            in.forward = frame.forward;
            in.up = frame.up;
            ik::ArmGoal goal;
            goal.hasPole = true;
            if (std::isfinite(floor.ankleAhead)) {
                double const reach = (in.thigh + in.shin) * 0.98;
                double const down = hip.z - floor.ankleUp;
                double const most = std::abs(down) < reach ? std::sqrt((std::max)(0.0, reach * reach - down * down)) : 0.0;
                goal.wrist = ik::Vec3{hip.x + (std::min)(floor.ankleAhead, most), hip.y, floor.ankleUp};
                goal.pole = frame.forward + frame.up;
            } else {
                ik::seated_body::LegGoal const sat = ik::seated_body::SeatedLeg(in);
                if (!sat.ok) continue;
                goal.wrist = sat.ankle;
                goal.pole = sat.knee - hip;
            }
            ik::PoseArm(s.world, s.parents, chain, side, frame, goal);
        }
    }
    if (s.adjust) s.adjust(s, seconds);
    for (int i = 0; i < count; ++i) {
        atoms[static_cast<std::size_t>(i)] = skeleton::ToAtom(s.world[static_cast<std::size_t>(i)]);
    }
    if (!WriteGuarded(body, atoms.data(), count, tag)) return false;
    ++s.frames;
    return true;
}

}  // namespace mevr::engine::seat_pose
