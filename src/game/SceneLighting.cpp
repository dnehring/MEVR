// SPDX-License-Identifier: MIT
#include "game/SceneLighting.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace mevr::game::scene_lighting {

namespace {
ue3::ClassRef gLightingTrack{"SFXGame.BioEvtSysTrackLighting", ue3::kEveryGame};
ue3::FieldRef gDisableTrack{"Engine.InterpTrack", "bDisableTrack", ue3::kEveryGame};

bool gHolding = false;
std::vector<ue3::Kept> gOff;     // the tracks this hold switched off (each was on)
std::uint64_t gLastWalkMs = 0;
unsigned gAlreadyOff = 0;        // tracks found off already (the game's own): left alone
bool gToldMissing = false;
} // namespace

void Hold(char const* why) {
    std::uint64_t const now = GetTickCount64();
    if (gHolding && now - gLastWalkMs < 1000) return;
    gLastWalkMs = now;
    ue3::Class* const cls = gLightingTrack.Get();
    if (cls == nullptr || gDisableTrack.Get() == nullptr || !ue3::runtime::Up()) {
        if (!gToldMissing) {
            gToldMissing = true;
            log::Info("scene lighting: {} not found: the director's lighting stays", cls == nullptr ? "SFXGame.BioEvtSysTrackLighting"
                                                                                                  : "Engine.InterpTrack.bDisableTrack");
        }
        return;
    }
    bool const first = !gHolding;
    gHolding = true;
    ue3::Reflection& r = ue3::runtime::Get();
    unsigned added = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsA(o, cls) || !r.IsAlive(o)) continue;
        // The class default object is a template: never written.
        if (r.NameText(o).starts_with("Default__")) continue;
        auto const off = gDisableTrack.ReadBool(o);
        if (!off) continue;
        if (*off) {
            bool ours = false;
            for (ue3::Kept const& k : gOff) ours = ours || k.Raw() == o;
            if (!ours) ++gAlreadyOff;
            continue;
        }
        if (gDisableTrack.WriteBool(o, true)) {
            write_journal::Wrote("SceneLighting.bDisableTrack", o, sizeof(std::uint32_t));
            gOff.emplace_back(o);
            ++added;
        }
    }
    if (first || added > 0) {
        log::Info("scene lighting: {}: {} of the director's lighting tracks switched off ({} in all this hold, {} the game's own off)",
            why, added, gOff.size(), gAlreadyOff);
    }
}

void Release(char const* why) {
    if (!gHolding) return;
    gHolding = false;
    unsigned back = 0, gone = 0;
    for (ue3::Kept const& k : gOff) {
        ue3::Object* const o = k.Live();
        if (o == nullptr) {
            ++gone;
            continue;
        }
        if (gDisableTrack.WriteBool(o, false)) {
            write_journal::Wrote("SceneLighting.bDisableTrack", o, sizeof(std::uint32_t));
            ++back;
        }
    }
    log::Info("scene lighting: {}: {} lighting tracks on again ({} gone with their level)", why, back, gone);
    gOff.clear();
    gAlreadyOff = 0;
}

bool Holding() {
    return gHolding;
}

} // namespace mevr::game::scene_lighting
