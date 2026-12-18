// SPDX-License-Identifier: MIT
#pragma once

#include "core/WriteJournal.hpp"
#include "game/OneCallWrites.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

namespace mevr::game::cdo_spawn {

// Clears bStatic and bNoDelete on `defaults` (the SpawnClass CDO) for the duration of one
// Actor.Spawn call inside a POD __try/__finally (one_call::Call), so an exception or early
// unwind can never leave the CDO mutated. Returns whether the Spawn call ran.
inline bool CallSpawnClearingCdoFlags(ue3::Object* controller, ue3::Function* spawnFn, ue3::Params& params,
    ue3::Object* defaults, ue3::FieldRef& staticField, ue3::FieldRef& noDeleteField, char const* tag) {
    if (controller == nullptr || spawnFn == nullptr) {
        return false;
    }
    one_call::Writes writes;
    if (defaults != nullptr) {
        if (staticField.ReadBool(defaults).value_or(false)) {
            if (ue3::PropertyInfo const* const prop = staticField.Get()) {
                if (writes.AddFlag(defaults, prop->offset, prop->boolMask, false)) {
                    write_journal::Wrote(tag, reinterpret_cast<std::uint8_t*>(defaults) + prop->offset, sizeof(std::uint32_t));
                }
            }
        }
        if (noDeleteField.ReadBool(defaults).value_or(false)) {
            if (ue3::PropertyInfo const* const prop = noDeleteField.Get()) {
                if (writes.AddFlag(defaults, prop->offset, prop->boolMask, false)) {
                    write_journal::Wrote(tag, reinterpret_cast<std::uint8_t*>(defaults) + prop->offset, sizeof(std::uint32_t));
                }
            }
        }
    }
    struct Ctx {
        ue3::Object* controller;
        ue3::Function* fn;
        ue3::Params* params;
        bool ok;
    } ctx{controller, spawnFn, &params, false};
    one_call::Call(writes, [](void* raw) {
        auto* const c = static_cast<Ctx*>(raw);
        c->ok = ue3::runtime::Call(c->controller, c->fn, *c->params);
    }, &ctx);
    return ctx.ok;
}

} // namespace mevr::game::cdo_spawn
