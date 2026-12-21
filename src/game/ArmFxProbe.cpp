// SPDX-License-Identifier: MIT
// The biotic arm spike (game/ArmFxProbe.hpp, research/106 section 7). Its console verbs are test only: every lookup is by name at the
// call, as the other probes' (game/HoloProbe). Since 2026-12-02 the shell also draws the player's arm (Tick, the new design): what that
// reads (Pawn.Mesh, SkeletalMeshComponent.SkeletalMesh, ME2's SFXCompositeSkeletalMesh.SourceMeshNames) has rows in engine/ReflectCheck.
#include "game/ArmFxProbe.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/ArmShell.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/VfxDash.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/NameLookup.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/OmniTool.hpp"
#include "game/PowerVfx.hpp"
#include "game/PowerWheel.hpp"
#include "game/SquadPowerWheel.hpp"
#include "game/ViewAnchor.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <vector>

namespace mevr::game::arm_fx_probe {
namespace {

// The header's size the host takes (Tick's `headerGestures`): today's from a v59 host, v58's (no gestures) from an older one.
std::uint32_t gHeaderSize = vr::vfx::kArmShellHeaderV2;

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

// ---- The arm's shell (research/106 section 9) ------------------------------------------------------------------------------
// Each mesh Shepard's body wears (ME2's composite: its source pieces) has a shell file from `mevr-rig shell-all` in
// %LOCALAPPDATA%\MEVR\rig\<GAME>\shells\<mesh>.shell.bin; posed with the body's own SpaceBases and drawn with the game's debug
// lines, the same frame's pose as the armour it should sit on.
struct ShellPiece {
    std::string name;
    vr::arm_shell::Shell shell;
    std::vector<int> bound;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
    std::vector<std::uint8_t> pointKind;  // 0 forearm, 1 wrist, 2 fingers, 3 other (the upper arm's share): the heaviest bone's
    std::vector<std::uint8_t> edgeKind;   // its first point's
    // Each point's normal on the back of the arm in the armour's rest pose (vr::vfx::ShellPoint `dorsal`, before ShellState's sign):
    // the back of the hand's direction there, from its finger roots (empty: the skeleton lacks them).
    std::vector<std::int8_t> dorsal;
};

struct ShellState {
    bool on = false;
    int stride = 1;
    float offsetCm = 0.3f;
    // The world's persistent lines, cleared (Actor.FlushPersistentDebugLines) and drawn again each tick: ME1 drew none of the
    // frame's own lines in the eyes (2026-12-01), as if its batcher were emptied between the mod's tick and the draw.
    bool persistent = false;
    // Our renderer instead (HostServices v52 setArmShell): ME1 shows no debug lines at all. `skin`: the biotic skin's `layers`
    // (research/106 section 10), else the fit check's dots.
    bool vfx = false;
    bool skin = false;
    std::uint8_t layers = vr::vfx::kSkinSwirl | vr::vfx::kSkinBands;  // v2 (research/106); v1's veins: kSkinChannels
    float strength = 1.0f;
    // The Tech tile's look (kShellTech: the game's omni-tool and the badges in its orange): -1 as the power wheel's equipped tile says,
    // 0 or 1 forced (`shell tech off|on|auto`, for a test without a tech class).
    int tech = -1;
    bool techSent = false;
    // Stage 4's meters: the power wheel's gesture powers (game/PowerWheel ArmMetersNow), or `shell meters <a,b,..>` for a test
    // (`meters off`: the game's again); each band's last fill and when it was ready again (its surge).
    std::vector<float> metersForced;
    bool metersForcedOn = false;
    std::array<float, vr::vfx::kArmMeters> lastFill{};
    std::array<std::chrono::steady_clock::time_point, vr::vfx::kArmMeters> readyAt{};
    bool sentVfx = false;
    // The pieces' `dorsal` known (the skeleton's finger roots); `dorsalSign` its sign, checked once against the drawn hand's palm
    // (the rest pose's cross product in the game's left-handed space: research/106 stage 4).
    bool dorsalKnown = false;
    int dorsalSign = 1;
    bool dorsalChecked = false;
    std::vector<vr::vfx::ShellPoint> dots;
    std::vector<vr::arm_shell::LineVertex> lineVertices;
    std::string dumpTo;  // `shell dump <file>`: what the host is sent next tick, written there (then cleared)
    ue3::Object* asset = nullptr;  // the body's mesh the pieces were loaded for
    std::vector<ShellPiece> pieces;
    std::vector<std::string> missing;
    vr::arm_shell::Posed posed;
    std::vector<ik::Transform> pose;
    std::uint64_t ticks = 0;
    int lines = 0;
    double ms = 0.0;
    std::string why = "off";
    std::chrono::steady_clock::time_point logged{};
    bool player = false;                                 // the player's arm drawn (game/PowerWheel asks), not the console's test
    std::chrono::steady_clock::time_point checkedWorn{};  // no shell: when the worn mesh was last checked for a change
};
ShellState gShell;

std::filesystem::path ShellPath(std::string const& mesh, std::wstring_view ending = L".shell.bin") {
    wchar_t* local = nullptr;
    std::size_t length = 0;
    if (_wdupenv_s(&local, &length, L"LOCALAPPDATA") != 0 || local == nullptr) {
        return {};
    }
    std::filesystem::path path = std::filesystem::path(local) / L"MEVR" / L"rig" / MEVR_GAME_NAME_W / L"shells" /
                                 std::filesystem::path(std::wstring(mesh.begin(), mesh.end()) + std::wstring(ending));
    std::free(local);
    return path;
}

// The names of the meshes a body component wears: an ordinary mesh its own; ME2's SFXCompositeSkeletalMesh its source pieces'
// (SourceMeshNames: full paths, the last part kept).
std::vector<std::string> WornMeshes(ue3::Object* asset) {
    std::vector<std::string> out;
    if (asset == nullptr) return out;
    ue3::Reflection& r = ue3::runtime::Get();
    if (ClassName(asset) != "SFXCompositeSkeletalMesh") {
        out.push_back(r.NameText(asset));
        return out;
    }
    auto const p = r.PropertyOf(r.ClassOf(asset), "SourceMeshNames");
    if (!p) return out;
    ue3::TArray<ue3::TArray<wchar_t>> names;
    std::memcpy(&names, reinterpret_cast<std::uint8_t const*>(asset) + p->offset, sizeof(names));
    if (names.data == nullptr || names.count <= 0 || names.count > 32) return out;
    for (std::int32_t i = 0; i < names.count; ++i) {
        ue3::TArray<wchar_t> const& text = names.data[i];
        if (text.data == nullptr || text.count <= 1 || text.count > 512) continue;
        std::string name;
        for (std::int32_t c = 0; c + 1 < text.count; ++c) name += static_cast<char>(text.data[c] < 128 ? text.data[c] : '?');
        std::size_t const dot = name.rfind('.');
        out.push_back(dot == std::string::npos ? name : name.substr(dot + 1));
    }
    return out;
}

std::uint8_t KindOf(std::string const& bone) {
    if (bone.find("Finger") != std::string::npos) return 2;
    if (bone.find("Wrist") != std::string::npos) return 1;
    if (bone.find("Elbow") != std::string::npos) return 0;
    return 3;
}

// The shell pieces of what `asset` wears for one arm (`right`: `mevr-rig shell --side right`'s <mesh>.right.shell.bin), bound to
// the body's skeleton, each point's `dorsal` from the rest pose. False: the skeleton is unreadable.
bool LoadPieces(ue3::Object* component, ue3::Object* asset, bool right, std::vector<ShellPiece>& pieces, std::vector<std::string>& missing,
                bool& dorsalKnown) {
    pieces.clear();
    missing.clear();
    dorsalKnown = false;
    auto const skeleton = engine::skeleton::ReadRefSkeleton(component);
    if (!skeleton) return false;
    // The rest pose in the component's space, and the back of the hand in it (out of the hand's back across its finger roots):
    // each point's `dorsal` is its rest normal along that, the same however the wrist turns.
    std::size_t const boneCount = skeleton->local.size();
    std::vector<ik::Transform> rest(boneCount);
    for (std::size_t i = 0; i < boneCount; ++i) {
        int const parent = i < skeleton->parents.size() ? skeleton->parents[i] : -1;
        rest[i] = parent >= 0 && static_cast<std::size_t>(parent) < i ? ik::Compose(skeleton->local[i], rest[static_cast<std::size_t>(parent)])
                                                                      : skeleton->local[i];
    }
    auto boneAt = [&](char const* name) -> std::optional<ik::Vec3> {
        for (std::size_t i = 0; i < skeleton->names.size() && i < boneCount; ++i) {
            if (skeleton->names[i] == name) return rest[i].translation;
        }
        return std::nullopt;
    };
    std::optional<ik::Vec3> back;
    {
        char const* const side = right ? "Right" : "Left";
        auto const wrist = boneAt(std::format("{}Wrist", side).c_str()), mid = boneAt(std::format("{}MiddleFinger", side).c_str()),
                   idx = boneAt(std::format("{}IndexFinger", side).c_str()), pink = boneAt(std::format("{}PinkFinger", side).c_str());
        if (wrist && mid && idx && pink) {
            // In tracking space (right-handed) fingers x (index - pinky) is out of the left palm (game/PowerVfx); the game's space is
            // left-handed, so here the same product is out of the back. The right hand is the mirror: out of its palm, so turned. The
            // drawn hand checks the sign once (Tick, TickWatch).
            ik::Vec3 const n = ik::Cross(*mid - *wrist, *idx - *pink);
            if (ik::Length(n) > 1e-6) back = ik::Normalize(right ? n * -1.0 : n);
        }
    }
    for (std::string const& mesh : WornMeshes(asset)) {
        std::filesystem::path const path = ShellPath(mesh, right ? L".right.shell.bin" : L".shell.bin");
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            missing.push_back(mesh);
            continue;
        }
        std::string const bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::string why;
        auto parsed = vr::arm_shell::Parse(bytes, &why);
        if (!parsed) {
            log::Warn("armfx shell: {} is unreadable ({})", ini::Utf8(path), why);
            missing.push_back(mesh + " (unreadable)");
            continue;
        }
        ShellPiece piece;
        piece.name = mesh;
        piece.bound = vr::arm_shell::Bind(*parsed, skeleton->names);
        piece.edges = vr::arm_shell::Edges(*parsed);
        // An edge's kind from its first point's heaviest carrier.
        std::vector<std::uint8_t> pointKind(parsed->Points(), 3);
        for (std::size_t i = 0; i < parsed->Points(); ++i) {
            float best = -1.0f;
            for (std::uint32_t k = parsed->first[i]; k < parsed->first[i + 1]; ++k) {
                auto const& f = parsed->influences[k];
                if (f.weight > best) best = f.weight, pointKind[i] = KindOf(parsed->carriers[f.carrier]);
            }
        }
        for (auto const& [a, b] : piece.edges) piece.edgeKind.push_back(pointKind[a]);
        piece.pointKind = std::move(pointKind);
        if (back) {
            vr::arm_shell::Posed resting;
            vr::arm_shell::Pose(*parsed, piece.bound, rest, resting);
            piece.dorsal.resize(resting.normals.size());
            for (std::size_t i = 0; i < resting.normals.size(); ++i) {
                double const d = std::clamp(ik::Dot(resting.normals[i], *back), -1.0, 1.0);
                piece.dorsal[i] = static_cast<std::int8_t>(std::lround(d * 127.0));
            }
            dorsalKnown = true;
        }
        int const bound = static_cast<int>(std::count_if(piece.bound.begin(), piece.bound.end(), [](int b) { return b >= 0; }));
        std::size_t samples = 0;
        for (auto const& line : parsed->lines) samples += line.size();
        log::Info("armfx shell: {}{} (version {}, {} points, {} triangles, {} edges; plate lines: {} in the mesh, {} in the normal map of {} "
                  "samples; {} of {} bones on this skeleton; made from a mesh of {} bones, this one has {})",
            mesh, right ? " (the right arm)" : "", parsed->version, parsed->Points(), parsed->triangles.size() / 3, piece.edges.size(), parsed->chains.size(), parsed->lines.size(), samples, bound,
            piece.bound.size(), parsed->bones, skeleton->names.size());
        piece.shell = std::move(*parsed);
        pieces.push_back(std::move(piece));
    }
    return true;
}

void LoadShells(ue3::Object* component, ue3::Object* asset) {
    gShell.asset = asset;
    gShell.dorsalChecked = false;
    gShell.dorsalSign = 1;
    if (!LoadPieces(component, asset, false, gShell.pieces, gShell.missing, gShell.dorsalKnown)) {
        gShell.why = "the body's skeleton is unreadable";
        return;
    }
    gShell.why = gShell.pieces.empty() ? "no shell file for what Shepard wears (mevr-rig shell-all)" : "on";
}

ue3::Vector ToVector(ik::Vec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }

void DrawLines(ue3::Object* pawn, ik::Affine const& toWorld);  // the game's debug lines (below Tick)

std::string ShellStatus() {
    std::string out = std::format("armfx shell: {} ({}); stride {}, offset {:.1f} cm, {}; {} drawn last tick in {:.2f} ms",
        gShell.on ? "on" : "off", gShell.why, gShell.stride, gShell.offsetCm,
        gShell.skin ? std::format("the biotic skin (layers {})", gShell.layers)
        : gShell.vfx ? std::string("our renderer's dots")
        : gShell.persistent ? std::string("persistent lines") : std::string("the frame's lines"),
        gShell.lines, gShell.ms);
    for (ShellPiece const& piece : gShell.pieces) {
        out += std::format("\n  {}: {} points, {} edges", piece.name, piece.shell.Points(), piece.edges.size());
    }
    for (std::string const& mesh : gShell.missing) out += "\n  no shell: " + mesh;
    // Stage 4's meters as the host gets them: the test's, else the power wheel's gesture powers.
    if (gShell.metersForcedOn) {
        out += std::format("\n  meters (test): {}", gShell.metersForced.size());
    } else {
        power_wheel::ArmMeters const m = power_wheel::ArmMetersNow();
        out += std::format("\n  meters (the power wheel's): {}", m.count);
        for (int i = 0; i < m.count && i < 9; ++i) out += std::format(" {:.2f}", m.fill[i]);
    }
    out += std::format("\n  look: {} ({})", gShell.techSent ? "tech (the omni-tool, orange badges)" : "biotic",
        gShell.tech < 0 ? "the equipped tile" : gShell.tech != 0 ? "forced on" : "forced off");
    return out;
}

// `wear [<mesh>|off]`: another armour already loaded in the level put on Shepard's body (SkeletalMeshComponent.SetSkeletalMesh),
// so the shell is checked on a second armour without a save for it; `off` puts the original back. No mesh: the loaded
// candidates (character armour, HMM_/HMF_ ... ARM). The original is kept as a ue3::Kept: ME2's is a composite built at runtime,
// collected once nothing holds it, and `off` handing the freed pointer back crashed ME2 in SetSkeletalMesh (2026-12-01, reading
// 0xFFFFFFFFFFFFFFF8: gotchas/kept-pointer-another-object).
ue3::Kept gWornOriginal;

std::string Wear(std::istringstream& words) {
    ue3::Object* const pawn = Pawn();
    ue3::Object* const component = ObjectField(pawn, "Mesh");
    if (component == nullptr) return "armfx wear: no player body";
    std::string text;
    words >> text;
    ue3::Reflection& r = ue3::runtime::Get();
    auto loaded = [&](auto&& take) {
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || (r.FlagsOf(o) & kClassDefaultFlag) != 0) continue;
            std::string const cls = ClassName(o);
            if (cls != "SkeletalMesh") continue;
            std::string const name = r.NameText(o);
            if ((name.starts_with("HMM_") || name.starts_with("HMF_")) && name.find("_ARM_") != std::string::npos && take(o, name)) return;
        }
    };
    ue3::Object* const now = ObjectField(component, "SkeletalMesh");
    if (text.empty()) {
        std::string out = std::format("armfx wear: Shepard wears {}; loaded armour:", ue3::runtime::FullName(now));
        loaded([&](ue3::Object* o, std::string const&) {
            out += "\n  " + ue3::runtime::FullName(o);
            return false;
        });
        return out;
    }
    ue3::Object* target = nullptr;
    if (text == "off") {
        if (!gWornOriginal) return "armfx wear: nothing to put back";
        target = gWornOriginal.Live();
        if (target == nullptr) {
            gWornOriginal = ue3::Kept();
            return "armfx wear: the original armour is gone (ME2's composite, collected once nothing held it): left as it is";
        }
    } else {
        // `auto`: the first loaded armour other than what Shepard wears that is a whole body (not ME2's composite pieces, not a
        // review or old copy) and has a shell file: picked and put on in one call (a mesh listed earlier may be gone by then).
        bool const pick = text == "auto";
        // Shepard's body type (HMM_ / HMF_, from what he wears: ME2's composite by its pieces): a mesh of the other skinned on this
        // skeleton is pulled out of shape (ME1's female armour on male Shepard, 2026-12-01).
        std::vector<std::string> const worn = WornMeshes(now);
        std::string const body = !worn.empty() && worn.front().starts_with("HMF_") ? "HMF_" : "HMM_";
        loaded([&](ue3::Object* o, std::string const& name) {
            if (pick) {
                if (!name.starts_with(body)) return false;
                static constexpr std::string_view kSkip[] = {"_Tor_", "_Sld_", "_Slv_", "_Leg_", "_old", "_Old", "Review", "Remaster"};
                if (o == now || std::any_of(std::begin(kSkip), std::end(kSkip), [&](std::string_view s) { return name.find(s) != std::string::npos; })) {
                    return false;
                }
                std::error_code ec;
                if (!std::filesystem::exists(ShellPath(name), ec)) return false;
            } else if (name != text) {
                return false;
            }
            target = o;
            return true;
        });
        if (target == nullptr) return std::format("armfx wear: no loaded armour mesh named '{}' (mevr armfx wear lists them)", text);
        if (!gWornOriginal) gWornOriginal = ue3::Kept(now);
    }
    bool const ok = CallOn(component, "SetSkeletalMesh", [&](ue3::Params& p) {
        p.Set("NewMesh", target);
        p.SetBool("bKeepSpaceBases", false);
    });
    if (text == "off" && ok) gWornOriginal = ue3::Kept();
    std::string const report = std::format("armfx wear: SetSkeletalMesh({}) {}; Shepard wears {}", ue3::runtime::FullName(target), ok,
        ue3::runtime::FullName(ObjectField(component, "SkeletalMesh")));
    log::Info("{}", report);
    return report;
}

