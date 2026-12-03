// SPDX-License-Identifier: MIT
#include "game/SceneLighting.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace mevr::game::scene_lighting {

namespace {
ue3::ClassRef gLightingTrack{"SFXGame.BioEvtSysTrackLighting", ue3::kEveryGame};
ue3::FieldRef gDisableTrack{"Engine.InterpTrack", "bDisableTrack", ue3::kEveryGame};

// The track's instance (one per playing matinee's group): the light it kept from before its key, and whose it is.
ue3::ClassRef gTrackInst{"SFXGame.BioEvtSysTrackLightingInst", ue3::kEveryGame};
ue3::ClassRef gGroupInst{"Engine.InterpGroupInst", ue3::kEveryGame};
ue3::FieldRef gGroupActor{"Engine.InterpGroupInst", "GroupActor", ue3::kEveryGame};
ue3::FieldRef gInitial{"SFXGame.BioEvtSysTrackLightingInst", "InitialLightingData", ue3::kEveryGame};
ue3::FieldRef gInKeyR{gInitial, "KeyLight_Scale_Red"};
ue3::FieldRef gInKeyG{gInitial, "KeyLight_Scale_Green"};
ue3::FieldRef gInKeyB{gInitial, "KeyLight_Scale_Blue"};
ue3::FieldRef gInFillR{gInitial, "FillLight_Scale_Red"};
ue3::FieldRef gInFillG{gInitial, "FillLight_Scale_Green"};
ue3::FieldRef gInFillB{gInitial, "FillLight_Scale_Blue"};
ue3::FieldRef gInRimColor{gInitial, "RimLightColor"};
ue3::FieldRef gInRimScale{gInitial, "RimLightScale"};
ue3::FieldRef gInRimYaw{gInitial, "RimLightYaw"};
ue3::FieldRef gInRimPitch{gInitial, "RimLightPitch"};
ue3::FieldRef gInLock{gInitial, "bLockEnvironment"};
ue3::FieldRef gInRimControl{gInitial, "RimLightControl"};
ue3::FieldRef gInRig{gInitial, "LightRig"};  // ME3's only

// A person's light environment (all three games).
ue3::ClassRef gEnvClass{"Engine.BioDynamicLightEnvironmentComponent", ue3::kEveryGame};
ue3::FieldRef gAllComponents{"Engine.Actor", "AllComponents", ue3::kEveryGame};
ue3::FieldRef gEnvKey{"Engine.BioDynamicLightEnvironmentComponent", "KeyLightScale", ue3::kEveryGame};
ue3::FieldRef gEnvFill{"Engine.BioDynamicLightEnvironmentComponent", "FillLightScale", ue3::kEveryGame};
ue3::FieldRef gEnvRimColor{"Engine.BioDynamicLightEnvironmentComponent", "RimLightColor", ue3::kEveryGame};
ue3::FieldRef gEnvRimScale{"Engine.BioDynamicLightEnvironmentComponent", "RimLightScale", ue3::kEveryGame};
ue3::FieldRef gEnvRimYaw{"Engine.BioDynamicLightEnvironmentComponent", "RimLightYaw", ue3::kEveryGame};
ue3::FieldRef gEnvRimPitch{"Engine.BioDynamicLightEnvironmentComponent", "RimLightPitch", ue3::kEveryGame};
ue3::FieldRef gEnvLock{"Engine.BioDynamicLightEnvironmentComponent", "bLockEnvironment", ue3::kEveryGame};
ue3::FieldRef gEnvRimControl{"Engine.BioDynamicLightEnvironmentComponent", "RimLightControl", ue3::kEveryGame};
ue3::FieldRef gEnvRig{"Engine.BioDynamicLightEnvironmentComponent", "CinematicLightRig", ue3::kEveryGame};  // ME3's only
ue3::FieldRef gEnvDirty{"Engine.BioDynamicLightEnvironmentComponent", "bHasDirtyInterpProperties", ue3::kEveryGame};
ue3::FieldRef gEnvCinematic{"Engine.BioDynamicLightEnvironmentComponent", "LastFrameWeight_Cinematic", ue3::kEveryGame};
ue3::FieldRef gEnvExploration{"Engine.BioDynamicLightEnvironmentComponent", "LastFrameWeight_Exploration", ue3::kEveryGame};

struct Light {
    ue3::Vector key{1.0f, 1.0f, 1.0f};
    ue3::Vector fill{1.0f, 1.0f, 1.0f};
    std::uint32_t rimColor = 0;
    float rimScale = 0.0f;
    float rimYaw = 0.0f;
    float rimPitch = 0.0f;
    bool lock = false;
    std::uint8_t control = 0;  // 0 RLCT_Key, 1 RLCT_Camera
    ue3::Object* rig = nullptr;
    bool hasRig = false;
};

bool Near(float a, float b) {
    return std::fabs(a - b) <= 1e-3f;
}
bool Near(ue3::Vector const& a, ue3::Vector const& b) {
    return Near(a.x, b.x) && Near(a.y, b.y) && Near(a.z, b.z);
}
bool Same(Light const& a, Light const& b) {
    return Near(a.key, b.key) && Near(a.fill, b.fill) && a.rimColor == b.rimColor && Near(a.rimScale, b.rimScale) &&
           Near(a.rimYaw, b.rimYaw) && Near(a.rimPitch, b.rimPitch) && a.lock == b.lock && a.control == b.control &&
           (!a.hasRig || !b.hasRig || a.rig == b.rig);
}

std::string Text(Light const& l) {
    return std::format("key ({:.2f}, {:.2f}, {:.2f}), fill ({:.2f}, {:.2f}, {:.2f}), rim {:.2f} at yaw {:.0f} pitch {:.0f} colour "
                       "#{:08x} from the {}{}{}",
        l.key.x, l.key.y, l.key.z, l.fill.x, l.fill.y, l.fill.z, l.rimScale, l.rimYaw, l.rimPitch, l.rimColor,
        l.control == 1 ? "camera" : "key", l.lock ? ", locked" : "", l.hasRig ? (l.rig != nullptr ? ", a light rig" : ", no rig") : "");
}

// The light environment among the actor's components, or nullptr.
ue3::Object* EnvOf(ue3::Object* actor) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor) || gEnvClass.Get() == nullptr) return nullptr;
    auto const components = gAllComponents.ElementsOf(actor);
    if (!components) return nullptr;
    for (std::int32_t i = 0; i < components->count; ++i) {
        auto* const c = *static_cast<ue3::Object**>(components->At(i));
        if (c != nullptr && ue3::runtime::IsAlive(c) && ue3::IsA(c, gEnvClass)) return c;
    }
    return nullptr;
}

