// SPDX-License-Identifier: MIT
// The biotic arm spike (game/ArmFxProbe.hpp, research/106 section 7). Test only: every lookup is by name at the call, as the other
// probes' (game/HoloProbe), so nothing here is a feature's handle.
#include "game/ArmFxProbe.hpp"

#include "core/Log.hpp"
#include "engine/NameLookup.hpp"
#include "game/OmniTool.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

namespace mevr::game::arm_fx_probe {
namespace {

constexpr std::uint64_t kClassDefaultFlag = 0x200;  // EObjectFlags: RF_ClassDefaultObject

// The effects material's instances on a piece (MeshComponent.m_aEffectsMaterialMICs), their parameters read as game/OmniTool's.
ue3::FieldRef gScalars{"Engine.MaterialInstanceConstant", "ScalarParameterValues", ue3::kEveryGame};
ue3::FieldRef gScalarName{gScalars, "ParameterName"};
ue3::FieldRef gScalarValue{gScalars, "ParameterValue"};
ue3::FieldRef gVectors{"Engine.MaterialInstanceConstant", "VectorParameterValues", ue3::kEveryGame};
ue3::FieldRef gVectorName{gVectors, "ParameterName"};
ue3::FieldRef gVectorValue{gVectors, "ParameterValue"};
ue3::FieldRef gParent{"Engine.MaterialInstance", "Parent", ue3::kEveryGame};

struct Linear {
    float r, g, b, a;
};

bool CallOn(ue3::Object* target, std::string_view name, std::function<void(ue3::Params&)> const& set,
    std::function<void(ue3::Params&)> const& get = nullptr) {
    if (target == nullptr) return false;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Function* const f = r.FindFunction(r.ClassOf(target), name);
    if (f == nullptr) return false;
    ue3::Params p(r, f);
    if (set) set(p);
    bool const ok = ue3::runtime::Call(target, f, p);
    if (ok && get) get(p);
    return ok;
}

ue3::Object* Pawn() {
    ue3::Object* const controller = player::Controller();
    return controller != nullptr ? player::BioPawn(controller) : nullptr;
}

std::string ClassName(ue3::Object* o) {
    ue3::Reflection& r = ue3::runtime::Get();
    return o != nullptr ? r.NameText(r.ClassOf(o)) : std::string();
}

// The effects names the sequels' material groups offer (RvrEffectsMaterialGroup.m_lstEffects: FEMG_Entry {material, name}),
// each name's key once.
std::vector<std::pair<std::string, std::uint64_t>> EffectNames() {
    ue3::Reflection& r = ue3::runtime::Get();
    std::vector<std::pair<std::string, std::uint64_t>> out;
    std::set<std::uint64_t> seen;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || ClassName(o) != "RvrEffectsMaterialGroup") continue;
        auto const list = r.PropertyOf(r.ClassOf(o), "m_lstEffects");
        if (!list) continue;
        ue3::TArray<std::uint8_t> array;
        std::memcpy(&array, reinterpret_cast<std::uint8_t const*>(o) + list->offset, sizeof(array));
        if (array.data == nullptr || array.count <= 0 || array.count > 256) continue;
        for (int k = 0; k < array.count; ++k) {
            std::uint64_t key = 0;
            std::memcpy(&key, array.data + static_cast<std::ptrdiff_t>(k) * 16 + 8, sizeof(key));
            if (key != 0 && seen.insert(key).second) out.emplace_back(ue3::runtime::NameText(key), key);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string Emt(std::istringstream& words) {
    ue3::Object* const pawn = Pawn();
    if (pawn == nullptr) return "armfx: no player pawn";
    std::string what;
    float fraction = 1.0f;
    words >> what >> fraction;
#if defined(MEVR_GAME_LE1)
    if (what == "list") {
        int now = -1;
        CallOn(pawn, "GetEffectsMaterialType", nullptr, [&](ue3::Params& p) { now = p.Return<std::uint8_t>().value_or(255); });
        return std::format("armfx: ME1's effects materials are an enum (Engine.BioEffectsMaterials EEffectsMaterialType: 9 "
                           "B_BioticMode, 10 Lift, 11 Throw, 12 Warp, 15 Stasis, 30 HoloWipe ...); Shepard's now {}", now);
    }
    int type = what == "off" ? 0 : std::atoi(what.c_str());
    if (what == "off") fraction = 0.0f;
    bool const set = CallOn(pawn, "SetEffectsMaterialType", [&](ue3::Params& p) { p.Set("EffectsMaterialType", static_cast<std::uint8_t>(type)); });
#else
    if (what == "list") {
        std::string out = "armfx: the effects names Shepard's materials' groups offer:";
        for (auto const& [name, key] : EffectNames()) out += " " + name;
        return out;
    }
    std::uint64_t key = 0;
    if (what != "off") {
        for (auto const& [name, k] : EffectNames()) {
            if (name == what) key = k;
        }
        if (key == 0) return std::format("armfx: no effects name '{}' (mevr armfx emt list)", what);
    } else {
        fraction = 0.0f;
    }
    bool const set = CallOn(pawn, "SetEffectsMaterialType", [&](ue3::Params& p) { p.Set("EffectsMaterialType", key); });
    int const type = 0;
    (void)type;
#endif
    bool const frac = CallOn(pawn, "SetFractionOfEffectsMaterialEnabled", [&](ue3::Params& p) { p.Set("FractionEnabled", fraction); });
    float now = -1.0f;
    CallOn(pawn, "GetFractionOfEffectsMaterialEnabled", nullptr, [&](ue3::Params& p) { now = p.Return<float>().value_or(-1.0f); });
    std::string const report = std::format("armfx: SetEffectsMaterialType({}) {}, SetFractionOfEffectsMaterialEnabled({:.2f}) {}; the "
                                           "fraction now {:.2f} (on {})", what, set, fraction, frac, now, ue3::runtime::FullName(pawn));
    log::Info("{}", report);
    return report;
}

bool IsTemplate(std::string const& cls) {
    return cls.find("VFXTemplate") != std::string::npos || cls == "ParticleSystem" || cls.find("ClientEffect") != std::string::npos ||
           cls.find("VisualEffect") != std::string::npos;
}

// `vfxOnly`: BioVFXTemplate alone, the one class CreateCrustEffect takes (ME2 faulted in it at MassEffect2.exe+0xD8D9D, given a
// ParticleSystem, 2026-12-01).
std::vector<ue3::Object*> Templates(std::string const& text, std::size_t most, bool vfxOnly = false) {
    ue3::Reflection& r = ue3::runtime::Get();
    std::vector<ue3::Object*> out;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n && out.size() < most; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || (r.FlagsOf(o) & kClassDefaultFlag) != 0) continue;
        std::string const cls = ClassName(o);
        if (vfxOnly ? cls != "BioVFXTemplate" : !IsTemplate(cls)) continue;
        std::string const full = r.FullName(o);
        if (full.find(text) == std::string::npos || full.find("TheWorld") != std::string::npos) continue;
        out.push_back(o);
    }
    return out;
}

std::string Find(std::istringstream& words) {
    std::string text;
    words >> text;
    if (text.empty()) return "armfx: find <text>";
    std::string out = std::format("armfx: templates holding '{}':", text);
    for (ue3::Object* o : Templates(text, 40)) out += std::format("\n  {} ({})", ue3::runtime::FullName(o), ClassName(o));
    log::Info("{}", out);
    return out;
}

ue3::Object* DefaultObjectOf(std::string const& className) {
    ue3::Reflection& r = ue3::runtime::Get();
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && (r.FlagsOf(o) & kClassDefaultFlag) != 0 && ClassName(o) == className) return o;
    }
    return nullptr;
}