std::string ShellCommand(std::istringstream& words) {
    std::string sub;
    words >> sub;
    if (sub == "on") {
        int stride = 1;
        float offset = 0.3f;
        std::string lines;
        int layers = vr::vfx::kSkinChannels | vr::vfx::kSkinBands;
        words >> stride >> offset >> lines >> layers;
        gShell.persistent = lines == "persistent";
        gShell.skin = lines == "skin";
        gShell.vfx = lines == "vfx" || gShell.skin;
        gShell.layers = static_cast<std::uint8_t>(std::clamp(layers, 0, 255));
        gShell.on = true;
        gShell.stride = std::clamp(stride, 1, 16);
        gShell.offsetCm = std::clamp(offset, -2.0f, 5.0f);
        gShell.asset = nullptr;  // load on the next tick
        gShell.why = "loading";
    } else if (sub == "off") {
        if (gShell.persistent) CallOn(Pawn(), "FlushPersistentDebugLines", nullptr);
        gShell.on = false;
        gShell.why = "off";
        gShell.pieces.clear();
        gShell.asset = nullptr;
    } else if (sub == "meters") {
        // `meters <a,b,...>`: the bands' fills for a test (0 just cast .. 1 ready); `meters off`: the power wheel's again.
        std::string list;
        words >> list;
        gShell.metersForced.clear();
        gShell.metersForcedOn = !list.empty() && list != "off";
        if (gShell.metersForcedOn) {
            std::size_t at = 0;
            while (at <= list.size() && gShell.metersForced.size() < static_cast<std::size_t>(vr::vfx::kArmMeters)) {
                std::size_t const comma = list.find(',', at);
                std::string const one = list.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
                gShell.metersForced.push_back(std::clamp(std::strtof(one.c_str(), nullptr), 0.0f, 1.0f));
                if (comma == std::string::npos) break;
                at = comma + 1;
            }
        }
        std::string fills;
        for (float const f : gShell.metersForced) fills += std::format("{}{:.2f}", fills.empty() ? "" : ",", f);
        return gShell.metersForcedOn ? std::format("armfx shell meters: {} bands, {}", gShell.metersForced.size(), fills)
                                     : std::string("armfx shell meters: the power wheel's");
    } else if (sub == "dump") {
        std::getline(words, gShell.dumpTo);
        gShell.dumpTo.erase(0, gShell.dumpTo.find_first_not_of(' '));
        if (gShell.dumpTo.empty()) return "armfx shell dump <file>";
        return std::format("armfx shell: what the host is sent next tick goes to {}", gShell.dumpTo);
    } else if (sub == "tech") {
        // `tech on|off|auto`: the Tech tile's look forced on or off for a test, or as the power wheel's equipped tile says.
        std::string what;
        words >> what;
        gShell.tech = what == "on" ? 1 : what == "off" ? 0 : -1;
    }
    std::string const report = ShellStatus();
    log::Info("{}", report);
    return report;
}

