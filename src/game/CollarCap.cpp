// SPDX-License-Identifier: MIT
#include "game/CollarCap.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace mevr::game::collar_cap {
namespace {

// The mesh's carrier: an actor spawned for its StaticMeshComponent, which then moves onto Shepard's mesh (the actor stays,
// hidden, without collision: its component's outer).
ue3::ClassRef gKActorSpawnable{"Engine.KActorSpawnable", ue3::kEveryGame};
ue3::ClassRef gStaticMeshClass{"Engine.StaticMesh", ue3::kEveryGame};
ue3::ClassRef gStaticMeshComponent{"Engine.StaticMeshComponent", ue3::kEveryGame};
ue3::FieldRef gDynamicComponent{"Engine.DynamicSMActor", "StaticMeshComponent", ue3::kEveryGame};
ue3::FieldRef gStatic{"Engine.Actor", "bStatic", ue3::kEveryGame};
ue3::FieldRef gNoDelete{"Engine.Actor", "bNoDelete", ue3::kEveryGame};
ue3::FieldRef gPrimitiveLightEnvironment{"Engine.PrimitiveComponent", "LightEnvironment", ue3::kEveryGame};
ue3::FieldRef gBounds{"Engine.PrimitiveComponent", "Bounds", ue3::kEveryGame};
ue3::FunctionRef gSpawn{"Engine.Actor.Spawn", ue3::kEveryGame};
ue3::FunctionRef gDestroy{"Engine.Actor.Destroy", ue3::kEveryGame};
ue3::FunctionRef gSetPhysics{"Engine.Actor.SetPhysics", ue3::kEveryGame};
ue3::FunctionRef gSetCollision{"Engine.Actor.SetCollision", ue3::kEveryGame};
ue3::FunctionRef gActorSetHidden{"Engine.Actor.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gActorDetach{"Engine.Actor.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gMeshAttach{"Engine.SkeletalMeshComponent.AttachComponent", ue3::kEveryGame};
ue3::FunctionRef gMeshDetach{"Engine.SkeletalMeshComponent.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gSetStaticMesh{"Engine.StaticMeshComponent.SetStaticMesh", ue3::kEveryGame};
ue3::FunctionRef gGetMaterial{"Engine.MeshComponent.GetMaterial", ue3::kEveryGame};
ue3::FunctionRef gSetMaterial{"Engine.MeshComponent.SetMaterial", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gSetActorCollision{"Engine.PrimitiveComponent.SetActorCollision", ue3::kEveryGame};
ue3::FunctionRef gSetBlockRigidBody{"Engine.PrimitiveComponent.SetBlockRigidBody", ue3::kEveryGame};
ue3::FunctionRef gSetTraceBlocking{"Engine.PrimitiveComponent.SetTraceBlocking", ue3::kEveryGame};
ue3::FunctionRef gSetLightEnvironment{"Engine.PrimitiveComponent.SetLightEnvironment", ue3::kEveryGame};

constexpr std::uint8_t kPhysNone = 0;
constexpr std::uint64_t kClassDefaultFlag = 0x200;  // EObjectFlags: RF_ClassDefaultObject
constexpr std::uint64_t kWantedWithinMs = 150;      // a Want older than this: the cap hides

struct BoxSphereBounds {
    ue3::Vector origin;
    ue3::Vector extent;
    float radius;
};
static_assert(sizeof(BoxSphereBounds) == 28);

constexpr char kBlock[] =
    "\n"
    "[CollarCap]\n"
    "; The collar cap (research/29 \"The collar cap\"): in first person Shepard's head is hidden, and looking straight down showed\n"
    "; the inside of the armour's open collar. A flattened shape in the armour's own material closes it, on his neck bone.\n"
    "; on = 0 turns it off. radiusM, thickM: its size (metres, the player's scale); upM, forwardM: its place from the neck bone;\n"
    "; axis: the bone's axis it is flattened along (x: along the neck); mesh: a loaded StaticMesh's name (auto: a sphere);\n"
    "; material: the body mesh's material element (a number) or a loaded material's name.\n"
    "on = 1\n"
    "bone = Neck\n"
    "radiusM = 0.075\n"
    "thickM = 0.035\n"
    "upM = -0.01\n"
    "forwardM = 0.0\n"
    "axis = x\n"
    "mesh = auto\n"
    "material = 0\n";

struct Settings {
    bool on = true;
    std::string bone = "Neck";
    double radiusM = 0.075;
    double thickM = 0.035;
    double upM = -0.01;
    double forwardM = 0.0;
    char axis = 'x';
    std::string mesh = "auto";
    std::string material = "0";
    bool operator==(Settings const&) const = default;
};

struct State {
    Settings settings;
    std::uint64_t settingsMs = 0;
    bool triedAppend = false;
    std::optional<bool> overrideOn;  // `mevr collar on|off`
    ue3::Kept actor;                 // the carrier
    ue3::Kept component;             // its StaticMeshComponent, on Shepard's mesh while `attachedTo`
    ue3::Kept attachedTo;            // Shepard's body mesh
    ue3::Kept staticMesh;
    BoxSphereBounds unit{};          // the static mesh's own bounds at scale 1 (read once attached)
    bool haveUnit = false;
    bool shown = false;
    bool applied = false;            // scale and place for the current settings and bounds
    std::uint64_t wantedMs = 0;
    std::uint64_t failedMs = 0;      // the last failed set-up: retried after 5 s
    std::string why = "not wanted yet";
    std::string loggedWhy;
    unsigned made = 0, shows = 0, hides = 0;
};
State g;

void NoteWhy(std::string why) {
    g.why = std::move(why);
    if (g.why != g.loggedWhy) {
        g.loggedWhy = g.why;
        log::Info("collar cap: {}", g.why);
    }
}

template <class F>
bool CallOn(ue3::Object* object, ue3::FunctionRef& function, F&& fill) {
    if (object == nullptr || function.Get() == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), function.Get());
    return fill(p) && ue3::runtime::Call(object, function.Get(), p);
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

void ReadSettings() {
    std::uint64_t const now = GetTickCount64();
    if (g.settingsMs != 0 && now - g.settingsMs < 1000) {
        return;
    }
    g.settingsMs = now;
    std::filesystem::path const path = engine::SettingsFile();
    ini::Loaded const loaded = vr::settings_file::Load(path);
    if (loaded.exists && loaded.file.find("CollarCap") == loaded.file.end() && !g.triedAppend) {
        g.triedAppend = true;
        if (std::string const error = vr::settings_file::Append(path, kBlock); error.empty()) {
            log::Info("collar cap: added the [CollarCap] defaults to {}", ini::Utf8(path));
        } else {
            log::Warn("collar cap: couldn't add the [CollarCap] defaults to {} ({}); they apply", ini::Utf8(path), error);
        }
    }
    Settings s;
    if (auto const v = ini::GetNumber(loaded.file, "CollarCap", "on")) s.on = *v != 0.0;
    if (auto const v = ini::Get(loaded.file, "CollarCap", "bone"); v && !v->empty()) s.bone = *v;
    if (auto const v = ini::GetNumber(loaded.file, "CollarCap", "radiusM"); v && *v > 0.005 && *v < 0.5) s.radiusM = *v;
    if (auto const v = ini::GetNumber(loaded.file, "CollarCap", "thickM"); v && *v > 0.002 && *v < 0.5) s.thickM = *v;
    if (auto const v = ini::GetNumber(loaded.file, "CollarCap", "upM"); v && std::abs(*v) < 0.5) s.upM = *v;
    if (auto const v = ini::GetNumber(loaded.file, "CollarCap", "forwardM"); v && std::abs(*v) < 0.5) s.forwardM = *v;
    if (auto const v = ini::Get(loaded.file, "CollarCap", "axis"); v && !v->empty()) {
        char const c = static_cast<char>(std::tolower(static_cast<unsigned char>((*v)[0])));
        if (c == 'x' || c == 'y' || c == 'z') s.axis = c;
    }
    if (auto const v = ini::Get(loaded.file, "CollarCap", "mesh"); v && !v->empty()) s.mesh = *v;
    if (auto const v = ini::Get(loaded.file, "CollarCap", "material"); v && !v->empty()) s.material = *v;
    if (!(s == g.settings)) {
        if (s.mesh != g.settings.mesh || s.bone != g.settings.bone || s.material != g.settings.material) {
            g.attachedTo = ue3::Kept{};  // set up again with the new mesh, bone or material
        }
        g.settings = s;
        g.applied = false;
    }
}

bool On() {
    return g.overrideOn.value_or(g.settings.on);
}

ue3::Object* DefaultObject(ue3::Class* cls) {
    ue3::Reflection& r = ue3::runtime::Get();
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.ClassOf(o) == cls && (r.FlagsOf(o) & kClassDefaultFlag) != 0) {
            return o;
        }
    }
    return nullptr;
}

// Loaded StaticMeshes whose name holds `text` (case-insensitive), the shortest names first, at most `max`.
std::vector<ue3::Object*> FindMeshes(std::string const& text, std::size_t max) {
    std::vector<ue3::Object*> found;
    ue3::Class* const cls = gStaticMeshClass.Get();
    if (cls == nullptr) {
        return found;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const want = Lower(text);
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || r.ClassOf(o) != cls || (r.FlagsOf(o) & kClassDefaultFlag) != 0) {
            continue;
        }
        if (Lower(r.NameText(o)).find(want) != std::string::npos) {
            found.push_back(o);
        }
    }
    std::sort(found.begin(), found.end(), [&](ue3::Object* a, ue3::Object* b) {
        return r.NameText(a).size() < r.NameText(b).size();
    });
    if (found.size() > max) found.resize(max);
    return found;
}

// The mesh the setting names (a full path's text or a name), else the first loaded sphere.
ue3::Object* PickMesh() {
    std::string const& name = g.settings.mesh;
    if (Lower(name) != "auto") {
        auto const found = FindMeshes(name, 1);
        return found.empty() ? nullptr : found.front();
    }
    for (char const* text : {"sphere", "ball", "dome"}) {
        if (auto const found = FindMeshes(text, 1); !found.empty()) {
            return found.front();
        }
    }
    return nullptr;
}

ue3::Object* PickMaterial(ue3::Object* body) {
    std::string const& m = g.settings.material;
    bool const isIndex = !m.empty() && std::all_of(m.begin(), m.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
    if (isIndex) {
        ue3::Params p(ue3::runtime::Get(), gGetMaterial.Get());
        if (gGetMaterial.Get() == nullptr || !p.Set("ElementIndex", std::stoi(m)) || !ue3::runtime::Call(body, gGetMaterial.Get(), p)) {
            return nullptr;
        }
        return p.Return<ue3::Object*>().value_or(nullptr);
    }
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const want = Lower(m);
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && (r.FlagsOf(o) & kClassDefaultFlag) == 0 && Lower(r.NameText(o)) == want &&
            Lower(r.FullName(o)).find("material") != std::string::npos) {
            return o;
        }
    }
    return nullptr;
}

