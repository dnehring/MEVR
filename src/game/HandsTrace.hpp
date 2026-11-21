// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Rigid.hpp"
#include "engine/XrToUnreal.hpp"

#include <array>
#include <optional>
#include <string>

namespace mevr::ue3 {
struct Object;
}

// `mevr armik trace <seconds> [label]` (lane HAND1, research/84: the drawn hands' stutter while walking): every mod tick, a CSV row
// in %LOCALAPPDATA%\MEVR\hands-trace-<stamp>[-label].csv with each drawn wrist (the pose the writer wrote into the frame just
// drawn, through the mesh's LocalToWorld as drawn) in the view's tracking space, against the goal arm IK published for that frame
// (in the frame it was computed in), the same goal carried by the mesh's move (what the writer was asked to draw), and the
// controllers now. Their differences split what the player sees into the controllers' own motion, the view moving otherwise
// than the mesh between the goals and the draw, and what the writer left of the goal. Every game; inert until asked.
namespace mevr::game::hands_trace {

// Arm IK's goals for the next write (component space; nullopt: that arm not driven): where the controllers are (`wrists`) and
// what was published for the writer (`published`: moved into the frame the mesh is drawn in, ik::GoalsInNextFrame), the mesh and its LocalToWorld they were
// computed against, the hand bones, and the view's tracking frame of this tick.
void NoteGoals(ue3::Object const* mesh, std::array<int, 2> const& handBones, ik::Affine const& componentToWorld,
    engine::TrackingFrame const& frame, std::array<std::optional<ik::Vec3>, 2> const& wrists,
    std::array<std::optional<ik::Vec3>, 2> const& published);
// No goals this tick (arm IK stopped, held, a seat): the next row says so.
void NoGoals();
// At the start of arm IK's tick (before this tick's goals): a row for the frame just drawn, if a trace runs.
void Tick(ue3::Object* mesh, double deltaSeconds);
bool Running();
std::string Command(std::string const& args);
void Shutdown();

} // namespace mevr::game::hands_trace