// ---- The omni-tool watch on the right wrist (2026-12-03) ----------------------------------------------------------------------
// While the squad's power wheel is open, the right arm's shell of what Shepard wears (`mevr-rig shell-all --side right`:
// <mesh>.right.shell.bin) posed with the body's SpaceBases as the left's and sent with kShellRight and kSkinWatch: the host lights
// the omni-tool's orange on the armour round the forearm's end (vr::vfx::AppendWatch, the owner: "borrow from" the biotic arm, not
// an overlay) and the wheel's light leaves from its emitter. Only the forearm's far half and the hand are sent.
struct WatchState {
    ue3::Object* asset = nullptr;
    std::vector<ShellPiece> pieces;
    std::vector<std::string> missing;
    bool dorsalKnown = false;
    int dorsalSign = 1;
    bool dorsalChecked = false;
    bool sent = false;
    bool open = false;
    std::vector<vr::vfx::ShellPoint> dots;
    std::vector<vr::arm_shell::LineVertex> lineVertices;
    vr::arm_shell::Posed posed;
    std::vector<ik::Transform> pose;
};
WatchState gWatch;
constexpr float kWatchSendFrom = 0.45f;  // along: from the forearm's middle (the axis needs it) ...
constexpr float kWatchSendTo = 1.30f;    // ... to the hand's knuckles (the back of the hand checks the sign)