std::optional<std::uint64_t> BoneKey(ue3::Object* mesh, std::string const& name) {
    for (int i = 0, n = engine::skeleton::RefBoneCount(mesh); i < n; ++i) {
        std::uint64_t const key = engine::skeleton::RefBoneKey(mesh, i);
        if (Lower(ue3::runtime::NameText(key)) == Lower(name)) {
            return key;
        }
    }
    return std::nullopt;
}

void DropCarrier(char const* why) {
    if (ue3::Object* const component = g.component.Live()) {
        if (ue3::Object* const mesh = g.attachedTo.Live()) {
            CallOn(mesh, gMeshDetach, [&](ue3::Params& p) { return p.Set("Component", component); });
        }
    }
    if (ue3::Object* const actor = g.actor.Live()) {
        CallOn(actor, gDestroy, [](ue3::Params&) { return true; });
    }
    if (g.actor) {
        log::Info("collar cap: removed ({})", why);
    }
    g.actor = g.component = g.attachedTo = g.staticMesh = ue3::Kept{};
    g.haveUnit = g.shown = g.applied = false;
}

ue3::Object* SpawnCarrier(ue3::Object* controller, ue3::Vector const& at) {
    ue3::Class* const cls = gKActorSpawnable.Get();
    ue3::Object* const defaults = cls != nullptr ? DefaultObject(cls) : nullptr;
    if (defaults == nullptr || gSpawn.Get() == nullptr) {
        return nullptr;
    }
    bool const wasStatic = gStatic.ReadBool(defaults).value_or(false);
    bool const wasNoDelete = gNoDelete.ReadBool(defaults).value_or(false);
    if (wasStatic || wasNoDelete) {
        gStatic.WriteBool(defaults, false);
        gNoDelete.WriteBool(defaults, false);
    }
    ue3::Params p(ue3::runtime::Get(), gSpawn.Get());
    p.Set("SpawnClass", cls);
    p.Set("SpawnOwner", controller);
    p.Set("SpawnLocation", at);
    p.SetBool("bNoCollisionFail", true);
    ue3::runtime::Call(controller, gSpawn.Get(), p);
    if (wasStatic || wasNoDelete) {
        gStatic.WriteBool(defaults, wasStatic);
        gNoDelete.WriteBool(defaults, wasNoDelete);
    }
    ue3::Object* const actor = p.Return<ue3::Object*>().value_or(nullptr);
    return ue3::IsA(actor, gKActorSpawnable) ? actor : nullptr;
}

