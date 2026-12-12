// SPDX-License-Identifier: MIT
#include "engine/SeatPose.hpp"

#include "core/WriteJournal.hpp"
#include "core/ik/SeatedBody.hpp"
#include "engine/Skeleton.hpp"

#include <algorithm>
#include <cmath>

namespace mevr::engine::seat_pose {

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
    if (s.body == nullptr || s.body != body || s.asset != asset) return false;
    auto atoms = skeleton::SpaceBases(body);
    if (atoms.size() != s.parents.size()) return false;
    auto const sample = ik::clip::At(clip, seconds);
    for (std::size_t i = 0; i < atoms.size(); ++i) {
        s.world[i] = skeleton::ToTransform(atoms[i]);
        int const p = s.parents[i];
        s.local[i] = p < 0 ? s.world[i] : ik::Relative(s.world[i], s.world[p]);
        if (s.tracks[i] >= 0) s.local[i].rotation = sample.locals[s.tracks[i]];
    }
    for (std::size_t i = 0; i < atoms.size(); ++i) {
        int const p = s.parents[i];
        s.world[i] = p < 0 ? s.local[i] : ik::Compose(s.local[i], s.world[p]);
    }
    auto const shift = anchor - s.world[s.pelvis].translation;
    for (std::size_t i = 0; i < atoms.size(); ++i) {
        s.world[i].translation = s.world[i].translation + shift;
    }
    if (std::isfinite(floor.ankleUp)) {
        ik::BodyFrame const frame;  // +X ahead, +Y right, +Z up: the seat's
        for (int side : {0, 1}) {
            if (!s.legs[side]) continue;
            ik::ArmChain const& chain = *s.legs[side];
            ik::Vec3 const hip = s.world[chain.upper].translation;
            ik::seated_body::LegInput in;
            in.hip = hip;
            in.thigh = ik::Length(s.world[chain.fore].translation - hip);
            in.shin = ik::Length(s.world[chain.hand].translation - s.world[chain.fore].translation);
            in.ankleUp = floor.ankleUp;
            in.forward = frame.forward;
            in.up = frame.up;
            ik::ArmGoal goal;
            goal.hasPole = true;
            if (std::isfinite(floor.ankleAhead)) {
                double const reach = (in.thigh + in.shin) * 0.98;
                double const down = hip.z - floor.ankleUp;
                double const most = down < reach ? std::sqrt(reach * reach - down * down) : 0.0;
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
    for (std::size_t i = 0; i < atoms.size(); ++i) {
        atoms[i] = skeleton::ToAtom(s.world[i]);
    }
    write_journal::Wrote(tag, atoms.data(), atoms.size_bytes());
    ++s.frames;
    return true;
}

}  // namespace mevr::engine::seat_pose
