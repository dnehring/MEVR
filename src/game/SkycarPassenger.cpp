// SPDX-License-Identifier: MIT

#if defined(MEVR_GAME_LE2)

#include "game/SkycarPassenger.hpp"

#include "core/Log.hpp"
#include "core/ik/Clip.hpp"
#include "core/ik/TwoHand.hpp"
#include <cstring>
#include "core/vr/SkycarKeyboard.hpp"
#include "engine/BodyBounds.hpp"
#include "engine/BonePose.hpp"
#include "engine/SeatPose.hpp"
#include "engine/SettingsFile.hpp"
#include "game/AnimDriver.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Memory.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <format>
#include <limits>
#include <memory>
#include <sstream>

namespace mevr::game::skycar_passenger {
namespace {

ue3::ClassRef gCarrierClass{"Engine.SkeletalMeshActorSpawnable", ue3::kEveryGame};
ue3::ClassRef gSkinned{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
ue3::ClassRef gBioPawn{"SFXGame.BioPawn", ue3::kEveryGame};
ue3::FieldRef gCarrierComponent{"Engine.SkeletalMeshActor", "SkeletalMeshComponent", ue3::kEveryGame};
ue3::FieldRef gPawnMesh{"Engine.Pawn", "Mesh", ue3::kEveryGame};
ue3::FieldRef gHeadMesh{"SFXGame.BioPawn", "HeadMesh", ue3::kEveryGame};
ue3::FieldRef gHairMesh{"SFXGame.BioPawn", "m_oHairMesh", ue3::kEveryGame};
ue3::FieldRef gComponentMesh{"Engine.SkeletalMeshComponent", "SkeletalMesh", ue3::kEveryGame};
ue3::FieldRef gParentAnim{"Engine.SkeletalMeshComponent", "ParentAnimComponent", ue3::kEveryGame};
ue3::FieldRef gLightEnvironment{"Engine.PrimitiveComponent", "LightEnvironment", ue3::kEveryGame};
ue3::FieldRef gTag{"Engine.Actor", "Tag", ue3::kEveryGame};
ue3::FunctionRef gSpawn{"Engine.Actor.Spawn", ue3::kEveryGame};

ue3::FunctionRef gSetPhysics{"Engine.Actor.SetPhysics", ue3::kEveryGame};
ue3::FunctionRef gSetCollision{"Engine.Actor.SetCollision", ue3::kEveryGame};
ue3::FunctionRef gActorDetach{"Engine.Actor.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gMeshAttach{"Engine.SkeletalMeshComponent.AttachComponent", ue3::kEveryGame};
ue3::FunctionRef gMeshDetach{"Engine.SkeletalMeshComponent.DetachComponent", ue3::kEveryGame};
ue3::FunctionRef gSetSkeletalMesh{"Engine.SkeletalMeshComponent.SetSkeletalMesh", ue3::kEveryGame};
ue3::FunctionRef gSetParentAnim{"Engine.SkeletalMeshComponent.SetParentAnimComponent", ue3::kEveryGame};
ue3::FunctionRef gSetActorCollision{"Engine.PrimitiveComponent.SetActorCollision", ue3::kEveryGame};
ue3::FunctionRef gSetBlockRigidBody{"Engine.PrimitiveComponent.SetBlockRigidBody", ue3::kEveryGame};
ue3::FunctionRef gSetTraceBlocking{"Engine.PrimitiveComponent.SetTraceBlocking", ue3::kEveryGame};
ue3::FunctionRef gSetLightEnvironment{"Engine.PrimitiveComponent.SetLightEnvironment", ue3::kEveryGame};
ue3::FunctionRef gGetMaterial{"Engine.MeshComponent.GetMaterial", ue3::kEveryGame};
ue3::FunctionRef gSetMaterial{"Engine.MeshComponent.SetMaterial", ue3::kEveryGame};
ue3::FunctionRef gGetNumElements{"Engine.MeshComponent.GetNumElements", ue3::kEveryGame};

constexpr std::uint8_t kPhysNone = 0;
// The passenger seat's hip (her Pelvis) on the taxi's Chassis bone. The cutscene car's four seats are one seat moved (the hide
// list's restyled pieces 100-103: the same 83 x 63 x 85 box); the rear-right seat's registered hip (rear-registration.json,
// hipNativeCm 63.78, 40.16, 124.17 in the taxi's component space, 34 cm ahead of its seat's back) moved 111.37 forward to the
// front-right seat, less the Chassis bone's reference position (4.594, 0, 147.609). Facing the car's +X, as the clip does.
// The first run (2026-12-11) sat her 15 cm ahead on the cushion: back to 158 in the taxi's space, 10 cm ahead of the seat's back.
constexpr ue3::Vector kSeat{153.4f, 40.16f, -23.44f};
// The footwell's floor under her feet: 95-99 in the taxi's space (the v022 blend's upward faces at x 240-300), her hip at
// 124.17; the ankle bone 9 above it (engine/BonePose's floorUp). In her component space (the hip at the origin).
constexpr double kAnkleUp = 97.0 + 9.0 - 124.17;
// The second run (2026-12-11): SeatedLeg's low seat (the shin straight down) put her knees at her chest. A passenger's legs
// reach into the footwell (its floor runs on to 300 in the taxi's space): the ankle 72 ahead of the hip, the knee near 120 degrees.
constexpr double kAnkleAhead = 72.0;
constexpr std::int32_t kYaw = 0;
constexpr char kClip[] = "seat-passenger-liara";
constexpr float kBoundsPad = 120.0f;

enum Part { kBody, kHead, kHair, kHelmet, kParts };
constexpr std::array<char const*, kParts> kPartNames{"body", "head", "hair", "helmet"};

struct State {
    bool wanted = true;  // `mevr skycarshell passenger on|off`
    ue3::Vector seat = kSeat;
    std::int32_t yaw = kYaw;
    double ankleUp = kAnkleUp;
    double ankleAhead = kAnkleAhead;  // `passenger feet <ahead>|chair`  // `passenger floor <z>`; `passenger floor off`: the clip's own legs
    std::string clipName = kClip;
    std::shared_ptr<ik::clip::Clip const> clip;
    bool clipTried = false;
    ue3::Kept taxiMesh, source;
    ue3::Kept cinematic, emitter;
    std::array<ue3::Kept, kParts> carriers, components;
    engine::seat_pose::Seat pose;
    int postSlot = -1;
    ULONGLONG retryAt = 0;
    std::string why = "not made";
    std::string loggedWhy;
    unsigned made = 0;
} g;
State rear, pendingRear;
bool usingSeated = false;
ue3::Kept squadWorld, squadPawn;
std::array<ue3::Kept, kParts> squadParts, squadAssets;
ue3::ClassRef gRearMeshClass{"Engine.SkeletalMesh", ue3::kEveryGame};
std::string appearance;
ue3::FieldRef gWorld{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gHelmet{"SFXGame.SFXPawn_Henchman", "HelmetMesh", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FunctionRef gLoadAppearance{"Core.Object.DynamicLoadObject", ue3::kEveryGame};
std::atomic<DWORD> gGameThread{0};

void NoteWhy(std::string why) {
    g.why = std::move(why);
    if (g.why != g.loggedWhy) {
        g.loggedWhy = g.why;
        log::Info("LE2 Skycar passenger: {}", g.why);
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

// Her pawn: tagged hench_liara, or of her own class (SFXPawn_Liara). Live through the chase, hidden.
ue3::Object* FindLiara() {
    if (ue3::Object* const kept = g.source.Live()) return kept;
    ue3::Reflection& r = ue3::runtime::Get();
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !ue3::IsA(o, gBioPawn)) continue;
        bool const byClass = Lower(r.NameText(r.ClassOf(o))).starts_with("sfxpawn_liara");
        auto const tag = gTag.Read<std::uint64_t>(o);
        bool const byTag = tag && Lower(ue3::runtime::NameText(*tag)) == "hench_liara";
        if (!byClass && !byTag) continue;
        if (r.NameText(o).starts_with("Default__")) continue;
        g.source = ue3::Kept{o};
        return o;
    }
    return nullptr;
}

std::shared_ptr<ik::clip::Clip const> Clip() {
    if (!g.clipTried) {
        g.clipTried = true;
        std::string error;
        if (g.clipName == kClip) {
            g.clip = anim_driver::LoadInstalledClip(engine::AsiDir() / L"SkycarPassenger.mevrclip.json", &error);
            if (g.clip && (g.clip->bones.size() != 21 || g.clip->frames != 160 || g.clip->fps != 20.0)) {
                g.clip.reset();
                error = "unexpected Skycab passenger clip format";
            }
        } else {
            g.clip = anim_driver::LoadClipFile(g.clipName, &error);
        }
        if (!g.clip) log::Warn("LE2 Skycar passenger: {}", error);
    }
    return g.clip;
}

void Tap(engine::seat_pose::Seat& seat, double seconds) {
    auto const phase = skycar_keyboard::At(seconds);
    if (!seat.rightArm || phase.reach <= 0.) return;
    auto const& chain = *seat.rightArm;
    auto const wrist = seat.world[chain.hand];
    if (usingSeated) {
        // The authored reach moves from the animated wrist, preserving the finger pose.
        ik::ArmGoal tap;
        tap.wrist = wrist.translation + ik::Vec3{2.4*phase.reach + .45*phase.press,0.,.8*phase.reach};
        tap.hasRotation = true;
        tap.rotation = wrist.rotation;
        tap.hasPole = true;
        tap.pole = seat.world[chain.fore].translation - seat.world[chain.upper].translation;
        ik::PoseArm(seat.world, seat.parents, chain, 1, {}, tap);
        return;
    }
    auto const key = skycar_keyboard::Key(phase.u, phase.v);
    ik::Vec3 const direction{.96, 0., -.28};
    ik::Vec3 finger{13., 0., -3.};
    if (seat.indexTip >= 0) finger = seat.world[seat.indexTip].translation - wrist.translation;
    auto const target = key + ik::Vec3{0., 0., 3.*(1.-phase.press)} - direction*(ik::Length(finger)+2.);
    ik::ArmGoal goal;
    goal.wrist = wrist.translation + (target-wrist.translation)*phase.reach;
    goal.hasRotation = true;
    auto const q = ik::FromTo(finger, direction);
    double const w = phase.reach;
    goal.rotation = ik::Normalize({q.x*w,q.y*w,q.z*w,1.-w+w*q.w}) * wrist.rotation;
    goal.hasPole = true;
    auto const oldPole = seat.world[chain.fore].translation - seat.world[chain.upper].translation;
    goal.pole = oldPole*(1.-w) + ik::Vec3{0.,15.,-24.}*w;
    ik::PoseArm(seat.world, seat.parents, chain, 1, {}, goal);
}

void DropSeat(State& seat, engine::body_bounds::Other owner) {
    ue3::Object* const taxiMesh = seat.taxiMesh.Live();
    for (int i = kParts - 1; i >= 0; --i) {
        ue3::Object* const component = seat.components[i].Live();
        if (component != nullptr && taxiMesh != nullptr) {
            CallOn(taxiMesh, gMeshDetach, [&](ue3::Params& p) { return p.Set("Component", component); });
        }
        // The game can clear a borrowed component during the exit cinematic.
        // Never call SkeletalMeshActor.Destroyed on a stripped actor. The level
        // owns this detached carrier until the next possession or world unload.
        seat.components[i] = ue3::Kept{};
    }
    seat.taxiMesh = ue3::Kept{};
    seat.pose = engine::seat_pose::Seat{};
    if (seat.postSlot >= 0) {
        engine::bone_pose::UnregisterPostPose(seat.postSlot);
        seat.postSlot = -1;
    }
    engine::body_bounds::PadOther(owner, nullptr, 0, 0.0f);
}

void DropParts() {
    DropSeat(rear, engine::body_bounds::Other::SkycarRear);
    rear.retryAt = 0;
    DropSeat(g, engine::body_bounds::Other::SkycarPassenger);
    gGameThread.store(0, std::memory_order_release);
}

// One part: a carrier spawned, its component given the source's mesh and materials, moved onto the taxi's bone at the seat.
ue3::Object* MakePart(Part part, ue3::Object* controller, ue3::Object* taxiMesh, std::uint64_t bone, ue3::Object* sourceComponent,
    ue3::Object* body, State& seat = g, ue3::Object* fallback = nullptr) {
    ue3::Object* mesh = sourceComponent ? gComponentMesh.Read<ue3::Object*>(sourceComponent).value_or(nullptr) : nullptr;
    if (!mesh) {
        mesh = fallback;
        sourceComponent = nullptr;
    }
    if (mesh == nullptr) return nullptr;
    auto* carrier = seat.carriers[part].Live();
    auto* world = gWorld.Read<ue3::Object*>(controller).value_or(nullptr);
    if (!world) return nullptr;
    bool const reuse = carrier && gWorld.Read<ue3::Object*>(carrier) == world;
    if (!reuse) {
        ue3::Params spawn(ue3::runtime::Get(), gSpawn.Get());
        spawn.Set("SpawnClass", gCarrierClass.Get());
        spawn.Set("SpawnOwner", controller);
        spawn.Set("SpawnLocation", player::Location(player::Pawn(controller)).value_or(ue3::Vector{}));
        spawn.SetBool("bNoCollisionFail", true);
        ue3::runtime::Call(controller, gSpawn.Get(), spawn);
        carrier = spawn.Return<ue3::Object*>().value_or(nullptr);
    }
    auto* component = ue3::IsA(carrier, gCarrierClass) ? gCarrierComponent.Read<ue3::Object*>(carrier).value_or(nullptr) : nullptr;
    if (!ue3::IsA(component, gSkinned)) return nullptr;
    seat.carriers[part] = ue3::Kept{carrier};
    CallOn(carrier, gSetPhysics, [](ue3::Params& p) { return p.Set("newPhysics", kPhysNone); });
    CallOn(carrier, gSetCollision, [](ue3::Params& p) {
        return p.SetBool("bNewColActors", false) && p.SetBool("bNewBlockActors", false) && p.SetBool("bNewIgnoreEncroachers", true);
    });
    CallOn(component, gSetActorCollision, [](ue3::Params& p) { return p.SetBool("NewCollideActors", false) && p.SetBool("NewBlockActors", false); });
    CallOn(component, gSetBlockRigidBody, [](ue3::Params& p) { return p.SetBool("bNewBlockRigidBody", false); });
    CallOn(component, gSetTraceBlocking, [](ue3::Params& p) { return p.SetBool("NewBlockZeroExtent", false) && p.SetBool("NewBlockNonZeroExtent", false); });
    CallOn(component, gSetSkeletalMesh, [&](ue3::Params& p) { return p.Set("NewMesh", mesh); });
    if (gComponentMesh.Read<ue3::Object*>(component).value_or(nullptr) != mesh) return nullptr;
    // Her materials, element by element (the pawn's own instances: her skin, her armour's tints).
    int elements = 0;
    // A persistent rear carrier must not retain the streaming squad pawn through its material instances.
    // Keep the mesh and its asset materials while BioH unloads and reloads for the crash.
    if (&seat == &g && sourceComponent && gGetNumElements.Get() != nullptr) {
        ue3::Params count(ue3::runtime::Get(), gGetNumElements.Get());
        if (ue3::runtime::Call(sourceComponent, gGetNumElements.Get(), count)) elements = count.Return<std::int32_t>().value_or(0);
    }
    for (int i = 0; i < elements && i < 32; ++i) {
        ue3::Params get(ue3::runtime::Get(), gGetMaterial.Get());
        if (!get.Set("ElementIndex", i) || !ue3::runtime::Call(sourceComponent, gGetMaterial.Get(), get)) continue;
        ue3::Object* const material = get.Return<ue3::Object*>().value_or(nullptr);
        if (material == nullptr) continue;
        CallOn(component, gSetMaterial, [&](ue3::Params& p) { return p.Set("ElementIndex", i) && p.Set("Material", material); });
    }
    if (body != nullptr) CallOn(component, gSetParentAnim, [&](ue3::Params& p) { return p.Set("NewParentAnimComp", body); });
    bool const detached = reuse || CallOn(carrier, gActorDetach, [&](ue3::Params& p) { return p.Set("ExComponent", component); });
    if (detached && !taxiMesh) {
        seat.components[part] = ue3::Kept{component};
        return component;
    }
    bool const attached = detached && CallOn(taxiMesh, gMeshAttach, [&](ue3::Params& p) {
        return p.Set("Component", component) && p.Set("BoneName", bone) && p.Set("RelativeLocation", seat.seat) &&
               p.Set("RelativeRotation", ue3::Rotator{0, seat.yaw, 0}) && p.Set("RelativeScale", ue3::Vector{1.0f, 1.0f, 1.0f});
    });
    if (!attached) return nullptr;
    seat.components[part] = ue3::Kept{component};
    if (ue3::Object* const lights = gLightEnvironment.Read<ue3::Object*>(taxiMesh).value_or(nullptr)) {
        CallOn(component, gSetLightEnvironment, [&](ue3::Params& p) { return p.Set("NewLightEnvironment", lights); });
    }
    return component;
}

ue3::Object* Breather(ue3::Object* controller) {
    auto& r = ue3::runtime::Get();
    for (int i=0, count=r.ObjectCount(); i<count; ++i) {
        auto* mesh = r.ObjectAt(i);
        if (mesh && r.NameIs(mesh, "HMF_HGR_LGTa_MDL") && r.IsAlive(mesh) &&
            Lower(r.FullName(mesh)) == "skeletalmesh biog_hmf_hgr_mir_r.lgta.hmf_hgr_lgta_mdl") return mesh;
    }
    if (gLoadAppearance.Get() && gRearMeshClass.Get()) {
        ue3::memory::OwnedString name(L"BIOG_HMF_HGR_MIR_R.LGTa.HMF_HGR_LGTa_MDL");
        ue3::Params args(r, gLoadAppearance.Get());
        if (name.Valid() && args.Set("ObjectName", name.Get()) && args.Set("ObjectClass", gRearMeshClass.Get()) &&
            args.SetBool("MayFail", true) && ue3::runtime::Call(controller, gLoadAppearance.Get(), args))
            return args.Return<ue3::Object*>().value_or(nullptr);
    }
    return nullptr;
}

void CacheAppearance(ue3::Object* pawn) {
    auto* mesh = gPawnMesh.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto* helmet = gHelmet.Read<ue3::Object*>(pawn).value_or(nullptr);
    if (helmet && gHiddenGame.ReadBool(helmet).value_or(true) && !Lower(appearance).starts_with("bioh_vixen_"))
        helmet = nullptr;
    std::array<ue3::Object*, kParts> const sources{mesh, gHeadMesh.Read<ue3::Object*>(pawn).value_or(nullptr),
        gHairMesh.Read<ue3::Object*>(pawn).value_or(nullptr), helmet};
    for (int i = 0; i < kParts; ++i) {
        auto* part = ue3::IsA(sources[i], gSkinned) ? sources[i] : nullptr;
        squadParts[i] = ue3::Kept{part};
        squadAssets[i] = ue3::Kept{part ? player::SkeletalMesh(part) : nullptr};
    }
}

void MakeRear(ue3::Object* controller, ue3::Object* taxiMesh, std::uint64_t bone) {
    auto const world = gWorld.Read<ue3::Object*>(controller).value_or(nullptr);
    if (appearance.empty() || !g.clip) return;
    if (!world || squadWorld.Live() != world) {
        log::Warn("LE2 Skycar rear: different world for {}", appearance);
        return;
    }
    auto* mesh = squadParts[kBody].Live();
    if (!mesh && !squadAssets[kBody].Live()) {
        // The chase unloads BioH between party selection and vehicle possession.
        if (!gLoadAppearance.Get() || !gBioPawn.Get()) return;
        ue3::memory::OwnedString name(ue3::memory::Widen(appearance));
        ue3::Params args(ue3::runtime::Get(), gLoadAppearance.Get());
        if (!name.Valid() || !args.Set("ObjectName", name.Get()) || !args.Set("ObjectClass", gBioPawn.Get()) ||
            !args.SetBool("MayFail", true)) return;
        ue3::runtime::Call(controller, gLoadAppearance.Get(), args);
        auto* pawn = args.Return<ue3::Object*>().value_or(nullptr);
        if (!ue3::IsA(pawn, gBioPawn)) {
            log::Warn("LE2 Skycar rear: cannot reload {}", appearance);
            return;
        }
        CacheAppearance(pawn);
        mesh = squadParts[kBody].Live();
        log::Info("LE2 Skycar rear: reloaded {}, component {}, asset {}", appearance, mesh != nullptr, squadAssets[kBody].Live() != nullptr);
    }
    DropSeat(rear, engine::body_bounds::Other::SkycarRear);
    rear.taxiMesh = ue3::Kept{taxiMesh};
    rear.seat = {59.19f, 40.16f, -23.44f}; // Rt_BackSeat pelvis minus Chassis, in cm
    rear.ankleAhead = kAnkleAhead;
    auto* body = MakePart(kBody, controller, taxiMesh, bone, mesh, nullptr, rear, squadAssets[kBody].Live());
    if (!body || !engine::seat_pose::Bind(rear.pose, body, player::SkeletalMesh(body), *g.clip)) {
        log::Warn("LE2 Skycar rear: failed binding {}, spawned {}", appearance, body != nullptr);
        DropSeat(rear, engine::body_bounds::Other::SkycarRear);
        return;
    }
    rear.postSlot = engine::bone_pose::RegisterPostPose(&AfterPose, body);
    std::array<void const*, kParts> padded{body};
    int count = 1;
    for (Part part : {kHead,kHair,kHelmet}) {
        auto* source = squadParts[part].Live();
        auto* fallback = squadAssets[part].Live();
        if (!fallback && part == kHelmet && Lower(appearance).starts_with("bioh_vixen_")) fallback = Breather(controller);
        if (!source && !fallback) continue;
        if (auto* component = MakePart(part, controller, taxiMesh, bone, source, body, rear, fallback))
            padded[count++] = component;
    }
    // Keep the detached BioH appearance across loss of the taxi and checkpoint retries.
    engine::body_bounds::PadOther(engine::body_bounds::Other::SkycarRear, padded.data(), count, kBoundsPad);
    log::Info("LE2 Skycar rear: seated {}, {} parts, helmet {}", appearance, count, rear.components[kHelmet].Live() != nullptr);
}

ue3::ClassRef gCabParticle{"Engine.ParticleSystem", ue3::kEveryGame};
ue3::ClassRef gCabAnim{"Engine.AnimSequence", ue3::kEveryGame};
ue3::ClassRef gCabWorld{"Engine.World", ue3::kEveryGame};
ue3::FieldRef gPool{"Engine.WorldInfo", "MyEmitterPool", ue3::kEveryGame};
ue3::FieldRef gParticleTemplate{"Engine.ParticleSystemComponent", "Template", ue3::kEveryGame};
ue3::FunctionRef gAttachFx{"Engine.EmitterPool.SpawnEmitterMeshAttachment", ue3::kEveryGame};
ue3::FunctionRef gScaleFx{"Engine.PrimitiveComponent.SetScale", ue3::kEveryGame};
ue3::FunctionRef gStopFx{"Engine.ParticleSystemComponent.DeactivateSystem", ue3::kEveryGame};
ue3::FieldRef gCabNames{"Engine.BioAnimSetData", "TrackBoneNames", ue3::kEveryGame};
ue3::FieldRef gCabCompressedByteStream{"Engine.AnimSequence", "CompressedByteStream", ue3::kEveryGame};
ue3::FieldRef gCabCompressedTrackOffsets{"Engine.AnimSequence", "CompressedTrackOffsets", ue3::kEveryGame};
ue3::FieldRef gCabm_pBioAnimSetData{"Engine.AnimSequence", "m_pBioAnimSetData", ue3::kEveryGame};
ue3::FieldRef gCabNumFrames{"Engine.AnimSequence", "NumFrames", ue3::kEveryGame};
ue3::FieldRef gCabRotationCompressionFormat{"Engine.AnimSequence", "RotationCompressionFormat", ue3::kEveryGame};
ue3::FieldRef gCabKeyEncodingFormat{"Engine.AnimSequence", "KeyEncodingFormat", ue3::kEveryGame};
ue3::Kept donorWorld, donorFx;
std::shared_ptr<ik::clip::Clip const> seated;
bool portableOnly = false;


// The original sequence uses 100 sample times. Single keys store XYZ floats.
// BioFixed48 packs three signed components and the omitted component index.
std::shared_ptr<ik::clip::Clip const> ReadSeated(ue3::Object* anim) {
    if (!anim || gCabNumFrames.Read<int>(anim) != 100 || gCabRotationCompressionFormat.Read<uint8_t>(anim) != 6 ||
        gCabKeyEncodingFormat.Read<uint8_t>(anim) != 1) return {};
    auto* set = gCabm_pBioAnimSetData.Read<ue3::Object*>(anim).value_or(nullptr);
    if (!set) return {};
    auto names = gCabNames.ElementsOf(set, 256);
    auto offsets = gCabCompressedTrackOffsets.ElementsOf(anim, 1024);
    auto bytes = gCabCompressedByteStream.ElementsOf(anim, 1024*1024);
    if (!names || !offsets || !bytes || names->stride != 8 || offsets->stride != 4 || bytes->stride != 1 ||
        offsets->count != names->count*4 || names->count < 20) {
        log::Warn("Skycab motion: names {}, offsets {}, bytes {}", names ? names->count : -1,
            offsets ? offsets->count : -1, bytes ? bytes->count : -1);
        return {};
    }
    auto c = std::make_shared<ik::clip::Clip>();
    c->name = "DP_Shuttle_Front_Right";
    c->fps = 30;
    c->frames = 101;
    c->loopEnd = 100;
    c->clip.resize(101);
    bool pelvis = false;
    for (int i = 0; i < names->count; ++i) {
        auto name = ue3::runtime::NameText(*static_cast<ue3::Name*>(names->At(i)));
        int start = *static_cast<int*>(offsets->At(i*4+2));
        int n = *static_cast<int*>(offsets->At(i*4+3));
        if (n == 0) continue;
        if (n < 1 || n > 100 || start < 0 || start > bytes->count-12) return {};
        int times = (start+24+n*6+3)&~3;
        if (n > 1 && times+n > bytes->count) return {};
        pelvis |= name == "Pelvis";
        c->bones.push_back(name);
        ik::Quat last;
        int prev = -1;
        for (int j = 0; j < n; ++j) {
            double q[4]{};
            int skip = 3;
            if (n == 1) {
                float xyz[3];
                std::memcpy(xyz, bytes->data+start, 12);
                for (int k = 0; k < 3; ++k) q[k] = xyz[k];
            } else {
                uint16_t words[3];
                std::memcpy(words, bytes->data+start+24+j*6, 6);
                skip = (words[0]>>15)*2 + (words[1]>>15);
                for (int k = 0; k < 3; ++k)
                    q[k+(k>=skip)] = ((words[k]&32767)/32767.0-.5)*std::sqrt(2.);
            }
            double remain = 1.;
            for (double x : q) remain -= x*x;
            if (!std::isfinite(remain) || remain < -.001) return {};
            q[skip] = std::sqrt((std::max)(0., remain));
            // UE3 stores child animation rotations inverse to the component pose.
            ik::Quat current{q[0],q[1],q[2],q[3]};
            // The old passenger actor was mounted at yaw 32768. Keep the taxi and its seat facing forward.
            if (name == "God") current = ik::Quat{0.,0.,1.,0.} * current;
            else current = ik::Conjugate(current);
            int frame = n == 1 ? 99 : bytes->data[times+j];
            if (frame <= prev || frame > 99) return {};
            for (int f = prev+1; f <= frame; ++f)
                c->clip[f].locals.push_back(j ? ik::Slerp(last, current, double(f-prev)/(frame-prev)) : current);
            prev = frame;
            last = current;
        }
        for (int f = prev+1; f < 100; ++f) c->clip[f].locals.push_back(last);
    }
    if (!pelvis || c->bones.empty() || c->bones.front() != "God") return {};
    for (auto required : {"Root", "LowerBack", "Head", "RightWrist", "LeftWrist"})
        if (std::find(c->bones.begin(), c->bones.end(), required) == c->bones.end()) return {};
    c->clip[100] = c->clip.front();
    return c;
}

void LoadCab(ue3::Object* controller, ue3::Object* taxi, uint64_t bone) {
    auto* world = gWorld.Read<ue3::Object*>(controller).value_or(nullptr);
    if (!world || !gLoadAppearance.Get()) return;
    auto load = [&](ue3::ClassRef& type, wchar_t const* path) -> ue3::Object* {
        ue3::memory::OwnedString name(path);
        ue3::Params args(ue3::runtime::Get(), gLoadAppearance.Get());
        if (!type.Get() || !name.Valid() || !args.Set("ObjectName", name.Get()) || !args.Set("ObjectClass", type.Get()) ||
            !args.SetBool("MayFail", true) || !ue3::runtime::Call(controller, gLoadAppearance.Get(), args)) return nullptr;
        auto* obj = args.Return<ue3::Object*>().value_or(nullptr);
        return ue3::IsA(obj,type) ? obj : nullptr;
    };
    if (donorWorld.Live() != world || (donorFx && !donorFx.Live())) {
        donorWorld = ue3::Kept{world};
        donorFx = {};
        seated.reset();
        // Resolve forced exports by their original names after opening the package.
        // Never add the donor level to StreamingLevels or run its mission scripts.
        load(gCabWorld,L"BioD_Exp1Lvl1_710Cutscene2.TheWorld");
        donorFx = ue3::Kept{load(gCabParticle,L"BioVFX_Env_EXP1_Lvl2.Particles.CarControl_emitter")};
        auto* anim = load(gCabAnim,L"BIOG_HMM_FC_A.HMM_FC_Custom_DP_Shuttle_Front_Right");
        if (!anim) {
            load(gCabAnim,L"BioD_Exp1Lvl1_710Cutscene2_LOC_INT.BIOG_HMM_FC_A.HMM_FC_Custom_DP_Shuttle_Front_Right");
            anim = load(gCabAnim,L"BIOG_HMM_FC_A.HMM_FC_Custom_DP_Shuttle_Front_Right");
        }
        seated = ReadSeated(anim);
        log::Info("Skycab donor: emitter {}, sequence {}, decoded {} tracks", donorFx.Live()!=nullptr, anim!=nullptr,
            seated ? seated->bones.size() : 0);
    }
    auto* fx = donorFx.Live();
    auto* pool = gPool.Read<ue3::Object*>(world).value_or(nullptr);
    if (!seated || !fx || !pool || !gParticleTemplate.Get() || !gAttachFx.Get() || !gStopFx.Get() || !gScaleFx.Get()) return;
    ue3::Params p(ue3::runtime::Get(),gAttachFx.Get());
    ue3::Vector loc{g.seat.x+59.75f,g.seat.y,g.seat.z+35.8f};
    if (!p.Set("EmitterTemplate",fx) || !p.Set("Mesh",taxi) || !p.Set("AttachPointName",bone) ||
        !p.SetBool("bAttachToSocket",false) || !p.Set("RelativeLoc",loc) || !p.Set("RelativeRot",ue3::Rotator{}) ||
        !ue3::runtime::Call(pool,gAttachFx.Get(),p)) return;
    auto* part = p.Return<ue3::Object*>().value_or(nullptr);
    if (!part || gParticleTemplate.Read<ue3::Object*>(part) != fx) return;
    g.emitter = ue3::Kept{part};
    CallOn(part,gScaleFx,[](ue3::Params& scale){return scale.Set("NewScale",1.8f);});
    log::Info("Skycab donor: attached CarControl to Chassis");
}

bool Make(ue3::Object* controller, ue3::Object* taxiMesh, std::uint64_t bone) {
    DropParts();
    // This actor is added only by the local passenger build. The stock dialogue pawn
    // is also present, so looking for Liara's pawn alone would seat her twice.
    auto& r = ue3::runtime::Get();
    for (int i = 0, count = r.ObjectCount(); i < count; ++i) {
        auto* actor = r.ObjectAt(i);
        if (!actor || !r.NameIs(actor, "MEVR_LiaraPassenger") || !r.IsAlive(actor) ||
            r.FullName(actor) != "SkeletalMeshActor BioD_Exp1Lvl2_100Carchase.TheWorld.PersistentLevel.MEVR_LiaraPassenger") continue;
        g.taxiMesh = ue3::Kept{taxiMesh};
        g.cinematic = ue3::Kept{actor};
        std::array<void const*, kParts> frontParts{}, rearParts{};
        int frontCount = 0, rearCount = 0;
        for (int j = 0; j < count; ++j) {
            auto* part = r.ObjectAt(j);
            if (!part) continue;
            auto* owner = r.OuterOf(part);
            if (owner == actor && r.IsAlive(part)) {
                if (r.NameIs(part, "CinematicCarControl")) g.emitter = ue3::Kept{part};
                if (frontCount < kParts && ue3::IsA(part, gSkinned)) frontParts[frontCount++] = part;
            } else if (owner && rearCount < kParts && r.NameIs(owner, "MEVR_RearSquadmate") &&
                       r.IsAlive(part) && ue3::IsA(part, gSkinned) &&
                       r.PathName(owner) == "BioD_Exp1Lvl2_100Carchase.TheWorld.PersistentLevel.MEVR_RearSquadmate") {
                rearParts[rearCount++] = part;
                if (r.NameIs(part,"Helmet")) {
                    if (!player::SkeletalMesh(part) && squadWorld.Live() == gWorld.Read<ue3::Object*>(controller).value_or(nullptr) &&
                        Lower(appearance).starts_with("bioh_vixen_")) {
                        if (auto* mask = squadAssets[kHelmet].Live())
                            CallOn(part, gSetSkeletalMesh, [&](ue3::Params& p) { return p.Set("NewMesh", mask); });
                    }
                    auto* mesh = player::SkeletalMesh(part);
                    log::Info("LE2 Skycar rear: mission headgear {}", mesh ? r.FullName(mesh) : "none");
                }
            }
        }
        engine::body_bounds::PadOther(engine::body_bounds::Other::SkycarPassenger, frontParts.data(), frontCount, kBoundsPad);
        engine::body_bounds::PadOther(engine::body_bounds::Other::SkycarRear, rearParts.data(), rearCount, kBoundsPad);
        log::Info("LE2 Skycar: padded {} front and {} rear passenger components", frontCount, rearCount);
        NoteWhy(g.emitter.Live() ? "mission seated loop and cinematic CarControl" : "mission seated loop");
        return true;
    }

    auto const clip = Clip();
    if (!clip) {
        NoteWhy(std::format("missing or invalid passenger clip {} (run MEVR Setup Repair)", g.clipName));
        return false;
    }
    ue3::Object* const liara = FindLiara();
    if (liara == nullptr) {
        NoteWhy("Liara's pawn is not loaded");
        return false;
    }
    if (gCarrierClass.Get() == nullptr || gSpawn.Get() == nullptr || gGetMaterial.Get() == nullptr || gSetMaterial.Get() == nullptr) {
        NoteWhy("a spawn or material function did not resolve");
        return false;
    }
    std::array<ue3::Object*, kParts> const sources{gPawnMesh.Read<ue3::Object*>(liara).value_or(nullptr),
        gHeadMesh.Read<ue3::Object*>(liara).value_or(nullptr), gHairMesh.Read<ue3::Object*>(liara).value_or(nullptr)};
    if (!ue3::IsA(sources[kBody], gSkinned)) {
        NoteWhy(std::format("{} has no body mesh", ue3::runtime::FullName(liara)));
        return false;
    }
    g.taxiMesh = ue3::Kept{taxiMesh};
    ue3::Object* const body = MakePart(kBody, controller, taxiMesh, bone, sources[kBody], nullptr);
    if (body == nullptr) {
        NoteWhy("couldn't put her body on the taxi");
        DropParts();
        return false;
    }
    std::string parts = kPartNames[kBody];
    for (Part part : {kHead, kHair}) {
        if (!ue3::IsA(sources[part], gSkinned)) continue;
        if (MakePart(part, controller, taxiMesh, bone, sources[part], body) != nullptr) parts += std::string(", ") + kPartNames[part];
    }
    ue3::Object* const asset = player::SkeletalMesh(body);
    if (!portableOnly && g.clipName == kClip) LoadCab(controller, taxiMesh, bone);
    usingSeated = seated && CinematicMenu();
    if (!engine::seat_pose::Bind(g.pose, body, asset, usingSeated ? *seated : *clip)) {
        NoteWhy(std::format("{} does not take the clip {} (no Pelvis, or an odd skeleton)", ue3::runtime::FullName(asset), g.clipName));
        DropParts();
        return false;
    }
    g.postSlot = engine::bone_pose::RegisterPostPose(&AfterPose, body);
    if (g.clipName == kClip) {
        g.pose.adjust = Tap;
        log::Info("LE2 Skycar keyboard: right arm {}, index {}", g.pose.rightArm.has_value(), g.pose.indexTip);
    }
    // Her parts' boxes are their standing reference pose's (no physics asset on a carrier): the head's sits a metre above her
    // seated head, culled when the view looks down past it (the first run, 2026-12-11: headless at 70 degrees right, 15 down).
    // Grown by 1.2 m on every side, every part covers where she sits.
    std::array<void const*, kParts> padded{};
    int count = 0;
    for (auto const& part : g.components) {
        if (ue3::Object* const component = part.Live()) padded[count++] = component;
    }
    engine::body_bounds::PadOther(engine::body_bounds::Other::SkycarPassenger, padded.data(), count, kBoundsPad);
    int mapped = 0;
    for (int track : g.pose.tracks) mapped += track >= 0 ? 1 : 0;
    ++g.made;
    NoteWhy(std::format("{} copied from {} ({}), on the taxi's Chassis at ({:.2f}, {:.2f}, {:.2f}) yaw {}, posed by {} ({} of {} bones)",
        ue3::runtime::FullName(asset), ue3::runtime::FullName(liara), parts, g.seat.x, g.seat.y, g.seat.z, g.yaw, usingSeated ? seated->name : g.clipName, mapped,
        g.pose.parents.size()));
    return true;
}

}  // namespace

bool CinematicMenu() { auto* part = g.emitter.Live();
    return part && (g.cinematic.Live() || (donorFx.Live() && gParticleTemplate.Read<ue3::Object*>(part) == donorFx.Live())); }

void ObserveSquadmate(ue3::Object* world, ue3::Object* pawn) {
    if (!world || !pawn || squadPawn.Live() == pawn) return;
    auto& r = ue3::runtime::Get();
    if (!r.PathName(world).starts_with("BioP_Exp1Lvl2.")) return;
    auto path = r.PathName(pawn);
    auto const lower = Lower(path);
    if (!lower.starts_with("bioh_") || lower.starts_with("bioh_liara") ||
        lower.find(".theworld.persistentlevel.") == std::string::npos) return;
    squadWorld = ue3::Kept{world};
    squadPawn = ue3::Kept{pawn};
    appearance = std::move(path);
    CacheAppearance(pawn);
    // Preserve the appearance through the BioH unload. Detached components owned
    // by the persistent level hold the meshes and material instances through GC.
    auto* controller = player::Controller();
    if (controller && g.wanted && Clip() && gCarrierClass.Get() && gSpawn.Get() && gGetMaterial.Get() && gSetMaterial.Get()) {
        DropSeat(pendingRear, engine::body_bounds::Other::SkycarRear);
        for (Part part : {kBody, kHead, kHair, kHelmet}) {
            auto* source = squadParts[part].Live();
            auto* asset = squadAssets[part].Live();
            if (!asset && part == kHelmet && lower.starts_with("bioh_vixen_")) asset = Breather(controller);
            if (!asset) continue;
            if (auto* held = MakePart(part, controller, nullptr, 0, source, nullptr, pendingRear, asset)) {
                squadParts[part] = ue3::Kept{held};
                squadAssets[part] = ue3::Kept{asset};
                log::Info("LE2 Skycar rear: holding {} {}", kPartNames[part], r.FullName(asset));
            }
        }
    }
    log::Info("LE2 Skycar rear: selected {}, body {}", appearance, squadAssets[kBody].Live() != nullptr);
}

bool Tick(ue3::Object* controller, ue3::Object* taxiMesh, std::uint64_t bone) {
    if (!g.wanted) {
        if (g.components[kBody]) Drop("turned off");
        return false;
    }
    if (g.taxiMesh && g.taxiMesh.Live() != taxiMesh) Drop("another taxi");
    if (g.cinematic.Live()) return true;
    ue3::Object* const body = g.components[kBody].Live();
    if (body == nullptr) {
        ULONGLONG const now = GetTickCount64();
        if (now < g.retryAt) return false;
        g.retryAt = now + 1000;
        if (!Make(controller, taxiMesh, bone)) return false;
        if (g.cinematic.Live()) return true;
    }
    if (!rear.components[kBody].Live() && GetTickCount64() >= rear.retryAt) {
        rear.retryAt = GetTickCount64() + 3000;
        MakeRear(controller, taxiMesh, bone);
    }
    gGameThread.store(GetCurrentThreadId(), std::memory_order_release);
    return true;
}

void Drop(char const* why) {
    if (g.components[kBody]) log::Info("LE2 Skycar passenger: removed ({})", why);
    DropParts();
    g.taxiMesh = ue3::Kept{};
    if (!g.cinematic.Live() && CinematicMenu())
        CallOn(g.emitter.Live(),gStopFx,[](ue3::Params&){return true;});
    usingSeated = false;
    g.cinematic = g.emitter = ue3::Kept{};
    g.retryAt = 0;
    g.why = std::string("removed (") + why + ")";
}

void AfterPose(ue3::Object* component) {
    if (component == nullptr || gGameThread.load(std::memory_order_acquire) != GetCurrentThreadId() ||
        !g.clip) {
        return;
    }
    if (component == rear.pose.body) {
        engine::seat_pose::Write(rear.pose, component, player::SkeletalMesh(component), *g.clip, GetTickCount64() * .001,
            ik::Vec3{}, "SkycarRear.pose", {rear.ankleUp, rear.ankleAhead});
        return;
    }
    if (component != g.pose.body) return;
    engine::seat_pose::Write(g.pose, component, player::SkeletalMesh(component), usingSeated ? *seated : *g.clip, GetTickCount64() * 0.001, ik::Vec3{},
        "SkycarPassenger.pose", usingSeated ? engine::seat_pose::Floor{} : engine::seat_pose::Floor{g.ankleUp, g.ankleAhead});
}

std::string Status() {
    return std::format("passenger: {}{}; keyboard {}", g.wanted ? "" : "off; ", g.why,
               CinematicMenu() ? "CarControl" : "portable") +
           (g.pose.body != nullptr ? std::format(" ({} poses written)", g.pose.frames) : std::string());
}

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "on" || verb == "off") {
        g.wanted = verb == "on";
    } else if (verb == "at") {
        ue3::Vector v{};
        if (!(words >> v.x >> v.y >> v.z)) return "usage: mevr skycarshell passenger at <x> <y> <z> (her pelvis, units on the Chassis bone)";
        g.seat = v;
    } else if (verb == "yaw") {
        std::int32_t yaw = 0;
        if (!(words >> yaw)) return "usage: mevr skycarshell passenger yaw <unreal units, 65536 a turn>";
        g.yaw = yaw;
    } else if (verb == "floor") {
        std::string value;
        words >> value;
        if (value == "off") {
            g.ankleUp = std::numeric_limits<double>::quiet_NaN();
        } else {
            try {
                g.ankleUp = std::stod(value);
            } catch (...) {
                return "usage: mevr skycarshell passenger floor <ankle height from her hip, units> | off";
            }
        }
        return Status();
    } else if (verb == "feet") {
        std::string value;
        words >> value;
        if (value == "chair") {
            g.ankleAhead = std::numeric_limits<double>::quiet_NaN();
        } else {
            try {
                g.ankleAhead = std::stod(value);
            } catch (...) {
                return "usage: mevr skycarshell passenger feet <ankle ahead of her hip, units> | chair";
            }
        }
        return Status();
    } else if (verb == "source") {
        std::string source;
        words >> source;
        if (source != "auto" && source != "portable") return "usage: mevr skycarshell passenger source auto|portable";
        portableOnly = source == "portable";
        Drop("source changed");
    } else if (verb == "clip") {
        std::string name;
        if (!(words >> name)) return "usage: mevr skycarshell passenger clip <clip name or .mevrclip.json>";
        g.clipName = name;
        g.clipTried = false;
        g.clip.reset();
    } else if (!verb.empty() && verb != "status") {
        return "usage: mevr skycarshell passenger [on|off|status|at x y z|yaw u|floor z|off|feet ahead|chair|clip <name>|source auto|portable]";
    }
    if (verb == "at" || verb == "yaw" || verb == "clip") Drop("changed");
    return Status();
}

}  // namespace mevr::game::skycar_passenger

#endif
