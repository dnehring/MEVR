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

// The level's own light on a person: what an environment no lighting track touched reads (Miranda and Jacob on ME2's Lazarus,
// 2026-12-04/05: key (1, 1, 1), fill (1, 1, 1), rim 0, unlocked). The rim's colour and angles stay as they are (no rim shows
// them), so a neutral light is written once and then reads the same.
Light Neutral(Light const& now) {
    Light t = now;
    t.key = {1.0f, 1.0f, 1.0f};
    t.fill = {1.0f, 1.0f, 1.0f};
    t.rimScale = 0.0f;
    t.lock = false;
    t.control = 0;
    if (t.hasRig) t.rig = nullptr;
    return t;
}

// Not the level's light: a key or fill scale off 1, a rim, a lock or a rig (the judge's `relit`, tools/scene_audit.py, uses
// the same tolerances on the stance record's light).
bool Custom(Light const& l) {
    auto off = [](ue3::Vector const& v) {
        return std::fabs(v.x - 1.0f) > 0.05f || std::fabs(v.y - 1.0f) > 0.05f || std::fabs(v.z - 1.0f) > 0.05f;
    };
    return off(l.key) || off(l.fill) || l.rimScale > 0.05f || l.lock || (l.hasRig && l.rig != nullptr);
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

// The people a lighting track lit this session (the group actor of each track instance seen, held or on the 3D screen): on foot
// and in a held scene they get the level's light. A person no track touched keeps whatever light its level gave it (a
// hologram's own rim), unless it is one of a held scene's people.
struct Touched {
    ue3::Kept actor;
    std::string name;
    unsigned writes = 0;
};
std::vector<Touched> gTouched;
unsigned gWrites = 0;        // neutral writes this hold
unsigned gFootWrites = 0;    // neutral writes on foot since the last scene
std::uint64_t gSceneMs = 0;  // the last tick a scene held or showed a lighting track (OnFoot logs 10 s after it)
std::uint64_t gSurveyMs = 0;

Touched* Touch(ue3::Reflection& r, ue3::Object* actor) {
    if (actor == nullptr || !r.IsAlive(actor)) return nullptr;
    for (Touched& t : gTouched) {
        if (t.actor.Raw() == actor && t.actor.Live() != nullptr) return &t;
    }
    // Forget the dead (a level torn down), and keep the list small: the oldest go first.
    std::erase_if(gTouched, [](Touched const& t) { return t.actor.Live() == nullptr; });
    if (gTouched.size() >= 96) gTouched.erase(gTouched.begin());
    gTouched.push_back({ue3::Kept(actor), r.NameText(actor), 0});
    return &gTouched.back();
}

void TouchFromInstance(ue3::Reflection& r, ue3::Object* inst) {
    ue3::Object* const group = gGroupInst.Get() != nullptr ? r.OuterOfA(inst, gGroupInst.Get()) : nullptr;
    ue3::Object* const actor = group != nullptr ? gGroupActor.Read<ue3::Object*>(group).value_or(nullptr) : nullptr;
    Touch(r, actor);
}

// One person to the level's light if theirs differs. Returns whether it wrote.
bool Settle(ue3::Object* actor, std::string const& name, unsigned& writes, char const* why) {
    ue3::Object* const env = EnvOf(actor);
    if (env == nullptr) return false;
    auto const now = ReadEnv(env);
    if (!now) return false;
    Light const target = Neutral(*now);
    if (Same(*now, target)) return false;
    if (writes == 0 || writes % 200 == 0) {
        // Once per person, then every 200th write (a write that does not hold, or a track still lighting on foot, shows as a
        // count that climbs: the block plan's R12).
        log::Info("scene lighting: {} in custom light ({}): the level's light written ({}; {} writes for it so far)", name, Text(*now),
            why, writes);
    }
    WriteEnv(env, target);
    ++writes;
    return true;
}

// Each touched person, and each of `people`, in the level's light.
void Keep(std::span<ue3::Object* const> people, char const* why) {
    ue3::Reflection& r = ue3::runtime::Get();
    for (ue3::Object* const p : people) {
        if (p != nullptr && r.IsAlive(p)) Touch(r, p);
    }
    for (Touched& t : gTouched) {
        ue3::Object* const actor = t.actor.Live();
        if (actor != nullptr && Settle(actor, t.name, t.writes, why)) ++gWrites;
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

void Hold(char const* why, std::span<ue3::Object* const> people) {
    std::uint64_t const now = GetTickCount64();
    gSceneMs = now;
    if (gHolding && ue3::runtime::Up()) Keep(people, why);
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
        gSeen.clear();
        gWrites = 0;
    }
    gHolding = true;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const inst = gTrackInst.Get();
    unsigned added = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr) continue;
        if (inst != nullptr && r.IsA(o, inst) && r.IsAlive(o)) {
            TouchFromInstance(r, o);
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
        log::Info("scene lighting: {}: {} of the director's lighting tracks switched off ({} in all this hold, {} the game's own off; "
                  "{} people a track lit this session)", why, added, gOff.size(), gAlreadyOff, gTouched.size());
    }
    Keep(people, why);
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
    // A matinee that stops puts back the light its people had when it began (its saved actor state): for someone who came into
    // the scene in a director's light, that light again, the same tick the scene ends (the block's ME2 stretch, 2026-12-06: Tali
    // at the end of her return's moment, rim 8 as at its start, until the next conversation's hold settled her). Settle them now.
    if (ue3::runtime::Up()) Keep({}, why);
    log::Info("scene lighting: {}: {} lighting tracks on again ({} gone with their level); {} people a track lit this session, "
              "{} writes of the level's light in the hold; they keep it on foot", why, back, gone, gTouched.size(), gWrites);
    gOff.clear();
    gAlreadyOff = 0;
    gSeen.clear();
    gSceneMs = GetTickCount64();
    gFootWrites = 0;
}

bool Holding() {
    return gHolding;
}

void Survey() {
    if (gHolding || gTrackInst.Get() == nullptr || gGroupInst.Get() == nullptr || !ue3::runtime::Up()) return;
    std::uint64_t const now = GetTickCount64();
    if (now - gSurveyMs < 1000) return;
    gSurveyMs = now;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const inst = gTrackInst.Get();
    std::size_t const before = gTouched.size();
    bool any = false;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsA(o, inst) || !r.IsAlive(o)) continue;
        if (r.NameText(o).starts_with("Default__")) continue;
        any = true;
        TouchFromInstance(r, o);
    }
    if (any) {
        gSceneMs = now;
        gFootWrites = 0;
    }
    if (gTouched.size() > before) {
        log::Info("scene lighting: a scene the director lights (not held): {} more people a lighting track lit ({} this session); "
                  "the level's light for them on foot", gTouched.size() - before, gTouched.size());
    }
}

