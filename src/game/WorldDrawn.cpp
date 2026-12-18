// SPDX-License-Identifier: MIT
#include "game/WorldDrawn.hpp"

#include "engine/Engine.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

namespace mevr::game::world_drawn {
namespace {

ue3::FieldRef gLastRenderTime{"Engine.PrimitiveComponent", "LastRenderTime", ue3::kEveryGame};
void const* gWorld = nullptr;  // world transition immediately clears stale gMovedMs (no 500 ms leak across loads)
ue3::Kept gMesh;               // the mesh the last value came from (a new pawn or mesh starts over; Kept prevents pointer-reuse spoofing)
float gLast = -1.0f;
std::uint64_t gMovedMs = 0;

} // namespace

void Tick() {
    if (!ue3::runtime::Up()) {
        gWorld = nullptr;
        gMesh = {};
        gLast = -1.0f;
        gMovedMs = 0;
        return;
    }
    void const* const world = engine::World();
    if (world == nullptr || world != gWorld) {
        gWorld = world;
        gMesh = {};
        gLast = -1.0f;
        gMovedMs = 0;
        if (world == nullptr) return;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Object* const mesh = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Mesh(pawn) : nullptr;
    auto const last = mesh != nullptr ? gLastRenderTime.Read<float>(mesh) : std::nullopt;
    if (!last) {
        gMesh = {};
        gLast = -1.0f;
        return;
    }
    if (mesh == gMesh.Live() && gLast >= 0.0f && *last != gLast) gMovedMs = GetTickCount64();
    gMesh = ue3::Kept(mesh);
    gLast = *last;
}

bool Now(std::uint64_t withinMs) {
    std::uint64_t const now = GetTickCount64();
    return gMovedMs != 0 && now >= gMovedMs && now - gMovedMs < withinMs;
}

void Shutdown() {
    gWorld = nullptr;
    gMesh = {};
    gLast = -1.0f;
    gMovedMs = 0;
}

} // namespace mevr::game::world_drawn