std::string Crust(std::istringstream& words) {
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2)
    ue3::Object* const pawn = Pawn();
    if (pawn == nullptr) return "armfx: no player pawn";
    std::string text;
    float life = 6.0f;
    words >> text >> life;
    auto const found = Templates(text, 1, true);
    if (found.empty()) return std::format("armfx: no loaded template holds '{}' (mevr armfx find)", text);
    ue3::Object* const defaults = DefaultObjectOf("BioVisualEffect");
    ue3::Object* effect = nullptr;
    bool const ok = CallOn(defaults, "CreateCrustEffect", [&](ue3::Params& p) {
        p.Set("a_pTemplate", found.front());
        p.Set("Target", pawn);
        p.Set("fLifeTime", life);
        p.SetBool("bUseVFXPool", false);
    }, [&](ue3::Params& p) { effect = p.Return<ue3::Object*>().value_or(nullptr); });
    std::string const report = std::format("armfx: CreateCrustEffect({}, Shepard, {:.1f} s) {}: {}", ue3::runtime::FullName(found.front()), life,
        ok, effect != nullptr ? ue3::runtime::FullName(effect) : std::string("no effect"));
    log::Info("{}", report);
    return report;
#else
    (void)words;
    return "armfx: crust is ME1 and ME2 only (ME3's effects are RvrClientEffect)";
