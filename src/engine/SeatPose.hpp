// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/ArmPose.hpp"
#include "core/ik/Clip.hpp"
#include "core/ik/Rigid.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace mevr::ue3 {
struct Object;
}

// A seated body posed by one of our generated clips (tools/motion), for the people who ride in a vehicle: the Hammerhead's
// crew (game/FirewalkerCrewPose) and the skycab's passengers (game/SkycarPassenger). Called from engine/BonePose's
// UpdateSkelPose hook right after the engine composed the body: the clip's mapped bones take its local rotations, every other
// bone keeps what the engine composed (fingers, face, twists), and the whole pose is moved so the Pelvis lands on an anchor in
// the body's component space (the seat; the clip's own hips travel is thrown away). Game thread only; journalled.
namespace mevr::engine::seat_pose {

struct Seat {
    ue3::Object* body = nullptr;   // the SkeletalMeshComponent, compared by address
    ue3::Object* asset = nullptr;  // its SkeletalMesh when bound
    std::vector<int> parents;
    std::vector<int> tracks;  // per bone: the clip's track, or -1
    int pelvis = -1;
    std::optional<ik::ArmChain> rightArm;
    int indexTip = -1;
    void (*adjust)(Seat&, double) = nullptr;
    std::vector<ik::Transform> world;
    std::vector<ik::Transform> local;
    std::array<std::optional<ik::ArmChain>, 2> legs;  // hip, knee, ankle (ik::FindLegChain), for the feet to a floor
    unsigned frames = 0;  // poses written since the binding
};

// A floor for the feet (the skycab's footwell): the clip's legs are a chair's, the shins straight down; a lower seat needs the
// knees up and the feet ahead. With `ankleUp` finite each leg is solved to it as the player's seated legs are
// (ik::seated_body::SeatedLeg, then ik::PoseArm): the ankle `ankleUp` along +Z in component space, the knee ahead along +X.
// With `ankleAhead` finite too, the ankle goes that far ahead of the hip instead (a car's footwell: the legs reach forward under
// the dash, the knee bending up and ahead), never further than the leg reaches.
struct Floor {
    double ankleUp = std::numeric_limits<double>::quiet_NaN();
    double ankleAhead = std::numeric_limits<double>::quiet_NaN();
};

// The body's reference skeleton matched to the clip's bones by name. False (the seat left unbound) for a skeleton out of range
// or without a Pelvis.
bool Bind(Seat& seat, ue3::Object* body, ue3::Object* asset, ik::clip::Clip const& clip);

// The pose at `seconds` into the clip written into the body's SpaceBases, the Pelvis on `anchor`. False when the body no longer
// matches its binding (another mesh, another bone count): nothing written. `tag` names the write in the journal.
bool Write(Seat& seat, ue3::Object* body, ue3::Object* asset, ik::clip::Clip const& clip, double seconds, ik::Vec3 anchor,
    char const* tag, Floor floor = {});

}  // namespace mevr::engine::seat_pose