void TickWatch(ShellPublish publish) {
    bool const open = squad_power_wheel::IsOpen() && publish != nullptr;
    if (open != gWatch.open) {
        gWatch.open = open;
        if (open) {
            log::Info("armfx watch: the squad's power wheel is open: the omni-tool watch on the right arm{}",
                gWatch.asset != nullptr && gWatch.pieces.empty() ? " (no right-arm shell for what Shepard wears: the wheel's light from the wrist)"
                                                                  : "");
        }
    }
    if (!open) {
        if (gWatch.sent && publish != nullptr) {
            vr::vfx::ArmShellHeader header;
            header.size = gHeaderSize;
            header.flags = vr::vfx::kShellRight;
            publish(&header, nullptr, 0);  // the host forgets the right arm's
        }
        gWatch.sent = false;
        return;
    }
    ue3::Object* const pawn = Pawn();
    ue3::Object* const component = ObjectField(pawn, "Mesh");
    ue3::Object* const asset = ObjectField(component, "SkeletalMesh");
    if (pawn == nullptr || component == nullptr || asset == nullptr || !ue3::runtime::IsAlive(component)) return;
    if (asset != gWatch.asset) {
        gWatch.asset = asset;
        gWatch.dorsalChecked = false;
        gWatch.dorsalSign = 1;
        if (!LoadPieces(component, asset, true, gWatch.pieces, gWatch.missing, gWatch.dorsalKnown)) gWatch.pieces.clear();
        for (std::string const& mesh : gWatch.missing) log::Info("armfx watch: no right-arm shell for {}", mesh);
    }
    std::span<engine::skeleton::BoneAtom> const bases = engine::skeleton::SpaceBases(component);
    std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
    if (bases.empty() || gWatch.pieces.empty() || !gWatch.dorsalKnown || !frame) return;
    gWatch.pose.resize(bases.size());
    for (std::size_t i = 0; i < bases.size(); ++i) gWatch.pose[i] = engine::skeleton::ToTransform(bases[i]);
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(component);
    gWatch.dots.clear();
    auto toPoint = [&](ik::Vec3 p, ik::Vec3 n, std::uint8_t kind, float along, float lineDistUnits, std::int8_t dorsal) {
        if (along < kWatchSendFrom || along > kWatchSendTo) return;
        ik::Vec3 const at = ik::TransformPoint(toWorld, p + n * 0.3);  // 3 mm out, as the left arm's skin
        ik::Vec3 const dir = ik::TransformDirection(toWorld, n);
        vr::vfx::ShellPoint dot;
        dot.pos = engine::ToTracking(*frame, engine::UnrealVector{at.x, at.y, at.z});
        dot.normal = engine::DirectionToTracking(*frame, engine::UnrealVector{dir.x, dir.y, dir.z});
        dot.kind = kind;
        dot.dorsal = static_cast<std::int8_t>(gWatch.dorsalSign * dorsal);
        dot.along = along;
        dot.lineDist = lineDistUnits / static_cast<float>(engine::kUnitsPerMeter);
        gWatch.dots.push_back(dot);
    };
    for (ShellPiece const& piece : gWatch.pieces) {
        vr::arm_shell::Pose(piece.shell, piece.bound, gWatch.pose, gWatch.posed);
        vr::arm_shell::Shell const& s = piece.shell;
        auto dorsalOf = [&](std::size_t i) { return i < piece.dorsal.size() ? piece.dorsal[i] : std::int8_t{0}; };
        for (std::size_t i = 0; i < gWatch.posed.points.size(); ++i) {
            toPoint(gWatch.posed.points[i], gWatch.posed.normals[i], i < piece.pointKind.size() ? piece.pointKind[i] : 3,
                i < s.along.size() ? s.along[i] : 0.0f, i < s.lineDist.size() ? s.lineDist[i] : 1e3f, dorsalOf(i));
        }
        gWatch.lineVertices.clear();
        vr::arm_shell::LineVertices(s, gWatch.posed, true, gWatch.lineVertices);
        for (vr::arm_shell::LineVertex const& v : gWatch.lineVertices) {
            std::uint8_t const part = v.corner < piece.pointKind.size() ? piece.pointKind[v.corner] : 3;
            toPoint(v.pos, v.normal,
                static_cast<std::uint8_t>(part | vr::vfx::kShellLine | (v.start ? vr::vfx::kShellLineStart : 0) |
                                          (v.stream ? vr::vfx::kShellStream : 0)),
                v.corner < s.along.size() ? s.along[v.corner] : 0.0f, 0.0f, dorsalOf(v.corner));
        }
    }
    // The rest pose's back checked once against the right controller: OpenXR's grip +X is the user's right, the back of the right
    // hand; the hand's points marked as its back must face that way, else every mark's sign flips.
    if (!gWatch.dorsalChecked) {
        vr::controllers::State const controllers = vr::controllers::Latest();
        if (controllers.active && controllers.right.gripValid) {
            XrQuaternionf const q = controllers.right.grip.orientation;
            // The grip's +X turned into tracking space.
            XrVector3f const x{1.0f - 2.0f * (q.y * q.y + q.z * q.z), 2.0f * (q.x * q.y + q.w * q.z), 2.0f * (q.x * q.z - q.w * q.y)};
            double agree = 0.0;
            int counted = 0;
            for (vr::vfx::ShellPoint const& d : gWatch.dots) {
                if ((d.kind & vr::vfx::kShellLine) != 0 || d.along < 1.1f || std::abs(d.dorsal) < 64) continue;
                double const facing = d.normal.x * x.x + d.normal.y * x.y + d.normal.z * x.z;
                agree += d.dorsal > 0 ? facing : -facing;
                ++counted;
            }
            if (counted >= 20) {
                gWatch.dorsalChecked = true;
                if (agree < 0.0) {
                    gWatch.dorsalSign = -gWatch.dorsalSign;
                    for (vr::vfx::ShellPoint& d : gWatch.dots) d.dorsal = static_cast<std::int8_t>(-d.dorsal);
                }
                log::Info("armfx watch: the right arm's back from the rest pose {} the right controller ({} of the hand's points, {:.2f} "
                          "each){}", agree < 0.0 ? "disagreed with" : "agrees with", counted, std::abs(agree) / counted,
                    agree < 0.0 ? ": its sign turned" : "");
            }
        }
    }
    if (gWatch.dots.empty()) return;
    vr::vfx::ArmShellHeader header;
    header.size = gHeaderSize;
    header.mode = 1;
    header.layers = vr::vfx::kSkinWatch;
    header.flags = static_cast<std::uint8_t>(vr::vfx::kShellRight | vr::vfx::kShellDorsal);
    publish(&header, gWatch.dots.data(), static_cast<std::uint32_t>(gWatch.dots.size()));
    if (!gWatch.sent) log::Info("armfx watch: {} points of the right forearm's end sent", gWatch.dots.size());
    gWatch.sent = true;
}

}  // namespace

