// SPDX-License-Identifier: MIT
#include "game/SkycarSeat.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/HandleHold.hpp"
#include "core/ik/SeatedBody.hpp"
#include "core/ik/TwoHand.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/FirewalkerSeat.hpp"
#include "engine/BonePose.hpp"
#include "engine/Skeleton.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <Windows.h>
#include <cmath>
#include <format>
#include <numbers>
#include <vector>

#if defined(MEVR_GAME_LE2)
namespace mevr::game::skycar_seat {
namespace {

ue3::FieldRef gDriver{"Engine.Vehicle", "Driver", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gSquad{"SFXGame.BioWorldInfo", "m_playerSquad", ue3::kEveryGame};
ue3::FieldRef gPlayer{"SFXGame.BioPlayerSquad", "m_playerPawn", ue3::kEveryGame};
ue3::FieldRef gInitialPlayer{"SFXGame.BioPlayerSquad", "m_InitialPlayerPawn", ue3::kEveryGame};
ue3::ClassRef gPlayerClass{"SFXGame.SFXPawn_Player", ue3::kEveryGame};
ue3::FieldRef gLocation{"Engine.Actor", "Location", ue3::kEveryGame};
ue3::FieldRef gRotation{"Engine.Actor", "Rotation", ue3::kEveryGame};
ue3::FieldRef gVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FieldRef gComponents{"Engine.Actor", "AllComponents", ue3::kEveryGame};
ue3::ClassRef gSkinned{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.Actor.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gHidePart{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gUpdate{"Engine.Actor.ForceUpdateComponents", ue3::kEveryGame};
ue3::FunctionRef gForcePose{"Engine.SkeletalMeshComponent.ForceSkelUpdate", ue3::kEveryGame};

struct Driver {
    ue3::Kept taxi, pawn, mesh;
    ue3::Kept bakedDriver;
    bool firewalker{}, bakedWasOwnerHidden{};
    bool submitted{};
    ue3::Vector location{}, placed{};
    ue3::Rotator rotation{}, turned{};
    bool hidden{}, shown{}, moved{};
    std::optional<ik::Vec3> hips, head;
    std::vector<ue3::Kept> hiddenParts;
    ik::handle_hold::Blend grip[2];
};
Driver gSeat;
ue3::Kept lastPlayer;
ue3::Kept searchedVehicle;
ULONGLONG nextSearch{};
std::optional<vehicle_seat::Seat> gCurrent;
char const* gReported = nullptr;

void Report(char const* reason) {
    if (gReported == reason) return;
    gReported = reason;
    log::Info("LE2 vehicle: driver pose {}", reason);
}

ue3::Object* Read(ue3::FieldRef& field, ue3::Object* object) {
    return object ? field.Read<ue3::Object*>(object).value_or(nullptr) : nullptr;
}

bool IsShepard(ue3::Object* pawn) {
    return pawn && ue3::runtime::IsAlive(pawn) && ue3::IsA(pawn, gPlayerClass);
}

ue3::Object* FindDriver(ue3::Object* taxi, bool firewalker) {
    auto* driver = Read(gDriver, taxi);
    if (IsShepard(driver)) return driver;
    auto* squad = Read(gSquad, Read(gWorldInfo, taxi));
    // The chase uses Sequence Possess. Its taxi can have an empty Vehicle.Driver slot.
    driver = Read(gPlayer, squad);
    if (IsShepard(driver)) return driver;
    driver = Read(gInitialPlayer, squad);
    if (IsShepard(driver)) return driver;
    // Firewalker's squad selection owns Shepard in the persistent map, while
    // the fitted vehicle belongs to a streamed sublevel of the same world.
    driver = lastPlayer.Live();
    auto* world = Read(gWorldInfo, taxi);
    if (IsShepard(driver) && world && Read(gWorldInfo, driver) == world) return driver;
    // Sequence Possess can replace the squad's player pointer too. The chase keeps one live
    // Shepard in the taxi's persistent level for the final hand-off.
    auto& runtime = ue3::runtime::Get();
    auto* const level = firewalker && squad ? runtime.OuterOf(squad) : runtime.OuterOf(taxi);
    ue3::Object* found = nullptr;
    for (int i = 0, count = runtime.ObjectCount(); i < count; ++i) {
        auto* candidate = runtime.ObjectAt(i);
        if (!candidate || runtime.OuterOf(candidate) != level || !IsShepard(candidate)) continue;
        if (found) return nullptr;
        found = candidate;
    }
    return found;
}

bool Hide(ue3::Object* object, ue3::FunctionRef& function, char const* field, bool hidden) {
    auto* fn = function.Get();
    if (!fn) return false;
    ue3::Params args(ue3::runtime::Get(), fn);
    return args.SetBool(field, hidden) && ue3::runtime::Call(object, fn, args);
}

ue3::FieldRef gOwnerHidden{"Engine.PrimitiveComponent", "bOwnerNoSee", ue3::kEveryGame};
ue3::FunctionRef gOwnerHide{"Engine.PrimitiveComponent.SetOwnerNoSee", ue3::kEveryGame};

ue3::Object* BakedDriver(ue3::Object* vehicle) {
    static ue3::ClassRef componentClass{"Engine.StaticMeshComponent", ue3::kEveryGame};
    static ue3::FieldRef asset{"Engine.StaticMeshComponent", "StaticMesh", ue3::kEveryGame};
    auto const components = gComponents.ElementsOf(vehicle);
    auto& runtime = ue3::runtime::Get();
    auto const matches = [&](ue3::Object* part) {
        if (!part || runtime.OuterOf(part) != vehicle || !ue3::IsA(part, componentClass)) return false;
        auto* mesh = Read(asset, part);
        return mesh && runtime.NameIs(mesh, "MEVR_HH35_HHChunk028");
    };
    if (components) for (int i = 0; i < components->count; ++i) {
        auto* part = *static_cast<ue3::Object**>(components->At(i));
        if (matches(part)) return part;
    }
    // Chassis-bone attachments may only occur in the skeletal mesh attachment list.
    for (int i = 0, n = runtime.ObjectCount(); i < n; ++i) {
        auto* part = runtime.ObjectAt(i);
        if (matches(part)) return part;
    }
    return nullptr;
}

void Refresh(ue3::Object* pawn, bool transformOnly) {
    if (auto* fn = gUpdate.Get()) {
        ue3::Params args(ue3::runtime::Get(), fn);
        if (args.SetBool("bCollisionUpdate", false) && args.SetBool("bTransformOnly", transformOnly))
            ue3::runtime::Call(pawn, fn, args);
    }
}

engine::UnrealVector V(float const (&v)[3]) { return {v[0], v[1], v[2]}; }

void Place(ue3::Object* pawn, ue3::Object* mesh, engine::Basis const& cabin, engine::UnrealVector const& eye) {
    auto* at = gLocation.In<ue3::Vector>(pawn);
    auto* turned = gRotation.In<ue3::Rotator>(pawn);
    if (!at || !turned || !gSeat.hips) return;
    auto const component = engine::skeleton::LocalToWorld(mesh);
    auto const previous = engine::ToBasis(engine::UnrealRotation{turned->pitch, turned->yaw, turned->roll});
    auto const relative = [&](ik::Vec3 p) {
        auto const w = ik::TransformPoint(component, p);
        return engine::Apply(engine::Inverse(previous), {w.x - at->x, w.y - at->y, w.z - at->z});
    };
    // The V013 cushion is 78 cm below the eye. Raise the pelvis 12 cm over the cushion.
    auto hip = gSeat.firewalker ? vr::firewalker_seat::hips : engine::UnrealVector{18, 0, -66};
    auto const pelvis = relative(*gSeat.hips);
    auto body = cabin;
    if (gSeat.head) {
        auto const head = relative(*gSeat.head);
        double const forward = head.x - pelvis.x, up = head.z - pelvis.z;
        double const radius = std::hypot(forward, up);
        if (radius > 1.0) {
            // The Mako's locked-seat recline. Keep the H-point over the cushion and the neck behind the view.
            double const behind = ik::seated_body::kHeadBoneBehindEyeM * engine::kUnitsPerMeter;
            double const pitch = std::atan2(forward, up) + std::asin(std::clamp((hip.x + behind) / radius, -1.0, 1.0));
            int const uu = static_cast<int>(std::lround(std::clamp(pitch, 0.0, std::numbers::pi / 6.0) * 32768.0 / std::numbers::pi));
            auto const recline = engine::ToBasis(engine::UnrealRotation{uu, 0, 0});
            auto const neck = engine::Apply(recline, {forward, head.y - pelvis.y, up});
            hip.x = ik::seated_body::SlideBack(hip.x, 0.0, neck.x, behind,
                ik::seated_body::kSlideBackM * engine::kUnitsPerMeter);
            body = engine::Compose(cabin, recline);
        }
    }
    auto const target = engine::Apply(cabin, hip);
    auto const offset = engine::Apply(body, pelvis);
    auto const turn = engine::BasisRotation(body);
    *at = {static_cast<float>(eye.x + target.x - offset.x), static_cast<float>(eye.y + target.y - offset.y),
           static_cast<float>(eye.z + target.z - offset.z)};
    *turned = {turn.pitch, turn.yaw, turn.roll};
    write_journal::Wrote("Skycar.driverLocation", at, sizeof(*at));
    write_journal::Wrote("Skycar.driverRotation", turned, sizeof(*turned));
    gSeat.placed = *at;
    gSeat.turned = *turned;
    gSeat.moved = true;
    Refresh(pawn, true);
}


ue3::FunctionRef gCameraUpdate{"Engine.Camera.UpdateCamera", ue3::kEveryGame};
vr::skycar_seat::ReadFrame lateRead{};
bool cameraRegistered{};
bool cameraFresh{};

// Move the already posed body as a single rigid transform after physics.
// No second IK tick or speculative integration of this frame's velocity.
void AlignDriver(ue3::Object*, ue3::Function*, void*, void*) {
    if (!lateRead || !gCurrent || gSeat.firewalker || !gSeat.moved) return;
    auto* taxi = gSeat.taxi.Live();
    auto* pawn = gSeat.pawn.Live();
    auto* mesh = gSeat.mesh.Live();
    vr::skycar_seat::Frame frame{};
    if (!taxi || !pawn || !mesh || !lateRead(&frame) || frame.taxi != reinterpret_cast<std::uintptr_t>(taxi)) return;
    auto eye = V(frame.eye);
    auto const prior = gCurrent->eye;
    double const distance = std::hypot(eye.x-prior.x, eye.y-prior.y, eye.z-prior.z);
    if (!std::isfinite(distance) || distance > 2000.) return;
    cameraFresh = true;
    static ULONGLONG report{};
    if (auto now = GetTickCount64(); now >= report) {
        report = now + 3000;
        log::Info("LE2 Skycar: camera seat correction {:.1f} cm", distance);
    }
    if (distance < .01) return;
    engine::Basis const cabin{V(frame.axes[0]), V(frame.axes[1]), V(frame.axes[2])};
    Place(pawn, mesh, cabin, eye);
}

} // namespace

void Stop(bool exiting) {
    lateRead = nullptr;
    cameraFresh = false;
    gCurrent.reset();
    if (!exiting) {
        if (gSeat.shown) {
            if (auto* baked = gSeat.bakedDriver.Live()) Hide(baked, gOwnerHide, "bNewOwnerNoSee", gSeat.bakedWasOwnerHidden);
        }
        if (auto* pawn = gSeat.pawn.Live()) {
            for (auto const& part : gSeat.hiddenParts) {
                if (auto* component = part.Live()) Hide(component, gHidePart, "NewHidden", false);
            }
            // The mission may have already put Shepard somewhere else on a cut or retry.
            if (gSeat.moved) {
                if (auto* at = gLocation.In<ue3::Vector>(pawn); at &&
                    std::hypot(at->x - gSeat.placed.x, at->y - gSeat.placed.y, at->z - gSeat.placed.z) < 1.0) {
                    *at = gSeat.location;
                    write_journal::Wrote("Skycar.driverLocation(restore)", at, sizeof(*at));
                }
                if (auto* turn = gRotation.In<ue3::Rotator>(pawn); turn && turn->pitch == gSeat.turned.pitch &&
                    turn->yaw == gSeat.turned.yaw && turn->roll == gSeat.turned.roll) {
                    *turn = gSeat.rotation;
                    write_journal::Wrote("Skycar.driverRotation(restore)", turn, sizeof(*turn));
                }
            }
            if (gSeat.shown && player::Pawn(player::Controller()) != pawn) Hide(pawn, gSetHidden, "bNewHidden", gSeat.hidden);
            Refresh(pawn, false);
            log::Info("LE2 {}: restored Shepard after the seated pose", gSeat.firewalker ? "Hammerhead" : "Skycar");
        }
    }
    gSeat = {};
}

void Tick(float deltaSeconds, vr::skycar_seat::ReadFrame read, bool poseEnabled) {
    vr::skycar_seat::Frame frame{};
    gSeat.submitted = false;
    auto const controllers = vr::controllers::Latest();
    auto* pc = player::Controller();
    auto* taxi = player::GameMode(pc) == 4 ? player::Pawn(pc) : nullptr;
    auto const vehicleClass = taxi ? ue3::runtime::Get().NameText(ue3::runtime::Get().ClassOf(taxi)) : std::string{};
    bool const firewalker = vehicleClass == "SFXVehicleHover_Content_DLC_00_Shared";
    if (!firewalker && vehicleClass != "SFXVehicleHover_TaxiCab") {
        auto* pawn = player::Pawn(pc);
        if (pawn != lastPlayer.Raw() && IsShepard(pawn)) lastPlayer = ue3::Kept(pawn);
        gReported = nullptr;
        return Stop();
    }
    if (!poseEnabled || !controllers.active || (!controllers.left.gripValid && !controllers.right.gripValid)) return Stop();
    if (!read || !read(&frame) || reinterpret_cast<std::uintptr_t>(taxi) != frame.taxi) {
        Report(read ? "waiting for the fitted cabin" : "waiting for the matching host");
        return Stop();
    }
    auto* pawn = gSeat.taxi.Live() == taxi ? gSeat.pawn.Live() : nullptr;
    if (!pawn) {
        auto const now = GetTickCount64();
        if (searchedVehicle.Live() == taxi && now < nextSearch) return Stop();
        searchedVehicle = ue3::Kept(taxi);
        nextSearch = now + 500;
        pawn = FindDriver(taxi, firewalker);
    }
    auto* mesh = player::Mesh(pawn);
    if (!mesh || !player::SkeletalMesh(mesh)) {
        Report(pawn ? "waiting for Shepard's equipped body" : "waiting for the persistent Shepard pawn");
        return Stop();
    }
    if (gSeat.pawn.Live() != pawn || gSeat.mesh.Live() != mesh || gSeat.taxi.Live() != taxi) {
        Stop();
        auto const at = gLocation.Read<ue3::Vector>(pawn);
        auto const turn = gRotation.Read<ue3::Rotator>(pawn);
        auto const hidden = gHidden.ReadBool(pawn);
        if (!at || !turn || !hidden || !gUpdate.Get() || !gSetHidden.Get() || !gHidePart.Get() || !gForcePose.Get()) {
            Report("could not resolve Shepard's placement and visibility");
            return;
        }
        gSeat.taxi = ue3::Kept(taxi);
        gSeat.pawn = ue3::Kept(pawn);
        gSeat.mesh = ue3::Kept(mesh);
        gSeat.location = *at;
        gSeat.rotation = *turn;
        gSeat.hidden = *hidden;
        gSeat.firewalker = firewalker;
        if (firewalker) {
            auto* baked = BakedDriver(taxi);
            auto hiddenFromOwner = baked ? gOwnerHidden.ReadBool(baked) : std::nullopt;
            if (!hiddenFromOwner || !gOwnerHide.Get()) {
                Report("waiting for the Hammerhead driver mesh");
                return Stop();
            }
            gSeat.bakedDriver = ue3::Kept(baked);
            gSeat.bakedWasOwnerHidden = *hiddenFromOwner;
        }
        // Face, hair, eyes and headgear can all be separate skinned attachments on Shepard.
        if (auto const components = gComponents.ElementsOf(pawn)) {
            for (int i = 0; i < components->count; ++i) {
                auto* component = *static_cast<ue3::Object**>(components->At(i));
                if (!component || component == mesh || !ue3::IsA(component, gSkinned)) continue;
                if (!gHiddenGame.ReadBool(component).value_or(true) && Hide(component, gHidePart, "NewHidden", true))
                    gSeat.hiddenParts.emplace_back(component);
            }
        }
        log::Info("LE2 {}: preparing Shepard's seated VRIK on {}", firewalker ? "Hammerhead" : "Skycar", ue3::runtime::FullName(pawn));
        gReported = nullptr;
    }
    engine::Basis const cabin{V(frame.axes[0]), V(frame.axes[1]), V(frame.axes[2])};
    if (!firewalker && !cameraRegistered) {
        if (auto* fn = gCameraUpdate.Get()) {
            engine::process_event::AddPostHandler(fn, &AlignDriver);
            cameraRegistered = true;
        }
    }
    lateRead = firewalker ? nullptr : read;
    bool const useLead = firewalker || !cameraFresh;
    cameraFresh = false;
    // Keep the previous prediction for Hammerhead and missing camera callbacks.
    static const int leadPercent = vr::settings_file::Int(L"Experimental", L"SkycarSeatLead", 100, engine::SettingsFile().c_str());
    auto eye = V(frame.eye);
    engine::UnrealVector ahead{};
    if (auto const velocity = gVelocity.Read<ue3::Vector>(taxi); useLead && velocity && deltaSeconds > 0.f && deltaSeconds < .1f) {
        double const lead = deltaSeconds * leadPercent / 100.0;
        ahead = {velocity->x * lead, velocity->y * lead, velocity->z * lead};
        eye.x += ahead.x;
        eye.y += ahead.y;
        eye.z += ahead.z;
        static ULONGLONG nextLog{};
        if (auto const now = GetTickCount64(); now >= nextLog) {
            nextLog = now + 5000;
            log::Info("LE2 {}: seat lead {:.1f} cm at {:.1f} m/s ({}% of a {:.1f} ms frame)", firewalker ? "Hammerhead" : "Skycar",
                std::hypot(velocity->x, velocity->y, velocity->z) * lead, std::hypot(velocity->x, velocity->y, velocity->z) / 100.0,
                leadPercent, deltaSeconds * 1000.f);
        }
    }
    Place(pawn, mesh, cabin, eye);
    const auto fromEye = [&](engine::UnrealVector local) {
        auto const off = engine::Apply(cabin, local);
        return engine::UnrealVector{eye.x + off.x, eye.y + off.y, eye.z + off.z};
    };
    vehicle_seat::Seat seat;
    seat.driver = pawn;
    seat.mesh = mesh;
    seat.eye = eye;
    seat.haveAxes = true;
    seat.skycar = true;
    seat.vehicleName = firewalker ? "Hammerhead" : "Skycar";
    seat.tracking = frame.tracking;
    if (!firewalker) seat.wheelForward = cabin.forward;
    for (int side : {0, 1}) {
        double const right = side == 0 ? -12.0 : 12.0;
        auto const ankle = firewalker ? vr::firewalker_seat::ankles[side] : engine::UnrealVector{74, right, -87};
        seat.knee[side] = fromEye(firewalker ? vr::firewalker_seat::knees[side] : engine::UnrealVector{55, right, -58});
        seat.heel[side] = fromEye({ankle.x, ankle.y, ankle.z - vehicle_seat::kAnkleAboveHeelM * engine::kUnitsPerMeter});
        seat.fixedAnkle[side] = fromEye(ankle);
        auto const grip = V(frame.grip[side]);
        seat.grip[side] = {grip.x + ahead.x, grip.y + ahead.y, grip.z + ahead.z};
        seat.axis[side] = V(frame.tangent[side]);
        seat.holdWeight[side] = gSeat.grip[side].Step(deltaSeconds, (frame.held & (1u << side)) != 0, {.12, .15});
        seat.held[side] = seat.holdWeight[side] > 0.0;
    }
    gCurrent = seat;
}

std::optional<vehicle_seat::Seat> Current() { return gCurrent; }

void NotePose(ue3::Object* mesh, ik::Vec3 hips, std::optional<ik::Vec3> head) {
    if (mesh != gSeat.mesh.Live()) return;
    gSeat.submitted = true;
    gSeat.hips = hips;
    gSeat.head = head;
}

void Animate() {
    auto* mesh = gSeat.mesh.Live();
    auto* fn = gForcePose.Get();
    if (!gCurrent || !mesh || !fn) return;
    if (gSeat.shown && !gSeat.submitted) return Stop();
    // The chase parks Shepard when it possesses the taxi. Its parked pawn can skip native pose ticks.
    ue3::Params args(ue3::runtime::Get(), fn);
    if (!ue3::runtime::Call(mesh, fn, args)) return;
    if (gSeat.moved && gSeat.submitted && !gSeat.shown) {
        auto* pawn = gSeat.pawn.Live();
        auto* baked = gSeat.bakedDriver.Live();
        if (gSeat.firewalker && (!baked || !Hide(baked, gOwnerHide, "bNewOwnerNoSee", true))) return;
        if (pawn && Hide(pawn, gSetHidden, "bNewHidden", false)) {
            gSeat.shown = true;
            Refresh(pawn, false);
            log::Info("LE2 {}: Shepard seated in the driver's cabin", gSeat.firewalker ? "Hammerhead" : "Skycar");
        } else if (baked) {
            Hide(baked, gOwnerHide, "bNewOwnerNoSee", gSeat.bakedWasOwnerHidden);
        }
    }
}

namespace {

constexpr auto kChaseLevel = "BioD_Exp1Lvl2_100Carchase.TheWorld.PersistentLevel.";
ue3::FieldRef gConversation{"SFXGame.BioWorldInfo", "m_oCurrentConversation", ue3::kEveryGame};
ue3::ClassRef gConversationClass{"SFXGame.BioConversation", ue3::kEveryGame};
ue3::FieldRef gSpeaker{"SFXGame.BioConversation", "m_pSpeaker", ue3::kEveryGame};
ue3::FieldRef gOwner{"SFXGame.BioConversation", "m_pConversationOwner", ue3::kEveryGame};
ue3::FieldRef gFaceLine{"SFXGame.BioConversation", "m_sCurrentFaceFXAnim", ue3::kEveryGame};
ue3::FieldRef gFaceSet{"SFXGame.BioConversation", "FaceFXSet", ue3::kEveryGame};
ue3::FieldRef gVoiceTime{"SFXGame.BioConversation", "m_fRemainingVOLength", ue3::kEveryGame};
ue3::FieldRef gSound{"SFXGame.BioConversation", "m_pCurrentSound", ue3::kEveryGame};
ue3::FieldRef gAnimations{"Engine.SkeletalMeshComponent", "Animations", ue3::kEveryGame};
ue3::FieldRef gPoseWeight{"Engine.AnimNodeBlend", "Child2Weight", ue3::kEveryGame};
ue3::FieldRef gTapTime{"Engine.AnimNodeSequence", "CurrentTime", ue3::kEveryGame};
ue3::FieldRef gVariableLinks{"Engine.SequenceOp", "VariableLinks", ue3::kEveryGame};
ue3::FieldRef gLinkName{gVariableLinks, "LinkDesc"};
ue3::FieldRef gLinkedVariables{gVariableLinks, "LinkedVariables"};
ue3::FieldRef gObjectValue{"Engine.SeqVar_Object", "ObjValue", ue3::kEveryGame};
ue3::FieldRef gPawnHead{"SFXGame.BioPawn", "HeadMesh", ue3::kEveryGame};
ue3::FieldRef gUpdateOffscreen{"Engine.SkeletalMeshComponent", "bUpdateSkelWhenNotRendered", ue3::kEveryGame};
ue3::FieldRef gBase{"Engine.Actor", "Base", ue3::kEveryGame};
ue3::FunctionRef gIsFacePlaying{"Engine.SkeletalMeshComponent.IsPlayingFaceFXAnim", ue3::kEveryGame};

enum class PassengerMode { Stock, Loop, Pawn };
std::optional<PassengerMode> gPassengerOverride;
bool gInspectPassenger{};

PassengerMode PassengerSetting() {
    static const auto mode = vr::settings_file::Int(L"Experimental", L"SkycarLiaraLipSync", 0,
        engine::SettingsFile().c_str()) ? PassengerMode::Pawn : PassengerMode::Stock;
    return gPassengerOverride.value_or(mode);
}
struct Passenger {
    ue3::Kept taxi, actor, observer, body, tapLoop;
    ue3::Kept savedDialogue, chaseStart, nativeOwnerVar, savedOwnerVar;
    float scanIn{};
    std::wstring attempted;
    struct FaceBone { int index, parent; std::uint64_t key; ik::Transform local; bool jaw; };
    ue3::Kept faceSource;
    std::vector<FaceBone> faceBones;
    bool restoreOffscreen{};
    float faceWeight{};
    double faceAngle{};
    double jawAngle{};
    unsigned faceWrites{};
};
Passenger gPassenger;
std::atomic<DWORD> gPassengerThread{};

std::string Describe(ue3::Object* object) {
    return object ? ue3::runtime::Get().FullName(object) : "none";
}

void FindPassenger(ue3::Object* taxi) {
    auto& r = ue3::runtime::Get();
    static const auto passenger = std::string(kChaseLevel) + "MEVR_LiaraPassenger";
    static const auto observer = std::string(kChaseLevel) + "MEVR_LiaraCueObserver";
    static const auto chaseStart = std::string(kChaseLevel) +
        "Main_Sequence.Spectre_Car.Dialog.BioSeqAct_StartConversation_0";
    static const auto nativeOwnerVar = std::string(kChaseLevel) +
        "Main_Sequence.Spectre_Car.End_Mission.ANIMCUTSCENE_EXP_Part01_CarCrashPt1.SeqVar_Object_1";
    for (int i = 0, count = r.ObjectCount(); i < count; ++i) {
        auto* obj = r.ObjectAt(i);
        if (!obj) continue;
        if (r.NameIs(obj, "MEVR_LiaraPassenger") && Describe(obj) == "SkeletalMeshActor " + passenger &&
            Read(gBase, obj) == taxi) gPassenger.actor = ue3::Kept(obj);
        if (r.NameIs(obj, "MEVR_LiaraCueObserver") && Describe(obj) == "MEVRSkycarLiaraCues " + observer)
            gPassenger.observer = ue3::Kept(obj);
        if (r.NameIs(obj, "BioSeqAct_StartConversation_0") && Describe(obj) == "BioSeqAct_StartConversation " + chaseStart)
            gPassenger.chaseStart = ue3::Kept(obj);
        if (r.NameIs(obj, "SeqVar_Object_1") && Describe(obj) == "SeqVar_Object " + nativeOwnerVar)
            gPassenger.nativeOwnerVar = ue3::Kept(obj);
    }
    auto* actor = gPassenger.actor.Live();
    if (!actor) return;
    for (int i = 0, count = r.ObjectCount(); i < count; ++i) {
        auto* obj = r.ObjectAt(i);
        if (!obj || r.OuterOf(obj) != actor || !ue3::IsA(obj, gSkinned)) continue;
        if (r.NameIs(obj, "Body")) gPassenger.body = ue3::Kept(obj);
    }
    auto* body = gPassenger.body.Live();
    for (int i = 0, count = r.ObjectCount(); body && i < count; ++i) {
        auto* obj = r.ObjectAt(i);
        if (obj && r.OuterOf(obj) == body && r.NameIs(obj, "SeatedLoop")) {
            gPassenger.tapLoop = ue3::Kept(obj);
            break;
        }
    }
}

void ContinueTapLoop(bool live) {
    auto& r = ue3::runtime::Get();
    auto* observer = gPassenger.observer.Live();
    if (!observer) return;
    auto const field = r.PropertyOf(r.ClassOf(observer), "ChaseDialogue");
    if (!field || field->kind != ue3::Kind::Object) return;
    auto** slot = reinterpret_cast<ue3::Object**>(reinterpret_cast<std::byte*>(observer) + field->offset);
    if (live && *slot) {
        gPassenger.savedDialogue = ue3::Kept(*slot);
        *slot = nullptr;
    } else if (!live && !*slot && gPassenger.savedDialogue.Live()) {
        *slot = gPassenger.savedDialogue.Live();
        gPassenger.savedDialogue = {};
    } else {
        return;
    }
    write_journal::Wrote("Skycar.LiaraCueObserver.ChaseDialogue", slot, sizeof(*slot));
}

bool FacePlaying(ue3::Object* mesh) {
    auto* fn = gIsFacePlaying.Get();
    if (!mesh || !fn) return false;
    ue3::Params args(ue3::runtime::Get(), fn);
    return ue3::runtime::Call(mesh, fn, args) && args.ReturnBool().value_or(false);
}

bool BindNativeOwner(bool enabled) {
    auto* donor = gPassenger.nativeOwnerVar.Live();
    auto* actor = Read(gObjectValue, donor);
    auto& r = ue3::runtime::Get();
    if (!donor || (enabled && (!actor || !r.NameIs(actor, "SFXPawn_Liara_0")))) return false;
    auto const links = gVariableLinks.ElementsOf(gPassenger.chaseStart.Live(), 32);
    if (!links) return false;
    for (int i = 0; i < links->count; ++i) {
        auto* link = links->At(i);
        auto const name = gLinkName.Read<ue3::FString>(link);
        if (!name || name->count != 6 || !name->data || std::wstring_view(name->data, 5) != L"Owner") continue;
        auto const variables = gLinkedVariables.ElementsOf(link, 1);
        if (!variables || variables->count != 1 ||
            variables->stride != static_cast<int>(sizeof(ue3::Object*))) return false;
        auto** slot = static_cast<ue3::Object**>(variables->At(0));
        if (enabled && *slot == donor) return true;
        if (enabled && *slot && r.NameIs(*slot, "BioSeqVar_ObjectFindByTag_0")) {
            gPassenger.savedOwnerVar = ue3::Kept(*slot);
            *slot = donor;
        } else if (!enabled && *slot == donor && gPassenger.savedOwnerVar.Live()) {
            *slot = gPassenger.savedOwnerVar.Live();
            gPassenger.savedOwnerVar = {};
        } else {
            return false;
        }
        write_journal::Wrote("Skycar.LiaraConversationOwner", slot, sizeof(*slot));
        return true;
    }
    return false;
}

int gPassengerPostSlot = -1;
std::atomic<bool> gPassengerFaceBroken{false};

void SyncPassengerPostSlot(ue3::Object const* mesh) {
    if (mesh == nullptr) {
        if (gPassengerPostSlot >= 0) engine::bone_pose::SetPostPoseMesh(gPassengerPostSlot, nullptr);
        return;
    }
    if (gPassengerPostSlot < 0) {
        gPassengerPostSlot = engine::bone_pose::RegisterPostPose(&AfterPassengerPose, mesh);
    } else {
        engine::bone_pose::SetPostPoseMesh(gPassengerPostSlot, mesh);
    }
}

void EndFaceRelay() {
    SyncPassengerPostSlot(nullptr);
    if (gPassenger.restoreOffscreen) {
        if (auto* source = gPassenger.faceSource.Live()) gUpdateOffscreen.WriteBool(source, false);
    }
    gPassenger.faceSource = {};
    gPassenger.faceBones.clear();
    gPassenger.restoreOffscreen = false;
    gPassenger.faceWeight = 0.f;
}

bool SampleNativeFace(ue3::Object* active, float dt) {
    auto* pawn = Read(gObjectValue, gPassenger.nativeOwnerVar.Live());
    auto* source = pawn ? player::Mesh(pawn) : nullptr;
    auto* target = gPassenger.body.Live();
    if (!source || !target ||
        player::SkeletalMesh(source) != player::SkeletalMesh(target)) {
        EndFaceRelay();
        return false;
    }
    if (source != gPassenger.faceSource.Live()) {
        EndFaceRelay();
        auto const skeleton = engine::skeleton::ReadRefSkeleton(source);
        if (!skeleton) return false;
        auto const base = std::find(skeleton->names.begin(), skeleton->names.end(), "headBase");
        if (base == skeleton->names.end()) return false;
        auto const index = static_cast<int>(base - skeleton->names.begin());
        for (int i = index + 1, count = static_cast<int>(skeleton->parents.size()); i < count; ++i) {
            auto const parent = skeleton->parents[i];
            if (parent < index || parent >= i) continue;
            int root = parent;
            while (root > index && skeleton->parents[root] < root) root = skeleton->parents[root];
            if (root == index) gPassenger.faceBones.push_back({i, parent, skeleton->keys[i], skeleton->local[i],
                skeleton->names[i] == "jawBone"});
        }
        gPassenger.faceSource = ue3::Kept(source);
        gPassenger.restoreOffscreen = !gUpdateOffscreen.ReadBool(source).value_or(true) &&
            gUpdateOffscreen.WriteBool(source, true);
    }
    bool const voiced = Read(gSpeaker, active) == pawn && FacePlaying(source);
    float const blendStep = std::clamp(dt, 0.f, .1f) / (voiced ? .045f : .10f);
    gPassenger.faceWeight = std::clamp(gPassenger.faceWeight + (voiced ? blendStep : -blendStep), 0.f, 1.f);
    if (!voiced || gPassenger.faceBones.empty()) return gPassenger.faceWeight > 0.f;
    using namespace engine::skeleton;
    auto const pose = SpaceBases(source);
    if (static_cast<std::size_t>(gPassenger.faceBones.back().index) >= pose.size()) return false;
    for (auto& bone : gPassenger.faceBones) {
        if (pose[bone.index].scale <= 0.f || pose[bone.parent].scale <= 0.f) continue;
        auto const local = ik::Relative(ToTransform(pose[bone.index]), ToTransform(pose[bone.parent]));
        if (std::isfinite(local.translation.x) && std::isfinite(local.translation.y) && std::isfinite(local.translation.z))
            bone.local = local;
    }
    return true;
}

} // namespace

void ResetPassenger(bool exiting) {
    if (gPassengerPostSlot >= 0) {
        engine::bone_pose::UnregisterPostPose(gPassengerPostSlot);
        gPassengerPostSlot = -1;
    }
    if (!exiting) {
        ContinueTapLoop(false);
        if (gPassenger.savedOwnerVar.Raw()) BindNativeOwner(false);
        EndFaceRelay();
    }
    gPassengerThread.store(0, std::memory_order_release);
    gPassengerFaceBroken.store(false, std::memory_order_release);
    gPassenger = {};
}

bool TickPassenger(float deltaSeconds) {
    auto const mode = PassengerSetting();
    if (!gInspectPassenger && mode == PassengerMode::Stock) return false;
    auto* taxi = player::Pawn(player::Controller());
    auto& r = ue3::runtime::Get();
    if (!taxi || !r.IsAlive(taxi) || !r.NameIs(r.ClassOf(taxi), "SFXVehicleHover_TaxiCab")) {
        if (gPassenger.taxi.Raw()) ResetPassenger(false);
        return false;
    }
    if (taxi != gPassenger.taxi.Live()) {
        ResetPassenger(false);
        gPassenger.taxi = ue3::Kept(taxi);
    }
    gPassenger.scanIn -= deltaSeconds;
    if ((!gPassenger.actor.Live() || !gPassenger.observer.Live()) && gPassenger.scanIn <= 0.f) {
        FindPassenger(taxi);
        gPassenger.scanIn = .25f;
    }
    auto* actor = gPassenger.actor.Live();
    if (!actor || gHidden.ReadBool(actor).value_or(true) || Read(gBase, actor) != taxi) {
        ContinueTapLoop(false);
        if (gPassenger.savedOwnerVar.Raw()) BindNativeOwner(false);
        EndFaceRelay();
        return false;
    }
    ContinueTapLoop(mode != PassengerMode::Stock);

    auto* active = Read(gConversation, Read(gWorldInfo, taxi));
    if (!active || !ue3::IsA(active, gConversationClass) || !r.NameIs(active, "twrli2_liaracar_a_dlg"))
        active = nullptr;
    if (mode == PassengerMode::Pawn && !gPassenger.savedOwnerVar.Raw()) BindNativeOwner(true);
    auto* owner = Read(gOwner, active);
    auto* speaker = Read(gSpeaker, active);
    auto* set = Read(gFaceSet, active);
    float const voiceLeft = gVoiceTime.Read<float>(active).value_or(0.f);
    auto const line = gFaceLine.Read<ue3::FString>(active);
    std::wstring_view key;
    if (line && line->data && line->count > 1 && line->count <= 80 &&
        (voiceLeft > 0.f || Read(gSound, active))) key = {line->data, static_cast<std::size_t>(line->count - 1)};
    if (key != gPassenger.attempted) {
        gPassenger.attempted = key;
        auto const label = ini::Utf8(std::filesystem::path(key));
        if (gInspectPassenger)
            log::Info("LE2 Skycar Liara: line={} owner={} speaker={} set={}", label, Describe(owner),
                Describe(speaker), Describe(set));
    }
    bool const relay = mode == PassengerMode::Pawn && SampleNativeFace(active, deltaSeconds);
    gPassengerThread.store(relay ? GetCurrentThreadId() : 0, std::memory_order_release);
    SyncPassengerPostSlot(relay ? gPassenger.body.Live() : nullptr);
    return relay;
}

namespace {
bool ApplyPassengerFaceGuarded(ue3::Object* mesh, Passenger::FaceBone const* bones, std::size_t boneCount, float weight,
    double* outFaceAngle, double* outJawAngle) {
    using namespace engine::skeleton;
    __try {
        auto const pose = SpaceBases(mesh);
        if (boneCount == 0 || boneCount > 128) return false;
        RefBonesView const refBones = ReadRefBonesView(mesh);
        if (!refBones.Valid()) return false;
        ik::Transform nativeLocals[128];
        int lowest = static_cast<int>(pose.size());
        int highest = -1;
        // Read locals before moving any parent in component space.
        for (std::size_t i = 0; i < boneCount; ++i) {
            auto const& bone = bones[i];
            if (bone.index < 0 || bone.parent < 0 ||
                static_cast<std::size_t>(bone.index) >= pose.size() ||
                static_cast<std::size_t>(bone.parent) >= pose.size() ||
                refBones.Key(bone.index) != bone.key ||
                pose[bone.index].scale <= 0.f || pose[bone.parent].scale <= 0.f) {
                return false;
            }
            nativeLocals[i] = ik::Relative(ToTransform(pose[bone.index]), ToTransform(pose[bone.parent]));
        }
        double faceAngle = 0.0;
        double jawAngle = 0.0;
        for (std::size_t i = 0; i < boneCount; ++i) {
            auto const& bone = bones[i];
            auto const& original = nativeLocals[i];
            auto const offset = bone.local.translation - original.translation;
            auto const rotation = ik::Slerp(original.rotation, bone.local.rotation, weight);
            auto const translation = original.translation + offset * weight;
            double const angle = ik::AngleBetween(original.rotation, rotation);
            faceAngle = (std::max)(faceAngle, angle);
            if (bone.jaw) jawAngle = angle;
            pose[bone.index] = ToAtom(ik::Compose({rotation, translation, original.scale}, ToTransform(pose[bone.parent])));
            lowest = (std::min)(lowest, bone.index);
            highest = (std::max)(highest, bone.index);
        }
        if (highest >= lowest) {
            write_journal::Wrote("Skycar.passengerFace", &pose[static_cast<std::size_t>(lowest)],
                static_cast<std::size_t>(highest - lowest + 1) * sizeof(BoneAtom));
        }
        *outFaceAngle = faceAngle;
        *outJawAngle = jawAngle;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gPassengerFaceBroken.store(true, std::memory_order_release);
        return false;
    }
}
} // namespace

void AfterPassengerPose(ue3::Object* mesh) {
    if (gPassengerFaceBroken.load(std::memory_order_acquire) ||
        gPassengerThread.load(std::memory_order_acquire) != GetCurrentThreadId() ||
        mesh != gPassenger.body.Raw() || gPassenger.faceBones.empty()) return;
    double faceAngle = 0.0;
    double jawAngle = 0.0;
    if (ApplyPassengerFaceGuarded(mesh, gPassenger.faceBones.data(), gPassenger.faceBones.size(), gPassenger.faceWeight,
            &faceAngle, &jawAngle)) {
        gPassenger.faceAngle = faceAngle;
        gPassenger.jawAngle = jawAngle;
        ++gPassenger.faceWrites;
    }
}

std::string PassengerCommand(std::string_view mode) {
    if (mode == "stock" || mode == "loop" || mode == "pawn" || mode == "auto") {
        gInspectPassenger = true;
        if (mode == "pawn" && (!gPassenger.actor.Live() || !BindNativeOwner(true)))
            return "Skycar Liara: the fitted taxi or live chase Owner link is unavailable";
        if (mode != "pawn") {
            if (gPassenger.savedOwnerVar.Raw()) BindNativeOwner(false);
            EndFaceRelay();
        }
        gPassenger.attempted.clear();
        gPassenger.faceAngle = gPassenger.jawAngle = 0.0;
        gPassenger.faceWrites = 0;
        if (mode == "pawn") gPassengerOverride = PassengerMode::Pawn;
        else if (mode == "loop") gPassengerOverride = PassengerMode::Loop;
        else if (mode == "stock") gPassengerOverride = PassengerMode::Stock;
        else {
            ContinueTapLoop(false);
            gPassengerOverride.reset();
            gInspectPassenger = false;
        }
        return std::format("Skycar Liara mode={}", mode);
    }
    if (mode.empty() || mode == "status") {
        gInspectPassenger = true;
        auto* taxi = gPassenger.taxi.Live();
        if (!taxi || !gPassenger.actor.Live()) return "Skycar Liara: waiting for the fitted taxi";
        auto* active = Read(gConversation, Read(gWorldInfo, taxi));
        auto* pose = Read(gAnimations, gPassenger.body.Live());
        auto* nativePawn = Read(gObjectValue, gPassenger.nativeOwnerVar.Live());
        return std::format("Skycar Liara: taxi={} line={} remaining={:.3f} owner={} speaker={} set={} nativePlaying={} tapTime={:.3f} cueWeight={:.3f} faceWrites={} faceAngle={:.4f} jawAngle={:.4f}",
            Describe(taxi), ini::Utf8(std::filesystem::path(gPassenger.attempted)),
            gVoiceTime.Read<float>(active).value_or(0.f), Describe(Read(gOwner, active)), Describe(Read(gSpeaker, active)),
            Describe(Read(gFaceSet, active)),
            FacePlaying(nativePawn ? player::Mesh(nativePawn) : nullptr) || FacePlaying(Read(gPawnHead, nativePawn)),
            gTapTime.Read<float>(gPassenger.tapLoop.Live()).value_or(-1.f), gPoseWeight.Read<float>(pose).value_or(-1.f),
            gPassenger.faceWrites, gPassenger.faceAngle, gPassenger.jawAngle);
    }
    return "usage: mevr skycarliara [status|stock|loop|pawn|auto]";
}

} // namespace mevr::game::skycar_seat
#endif