#endif
}

// research/106 section 8: whether the game's biotic body material can stay on the left arm. The pawn-wide call
// (BioPawn.SetEffectsMaterialType) puts it on every mesh piece; MeshComponent.SetEffectsMaterial puts it on one.
ue3::Object* ObjectField(ue3::Object* o, std::string_view name) {
    ue3::Reflection& r = ue3::runtime::Get();
    std::optional<ue3::PropertyInfo> const p = o != nullptr ? r.PropertyOf(r.ClassOf(o), name) : std::optional<ue3::PropertyInfo>{};
    if (!p || p->elementSize != static_cast<std::int32_t>(sizeof(void*))) return nullptr;
    ue3::Object* value = nullptr;
    std::memcpy(&value, reinterpret_cast<std::uint8_t const*>(o) + p->offset, sizeof(value));
    return value;
}

ue3::TArray<ue3::Object*> ObjectArray(ue3::Object* o, std::string_view name) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::TArray<ue3::Object*> array;
    std::optional<ue3::PropertyInfo> const p = o != nullptr ? r.PropertyOf(r.ClassOf(o), name) : std::optional<ue3::PropertyInfo>{};
    if (!p) return array;
    std::memcpy(&array, reinterpret_cast<std::uint8_t const*>(o) + p->offset, sizeof(array));
    if (array.data == nullptr || array.count < 0 || array.count > 512) array = {};
    return array;
}

// The pawn's mesh pieces: Actor.AllComponents' MeshComponents (the body, the head, ME2's armour pieces...).
std::vector<ue3::Object*> Parts(ue3::Object* pawn) {
    ue3::Reflection& r = ue3::runtime::Get();
    std::vector<ue3::Object*> out;
    ue3::Class* const meshClass = r.FindClass("Engine.MeshComponent");
    if (meshClass == nullptr || pawn == nullptr) return out;
    auto const all = ObjectArray(pawn, "AllComponents");
    for (std::int32_t i = 0; i < all.count; ++i) {
        ue3::Object* const c = all.data[i];
        if (c != nullptr && r.IsAlive(c) && r.IsA(c, meshClass)) out.push_back(c);
    }
    return out;
}

