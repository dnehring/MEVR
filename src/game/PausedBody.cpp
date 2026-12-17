// SPDX-License-Identifier: MIT
#include "game/PausedBody.hpp"

#include "core/Log.hpp"
#include "core/vr/PausedBody.hpp"
#include "engine/BonePose.hpp"
#include "game/ArmIk.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <cstdint>
#include <format>

namespace mevr::game::paused_body {
namespace {

ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gPlayersOnly{"Engine.WorldInfo", "bPlayersOnly", ue3::kEveryGame};
ue3::FunctionRef gForceSkel{"Engine.SkeletalMeshComponent.ForceSkelUpdate", ue3::kEveryGame};

vr::paused_body::State gState;
bool gOn = true;
bool gMissingLogged = false;
std::uint64_t gPosed = 0;      // ticks we posed him in, this session
std::uint64_t gPeriod = 0;     // ... since the last heartbeat
std::uint64_t gPauses = 0;     // pauses that needed it
std::uint64_t gUnwritten = 0;  // our poses the writer wrote nothing into

bool Paused(ue3::Object* controller) {
    auto* const world = gWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    return world != nullptr && gPlayersOnly.ReadBool(world).value_or(false);
}

} // namespace

void Tick() {
    if (!engine::bone_pose::Installed() || !ue3::runtime::Up()) return;
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Object* const mesh = pawn != nullptr ? player::Mesh(pawn) : nullptr;
    bool const driven = gOn && mesh != nullptr && arm_ik::Enabled() && arm_ik::FirstPerson();
    bool const was = gState.posing;
    if (!vr::paused_body::Step(gState, driven && Paused(controller), driven, engine::bone_pose::TotalWrites())) {
        if (was) log::Info("paused body: the game poses Shepard again ({} ticks posed by us so far)", gPosed);
        return;
    }
    ue3::Function* const force = gForceSkel.Get();
    if (force == nullptr) {
        if (!gMissingLogged) {
            gMissingLogged = true;
            log::Warn("paused body: SkeletalMeshComponent.ForceSkelUpdate not found: the hands stand still while the game is paused");
        }
        return;
    }
    std::uint64_t const before = engine::bone_pose::TotalWrites();
    ue3::Params parms(ue3::runtime::Get(), force);
    ue3::runtime::Call(mesh, force, parms);
    std::uint64_t const after = engine::bone_pose::TotalWrites();
    vr::paused_body::Posed(gState, after);
    ++gPosed;
    ++gPeriod;
    if (after == before) ++gUnwritten;
    if (!was) {
        ++gPauses;
        log::Info("paused body: the game is paused and poses nobody: Shepard's body is posed by us each tick, so his hands follow "
                  "the controllers{}", after == before ? " (the first pose was not written)" : "");
    }
}

std::string Command(std::string const& rest) {
    if (rest == "on" || rest == "auto") {
        gOn = true;
    } else if (rest == "off") {
        gOn = false;
    } else if (!rest.empty()) {
        return "usage: mevr pose paused [on|off|auto]";
    }
    return std::format("paused body: {}, {} now; {} ticks posed in {} pauses, {} not written", gOn ? "on" : "off",
        gState.posing ? "posing Shepard" : "standing by", gPosed, gPauses, gUnwritten);
}

void LogStats() {
    if (gPeriod == 0) return;
    log::Info("    paused body: Shepard posed by us in {} ticks this period ({} in {} pauses so far, {} not written)", gPeriod, gPosed,
        gPauses, gUnwritten);
    gPeriod = 0;
}

} // namespace mevr::game::paused_body
