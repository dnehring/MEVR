// SPDX-License-Identifier: MIT
#include "game/WorldTrace.hpp"

#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <cmath>
#include <cstdint>

namespace mevr::game::world_trace {
namespace {

ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::ClassRef gPawnClass{"Engine.Pawn", ue3::kEveryGame};
Stats gStats;

bool Finite(ue3::Vector const& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

bool Ready() {
    return gTrace.Get() != nullptr && gPawnClass.Get() != nullptr;
}

Stats Counts() {
    return gStats;
}

std::optional<Hit> Along(ue3::Object* tracer, ue3::Vector from, ue3::Vector to, bool actors, ue3::Vector extent, int extraFlags) {
    ue3::Function* const fn = gTrace.Get();
    if (fn == nullptr || tracer == nullptr || !ue3::runtime::IsAlive(tracer) || !Finite(from) || !Finite(to)) {
        return std::nullopt;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid()) {
        return std::nullopt;
    }
    p.Set("TraceStart", from);
    p.Set("TraceEnd", to);
    p.SetBool("bTraceActors", actors);
    if (extent.x != 0.0f || extent.y != 0.0f || extent.z != 0.0f) {
        p.Set("Extent", extent);
    }
    if (extraFlags != 0) {
        p.Set("ExtraTraceFlags", static_cast<std::int32_t>(extraFlags));
    }
    ++gStats.traces;
    if (!ue3::runtime::Call(tracer, fn, p)) {
        return std::nullopt;
    }
    Hit hit;
    hit.actor = p.Return<ue3::Object*>().value_or(nullptr);
    auto const at = p.Get<ue3::Vector>("HitLocation");
    if (hit.actor == nullptr || !at || !Finite(*at)) {
        return std::nullopt;
    }
    hit.location = *at;
    hit.normal = p.Get<ue3::Vector>("HitNormal").value_or(ue3::Vector{});
    // A trace that began inside something answers its own start (STEP2, research/79 section 6.4): no hit.
    double const dx = at->x - from.x, dy = at->y - from.y, dz = at->z - from.z;
    if (std::sqrt(dx * dx + dy * dy + dz * dz) < 0.5) {
        ++gStats.inside;
        return std::nullopt;
    }
    ++gStats.hits;
    return hit;
}

std::optional<double> FloorZ(ue3::Object* tracer, ue3::Vector at, double above, double below) {
    ue3::Vector const from{at.x, at.y, static_cast<float>(at.z + above)};
    ue3::Vector const to{at.x, at.y, static_cast<float>(at.z - below)};
    std::optional<Hit> const hit = Along(tracer, from, to, true);
    if (!hit) {
        return std::nullopt;
    }
    if (ue3::IsA(hit->actor, gPawnClass)) {
        return std::nullopt;  // a pawn isn't a floor
    }
    return static_cast<double>(hit->location.z);
}

} // namespace mevr::game::world_trace