// The carrier spawned, its component made harmless, given the mesh and material, and moved onto Shepard's mesh at the bone.
bool SetUp(ue3::Object* pawn, ue3::Object* body) {
    DropCarrier("set up again");
    ue3::Object* const controller = player::Controller();
    ue3::Object* const staticMesh = PickMesh();
    if (controller == nullptr || staticMesh == nullptr) {
        NoteWhy(staticMesh == nullptr ? std::format("no loaded StaticMesh for '{}' (mevr collar meshes)", g.settings.mesh)
                                      : std::string("no player controller"));
        return false;
    }
    auto const bone = BoneKey(body, g.settings.bone);
    if (!bone) {
        NoteWhy(std::format("Shepard's mesh has no bone '{}'", g.settings.bone));
        return false;
    }
    ue3::Object* const actor = SpawnCarrier(controller, player::Location(pawn).value_or(ue3::Vector{}));
    ue3::Object* const component = actor != nullptr ? gDynamicComponent.Read<ue3::Object*>(actor).value_or(nullptr) : nullptr;
    if (!ue3::IsA(component, gStaticMeshComponent)) {
        NoteWhy(actor == nullptr ? "Actor.Spawn of KActorSpawnable gave nothing" : "the carrier has no StaticMeshComponent");
        if (actor != nullptr) CallOn(actor, gDestroy, [](ue3::Params&) { return true; });
        return false;
    }
    g.actor = ue3::Kept{actor};
    // The carrier: no physics, no collision, hidden (its component leaves it).
    CallOn(actor, gSetPhysics, [](ue3::Params& p) { return p.Set("newPhysics", kPhysNone); });
    CallOn(actor, gSetCollision, [](ue3::Params& p) {
        return p.SetBool("bNewColActors", false) && p.SetBool("bNewBlockActors", false) && p.SetBool("bNewIgnoreEncroachers", true);
    });
    CallOn(component, gSetActorCollision, [](ue3::Params& p) { return p.SetBool("NewCollideActors", false) && p.SetBool("NewBlockActors", false); });
    CallOn(component, gSetBlockRigidBody, [](ue3::Params& p) { return p.SetBool("bNewBlockRigidBody", false); });
    CallOn(component, gSetTraceBlocking, [](ue3::Params& p) { return p.SetBool("NewBlockZeroExtent", false) && p.SetBool("NewBlockNonZeroExtent", false); });
    bool const meshSet = CallOn(component, gSetStaticMesh, [&](ue3::Params& p) { return p.Set("NewMesh", staticMesh); });
    ue3::Object* const material = PickMaterial(body);
    bool const materialSet = material != nullptr &&
        CallOn(component, gSetMaterial, [&](ue3::Params& p) { return p.Set("ElementIndex", 0) && p.Set("Material", material); });
    bool const detached = CallOn(actor, gActorDetach, [&](ue3::Params& p) { return p.Set("ExComponent", component); });
    bool const attached = detached && CallOn(body, gMeshAttach, [&](ue3::Params& p) {
        return p.Set("Component", component) && p.Set("BoneName", *bone) && p.Set("RelativeLocation", ue3::Vector{}) &&
               p.Set("RelativeRotation", ue3::Rotator{}) && p.Set("RelativeScale", ue3::Vector{1.0f, 1.0f, 1.0f});
    });
    CallOn(actor, gActorSetHidden, [](ue3::Params& p) { return p.SetBool("bNewHidden", true); });
    if (!meshSet || !attached) {
        NoteWhy(std::format("couldn't put {} on Shepard's mesh (mesh set {}, detached {}, attached {})", ue3::runtime::FullName(staticMesh),
            meshSet, detached, attached));
        DropCarrier("set-up failed");
        return false;
    }
    // Lit with the body: Shepard's light environment (a component's own is none; the cockpit's parts drew black without one).
    if (ue3::Object* const lights = gPrimitiveLightEnvironment.Read<ue3::Object*>(body).value_or(nullptr)) {
        CallOn(component, gSetLightEnvironment, [&](ue3::Params& p) { return p.Set("NewLightEnvironment", lights); });
    }
    g.component = ue3::Kept{component};
    g.attachedTo = ue3::Kept{body};
    g.staticMesh = ue3::Kept{staticMesh};
    g.haveUnit = g.applied = false;
    g.shown = true;  // attached visible; Tick hides it if unwanted
    ++g.made;
    log::Info("collar cap: {} on Shepard's {} at bone {} in {} (material {})", ue3::runtime::FullName(staticMesh),
        ue3::runtime::FullName(body), g.settings.bone, materialSet ? ue3::runtime::FullName(material) : std::string("its own"),
        g.settings.material);
    return true;
}