std::optional<Light> ReadEnv(ue3::Object* env) {
    auto const key = gEnvKey.Read<ue3::Vector>(env);
    auto const fill = gEnvFill.Read<ue3::Vector>(env);
    if (!key || !fill) return std::nullopt;
    Light l;
    l.key = *key;
    l.fill = *fill;
    l.rimColor = gEnvRimColor.Read<std::uint32_t>(env).value_or(0);
    l.rimScale = gEnvRimScale.Read<float>(env).value_or(0.0f);
    l.rimYaw = gEnvRimYaw.Read<float>(env).value_or(0.0f);
    l.rimPitch = gEnvRimPitch.Read<float>(env).value_or(0.0f);
    l.lock = gEnvLock.ReadBool(env).value_or(false);
    l.control = gEnvRimControl.Read<std::uint8_t>(env).value_or(0);
    if (auto const rig = gEnvRig.Read<ue3::Object*>(env)) {
        l.hasRig = true;
        l.rig = *rig;
    }
    return l;
}

std::optional<Light> ReadInitial(ue3::Object* inst) {
    void const* const d = gInitial.Address(inst);
    if (d == nullptr) return std::nullopt;
    auto const kr = gInKeyR.Read<float>(d), kg = gInKeyG.Read<float>(d), kb = gInKeyB.Read<float>(d);
    auto const fr = gInFillR.Read<float>(d), fg = gInFillG.Read<float>(d), fb = gInFillB.Read<float>(d);
    if (!kr || !kg || !kb || !fr || !fg || !fb) return std::nullopt;
    Light l;
    l.key = {*kr, *kg, *kb};
    l.fill = {*fr, *fg, *fb};
    l.rimColor = gInRimColor.Read<std::uint32_t>(d).value_or(0);
    l.rimScale = gInRimScale.Read<float>(d).value_or(0.0f);
    l.rimYaw = gInRimYaw.Read<float>(d).value_or(0.0f);
    l.rimPitch = gInRimPitch.Read<float>(d).value_or(0.0f);
    l.lock = gInLock.ReadBool(d).value_or(false);
    l.control = gInRimControl.Read<std::uint8_t>(d).value_or(0);
    if (auto const rig = gInRig.Read<ue3::Object*>(d)) {
        l.hasRig = true;
        l.rig = *rig;
    }
    return l;
}

