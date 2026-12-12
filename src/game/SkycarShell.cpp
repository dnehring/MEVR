// SPDX-License-Identifier: MIT
#include "game/SkycarShell.hpp"

#if defined(MEVR_GAME_LE2)
#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/SkycabInstalled.hpp"
#include "game/Player.hpp"
#include "game/SkycarHide.hpp"
#include "game/SkycarRestyle.hpp"
#include "game/SkycarPassenger.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <cctype>
#include <cstdint>
#include <format>
#include <optional>
#include <sstream>
#include <string>

namespace mevr::game::skycar_shell {
namespace {

// The player's own copy, in the chase package (BioD_Exp1Lvl2_100Carchase.pcc, export 22146 of the DLC's and the Community
// Patch's): 9,056 vertices, 3 sections (MAT_1a body, MAT_2a the whole interior, MAT_3a glass), 11 bones, origin and rot
// origin zero. `mevr-skycar mesh-sections` reads it.
constexpr char kCinematicMesh[] = "biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_FlyingCar_World";
constexpr char kTaxiClass[] = "SFXVehicleHover_TaxiCab";
constexpr char kBone[] = "Chassis";
// Where the lab put it (research/130 section 1, `mevr-skycar mesh-fit` of pass 1's VEH_TXI_MDL against the stock mesh, 874
// vertices within 0.1 unit): built = (-x, -y, z) + (-6.448, -26.049, 62.744) in the taxi's component space, the Chassis bone at
// (4.594, 0, 147.609) with no turn in the reference pose. So on the bone: turned half a circle, at this offset.
constexpr ue3::Vector kOffset{-11.042f, -26.049f, -84.865f};
constexpr std::int32_t kYaw = 32768;
constexpr std::uint8_t kPhysNone = 0;
// Our own parts (research/130 step 2): `mevr-skycar parts-build`'s package, from blender/export_taxi.py --parts, in the taxi's
// component space. On the Chassis bone, the bone's reference position taken away (it has no turn in the reference pose).
constexpr char kParts[] = "BIOG_MEVR_Skycab.MEVR_Skycab_Parts";
constexpr ue3::Vector kPartsOffset{-4.594f, 0.0f, -147.609f};

ue3::ClassRef gCarrierClass{"Engine.SkeletalMeshActorSpawnable", ue3::kEveryGame};
ue3::ClassRef gSkeletalMeshClass{"Engine.SkeletalMesh", ue3::kEveryGame};
ue3::ClassRef gSkinned{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
ue3::ClassRef gPartsCarrierClass{"Engine.DynamicSMActor_Spawnable", ue3::kEveryGame};
ue3::ClassRef gStaticMeshClass{"Engine.StaticMesh", ue3::kEveryGame};
ue3::ClassRef gStaticComponentClass{"Engine.StaticMeshComponent", ue3::kEveryGame};
ue3::FieldRef gPartsComponentField{"Engine.DynamicSMActor", "StaticMeshComponent", ue3::kEveryGame};
ue3::FieldRef gStaticComponentMesh{"Engine.StaticMeshComponent", "StaticMesh", ue3::kEveryGame};
ue3::FunctionRef gSetStaticMesh{"Engine.StaticMeshComponent.SetStaticMesh", ue3::kEveryGame};
ue3::FunctionRef gDynamicLoadObject{"Core.Object.DynamicLoadObject", ue3::kEveryGame};
ue3::FieldRef gCarrierComponent{"Engine.SkeletalMeshActor", "SkeletalMeshComponent", ue3::kEveryGame};
ue3::FieldRef gPawnMesh{"Engine.Pawn", "Mesh", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FieldRef gLightEnvironment{"Engine.PrimitiveComponent", "LightEnvironment", ue3::kEveryGame};
ue3::FieldRef gComponentMesh{"Engine.SkeletalMeshComponent", "SkeletalMesh", ue3::kEveryGame};
ue3::FunctionRef gSpawn{"Engine.Actor.Spawn", ue3::kEveryGame};
ue3::FunctionRef gDestroy{"Engine.Actor.Destroy", ue3::kEveryGame};
ue3::FunctionRef gSetPhysics{"Engine.Actor.SetPhysics", ue3::kEveryGame};
ue3::FunctionRef gSetCollision{"Engine.Actor.SetCollision", ue3::kEveryGame};
ue3::FunctionRef gActorDetach{"Engine.Actor.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gMeshAttach{"Engine.SkeletalMeshComponent.AttachComponent", ue3::kEveryGame};
ue3::FunctionRef gMeshDetach{"Engine.SkeletalMeshComponent.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gSetSkeletalMesh{"Engine.SkeletalMeshComponent.SetSkeletalMesh", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gSetActorCollision{"Engine.PrimitiveComponent.SetActorCollision", ue3::kEveryGame};
ue3::FunctionRef gSetBlockRigidBody{"Engine.PrimitiveComponent.SetBlockRigidBody", ue3::kEveryGame};
ue3::FunctionRef gSetTraceBlocking{"Engine.PrimitiveComponent.SetTraceBlocking", ue3::kEveryGame};
ue3::FunctionRef gSetLightEnvironment{"Engine.PrimitiveComponent.SetLightEnvironment", ue3::kEveryGame};

struct State {
    std::optional<bool> override;  // `mevr skycarshell on|off`; `auto` back to the setting
    bool parts = true;              // `mevr skycarshell parts on|off`: our parts with the car, or the game's car alone
    bool hide = true;               // `mevr skycarshell hide on|off`: the game's triangles our parts replace hidden (step 3)
    ue3::Vector partsOffset = kPartsOffset;
    ue3::Kept partsMesh, partsCarrier, partsComponent;
    std::string partsWhy = "not loaded";
    ue3::Vector offset = kOffset;
    std::int32_t yaw = kYaw;
    ue3::Kept taxi, taxiMesh, carrier, component, cinematic, parked, parkedOwner;
    std::uint64_t bone = 0;  // the taxi's Chassis, for the passenger
    bool taxiMeshWasHidden = false;
    ULONGLONG retryAt = 0;
    std::string why = "not set up";
    std::string loggedWhy;
    unsigned made = 0, dropped = 0;
} g;

bool Setting() {
    static bool const on = vr::settings_file::Int(L"Experimental", L"SkycarShell", engine::SkycabInstalled() &&
        vr::settings_file::Int(L"Experimental", L"SkycarFirstPerson", 1, engine::SettingsFile().c_str()) == 1 ? 1 : 0, engine::SettingsFile().c_str()) != 0;
    return on;
}

bool Wanted() { return g.override.value_or(Setting()); }

void NoteWhy(std::string why) {
    g.why = std::move(why);
    if (g.why != g.loggedWhy) {
        g.loggedWhy = g.why;
        log::Info("LE2 Skycar shell: {}", g.why);
    }
}

template <class F>
bool CallOn(ue3::Object* object, ue3::FunctionRef& function, F&& fill) {
    if (object == nullptr || function.Get() == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), function.Get());
    return fill(p) && ue3::runtime::Call(object, function.Get(), p);
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::optional<std::uint64_t> BoneKey(ue3::Object* mesh, std::string const& name) {
    for (int i = 0, n = engine::skeleton::RefBoneCount(mesh); i < n; ++i) {
        std::uint64_t const key = engine::skeleton::RefBoneKey(mesh, i);
        if (Lower(ue3::runtime::NameText(key)) == Lower(name)) return key;
    }
    return std::nullopt;
}

// The loaded cutscene car, by its path (the chase level loads it with the package). Searched once per set-up.
ue3::Object* FindCinematic() {
    if (ue3::Object* const kept = g.cinematic.Live()) return kept;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const meshClass = gSkeletalMeshClass.Get();
    if (meshClass == nullptr) return nullptr;
    std::string const want = Lower(std::string("SkeletalMesh ") + kCinematicMesh);
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || r.ClassOf(o) != meshClass || Lower(r.NameText(o)) != "cin_veh_flyingcar_world") continue;
        if (Lower(r.FullName(o)) == want) {
            g.cinematic = ue3::Kept{o};
            return o;
        }
    }
    return nullptr;
}

// Only the cinematic car's glazing. Never modify the shared cutscene material.
ue3::FunctionRef getPane{"Engine.MeshComponent.GetMaterial", ue3::kEveryGame};
ue3::FunctionRef createPane{"Engine.MeshComponent.CreateAndSetMaterialInstanceConstant", ue3::kEveryGame};
ue3::FunctionRef setReflection{"Engine.MaterialInstanceConstant.SetScalarParameterValue", ue3::kEveryGame};
ue3::FieldRef scalars{"Engine.MaterialInstanceConstant", "ScalarParameterValues", ue3::kEveryGame};
ue3::FieldRef scalarName{scalars, "ParameterName"};
ue3::FieldRef scalarValue{scalars, "ParameterValue"};
ue3::Kept pane;
uint64_t reflectionKey{};
float originalReflection{};
uint64_t opacityKey{};
float originalOpacity{};
int reflectionPercent = 10;

bool TintGlass(ue3::Object* component) {
    if (!component || !getPane.Get() || !createPane.Get() || !setReflection.Get()) return false;
    auto& r = ue3::runtime::Get();
    ue3::Params get(r, getPane.Get());
    if (!get.Set("ElementIndex", 2) || !ue3::runtime::Call(component, getPane.Get(), get)) return false;
    auto* material = get.Return<ue3::Object*>().value_or(nullptr);
    if (!material) return false;
    if (material != pane.Live()) {
        if (Lower(r.PathName(material)) != "biog_apl_veh_ambient01_l.asaricinematic.cin_veh_asaricar_skel_mat_3a") return false;
        auto values = scalars.ElementsOf(material, 128);
        if (!values) return false;
        uint64_t key{}, opacity{};
        float alpha{};
        float base{};
        for (int i=0; i<values->count; ++i) {
            auto* item = values->At(i);
            auto name = scalarName.Read<uint64_t>(item);
            if (name && Lower(ue3::runtime::NameText(*name)) == "vsr_cubemap_intensity") {
                key = *name;
                base = scalarValue.Read<float>(item).value_or(0.f);
            } else if (name && Lower(ue3::runtime::NameText(*name)) == "vsr_opacity") {
                opacity = *name;
                alpha = scalarValue.Read<float>(item).value_or(0.f);

            }
        }
        if (!opacity || !(alpha > 0 && alpha <= 1) || !key || !(base > 0 && base <= 100)) return false;
        ue3::Params create(r, createPane.Get());
        if (!create.Set("ElementIndex", 2) || !ue3::runtime::Call(component, createPane.Get(), create)) return false;
        auto* instance = create.Return<ue3::Object*>().value_or(nullptr);
        if (!instance || instance == material) return false;
        pane = ue3::Kept{instance};
        reflectionKey = key;
        originalReflection = base;
        opacityKey = opacity;
        originalOpacity = alpha;
    }
    auto apply = [&](uint64_t key, float base) {
        float const target = base * static_cast<float>(reflectionPercent) / 100.f;
        if (!CallOn(pane.Live(), setReflection, [&](ue3::Params& args) {
            return args.Set("ParameterName", key) && args.Set("Value", target);
        })) return false;
        auto values = scalars.ElementsOf(pane.Live(), 128);
        if (!values) return false;
        for (int i=0; i<values->count; ++i) {
            auto* item = values->At(i);
            if (scalarName.Read<uint64_t>(item) == key && scalarValue.Read<float>(item) == target) return true;
        }
        return false;
    };
    if (!apply(reflectionKey, originalReflection) || !apply(opacityKey, originalOpacity)) return false;
    log::Info("LE2 Skycar glass: reflection {}, opacity {}", originalReflection * reflectionPercent / 100.f,
        originalOpacity * reflectionPercent / 100.f);
    return true;
}

void DropParts() {
    ue3::Object* const component = g.partsComponent.Live();
    ue3::Object* const taxiMesh = g.taxiMesh.Live();
    if (component != nullptr && taxiMesh != nullptr) {
        CallOn(taxiMesh, gMeshDetach, [&](ue3::Params& p) { return p.Set("Component", component); });
    }
    if (ue3::Object* const carrier = g.partsCarrier.Live()) {
        CallOn(carrier, gDestroy, [](ue3::Params&) { return true; });
    }
    g.partsCarrier = g.partsComponent = ue3::Kept{};
}

void Drop(char const* why) {
    skycar_passenger::Drop(why);
    skycar_hide::Show();  // the cutscenes draw the same mesh: whole again
    DropParts();
    ue3::Object* const component = g.component.Live();
    ue3::Object* const taxiMesh = g.taxiMesh.Live();
    if (component != nullptr && taxiMesh != nullptr) {
        CallOn(taxiMesh, gMeshDetach, [&](ue3::Params& p) { return p.Set("Component", component); });
    }
    if (taxiMesh != nullptr && !g.taxiMeshWasHidden) {
        CallOn(taxiMesh, gSetHidden, [](ue3::Params& p) { return p.SetBool("NewHidden", false); });
    }
    // Keep at most one detached skeletal carrier for the same controller.
    // The exit cinematic can invalidate the mesh before Actor.Destroyed.
    if (component && g.carrier.Live()) g.parked = g.carrier;
    if (g.carrier) {
        ++g.dropped;
        log::Info("LE2 Skycar shell: removed ({})", why);
    }
    g.taxi = g.taxiMesh = g.carrier = g.component = ue3::Kept{};
}

// Our package's mesh through the engine's own loader (the package must be one the TOC lists). Kept while a carrier shows it.
ue3::Object* LoadParts(ue3::Object* controller) {
    if (ue3::Object* const kept = g.partsMesh.Live(); ue3::IsA(kept, gStaticMeshClass)) return kept;
    ue3::memory::OwnedString path(ue3::memory::Widen(kParts));
    if (!path.Valid() || gDynamicLoadObject.Get() == nullptr || gStaticMeshClass.Get() == nullptr) return nullptr;
    ue3::Params p(ue3::runtime::Get(), gDynamicLoadObject.Get());
    if (!p.Set("ObjectName", path.Get()) || !p.Set("ObjectClass", gStaticMeshClass.Get()) || !p.SetBool("MayFail", true)) return nullptr;
    ue3::runtime::Call(controller, gDynamicLoadObject.Get(), p);
    ue3::Object* const mesh = p.Return<ue3::Object*>().value_or(nullptr);
    if (!ue3::IsA(mesh, gStaticMeshClass)) return nullptr;
    g.partsMesh = ue3::Kept{mesh};
    return mesh;
}

// Our parts on the taxi beside the cutscene car: a second carrier, its static mesh component moved onto the taxi's Chassis.
void SetUpParts(ue3::Object* controller, ue3::Object* taxi, ue3::Object* taxiMesh, std::uint64_t bone) {
    DropParts();
    ue3::Object* const mesh = LoadParts(controller);
    if (mesh == nullptr) {
        g.partsWhy = std::format("{} did not load (not installed, or not in the TOC)", kParts);
        log::Warn("LE2 Skycar shell: {}", g.partsWhy);
        return;
    }
    ue3::Params spawn(ue3::runtime::Get(), gSpawn.Get());
    spawn.Set("SpawnClass", gPartsCarrierClass.Get());
    spawn.Set("SpawnOwner", controller);
    spawn.Set("SpawnLocation", player::Location(taxi).value_or(ue3::Vector{}));
    spawn.SetBool("bNoCollisionFail", true);
    ue3::runtime::Call(controller, gSpawn.Get(), spawn);
    ue3::Object* const carrier = spawn.Return<ue3::Object*>().value_or(nullptr);
    ue3::Object* const component =
        ue3::IsA(carrier, gPartsCarrierClass) ? gPartsComponentField.Read<ue3::Object*>(carrier).value_or(nullptr) : nullptr;
    if (!ue3::IsA(component, gStaticComponentClass)) {
        g.partsWhy = carrier == nullptr ? "Actor.Spawn of DynamicSMActor_Spawnable gave nothing" : "its carrier has no StaticMeshComponent";
        log::Warn("LE2 Skycar shell: {}", g.partsWhy);
        if (carrier != nullptr) CallOn(carrier, gDestroy, [](ue3::Params&) { return true; });
        return;
    }
    g.partsCarrier = ue3::Kept{carrier};
    CallOn(carrier, gSetPhysics, [](ue3::Params& p) { return p.Set("newPhysics", kPhysNone); });
    CallOn(carrier, gSetCollision, [](ue3::Params& p) {
        return p.SetBool("bNewColActors", false) && p.SetBool("bNewBlockActors", false) && p.SetBool("bNewIgnoreEncroachers", true);
    });
    CallOn(component, gSetActorCollision, [](ue3::Params& p) { return p.SetBool("NewCollideActors", false) && p.SetBool("NewBlockActors", false); });
    CallOn(component, gSetBlockRigidBody, [](ue3::Params& p) { return p.SetBool("bNewBlockRigidBody", false); });
    CallOn(component, gSetTraceBlocking, [](ue3::Params& p) { return p.SetBool("NewBlockZeroExtent", false) && p.SetBool("NewBlockNonZeroExtent", false); });
    CallOn(component, gSetStaticMesh, [&](ue3::Params& p) { return p.Set("NewMesh", mesh); });
    bool const meshSet = gStaticComponentMesh.Read<ue3::Object*>(component).value_or(nullptr) == mesh;
    bool const detached = CallOn(carrier, gActorDetach, [&](ue3::Params& p) { return p.Set("ExComponent", component); });
    bool const attached = meshSet && detached && CallOn(taxiMesh, gMeshAttach, [&](ue3::Params& p) {
        return p.Set("Component", component) && p.Set("BoneName", bone) && p.Set("RelativeLocation", g.partsOffset) &&
               p.Set("RelativeRotation", ue3::Rotator{}) && p.Set("RelativeScale", ue3::Vector{1.0f, 1.0f, 1.0f});
    });
    if (!attached) {
        g.partsWhy = std::format("couldn't put our parts on the taxi (mesh set {}, detached {})", meshSet, detached);
        log::Warn("LE2 Skycar shell: {}", g.partsWhy);
        DropParts();
        return;
    }
    g.partsComponent = ue3::Kept{component};
    if (ue3::Object* const lights = gLightEnvironment.Read<ue3::Object*>(taxiMesh).value_or(nullptr)) {
        CallOn(component, gSetLightEnvironment, [&](ue3::Params& p) { return p.Set("NewLightEnvironment", lights); });
    }
    g.partsWhy = std::format("{} on {} at ({:.3f}, {:.3f}, {:.3f})", ue3::runtime::FullName(mesh), kBone, g.partsOffset.x, g.partsOffset.y,
        g.partsOffset.z);
    log::Info("LE2 Skycar shell: {}", g.partsWhy);
}

bool SetUp(ue3::Object* taxi) {
    Drop("set up again");
    ue3::Object* const controller = player::Controller();
    ue3::Object* const taxiMesh = gPawnMesh.Read<ue3::Object*>(taxi).value_or(nullptr);
    if (controller == nullptr || !ue3::IsA(taxiMesh, gSkinned)) {
        NoteWhy(controller == nullptr ? "no player controller" : "the taxi has no skeletal mesh");
        return false;
    }
    auto const bone = BoneKey(taxiMesh, kBone);
    if (!bone) {
        NoteWhy(std::format("the taxi's mesh {} has no bone {}", ue3::runtime::FullName(taxiMesh), kBone));
        return false;
    }
    ue3::Object* const cinematic = FindCinematic();
    if (cinematic == nullptr) {
        NoteWhy(std::format("{} is not loaded", kCinematicMesh));
        return false;
    }
    ue3::Class* const carrierClass = gCarrierClass.Get();
    if (carrierClass == nullptr || gSpawn.Get() == nullptr) {
        NoteWhy("Engine.SkeletalMeshActorSpawnable or Actor.Spawn not found");
        return false;
    }
    auto* carrier = g.parkedOwner.Live() == controller ? g.parked.Live() : nullptr;
    bool const reuse = carrier != nullptr;
    g.parked = {};
    g.parkedOwner = ue3::Kept{controller};
    if (!carrier) {
        ue3::Params spawn(ue3::runtime::Get(), gSpawn.Get());
        spawn.Set("SpawnClass", carrierClass);
        spawn.Set("SpawnOwner", controller);
        spawn.Set("SpawnLocation", player::Location(taxi).value_or(ue3::Vector{}));
        spawn.SetBool("bNoCollisionFail", true);
        ue3::runtime::Call(controller, gSpawn.Get(), spawn);
        carrier = spawn.Return<ue3::Object*>().value_or(nullptr);
    }
    ue3::Object* const component = ue3::IsA(carrier, gCarrierClass) ? gCarrierComponent.Read<ue3::Object*>(carrier).value_or(nullptr) : nullptr;
    if (!ue3::IsA(component, gSkinned)) {
        NoteWhy(carrier == nullptr ? "Actor.Spawn of SkeletalMeshActorSpawnable gave nothing" : "the carrier has no SkeletalMeshComponent");
        return false;
    }
    g.carrier = ue3::Kept{carrier};
    g.taxi = ue3::Kept{taxi};
    g.taxiMesh = ue3::Kept{taxiMesh};
    g.bone = *bone;
    // The carrier: no physics, no collision (it rides the taxi; the taxi's own collision is unchanged).
    CallOn(carrier, gSetPhysics, [](ue3::Params& p) { return p.Set("newPhysics", kPhysNone); });
    CallOn(carrier, gSetCollision, [](ue3::Params& p) {
        return p.SetBool("bNewColActors", false) && p.SetBool("bNewBlockActors", false) && p.SetBool("bNewIgnoreEncroachers", true);
    });
    CallOn(component, gSetActorCollision, [](ue3::Params& p) { return p.SetBool("NewCollideActors", false) && p.SetBool("NewBlockActors", false); });
    CallOn(component, gSetBlockRigidBody, [](ue3::Params& p) { return p.SetBool("bNewBlockRigidBody", false); });
    CallOn(component, gSetTraceBlocking, [](ue3::Params& p) { return p.SetBool("NewBlockZeroExtent", false) && p.SetBool("NewBlockNonZeroExtent", false); });
    CallOn(component, gSetSkeletalMesh, [&](ue3::Params& p) { return p.Set("NewMesh", cinematic); });
    bool const meshSet = gComponentMesh.Read<ue3::Object*>(component).value_or(nullptr) == cinematic;
    bool const detached = reuse || CallOn(carrier, gActorDetach, [&](ue3::Params& p) { return p.Set("ExComponent", component); });
    bool const attached = meshSet && detached && CallOn(taxiMesh, gMeshAttach, [&](ue3::Params& p) {
        return p.Set("Component", component) && p.Set("BoneName", *bone) && p.Set("RelativeLocation", g.offset) &&
               p.Set("RelativeRotation", ue3::Rotator{0, g.yaw, 0}) && p.Set("RelativeScale", ue3::Vector{1.0f, 1.0f, 1.0f});
    });
    if (!attached) {
        NoteWhy(std::format("couldn't put the cutscene car on the taxi (mesh set {}, detached {})", meshSet, detached));
        Drop("set-up failed");
        return false;
    }
    g.component = ue3::Kept{component};
    if (!TintGlass(component)) log::Warn("LE2 Skycar glass: no verified reflection override");
    // Lit as the taxi is (a component's own light environment is none: drawn black without one, the cockpit's parts).
    if (ue3::Object* const lights = gLightEnvironment.Read<ue3::Object*>(taxiMesh).value_or(nullptr)) {
        CallOn(component, gSetLightEnvironment, [&](ue3::Params& p) { return p.Set("NewLightEnvironment", lights); });
    }
    g.taxiMeshWasHidden = gHiddenGame.ReadBool(taxiMesh).value_or(false);
    CallOn(taxiMesh, gSetHidden, [](ue3::Params& p) { return p.SetBool("NewHidden", true); });
    if (g.parts) {
        SetUpParts(controller, taxi, taxiMesh, *bone);
        if (!g.partsComponent) {
            Drop("interior unavailable");
            return false;
        }
        if (g.hide) skycar_hide::Hide(cinematic);
    } else {
        g.partsWhy = "off";
    }
    ++g.made;
    NoteWhy(std::format("{} on {}'s {} at ({:.3f}, {:.3f}, {:.3f}) yaw {}, the taxi's mesh hidden", ue3::runtime::FullName(cinematic),
        ue3::runtime::FullName(taxi), kBone, g.offset.x, g.offset.y, g.offset.z, g.yaw));
    return true;
}

} // namespace

std::uintptr_t AttachedTaxi() {
    if (!g.partsComponent.Live() || !g.component.Live() || !g.carrier.Live()) return 0;
    return reinterpret_cast<std::uintptr_t>(g.taxi.Live());
}

bool Tick() {
    ue3::Object* const controller = player::Controller();
    ue3::Object* taxi = player::GameMode(controller) == 4 ? player::Pawn(controller) : nullptr;
    if (taxi != nullptr && ue3::runtime::Get().NameText(ue3::runtime::Get().ClassOf(taxi)) != kTaxiClass) taxi = nullptr;
    if (taxi == nullptr || !Wanted()) {
        if (g.carrier) Drop(taxi == nullptr ? "no taxi" : "turned off");
        return false;
    }
    if (g.taxi.Live() != taxi || g.component.Live() == nullptr || g.carrier.Live() == nullptr ||
        (g.parts && !g.partsComponent.Live())) {
        ULONGLONG const now = GetTickCount64();
        if (now < g.retryAt) return false;
        if (!SetUp(taxi)) {
            g.retryAt = now + 2000;
            return false;
        }
    }
    ue3::Object* const taxiMesh = g.taxiMesh.Live();
    return taxiMesh != nullptr && skycar_passenger::Tick(controller, taxiMesh, g.bone);
}

void Stop(bool exiting) {
    if (g.carrier) Drop(exiting ? "unloading" : "stopped");
}

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "on" || verb == "off") {
        g.override = verb == "on";
        g.retryAt = 0;
    } else if (verb == "glass") {
        int percent{};
        if (!(words >> percent) || percent < 0 || percent > 100) return "usage: mevr skycarshell glass <percent 0-100>";
        reflectionPercent = percent;
        return TintGlass(g.component.Live()) ? std::format("glass reflection {}%", percent) : "glass unavailable";
    } else if (verb == "auto") {
        g.override.reset();
    } else if (verb == "offset") {
        ue3::Vector v{};
        if (!(words >> v.x >> v.y >> v.z)) return "usage: mevr skycarshell offset <x> <y> <z> (units on the Chassis bone)";
        g.offset = v;
        Drop("offset changed");
        g.retryAt = 0;
    } else if (verb == "yaw") {
        std::int32_t yaw = 0;
        if (!(words >> yaw)) return "usage: mevr skycarshell yaw <unreal units, 65536 a turn>";
        g.yaw = yaw;
        Drop("yaw changed");
        g.retryAt = 0;
    } else if (verb == "hide") {
        std::string what;
        words >> what;
        if (what == "probe") return skycar_hide::Probe();
        if (what != "on" && what != "off") return "usage: mevr skycarshell hide on|off|probe";
        g.hide = what == "on";
        Drop("hide changed");
        g.retryAt = 0;
    } else if (verb == "parts") {
        std::string what;
        words >> what;
        if (what == "on" || what == "off") {
            g.parts = what == "on";
        } else if (what == "offset") {
            ue3::Vector v{};
            if (!(words >> v.x >> v.y >> v.z)) return "usage: mevr skycarshell parts offset <x> <y> <z> (units on the Chassis bone)";
            g.partsOffset = v;
        } else {
            return "usage: mevr skycarshell parts on|off|offset x y z";
        }
        Drop("parts changed");
        g.retryAt = 0;
    } else if (verb == "passenger") {
        std::string rest;
        std::getline(words, rest);
        return skycar_passenger::Command(rest);
    } else if (!verb.empty() && verb != "status") {
        return "usage: mevr skycarshell [on|off|auto|status|glass <percent>|offset x y z|yaw u|parts on|off|offset x y z|hide on|off|probe|passenger ...]";
    }
    ue3::Object* const taxiMesh = g.taxiMesh.Live();
    return std::format("skycar shell: {} (setting {}, override {}); {}; parts: {}; {}; {}; made {}, removed {}; taxi mesh hidden {}",
        Wanted() ? "wanted" : "off", Setting() ? 1 : 0, g.override ? (*g.override ? "on" : "off") : "none", g.why, g.partsWhy,
        skycar_hide::Status() + "; " + skycar_restyle::Status(),
        skycar_passenger::Status(), g.made,
        g.dropped, taxiMesh != nullptr ? (gHiddenGame.ReadBool(taxiMesh).value_or(false) ? "yes" : "no") : "-");
}

} // namespace mevr::game::skycar_shell
#endif