// Scale and place from the static mesh's own bounds (read at scale 1 once attached): `radiusM` across, `thickM` along the axis.
void Apply(ue3::Object* body) {
    ue3::Object* const component = g.component.Live();
    if (component == nullptr) {
        return;
    }
    if (!g.haveUnit) {
        auto const bounds = gBounds.Read<BoxSphereBounds>(component);
        if (!bounds || !(bounds->extent.x > 0.01f && bounds->extent.y > 0.01f && bounds->extent.z > 0.01f)) {
            return;  // not updated yet: the next tick
        }
        g.unit = *bounds;
        g.haveUnit = true;
        log::Info("collar cap: the mesh's own extent ({:.1f}, {:.1f}, {:.1f}) units", bounds->extent.x, bounds->extent.y, bounds->extent.z);
    }
    if (g.applied) {
        return;
    }
    // Units per metre in the mesh's space: the body is scaled (research/58), but the cap hangs on its bone and scales with it.
    double const units = 100.0;
    double const across = g.settings.radiusM * units;
    double const along = 0.5 * g.settings.thickM * units;
    std::array<double, 3> extent{g.unit.extent.x, g.unit.extent.y, g.unit.extent.z};
    std::array<float, 3> scale{};
    int const axis = g.settings.axis - 'x';
    for (int i = 0; i < 3; ++i) {
        scale[i] = static_cast<float>((i == axis ? along : across) / extent[i]);
    }
    // Place: up the neck is the bone's +X on these skeletons [verify per game]; forward its +Y [verify].
    ue3::Vector const at{static_cast<float>(g.settings.upM * units), static_cast<float>(g.settings.forwardM * units), 0.0f};
    auto const bone = BoneKey(body, g.settings.bone);
    bool const ok = bone && CallOn(body, gMeshDetach, [&](ue3::Params& p) { return p.Set("Component", component); }) &&
        CallOn(body, gMeshAttach, [&](ue3::Params& p) {
            return p.Set("Component", component) && p.Set("BoneName", *bone) && p.Set("RelativeLocation", at) &&
                   p.Set("RelativeRotation", ue3::Rotator{}) && p.Set("RelativeScale", ue3::Vector{scale[0], scale[1], scale[2]});
        });
    if (ue3::Object* const lights = gPrimitiveLightEnvironment.Read<ue3::Object*>(body).value_or(nullptr)) {
        CallOn(component, gSetLightEnvironment, [&](ue3::Params& p) { return p.Set("NewLightEnvironment", lights); });
    }
    g.applied = ok;
    g.shown = true;
    log::Info("collar cap: {} {:.1f} cm across, {:.1f} cm thick along {}, at ({:.1f}, {:.1f}, 0) units from {} (scale {:.3f}, {:.3f}, {:.3f})",
        ok ? "placed" : "couldn't be placed:", 2.0 * across, 2.0 * along, g.settings.axis, at.x, at.y, g.settings.bone, scale[0], scale[1], scale[2]);
}