bool PlayerArmReady() { return gShell.asset == nullptr || !gShell.pieces.empty(); }

void Tick(ShellPublish publishShell, bool headerGestures) {
    gHeaderSize = headerGestures ? static_cast<std::uint32_t>(sizeof(vr::vfx::ArmShellHeader)) : vr::vfx::kArmShellHeaderV2;
    TickWatch(publishShell);
    // The player's arm (the new design; the owner, 2026-12-02): the layers game/PowerWheel asks for this tick (none with no gesture
    // tile equipped: the arm as it is), the biotic skin at full strength, 3 mm out, as the owner judged it; the console's test wins.
    std::uint8_t const playerLayers = gShell.on ? std::uint8_t{0} : power_wheel::ArmMetersNow().shellLayers;
    bool const player = playerLayers != 0;
    bool const active = gShell.on || player;
    bool const vfx = gShell.on ? gShell.vfx : true;
    bool const skin = gShell.on ? gShell.skin : true;
    float const offsetCm = gShell.on ? gShell.offsetCm : 0.3f;
    if (!active || !vfx) {
        if (gShell.sentVfx && publishShell != nullptr) publishShell(nullptr, nullptr, 0);  // the host forgets the dots
        gShell.sentVfx = false;
    }
    if (player != gShell.player) {
        gShell.player = player;
        log::Info("armfx shell: the player's arm {}", player ? std::format("drawn (layers {})", playerLayers) : std::string("put away"));
    }
    if (!active) {
        // No shell for the armour last tried (the first overlay stands in): once a second, whether Shepard wears another now, so
        // the next tick that wants the arm tries its shell.
        auto const now = std::chrono::steady_clock::now();
        if (gShell.asset != nullptr && gShell.pieces.empty() && now - gShell.checkedWorn > std::chrono::seconds(1)) {
            gShell.checkedWorn = now;
            if (ObjectField(ObjectField(Pawn(), "Mesh"), "SkeletalMesh") != gShell.asset) gShell.asset = nullptr;
        }
        return;
    }
    auto const started = std::chrono::steady_clock::now();
    gShell.lines = 0;
    ue3::Object* const pawn = Pawn();
    ue3::Object* const component = ObjectField(pawn, "Mesh");
    ue3::Object* const asset = ObjectField(component, "SkeletalMesh");
    if (pawn == nullptr || component == nullptr || asset == nullptr || !ue3::runtime::IsAlive(component)) {
        gShell.why = "no player body";
        return;
    }
    if (asset != gShell.asset) LoadShells(component, asset);
    std::span<engine::skeleton::BoneAtom> const bases = engine::skeleton::SpaceBases(component);
    if (bases.empty() || gShell.pieces.empty()) return;
    gShell.pose.resize(bases.size());
    for (std::size_t i = 0; i < bases.size(); ++i) gShell.pose[i] = engine::skeleton::ToTransform(bases[i]);
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(component);
    if (vfx) {
        // Our renderer's dots: every point and its normal in tracking space, as the biotic hand's bones are sent (game/PowerVfx).
        std::optional<engine::TrackingFrame> const frame = view_anchor::Current();
        if (publishShell == nullptr || !frame) {
            gShell.why = publishShell == nullptr ? "the host draws no shell (HostServices v52)" : "no tracking frame yet";
            return;
        }
        gShell.dots.clear();
        auto toPoint = [&](ik::Vec3 p, ik::Vec3 n, std::uint8_t kind, float along, float lineDistUnits, std::int8_t dorsal) {
            ik::Vec3 const at = ik::TransformPoint(toWorld, p + n * static_cast<double>(offsetCm));
            ik::Vec3 const dir = ik::TransformDirection(toWorld, n);
            vr::vfx::ShellPoint dot;
            dot.pos = engine::ToTracking(*frame, engine::UnrealVector{at.x, at.y, at.z});
            dot.normal = engine::DirectionToTracking(*frame, engine::UnrealVector{dir.x, dir.y, dir.z});
            dot.kind = kind;
            dot.dorsal = static_cast<std::int8_t>(gShell.dorsalSign * dorsal);
            dot.along = along;
            dot.lineDist = lineDistUnits / static_cast<float>(engine::kUnitsPerMeter);
            gShell.dots.push_back(dot);
        };
        // The surface's points (every piece), then (the skin) the plate lines' vertices, each line's first flagged.
        for (ShellPiece const& piece : gShell.pieces) {
            vr::arm_shell::Pose(piece.shell, piece.bound, gShell.pose, gShell.posed);
            vr::arm_shell::Shell const& s = piece.shell;
            auto dorsalOf = [&](std::size_t i) { return i < piece.dorsal.size() ? piece.dorsal[i] : std::int8_t{0}; };
            for (std::size_t i = 0; i < gShell.posed.points.size(); ++i) {
                toPoint(gShell.posed.points[i], gShell.posed.normals[i], i < piece.pointKind.size() ? piece.pointKind[i] : 3,
                    i < s.along.size() ? s.along[i] : 0.0f, i < s.lineDist.size() ? s.lineDist[i] : 1e3f, dorsalOf(i));
            }
            if (!skin) continue;
            // The channels, then the plate lines (core/vr/ArmShell LineVertices; the preview's --shell builds the same).
            gShell.lineVertices.clear();
            vr::arm_shell::LineVertices(s, gShell.posed, true, gShell.lineVertices);
            for (vr::arm_shell::LineVertex const& v : gShell.lineVertices) {
                std::uint8_t const part = v.corner < piece.pointKind.size() ? piece.pointKind[v.corner] : 3;
                toPoint(v.pos, v.normal,
                    static_cast<std::uint8_t>(part | vr::vfx::kShellLine | (v.start ? vr::vfx::kShellLineStart : 0) |
                                              (v.stream ? vr::vfx::kShellStream : 0)),
                    v.corner < s.along.size() ? s.along[v.corner] : 0.0f, 0.0f, dorsalOf(v.corner));
            }
        }
        // The rest pose's back checked once against the drawn hand: the hand's points (past the wrist) marked as its back must face
        // the way the drawn palm doesn't; else every mark's sign flips.
        if (gShell.dorsalKnown && !gShell.dorsalChecked) {
            if (XrVector3f palm{}; power_vfx::LeftPalm(palm)) {
                double agree = 0.0;
                int counted = 0;
                for (vr::vfx::ShellPoint const& d : gShell.dots) {
                    if ((d.kind & vr::vfx::kShellLine) != 0 || d.along < 1.1f || std::abs(d.dorsal) < 64) continue;
                    double const facing = -(d.normal.x * palm.x + d.normal.y * palm.y + d.normal.z * palm.z);
                    agree += d.dorsal > 0 ? facing : -facing;
                    ++counted;
                }
                if (counted >= 20) {
                    gShell.dorsalChecked = true;
                    if (agree < 0.0) {
                        gShell.dorsalSign = -gShell.dorsalSign;
                        for (vr::vfx::ShellPoint& d : gShell.dots) d.dorsal = static_cast<std::int8_t>(-d.dorsal);
                    }
                    log::Info("armfx shell: the arm's back from the rest pose {} the drawn palm ({} of the hand's points, {:.2f} each){}",
                        agree < 0.0 ? "disagreed with" : "agrees with", counted, std::abs(agree) / counted,
                        agree < 0.0 ? ": its sign turned" : "");
                }
            }
        }
        vr::vfx::ArmShellHeader header;
        header.size = gHeaderSize;
        header.mode = skin ? 1 : 0;
        header.layers = gShell.on ? gShell.layers : playerLayers;
        header.strength = gShell.on ? gShell.strength : 1.0f;
        if (gShell.dorsalKnown) header.flags = static_cast<std::uint8_t>(header.flags | vr::vfx::kShellDorsal);
        power_wheel::ArmMeters const m = power_wheel::ArmMetersNow();
        // The Tech tile's powers: the game's own omni-tool on the forearm while the skin shows (it ticks with the world screens, after
        // this), the host drawing only the badges, in its orange (the owner, 2026-12-02).
        bool const tech = skin && (gShell.tech >= 0 ? gShell.tech != 0 : m.tech);
        if (tech) {
            header.flags = static_cast<std::uint8_t>(header.flags | vr::vfx::kShellTech);
            omni_tool::Request();
        }
        if (tech != gShell.techSent) {
            log::Info("armfx shell: {}", tech ? "the Tech tile's look: the omni-tool and the badges in its orange" : "the biotic skin");
            gShell.techSent = tech;
        }
        // How open the player's left hand is (the badges' palm side): its grip and trigger let go, its thumb lifted where the
        // controller can tell (a thumb on the stick or a button is a hand at rest, not held open).
        if (vr::controllers::State const controllers = vr::controllers::Latest(); controllers.active) {
            vr::controllers::Hand const& left = controllers.left;
            float const free = (1.0f - std::clamp(left.squeeze, 0.0f, 1.0f)) * (1.0f - std::clamp(left.trigger, 0.0f, 1.0f));
            header.open = left.thumbTouchKnown && left.thumbTouch ? std::min(free, 0.6f) : free;
        }
        // Stage 4: each power's refill, and the seconds since it was ready again (the band's surge).
        {
            int count = 0;
            float fills[vr::vfx::kArmMeters]{};
            if (gShell.metersForcedOn) {
                for (float const f : gShell.metersForced) fills[count++] = f;
            } else {
                for (int i = 0; i < m.count && i < vr::vfx::kArmMeters; ++i) fills[count++] = m.fill[i];
            }
            // The emblems' icons and counts: the wheel's powers (also under test fills, as far as it has them).
            for (int i = 0; i < count; ++i) {
                header.icon[i] = i < m.count ? m.icon[i] : 0;
                header.gesture[i] = i < m.count && !gShell.metersForcedOn ? m.gesture[i] : std::uint8_t{0};
                header.seconds[i] = i < m.count && !gShell.metersForcedOn ? m.seconds[i] : 0.0f;
            }
            header.meters = static_cast<std::uint8_t>(count);
            for (int i = 0; i < count; ++i) {
                std::size_t const k = static_cast<std::size_t>(i);
                if (fills[i] >= 0.999f && gShell.lastFill[k] < 0.999f) gShell.readyAt[k] = started;
                gShell.lastFill[k] = fills[i];
                header.fill[i] = fills[i];
                header.since[i] = gShell.readyAt[k] == std::chrono::steady_clock::time_point{}
                                      ? 1e3f
                                      : static_cast<float>(std::chrono::duration<double>(started - gShell.readyAt[k]).count());
            }
        }
        publishShell(&header, gShell.dots.data(), static_cast<std::uint32_t>(gShell.dots.size()));
        gShell.sentVfx = true;
        gShell.lines = static_cast<int>(gShell.dots.size());
        gShell.why = std::string(tech ? "on, the Tech tile's look" : skin ? "on, the biotic skin" : "on, our renderer's dots") +
                     (player ? " (the player's arm)" : "");
        if (!gShell.dumpTo.empty()) {
            // The frozen frame's other half: exactly what the host was sent ("MEVRSK01", u32 header size, the header, u32 point size,
            // u32 count, the points), beside a snapshot of the same held pose (research/106 section 10).
            std::ofstream out(std::filesystem::path(std::wstring(gShell.dumpTo.begin(), gShell.dumpTo.end())), std::ios::binary);
            auto put = [&](void const* p, std::size_t n) { out.write(static_cast<char const*>(p), static_cast<std::streamsize>(n)); };
            std::uint32_t const headerSize = sizeof(header), pointSize = sizeof(vr::vfx::ShellPoint),
                                count = static_cast<std::uint32_t>(gShell.dots.size());
            put("MEVRSK01", 8);
            put(&headerSize, 4);
            put(&header, sizeof(header));
            put(&pointSize, 4);
            put(&count, 4);
            put(gShell.dots.data(), gShell.dots.size() * sizeof(vr::vfx::ShellPoint));
            log::Info("armfx shell: dumped {} points ({} skin) to {}", count, skin ? "the" : "no", gShell.dumpTo);
            gShell.dumpTo.clear();
        }
    } else {
        DrawLines(pawn, toWorld);
    }
    ++gShell.ticks;
    gShell.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    if (gShell.on && started - gShell.logged > std::chrono::seconds(5)) {  // the test's status; the player's arm logs its changes only
        gShell.logged = started;
        log::Info("{}", ShellStatus());
    }
}