bool WriteEnv(ue3::Object* env, Light const& l) {
    bool ok = true;
    auto put = [&](ue3::FieldRef& f, auto value, char const* tag) {
        using T = decltype(value);
        if (T* const p = f.In<T>(env)) {
            *p = value;
            write_journal::Wrote(tag, p, sizeof(T));
        } else {
            ok = false;
        }
    };
    put(gEnvKey, l.key, "SceneLighting.KeyLightScale");
    put(gEnvFill, l.fill, "SceneLighting.FillLightScale");
    put(gEnvRimColor, l.rimColor, "SceneLighting.RimLightColor");
    put(gEnvRimScale, l.rimScale, "SceneLighting.RimLightScale");
    put(gEnvRimYaw, l.rimYaw, "SceneLighting.RimLightYaw");
    put(gEnvRimPitch, l.rimPitch, "SceneLighting.RimLightPitch");
    put(gEnvRimControl, l.control, "SceneLighting.RimLightControl");
    if (l.hasRig && gEnvRig.In<ue3::Object*>(env) != nullptr) put(gEnvRig, l.rig, "SceneLighting.CinematicLightRig");
    if (gEnvLock.WriteBool(env, l.lock)) write_journal::Wrote("SceneLighting.bLockEnvironment", env, 4);
    // The matinee's own signal that an interpolated field changed: the environment takes the new values on its next update.
    if (gEnvDirty.WriteBool(env, true)) write_journal::Wrote("SceneLighting.bHasDirtyInterpProperties", env, 4);
    return ok;
}

bool gHolding = false;
std::vector<ue3::Kept> gOff;     // the tracks this hold switched off (each was on)
std::uint64_t gLastWalkMs = 0;
unsigned gAlreadyOff = 0;        // tracks found off already (the game's own): left alone
bool gToldMissing = false;

// The people a track had lit: the light from before its key (the first seen this hold), kept on them while the hold lasts.
struct Lit {
    ue3::Kept actor;
    std::string name;
    Light before;
    unsigned writes = 0;
};
std::vector<Lit> gLit;
unsigned gRestores = 0;

void Collect(ue3::Reflection& r, ue3::Object* inst) {
    ue3::Object* const group = gGroupInst.Get() != nullptr ? r.OuterOfA(inst, gGroupInst.Get()) : nullptr;
    ue3::Object* const actor = group != nullptr ? gGroupActor.Read<ue3::Object*>(group).value_or(nullptr) : nullptr;
    if (actor == nullptr || !r.IsAlive(actor)) return;
    for (Lit const& l : gLit) {
        if (l.actor.Raw() == actor) return;  // the first seen stands (a later line's instance kept a light already relit)
    }
    auto const before = ReadInitial(inst);
    if (!before) return;
    gLit.push_back({ue3::Kept(actor), r.NameText(actor), *before, 0});
    log::Info("scene lighting: {}'s light before the director's: {}", r.NameText(actor), Text(*before));
}