void OnFoot() {
    if (gHolding || gTouched.empty() || !ue3::runtime::Up()) return;
    std::uint64_t const now = GetTickCount64();
    static std::uint64_t s_lastMs = 0;
    if (now - s_lastMs < 250) return;  // four times a second is enough for a light nothing on foot rewrites
    s_lastMs = now;
    std::vector<ue3::Object*> live;
    live.reserve(gTouched.size());
    unsigned wrote = 0;
    for (Touched& t : gTouched) {
        ue3::Object* const actor = t.actor.Live();
        if (actor == nullptr) continue;
        live.push_back(actor);
        if (Settle(actor, t.name, t.writes, "on foot after a scene")) ++wrote;
    }
    if (wrote > 0 && gFootWrites == 0) {
        log::Info("scene lighting: on foot after a scene: {} people put in the level's light", wrote);
    }
    gFootWrites += wrote;
    // The measurement on foot (the block plan's step 5): the touched people's light for 10 s after a scene, as it changes.
    if (gSceneMs != 0 && now - gSceneMs < 10000) Watch(live, "on foot");
}

std::string LightJson(ue3::Object* actor) {
    if (gEnvClass.Get() == nullptr || !ue3::runtime::Up()) return "null";
    ue3::Object* const env = EnvOf(actor);
    if (env == nullptr) return "null";
    auto const l = ReadEnv(env);
    if (!l) return "null";
    return std::format("{{\"key\": [{:.2f}, {:.2f}, {:.2f}], \"fill\": [{:.2f}, {:.2f}, {:.2f}], \"rim\": {:.2f}, \"from\": \"{}\", "
                       "\"locked\": {}, \"rig\": {}, \"custom\": {}}}",
        l->key.x, l->key.y, l->key.z, l->fill.x, l->fill.y, l->fill.z, l->rimScale, l->control == 1 ? "camera" : "key",
        l->lock ? "true" : "false", l->hasRig && l->rig != nullptr ? "true" : "false", Custom(*l) ? "true" : "false");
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