namespace {

void DrawLines(ue3::Object* pawn, ik::Affine const& toWorld) {
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Function* const draw = r.FindFunction(r.ClassOf(pawn), "DrawDebugLine");
    if (draw == nullptr) {
        gShell.why = "no Actor.DrawDebugLine";
        return;
    }
    ue3::Params p(r, draw);
    if (gShell.persistent) CallOn(pawn, "FlushPersistentDebugLines", nullptr);
    static constexpr std::uint8_t kColour[4][3] = {{0, 255, 255}, {255, 230, 0}, {255, 0, 255}, {255, 255, 255}};
    for (ShellPiece const& piece : gShell.pieces) {
        vr::arm_shell::Pose(piece.shell, piece.bound, gShell.pose, gShell.posed);
        std::vector<ik::Vec3> world(gShell.posed.points.size());
        for (std::size_t i = 0; i < world.size(); ++i) {
            ik::Vec3 const out = gShell.posed.points[i] + gShell.posed.normals[i] * static_cast<double>(gShell.offsetCm);
            world[i] = ik::TransformPoint(toWorld, out);
        }
        for (std::size_t e = 0; e < piece.edges.size(); e += static_cast<std::size_t>(gShell.stride)) {
            auto const [a, b] = piece.edges[e];
            std::uint8_t const* const c = kColour[piece.edgeKind[e]];
            p.Set("LineStart", ToVector(world[a]));
            p.Set("LineEnd", ToVector(world[b]));
            p.Set("R", c[0]);
            p.Set("G", c[1]);
            p.Set("B", c[2]);
            p.SetBool("bPersistentLines", gShell.persistent);
            if (ue3::runtime::Call(pawn, draw, p)) ++gShell.lines;
        }
    }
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
    if (verb == "shell") return ShellCommand(words);
    if (verb == "wear") return Wear(words);
    if (verb == "tint") {
        float red = 0.55f, green = 0.25f, blue = 1.0f;
        words >> red >> green >> blue;
        return omni_tool::TintForTest(red, green, blue);
    }
    return "armfx: emt list | emt <type|name> <fraction> | emt off | find <text> | crust <text> [seconds] | tint <r> <g> <b> | parts | "
           "part <i|all> <name|off> [fraction] | mic <i> <scalar> <value> | shell on [stride] [offset cm] | shell off | shell | "
           "wear [<mesh>|off]";
}

}  // namespace mevr::game::arm_fx_probe