// Each person a track lit gets the light from before back, if the environment holds another.
void Keep() {
    for (Lit& l : gLit) {
        ue3::Object* const actor = l.actor.Live();
        ue3::Object* const env = actor != nullptr ? EnvOf(actor) : nullptr;
        if (env == nullptr) continue;
        auto const now = ReadEnv(env);
        if (!now || Same(*now, l.before)) continue;
        if (l.writes == 0) {
            log::Info("scene lighting: {} relit by the director ({}): its light from before written back", l.name, Text(*now));
        }
        WriteEnv(env, l.before);
        ++l.writes;
        ++gRestores;
    }
}

// The light last logged per person (Watch).
struct Seen {
    ue3::Object* actor = nullptr;
    Light light;
    float cinematic = -1.0f;
    std::uint64_t ms = 0;
};
std::vector<Seen> gSeen;
} // namespace

void Hold(char const* why) {
    std::uint64_t const now = GetTickCount64();
    if (gHolding) Keep();
    if (gHolding && now - gLastWalkMs < 1000) return;
    gLastWalkMs = now;
    ue3::Class* const cls = gLightingTrack.Get();
    if (cls == nullptr || gDisableTrack.Get() == nullptr || !ue3::runtime::Up()) {
        if (!gToldMissing) {
            gToldMissing = true;
            log::Info("scene lighting: {} not found: no director's lighting track to withhold on this game",
                cls == nullptr ? "SFXGame.BioEvtSysTrackLighting" : "Engine.InterpTrack.bDisableTrack");
        }
        return;
    }
    bool const first = !gHolding;
    if (first) {
        gLit.clear();
        gSeen.clear();
        gRestores = 0;
    }
    gHolding = true;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const inst = gTrackInst.Get();
    unsigned added = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr) continue;
        if (inst != nullptr && r.IsA(o, inst) && r.IsAlive(o)) {
            Collect(r, o);
            continue;
        }
        if (!r.IsA(o, cls) || !r.IsAlive(o)) continue;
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
    Keep();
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
    log::Info("scene lighting: {}: {} lighting tracks on again ({} gone with their level); {} people's light from before kept "
              "({} writes)", why, back, gone, gLit.size(), gRestores);
    gOff.clear();
    gAlreadyOff = 0;
    gLit.clear();
    gSeen.clear();
}

bool Holding() {
    return gHolding;
}

void Watch(std::span<ue3::Object* const> people, char const* owner) {
    if (gEnvClass.Get() == nullptr || !ue3::runtime::Up()) return;
    std::uint64_t const now = GetTickCount64();
    ue3::Reflection& r = ue3::runtime::Get();
    if (gSeen.size() > 64) gSeen.clear();  // (people come and go over a session: the log of a change is all it keeps)
    for (ue3::Object* const actor : people) {
        ue3::Object* const env = EnvOf(actor);
        if (env == nullptr) continue;
        auto const light = ReadEnv(env);
        if (!light) continue;
        float const cinematic = gEnvCinematic.Read<float>(env).value_or(-1.0f);
        float const exploration = gEnvExploration.Read<float>(env).value_or(-1.0f);
        Seen* seen = nullptr;
        for (Seen& s : gSeen) {
            if (s.actor == actor) seen = &s;
        }
        bool const changed = seen == nullptr || !Same(seen->light, *light) || std::fabs(seen->cinematic - cinematic) >= 0.25f;
        if (!changed || (seen != nullptr && now - seen->ms < 500)) continue;
        log::Info("{}: {}'s light: {}; cinematic weight {:.2f}, exploration {:.2f}", owner, r.NameText(actor), Text(*light), cinematic,
            exploration);
        if (seen == nullptr) {
            gSeen.push_back({actor, *light, cinematic, now});
        } else {
            *seen = {actor, *light, cinematic, now};
        }
    }
}

} // namespace mevr::game::scene_lighting