void Show(bool show) {
    ue3::Object* const component = g.component.Live();
    if (component == nullptr || show == g.shown) {
        return;
    }
    if (CallOn(component, gSetHidden, [&](ue3::Params& p) { return p.SetBool("NewHidden", !show); })) {
        g.shown = show;
        ++(show ? g.shows : g.hides);
    }
}

} // namespace

void Want(ue3::Object* pawn, ue3::Object* mesh) {
    ReadSettings();
    if (!On() || pawn == nullptr || mesh == nullptr) {
        if (!On()) {
            NoteWhy("off ([CollarCap] on = 0, or the console)");
        }
        return;
    }
    g.wantedMs = GetTickCount64();
    ue3::Object* const attached = g.attachedTo.Live();
    if (attached != mesh || g.component.Live() == nullptr || g.actor.Live() == nullptr) {
        if (g.failedMs != 0 && g.wantedMs - g.failedMs < 5000) {
            return;
        }
        if (!SetUp(pawn, mesh)) {
            g.failedMs = g.wantedMs;
            return;
        }
        g.failedMs = 0;
    }
    Apply(mesh);
    Show(true);
    NoteWhy("shown: first person");
}

void Tick() {
    if (!g.component) {
        return;
    }
    if (g.component.Live() == nullptr) {
        g.actor = g.component = g.attachedTo = g.staticMesh = ue3::Kept{};
        g.haveUnit = g.shown = g.applied = false;
        NoteWhy("gone with its level");
        return;
    }
    if (!On() || GetTickCount64() - g.wantedMs > kWantedWithinMs) {
        Show(false);
        if (!On()) {
            DropCarrier("turned off");
        } else {
            NoteWhy("hidden: not first person");
        }
    }
}