std::string Mic(ue3::Object* mic) {
    std::string out = ue3::runtime::FullName(mic);
    ue3::Object* parent = gParent.Read<ue3::Object*>(mic).value_or(nullptr);
    for (int depth = 0; parent != nullptr && depth < 3; ++depth) {
        out += " < " + ue3::runtime::FullName(parent);
        parent = gParent.Read<ue3::Object*>(parent).value_or(nullptr);
    }
    if (auto const list = gScalars.ElementsOf(mic, 256)) {
        for (std::int32_t i = 0; i < list->count; ++i) {
            void* const e = list->At(i);
            out += std::format("\n      scalar {}={:.3f}", ue3::runtime::NameText(gScalarName.Read<ue3::Name>(e).value_or(ue3::Name{})),
                gScalarValue.Read<float>(e).value_or(0.0f));
        }
    }
    if (auto const list = gVectors.ElementsOf(mic, 256)) {
        for (std::int32_t i = 0; i < list->count; ++i) {
            void* const e = list->At(i);
            Linear const v = gVectorValue.Read<Linear>(e).value_or(Linear{});
            out += std::format("\n      vector {}=({:.2f},{:.2f},{:.2f},{:.2f})",
                ue3::runtime::NameText(gVectorName.Read<ue3::Name>(e).value_or(ue3::Name{})), v.r, v.g, v.b, v.a);
        }
    }
    return out;
}

std::string ListParts() {
    ue3::Object* const pawn = Pawn();
    if (pawn == nullptr) return "armfx: no player pawn";
    auto const parts = Parts(pawn);
    std::string out = std::format("armfx: {} mesh pieces on {}:", parts.size(), ue3::runtime::FullName(pawn));
    for (std::size_t i = 0; i < parts.size(); ++i) {
        ue3::Object* const c = parts[i];
        ue3::Object* asset = ObjectField(c, "SkeletalMesh");
        if (asset == nullptr) asset = ObjectField(c, "StaticMesh");
        std::uint64_t effect = 0;
        float fraction = -1.0f;
        CallOn(c, "GetEffectsMaterial", nullptr, [&](ue3::Params& p) { effect = p.Return<std::uint64_t>().value_or(0); });
        CallOn(c, "GetFractionOfEffectEnabled", nullptr, [&](ue3::Params& p) { fraction = p.Return<float>().value_or(-1.0f); });
        auto const materials = ObjectArray(c, "Materials");
        auto const meshMaterials = ObjectArray(asset, "Materials");
        auto const mics = ObjectArray(c, "m_aEffectsMaterialMICs");
        out += std::format("\n  [{}] {} ({}) mesh={} effect='{}' fraction={:.2f} materials {} (mesh's {}), effect MICs {}", i,
            ue3::runtime::FullName(c), ClassName(c), asset != nullptr ? ue3::runtime::FullName(asset) : std::string("none"),
            effect != 0 ? ue3::runtime::NameText(effect) : std::string("None"), fraction, materials.count, meshMaterials.count, mics.count);
        for (std::int32_t m = 0; m < meshMaterials.count && m < 8; ++m) {
            ue3::Object* const own = m < materials.count ? materials.data[m] : nullptr;
            out += std::format("\n    material {}: {}", m, ue3::runtime::FullName(own != nullptr ? own : meshMaterials.data[m]));
        }
        for (std::int32_t m = 0; m < mics.count && m < 4; ++m) out += "\n    effect MIC " + Mic(mics.data[m]);
    }
    log::Info("{}", out);
    return out;
}

// The effects name `what` (ME2/ME3: the material groups' names; ME1: any existing engine name, e.g. one `parts` showed).
std::uint64_t EffectKey(std::string const& what) {
    for (auto const& [name, k] : EffectNames()) {
        if (name == what) return k;
    }
#if defined(MEVR_GAME_LE1)
    std::wstring const wide(what.begin(), what.end());
    if (auto const name = engine::name_lookup::Find(wide)) {
        std::uint64_t key = 0;
        std::memcpy(&key, &*name, sizeof(key));
        return key;
    }
#endif
    return 0;
}

