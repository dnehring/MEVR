// SPDX-License-Identifier: MIT
#include "game/SkycarSeat.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/HandleHold.hpp"
#include "core/ik/SeatedBody.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/FirewalkerSeat.hpp"
#include "engine/Skeleton.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"

#include <algorithm>
#include <Windows.h>
#include <cmath>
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
std::optional<cockpit_probe::Seat> gCurrent;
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

} // namespace

void Stop(bool exiting) {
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
                    std::hypot(at->x - gSeat.placed.x, at->y - gSeat.placed.y, at->z - gSeat.placed.z) < 1.0)
                    *at = gSeat.location;
                if (auto* turn = gRotation.In<ue3::Rotator>(pawn); turn && turn->pitch == gSeat.turned.pitch &&
                    turn->yaw == gSeat.turned.yaw && turn->roll == gSeat.turned.roll)
                    *turn = gSeat.rotation;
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
    const auto eye = V(frame.eye);
    Place(pawn, mesh, cabin, eye);
    const auto fromEye = [&](engine::UnrealVector local) {
        auto const off = engine::Apply(cabin, local);
        return engine::UnrealVector{eye.x + off.x, eye.y + off.y, eye.z + off.z};
    };
    cockpit_probe::Seat seat;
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
        seat.heel[side] = fromEye({ankle.x, ankle.y, ankle.z - cockpit_probe::kAnkleAboveHeelM * engine::kUnitsPerMeter});
        seat.fixedAnkle[side] = fromEye(ankle);
        seat.grip[side] = V(frame.grip[side]);
        seat.axis[side] = V(frame.tangent[side]);
        seat.holdWeight[side] = gSeat.grip[side].Step(deltaSeconds, (frame.held & (1u << side)) != 0, {.12, .15});
        seat.held[side] = seat.holdWeight[side] > 0.0;
    }
    gCurrent = seat;
}

std::optional<cockpit_probe::Seat> Current() { return gCurrent; }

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

} // namespace mevr::game::skycar_seat
#endif