std::string Command(std::string const& args) {
    std::istringstream words(args);
    std::string verb;
    words >> verb;
    if (verb == "on" || verb == "off") {
        g.overrideOn = verb == "on";
        return std::format("collar cap: {} (the console)", verb);
    }
    if (verb == "auto") {
        g.overrideOn.reset();
        return "collar cap: [CollarCap] on decides";
    }
    if (verb == "meshes") {
        std::string text;
        words >> text;
        std::string out = "collar cap: loaded StaticMeshes";
        for (char const* t : text.empty() ? std::vector<char const*>{"sphere", "ball", "dome", "cylinder", "disc", "cube"}
                                          : std::vector<char const*>{text.c_str()}) {
            out += std::format("\n  {}:", t);
            for (ue3::Object* m : FindMeshes(t, 6)) out += " " + ue3::runtime::FullName(m);
        }
        return out;
    }
    if (verb == "mesh" || verb == "material" || verb == "axis") {
        std::string value;
        words >> value;
        if (value.empty()) return "usage: mevr collar mesh <name> | material <index|name> | axis x|y|z";
        if (verb == "mesh") g.settings.mesh = value;
        if (verb == "material") g.settings.material = value;
        if (verb == "axis" && (value == "x" || value == "y" || value == "z")) g.settings.axis = value[0];
        g.settingsMs = GetTickCount64() + 3600000;  // the console's values stand until `redo`
        g.attachedTo = ue3::Kept{};
        g.applied = false;
        return std::format("collar cap: {} = {} (set up again next tick; `mevr collar redo` reads the file again)", verb, value);
    }
    if (verb == "size" || verb == "at") {
        double a = 0.0, b = 0.0;
        words >> a >> b;
        if (verb == "size" && a > 0.005 && b > 0.002) {
            g.settings.radiusM = a;
            g.settings.thickM = b;
        } else if (verb == "at") {
            g.settings.upM = a;
            g.settings.forwardM = b;
        } else {
            return "usage: mevr collar size <radiusM> <thickM> | at <upM> <forwardM>";
        }
        g.settingsMs = GetTickCount64() + 3600000;
        g.applied = false;
        return std::format("collar cap: radius {:.3f} m, thick {:.3f} m, up {:.3f} m, forward {:.3f} m", g.settings.radiusM,
            g.settings.thickM, g.settings.upM, g.settings.forwardM);
    }
    if (verb == "redo") {
        g.settingsMs = 0;
        DropCarrier("redo");
        return "collar cap: set up again from the settings file";
    }
    return std::format("collar cap: {} ({}); {}; mesh {}, material {}, bone {}, radius {:.3f} m, thick {:.3f} m along {}, up {:.3f} m, "
        "forward {:.3f} m; made {}, shown {}, hidden {}",
        On() ? "on" : "off", g.shown ? "shown" : "hidden", g.why, g.staticMesh ? ue3::runtime::FullName(g.staticMesh.Raw()) : g.settings.mesh,
        g.settings.material, g.settings.bone, g.settings.radiusM, g.settings.thickM, g.settings.axis, g.settings.upM, g.settings.forwardM,
        g.made, g.shows, g.hides);
}

void LogStats() {
    if (g.made == 0 && g.why == "not wanted yet") {
        return;
    }
    log::Info("    collar cap: {} ({}); made {}, shown {}, hidden {}", On() ? "on" : "off", g.why, g.made, g.shows, g.hides);
}

std::string SnapshotJson() {
    return std::format("{{\"on\": {}, \"shown\": {}, \"why\": \"{}\", \"made\": {}, \"radiusM\": {:.3f}, \"thickM\": {:.3f}, \"upM\": {:.3f}, "
        "\"forwardM\": {:.3f}, \"axis\": \"{}\"}}",
        On() ? "true" : "false", g.shown ? "true" : "false", g.why, g.made, g.settings.radiusM, g.settings.thickM, g.settings.upM,
        g.settings.forwardM, g.settings.axis);
}

void Shutdown() {
    DropCarrier("shutdown");
    g = State{};
}

} // namespace mevr::game::collar_cap