std::string Part(std::istringstream& words) {
    ue3::Object* const pawn = Pawn();
    if (pawn == nullptr) return "armfx: no player pawn";
    std::string which, what;
    float fraction = 1.0f;
    words >> which >> what >> fraction;
    auto const parts = Parts(pawn);
    std::vector<ue3::Object*> pick;
    if (which == "all") {
        pick = parts;
    } else {
        std::size_t const index = static_cast<std::size_t>(std::atoi(which.c_str()));
        if (which.empty() || index >= parts.size()) return std::format("armfx: part <0..{}|all> <name|off> [fraction] (mevr armfx parts)", parts.size());
        pick.push_back(parts[index]);
    }
    std::uint64_t const key = what == "off" ? 0 : EffectKey(what);
    if (what != "off" && key == 0) return std::format("armfx: no effects name '{}'", what);
    std::string out = std::format("armfx: part {} {} {:.2f}:", which, what, fraction);
    for (ue3::Object* c : pick) {
        bool const set = what == "off" ? CallOn(c, "ClearEffectsMaterial", nullptr)
                                       : CallOn(c, "SetEffectsMaterial", [&](ue3::Params& p) { p.Set("nmEffect", key); });
        bool const frac = what != "off" && CallOn(c, "SetFractionOfEffectEnabled", [&](ue3::Params& p) { p.Set("fFraction", fraction); });
        out += std::format("\n  {} set {} fraction {}", ue3::runtime::FullName(c), set, frac);
    }
    log::Info("{}", out);
    return out;
}

// `mic <part> <parameter> <value>`: a scalar on the piece's effect instances (its own MICs, made for it), to find what dims it.
std::string MicScalar(std::istringstream& words) {
    ue3::Object* const pawn = Pawn();
    if (pawn == nullptr) return "armfx: no player pawn";
    std::size_t index = 0;
    std::string param;
    float value = 0.0f;
    words >> index >> param >> value;
    auto const parts = Parts(pawn);
    if (index >= parts.size() || param.empty()) return "armfx: mic <part> <parameter> <value>";
    auto const mics = ObjectArray(parts[index], "m_aEffectsMaterialMICs");
    ue3::Name name{};
    bool found = false;
    for (std::int32_t m = 0; m < mics.count && !found; ++m) {
        if (auto const list = gScalars.ElementsOf(mics.data[m], 256)) {
            for (std::int32_t i = 0; i < list->count && !found; ++i) {
                ue3::Name const n = gScalarName.Read<ue3::Name>(list->At(i)).value_or(ue3::Name{});
                if (ue3::runtime::NameText(n) == param) name = n, found = true;
            }
        }
    }
    if (!found) return std::format("armfx: no scalar '{}' on part {}'s effect MICs (mevr armfx parts)", param, index);
    int called = 0;
    for (std::int32_t m = 0; m < mics.count; ++m) {
        called += CallOn(mics.data[m], "SetScalarParameterValue", [&](ue3::Params& p) {
            p.Set("ParameterName", name);
            p.Set("Value", value);
        }) ? 1 : 0;
    }
    std::string const report = std::format("armfx: {}={:.3f} on {} of part {}'s {} effect MICs", param, value, called, index, mics.count);
    log::Info("{}", report);
    return report;
}

}  // namespace

std::string Command(std::string const& rest) {
    std::istringstream words{rest};
    std::string verb;
    words >> verb;
    if (verb == "emt") return Emt(words);
    if (verb == "find") return Find(words);
    if (verb == "crust") return Crust(words);
    if (verb == "parts") return ListParts();
    if (verb == "part") return Part(words);
    if (verb == "mic") return MicScalar(words);
    if (verb == "tint") {
        float red = 0.55f, green = 0.25f, blue = 1.0f;
        words >> red >> green >> blue;
        return omni_tool::TintForTest(red, green, blue);
    }
    return "armfx: emt list | emt <type|name> <fraction> | emt off | find <text> | crust <text> [seconds] | tint <r> <g> <b> | parts | "
           "part <i|all> <name|off> [fraction] | mic <i> <scalar> <value>";
}

}  // namespace mevr::game::arm_fx_probe
