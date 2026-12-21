// SPDX-License-Identifier: MIT
#include "game/Le3Traversal.hpp"
#include "game/TraversalClimb.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/GameAdapter.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/CallFunction.hpp"
#include "engine/Engine.hpp"
#include "engine/ProcessEvent.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#if defined(MEVR_GAME_LE3)
#include "core/vr/Controllers.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/OneCallWrites.hpp"
#include "game/WorldTrace.hpp"
#include <algorithm>
#include <array>
#include <vector>
#endif
#include <Windows.h>
#include <cmath>
#include <cstring>
#include <format>
#include <sstream>

namespace mevr::game::traversal::le3 {
namespace {
namespace tv = vr::traversal;
// The staged requests (and with them the double A): kDoubleTapByDefault (game/Le3Traversal.hpp), the default's one switch.
bool gStarted = false, gRequests = kDoubleTapByDefault;
std::string gNote = "LE3 traversal off";
tv::ActionLifecycle gLife;
tv::MoveRecord gRecord;
tv::PressTracker gPresses;
bool gEvadeDown = true;
bool gRecovered = false;
Link gLink;
std::string gTarget;
std::string gRequested;
std::string gActionName;
std::int32_t gActionId = 0;
double gRecoveredAt = 0;
std::optional<double> gCameraYawStart;
double gCameraYawDelta = 0;
tv::Settings gSettings;
tv::LevelView gLevel;
tv::AuthoredYaw gYaw;
std::optional<tv::Pose> gRawPose;
double gViewCameraAt = 0, gViewEndedAt = 0;
bool gViewWasOwned = false;
std::uint64_t gViewGeneration = 0, gViewWrites = 0;
bool gViewAccepted = false;
#if defined(MEVR_GAME_LE3)
ue3::ClassRef gModeClass{"SFXGame.SFXGameModeDefault", ue3::kEveryGame};
ue3::ClassRef gInputClass{"SFXGame.BioPlayerInput", ue3::kEveryGame};
ue3::ClassRef gWeaponClass{"SFXGame.SFXWeapon", ue3::kEveryGame};
ue3::ClassRef gLadderClass{"SFXGame.SFXNav_LadderNode", ue3::kEveryGame};
ue3::ClassRef gSpecClass{"SFXGame.SFXLadderReachSpec", ue3::kEveryGame};
ue3::ClassRef gActionClass{"SFXGame.BioCustomAction", ue3::kEveryGame};
ue3::FieldRef gWorld{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gCurrent{"SFXGame.BioPawn", "CurrentCustomAction", ue3::kEveryGame};
ue3::FieldRef gActionPawn{"SFXGame.BioCustomAction", "m_oPawn", ue3::kEveryGame};
ue3::FieldRef gCoverType{"SFXGame.BioPawn", "CoverType", ue3::kEveryGame};
ue3::FieldRef gCoverAction{"SFXGame.BioPawn", "CoverAction", ue3::kEveryGame};
ue3::FieldRef gStorming{"SFXGame.BioPawn", "bStorming", ue3::kEveryGame};
ue3::FieldRef gCombatPawn{"SFXGame.BioPawn", "bCombatPawn", ue3::kEveryGame};
ue3::FieldRef gWeapon{"Engine.Pawn", "Weapon", ue3::kEveryGame};
ue3::FieldRef gPhysics{"Engine.Actor", "Physics", ue3::kEveryGame};
ue3::FieldRef gCollision{"Engine.Actor", "bBlockActors", ue3::kEveryGame};
ue3::FieldRef gInput{"Engine.PlayerController", "PlayerInput", ue3::kEveryGame};
ue3::FieldRef gJoyUp{"SFXGame.BioPlayerInput", "RawJoyUp", ue3::kEveryGame};
ue3::FieldRef gJoyRight{"SFXGame.BioPlayerInput", "RawJoyRight", ue3::kEveryGame};
ue3::FieldRef gSpecStart{"Engine.ReachSpec", "Start", ue3::kEveryGame};
ue3::FieldRef gSpecEnd{"Engine.ReachSpec", "End", ue3::kEveryGame};
ue3::FieldRef gEndActor{gSpecEnd, "Actor"};
ue3::FieldRef gLadderDest{"SFXGame.SFXNav_LadderNode", "LadderDest", ue3::kEveryGame};
ue3::FieldRef gSelection{"SFXGame.BioPlayerController", "m_oPlayerSelection", ue3::kEveryGame};
ue3::FieldRef gSelectionTarget{"SFXGame.BioPlayerSelection", "m_oCurrentSelectionTarget", ue3::kEveryGame};
ue3::FieldRef gSelectionCombat{"SFXGame.BioPlayerSelection", "m_bCurrentSelectionIsCombatTarget", ue3::kEveryGame};
ue3::FunctionRef gGetAction{"SFXGame.BioPawn.GetCurrentCustomAction", ue3::kEveryGame};
ue3::FunctionRef gGetMode{"SFXGame.BioPlayerController.GetGameModeDefault", ue3::kEveryGame};
ue3::FunctionRef gIgnored{"Engine.PlayerController.IsMoveInputIgnored", ue3::kEveryGame};
ue3::FunctionRef gDead{"Engine.Pawn.IsDead", ue3::kEveryGame};
ue3::FunctionRef gReload{"SFXGame.BioPlayerController.IsReloading", ue3::kEveryGame};
ue3::FunctionRef gZoom{"SFXGame.BioPlayerController.IsZoomed", ue3::kEveryGame};
ue3::FunctionRef gWeaponState{"Core.Object.GetStateName", ue3::kEveryGame};
ue3::FunctionRef gFindLadder{"SFXGame.BioPlayerController.FindLadderNode", ue3::kEveryGame};
ue3::FunctionRef gCanLadder{"SFXGame.BioPlayerController.CanUseLadder", ue3::kEveryGame};
ue3::FunctionRef gUseLadder{"SFXGame.BioPlayerController.TryUseLadder", ue3::kEveryGame};
ue3::FunctionRef gVault{"SFXGame.SFXGameModeDefault.MantleCover", ue3::kEveryGame};
ue3::FunctionRef gClimb{"SFXGame.SFXGameModeDefault.ClimbCover", ue3::kEveryGame};
ue3::FunctionRef gFindCover{"SFXGame.SFXGameModeDefault.FindCover", ue3::kEveryGame};
ue3::FunctionRef gCanClimb{"SFXGame.BioPlayerController.CanPerformClimb", ue3::kEveryGame};
ue3::FieldRef gFoundCover{gFindCover, "FoundCover"};
ue3::FieldRef gClimbCoverInfo{gCanClimb, "CoverInfo"};
ue3::FunctionRef gRoll{"SFXGame.SFXGameModeDefault.TryRoll", ue3::kEveryGame};
ue3::FunctionRef gForwardRoll{"SFXGame.SFXGameModeDefault.TryForwardRoll", ue3::kEveryGame};
// ME3's roll from A refused on foot in VR, as cover snapping is (the owner's answer Q3 (a), 2026-11-21; research/76-no-authored-shepard.md
// section 9.3): the pad's A reaches the game, PressAction asks TryAcquireCover (refused by posture) and then TryRoll, TapAction
// TryForwardRoll; both are script calls, answered false before they run (they cancel the reload first). Our own request (`mevr
// traversal evade`) calls them through ProcessEvent and is never refused. `mevr traversal roll on|off`: on is the broken run.
bool gRollRule = true;
bool gRefuseRollNow = false;           // this tick: VR on foot (the rule's)
std::uint64_t gRefuseRollMs = 0;       // when the tick last said so (a stale tick refuses nothing)
unsigned gRollsRefused = 0;
std::uint64_t gRollRefusedLogMs = 0;
ue3::FunctionRef gStart{"SFXGame.BioPawn.StartCustomAction", ue3::kEveryGame};
ue3::FunctionRef gEnd{"SFXGame.BioCustomAction.EndThisCustomAction", ue3::kEveryGame};
ue3::FunctionRef gActionInterrupt{"SFXGame.BioCustomAction.InterruptThisCustomAction", ue3::kEveryGame};
ue3::FunctionRef gCameraUpdate{"Engine.Camera.UpdateCamera", ue3::kEveryGame};
// Ladders through the one climb driver (game/TraversalClimb, research/81 section 3.4; T57): every ladder node registers itself in
// BioWorldInfo.Ladders (SFXNav_LadderNode.PostBeginPlay); the game's procedural move reports its stage; the pawn's time
// dilation paces it; the game's own walk-in (TickJumpDown) and sprint-in (AutoUseFromStorm) stand down in VR on foot (D2 (a)).
ue3::FieldRef gLadders{"SFXGame.BioWorldInfo", "Ladders", ue3::kEveryGame};
ue3::FieldRef gMoveStage{"SFXGame.SFXCustomAction_ProceduralMoveBase", "MoveStage", ue3::kEveryGame};
ue3::ClassRef gProceduralClass{"SFXGame.SFXCustomAction_ProceduralMoveBase", ue3::kEveryGame};
ue3::FieldRef gTimeDilation{"Engine.Actor", "CustomTimeDilation", ue3::kEveryGame};
ue3::FieldRef gLadderDisabled{"SFXGame.SFXNav_LadderNode", "bDisabled", ue3::kEveryGame};
ue3::FunctionRef gTickJumpDown{"SFXGame.BioPlayerController.TickJumpDown", ue3::kEveryGame};
ue3::FunctionRef gAutoUseFromStorm{"SFXGame.BioPlayerController.AutoUseFromStorm", ue3::kEveryGame};
ue3::Kept gPacedPawn;           // the pawn whose time dilation the climb set
float gPacedOriginal = 1.0f;    // its own value before
unsigned gWalkInsRefused = 0, gSprintInsRefused = 0;
std::uint64_t gWalkInLogMs = 0;
struct Context {
    ue3::Object* pc = nullptr;
    ue3::Object* pawn = nullptr;
    ue3::Object* world = nullptr;
    std::uint64_t generation = 0;
    std::uint8_t mode = 255;
    bool operator==(Context const&) const = default;
};
Context gContext;
// View lifetime differs from input lifetime: a GUI/focus pause must not throw away
// the persistent basis correction. Only real scene/actor/space changes reset it.
struct ViewContext {
    ue3::Object* world = nullptr;
    ue3::Object* pc = nullptr;
    ue3::Object* pawn = nullptr;
    std::uint32_t recenters = 0, sessions = 0;
    bool operator==(ViewContext const&) const = default;
};
ViewContext gViewContext;
double Now() { return static_cast<double>(GetTickCount64()) * .001; }
struct ParamShape { char const* name; ue3::Kind kind; int offset, bytes; };
bool Signature(ue3::FunctionRef& ref, int bytes, std::initializer_list<ParamShape> shapes) {
    ue3::Params p(ue3::runtime::Get(), ref.Get());
    if (!p.Valid() || p.Size() != bytes || p.Specs().size() != shapes.size()) return false;
    for (auto const& shape : shapes) {
        auto const* found = p.Find(shape.name);
        if (!found || found->kind != shape.kind || found->offset != shape.offset || found->size != shape.bytes) return false;
    }
    return true;
}
bool FieldShape(ue3::FieldRef& field, ue3::Kind kind, int bytes) {
    auto const* f = field.Get();
    return f && f->kind == kind && f->elementSize == bytes && f->arrayDim == 1;
}
ue3::Object* Object(ue3::FieldRef& field, void const* owner) {
    auto* object = field.Read<ue3::Object*>(owner).value_or(nullptr);
    return ue3::runtime::IsAlive(object) ? object : nullptr;
}
std::optional<bool> Bool(ue3::Object* object, ue3::FunctionRef& ref) {
    auto* fn = ref.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Valid() && ue3::runtime::Call(object, fn, p) ? p.ReturnBool() : std::nullopt;
}
Context ReadContext(Link const& link) {
    Context c;
    c.generation = link.sceneGeneration;
    c.pc = player::Controller();
    if (!ue3::runtime::IsAlive(c.pc)) { c.pc = nullptr; return c; }
    c.pawn = player::BioPawn(c.pc);
    if (!ue3::runtime::IsAlive(c.pawn)) c.pawn = nullptr;
    c.world = Object(gWorld, c.pc);
    c.mode = player::GameMode(c.pc).value_or(255);
    return c;
}
void Refresh(Link const& link) {
    auto const c = ReadContext(link);
    if (!(c == gContext)) {
        if (gLife.Busy()) gNote = "scene/actor/mode changed; observation cancelled, native action untouched";
        gLife.Cancel();
        if (gRecord.Active()) gRecord.End(Now() - gLife.startedAt);
        gPresses.Reset();
        tv::PressInput held;
        held.nowS = Now(); held.down = link.controllers && link.rightA; held.focused = false; held.onFoot = false;
        gPresses.Step(held); // load/mode changes consume a held A instead of inventing a first tap
        gEvadeDown = true;
        gRecovered = false;
        gContext = c;
    }
}
tv::Kind KindOf(std::int32_t id) {
    switch (id) {
    case 31: case 32: return tv::Kind::Vault;
    case 33: return tv::Kind::ClimbUp;
    case 46: return tv::Kind::LadderUp;
    case 47: return tv::Kind::LadderDown;
    case 30: return tv::Kind::JumpDown;
    case 54: case 55: case 56: case 57: return tv::Kind::Evade;
    // The gap jump between two SFXNav_JumpNodes (A's TryStandingJump 29, a sprint's AutoUseFromStorm 28): observed as a floor
    // move (D11 (a), research/81): the floor lock's hold and the base body through it; the game's own trigger stays.
    case 28: case 29: return tv::Kind::GapJump;
    default: return tv::Kind::None;
    }
}
std::optional<ue3::Object*> Current() {
    auto* fn = gGetAction.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (gContext.pawn == nullptr || !p.Valid() || !ue3::runtime::Call(gContext.pawn, fn, p)) return std::nullopt;
    auto has = p.ReturnBool();
    if (!has) return std::nullopt;
    if (!*has) return static_cast<ue3::Object*>(nullptr);
    auto* action = p.Get<ue3::Object*>("pAction").value_or(nullptr);
    if (!ue3::runtime::IsAlive(action) || !ue3::IsA(action, gActionClass) || Object(gActionPawn, action) != gContext.pawn)
        return std::nullopt;
    return action;
}
void Observe() {
    if (!gLife.Busy()) return;
    auto const current = Current();
    if (!current) { gLife.Cancel(); gNote = "current action query failed"; return; }
    auto const old = gLife.phase;
    auto kind = KindOf(gCurrent.Read<std::int32_t>(gContext.pawn).value_or(-1));
    bool const expected = gRequested == "native" ? kind != tv::Kind::None :
        gRequested == "vault" ? kind == tv::Kind::Vault : gRequested == "climb" ? kind == tv::Kind::ClimbUp :
        gRequested == "evade" ? kind == tv::Kind::Evade :
        kind == tv::Kind::LadderUp || kind == tv::Kind::LadderDown || kind == tv::Kind::JumpDown;
    if (!expected && gLife.phase == tv::ActionPhase::Requested) kind = tv::Kind::None;
    gLife.Observe(gContext.generation, reinterpret_cast<std::uintptr_t>(*current), kind, Now());
    if (old != tv::ActionPhase::Started && gLife.phase == tv::ActionPhase::Started) {
        gRecord.Begin(gLife.kind);
        gActionName = ue3::runtime::FullName(*current);
        gActionId = gCurrent.Read<std::int32_t>(gContext.pawn).value_or(-1);
        gNote = "native action observed: " + gActionName;
        log::Info("traversal LE3: #{} {}", gLife.serial, gNote);
    }
    if (old == tv::ActionPhase::Started && !gLife.Busy()) gRecord.End(Now() - gLife.startedAt);
}
bool SameScene() {
    return gStarted && ue3::runtime::Up() && ReadContext(gLink) == gContext;
}
void OnStart(ue3::Object* object, ue3::Function*, void*) {
    if (!SameScene() || object != gContext.pawn) return;
    Observe();
    // Native controls are a comparison, not a second request. Observe a natural traversal without issuing anything.
    if (!gLife.Busy() && KindOf(gCurrent.Read<std::int32_t>(object).value_or(-1)) != tv::Kind::None) {
        gLife.Request(gContext.generation, Now());
        gRequested = "native";
        gRecovered = false; gRecoveredAt = 0; gTarget.clear(); gCameraYawStart.reset(); gCameraYawDelta = 0;
        Observe();
    }
}
void OnStartPe(ue3::Object* object, ue3::Function* fn, void*, void* result) { OnStart(object, fn, result); }
void End(bool interrupted, ue3::Object* owner) {
    if (!SameScene() || gLife.action == 0 || gRecovered) return;
    if (reinterpret_cast<std::uintptr_t>(owner) != gLife.action) return;
    if (gLife.phase != tv::ActionPhase::Started &&
        !(interrupted && gLife.phase == tv::ActionPhase::Completed && Now() - gLife.endedAt < .05) &&
        !(gLife.phase == tv::ActionPhase::EndedUnknown && Now() - gLife.endedAt < .05)) return;
    gLife.End(gContext.generation, gLife.action, interrupted, Now());
    if (gRecord.Active()) gRecord.End(Now() - gLife.startedAt);
    gNote = tv::Name(gLife.phase);
    // The end, named as its start was (lane BETA7): the request, the action and how it ended.
    auto const s = gRecord.Current();
    log::Info("traversal LE3: #{} {} (request {}, custom action {} {}) {} after {:.2f} s: the pawn went {:.2f} m flat and rose {:.2f} m; "
              "target {}", gLife.serial, tv::Name(gLife.kind), gRequested.empty() ? "none" : gRequested, gActionId, gActionName,
        interrupted ? "was interrupted" : "ended", gLife.endedAt - gLife.startedAt, s.horizontalM, s.riseM,
        gTarget.empty() ? "unknown" : gTarget);
}
void OnEnd(ue3::Object* object, ue3::Function*, void*) { End(false, object); }
void OnInterrupt(ue3::Object* object, ue3::Function*, void*) { End(true, object); }
void OnEndPe(ue3::Object* object, ue3::Function* fn, void*, void* result) { OnEnd(object, fn, result); }
void OnInterruptPe(ue3::Object* object, ue3::Function* fn, void*, void* result) { OnInterrupt(object, fn, result); }
void ClearPresentation(bool resetBasis) {
    if (gLink.setPresentation) gLink.setPresentation(nullptr);
    gViewAccepted = false;
    if (resetBasis) {
        gYaw.Reset(); gLevel.Reset(); gRawPose.reset();
        gViewCameraAt = gViewEndedAt = 0; gViewWasOwned = false;
    }
}
bool RefreshPresentation() {
    auto const c = ReadContext(gLink);
    auto const mode = engine::adapter::GameMode(c.mode);
    bool const transient = mode == engine::adapter::Mode::Gui || mode == engine::adapter::Mode::PowerWheel ||
        mode == engine::adapter::Mode::WeaponWheel || mode == engine::adapter::Mode::Command;
    if (!c.world || !c.pc || !c.pawn || !gLink.viewSpaceKnown ||
        (mode != engine::adapter::Mode::OnFoot && !transient)) {
        ClearPresentation(true); gViewContext = {}; return false;
    }
    ViewContext const next{c.world, c.pc, c.pawn, gLink.viewRecenters, gLink.viewSessions};
    if (!(next == gViewContext)) { ClearPresentation(true); gViewContext = next; ++gViewGeneration; }
    if (!gSettings.enabled || gSettings.view != tv::View::Level) {
        ClearPresentation(true); return false;
    }
    if (transient || !gLink.headTrackedView || !gLink.setPresentation ||
        !gLink.allowPresentation || !gLink.allowPresentation()) {
        ClearPresentation(false); return false;
    }
    return true;
}
void Present(tv::Pose const& native, double now) {
    if (!std::isfinite(native.location.x) || !std::isfinite(native.location.y) || !std::isfinite(native.location.z)) {
        ClearPresentation(true); return;
    }
    if (!RefreshPresentation()) return;
    auto const current = Current();
    bool const owned = current && *current != nullptr &&
        KindOf(gCurrent.Read<std::int32_t>(gContext.pawn).value_or(-1)) != tv::Kind::None;
    // The prior native camera is captured before the first authored action update.
    // If it isn't available (entering a scene mid-action), do not invent a heading.
    if (owned && !gViewWasOwned && gRawPose) {
        gYaw.Begin(gRawPose->yaw);
        gLevel.Begin(*gRawPose);
        gViewEndedAt = 0;
    }
    if (!owned && gViewWasOwned) { gLevel.End(); gViewEndedAt = now; }
    double const dt = gViewCameraAt > 0 ? now - gViewCameraAt : 0;
    auto yaw = gYaw; // a declined publication must not advance the correction transaction
    tv::Pose result = native;
    if (owned && gLevel.Started()) result = gLevel.During(native, dt, gSettings.levelTauS);
    else if (gLevel.Started() && gViewEndedAt > 0) {
        if (auto const pose = gLevel.After(native, now - gViewEndedAt, gSettings.settleS)) result = *pose;
    }
    // Recovery never drags the view behind native horizontal movement.
    result.location.x = native.location.x; result.location.y = native.location.y;
    result.yaw = yaw.Update(native.yaw, owned);
    tv::Presentation message;
    message.flags = tv::kPresentationActive | (owned ? tv::kPresentationActionOwned : 0u);
    message.yawOffsetUU = static_cast<std::int32_t>(std::lround(yaw.Offset() * 65536 / 360));
    message.recenters = gViewContext.recenters; message.sessions = gViewContext.sessions;
    message.sceneGeneration = gViewGeneration; message.timeMs = GetTickCount64();
    if (!gLink.setPresentation(&message)) { gViewAccepted = false; return; }
    auto const pov = player::CameraPov(player::Camera(gViewContext.pc));
    if (!pov || !pov->location || !pov->rotation) { ClearPresentation(false); return; }
    auto units = [](double value) { return static_cast<std::int32_t>(std::lround(tv::SignedDegrees(value) * 65536 / 360)); };
    // No pawn/controller writes. Horizontal/metric translation is the native camera's;
    // LevelView only supplies its existing optional vertical filter and recovery blend.
    *pov->location = {static_cast<float>(result.location.x), static_cast<float>(result.location.y), static_cast<float>(result.location.z)};
    *pov->rotation = {units(result.pitch), units(result.yaw), units(result.roll)};
    write_journal::Wrote("LE3 traversal presentation POV", pov->location, sizeof(ue3::Vector));
    write_journal::Wrote("LE3 traversal presentation rotation", pov->rotation, sizeof(ue3::Rotator));
    gYaw = yaw; gViewAccepted = true; ++gViewWrites;
    gRawPose = native; gViewCameraAt = now; gViewWasOwned = owned;
}
void OnCamera(ue3::Object* camera, ue3::Function*, void*, void*) {
    if (!gStarted || !ue3::runtime::Up()) return;
    // Refresh input observation separately; presentation keeps its basis through transient UI/focus.
    Refresh(gLink);
    if (player::CameraOwner(camera) != gContext.pc) return;
    Observe();
    auto const pawn = player::Location(gContext.pawn);
    auto const rotation = player::Rotation(gContext.pawn);
    auto const pov = player::CameraPov(camera);
    if (!pawn || !rotation || !pov || !pov->location || !pov->rotation) { ClearPresentation(false); return; }
    auto deg = [](std::int32_t value) { return tv::SignedDegrees(static_cast<double>(value) * 360 / 65536); };
    tv::Pose const native{{pov->location->x, pov->location->y, pov->location->z},
        deg(pov->rotation->pitch), deg(pov->rotation->yaw), deg(pov->rotation->roll)};
    if (gLife.action != 0 && (gLife.phase == tv::ActionPhase::Started || !gRecovered)) {
        tv::Sample sample;
        sample.t = Now() - gLife.startedAt;
        sample.pawn = {pawn->x, pawn->y, pawn->z}; sample.pawnYaw = deg(rotation->yaw);
        sample.camera = native.location;
        sample.pitch = native.pitch; sample.yaw = native.yaw; sample.roll = native.roll;
        if (!gCameraYawStart) gCameraYawStart = sample.yaw;
        gCameraYawDelta = tv::SignedDegrees(sample.yaw - *gCameraYawStart);
        sample.collision = gCollision.ReadBool(gContext.pawn).value_or(false);
        sample.physics = gPhysics.Read<std::uint8_t>(gContext.pawn).value_or(0);
        sample.running = gLife.phase == tv::ActionPhase::Started;
        gRecord.Add(sample); // always raw native values, before presentation writes
    }
    Present(native, Now());
}
char const* Guard(Link const& link, bool staged = true) {
    if (!gStarted || !ue3::runtime::Up()) return "reflection adapter not ready";
    if (staged && !gRequests) return "native requests/settings off (traversal requests on)";
    if (!gSettings.enabled) return "[Traversal] enabled = 0";
    // The scene's own reason when there is one (the mod's ActionSceneWhy: a menu, a held view, a game mode...; lane BETA8: the
    // generic words hid why Menae's tries were refused).
    if (link.authoredSeated || link.menuOpen) return link.sceneWhy != nullptr ? link.sceneWhy : "scene/menu/focus/hand ownership denies traversal";
    // The staged requests also want every control released (the double A's rule); a grip on a ladder is a closing grip, so the
    // climb's start asks only the scene, the menu and the movement facts below.
    if (staged && (!link.allowNativeTraversal || !link.allowNativeTraversal()))
        return "a control held or a hand busy (no tracked controllers, a trigger or button down, a hand in a holster or on a "
               "grenade, the vent, the radio or a reload)";
    if (!gContext.pc || !gContext.pawn || !gContext.world || gContext.mode != 0) return "not ordinary Shepard gameplay";
    // The movement facts through the one admission read (game/Player `MovementRefused`), in this guard's order of reasons.
    namespace admit = player::admission;
    auto const admitted = [](admit::Facts facts) { return player::MovementAdmitted(gContext.pc, gContext.pawn, facts); };
    if (!admitted(admit::kMoveInput | admit::kAlive)) return "native movement ignored/dead/unknown";
    if (!admitted(admit::kOutOfCover | admit::kNoCoverAction | admit::kNotStorming))
        return "cover/storm action needs separate intentional support";
    if (!admitted(admit::kWalking)) return "not native walking physics";
    if (!admitted(admit::kNoAction) || gLife.Busy()) return "native action/pending request owns movement";
    if (Bool(gContext.pc, gReload) != false || Bool(gContext.pc, gZoom) != false) return "reload/zoom/unknown blocks request";
    return nullptr;
}
ue3::Object* Mode() {
    auto* fn = gGetMode.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !ue3::runtime::Call(gContext.pc, fn, p)) return nullptr;
    auto* mode = p.Return<ue3::Object*>().value_or(nullptr);
    return ue3::runtime::IsAlive(mode) && ue3::IsA(mode, gModeClass) && ue3::runtime::Get().OuterOf(mode) == gContext.pc ? mode : nullptr;
}
struct Ladder { ue3::Object* spec = nullptr; ue3::Object* node = nullptr; ue3::Object* end = nullptr; };
std::optional<Ladder> FindLadder() {
    auto* fn = gFindLadder.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("MinDistance", 75.0f) || !ue3::runtime::Call(gContext.pc, fn, p) || p.ReturnBool() != true) return std::nullopt;
    Ladder l;
    l.spec = p.Get<ue3::Object*>("out_LadderSpec").value_or(nullptr);
    if (!ue3::runtime::IsAlive(l.spec) || !ue3::IsA(l.spec, gSpecClass)) return std::nullopt;
    l.node = Object(gSpecStart, l.spec);
    l.end = Object(gEndActor, gSpecEnd.Address(l.spec));
    if (!ue3::IsA(l.node, gLadderClass) || !l.end || Object(gLadderDest, l.node) != l.end) return std::nullopt;
    // Discovery is native. An additional bounded distance check prevents a bad/wrong-side spec becoming a remote use.
    auto const here = player::Location(gContext.pawn);
    auto const at = player::Location(l.node);
    if (!here || !at || !std::isfinite(at->x) || !std::isfinite(at->y) || !std::isfinite(at->z) ||
        std::hypot(static_cast<double>(at->x - here->x), static_cast<double>(at->y - here->y), static_cast<double>(at->z - here->z)) > 150)
        return std::nullopt;
    return l;
}
std::string Request(std::string const& kind, Link const& link) {
    Refresh(link);
    if (auto const* why = Guard(link)) return std::string("traversal LE3: refused: ") + why;
    auto* mode = Mode();
    if (!mode) return "traversal LE3: default mode missing/owner mismatch";
    ue3::Object* receiver = mode;
    ue3::Function* fn = nullptr;
    ue3::Object* node = nullptr;
    gTarget.clear();
    if (kind == "ladder") {
        auto const ladder = FindLadder();
        if (!ladder) return "traversal LE3: no native nearby ladder/reach match";
        auto* can = gCanLadder.Get();
        ue3::Params p(ue3::runtime::Get(), can);
        if (!p.Valid() || !p.Set("LadderNode", ladder->node) || !ue3::runtime::Call(gContext.pc, can, p) || p.ReturnBool() != true)
            return "traversal LE3: native CanUseLadder refused";
        node = ladder->node;
        gTarget = ue3::runtime::FullName(node) + " -> " + ue3::runtime::FullName(ladder->end);
        receiver = gContext.pc;
        fn = gUseLadder.Get();
    } else if (kind == "vault") {
        // StartCustomAction owns InternalCanDoCustomAction -> CanPerformMantleSlow -> FindMantleDistance/VerifyLandingClear.
        // Let the action own its MantleInfo and embedded arrays; do not allocate/copy a synthetic CoverInfo or force a slot.
        fn = gVault.Get();
    } else if (kind == "climb") {
        // The actual ME3 native query produces the input to its own admission function. We do not
        // synthesize a slot, copy LE2 layouts, force the out-of-cover flag or spoof forward input.
        auto* find = gFindCover.Get();
        auto* can = gCanClimb.Get();
        ue3::Params found(ue3::runtime::Get(), find), admission(ue3::runtime::Get(), can);
        if (!found.SetBool("bWideCheck", true) || !ue3::runtime::Call(mode, find, found) || found.ReturnBool() != true)
            return "traversal LE3: native FindCover found no climb approach";
        auto const* source = gFoundCover.Get();
        auto const* dest = gClimbCoverInfo.Get();
        if (!source || !dest || source->kind != ue3::Kind::Struct || !source->typed || source->typed != dest->typed ||
            source->elementSize != 56 || dest->elementSize != 56) return "traversal LE3: native cover query types disagree";
        // CovPosInfo is the verified POD query result (no arrays/strings); the game's output is passed unchanged.
        std::memcpy(gClimbCoverInfo.Address(admission.Data()), gFoundCover.Address(found.Data()), 56);
        if (!ue3::runtime::Call(gContext.pc, can, admission) || admission.ReturnBool() != true)
            return "traversal LE3: native CanPerformClimb refused; no flag/stick override";
        // PlayerMantleUp then resolves the authored reach path and owns its lifetime.
        fn = gClimb.Get();
    } else if (kind == "evade") {
        auto* input = Object(gInput, gContext.pc);
        auto* weapon = Object(gWeapon, gContext.pawn);
        if (!ue3::IsA(input, gInputClass) || !ue3::IsA(weapon, gWeaponClass) || gCombatPawn.ReadBool(gContext.pawn) != true)
            return "traversal LE3: evade requires native combat pawn/weapon/input";
        auto* stateFn = gWeaponState.Get();
        ue3::Params state(ue3::runtime::Get(), stateFn);
        if (!state.Valid() || !ue3::runtime::Call(weapon, stateFn, state)) return "traversal LE3: weapon state unavailable";
        auto const stateName = state.Return<ue3::Name>();
        if (!stateName) return "traversal LE3: weapon state unavailable";
        auto const name = ue3::runtime::NameText(*stateName);
        if (ue3::names::EqualsNoCase(name, "WeaponEquipping") || ue3::names::EqualsNoCase(name, "WeaponPuttingDown") ||
            ue3::names::EqualsNoCase(name, "Inactive") || ue3::names::EqualsNoCase(name, "None")) return "traversal LE3: weapon not ready";
        auto const up = gJoyUp.Read<float>(input), right = gJoyRight.Read<float>(input);
        if (!up || !right || !std::isfinite(*up) || !std::isfinite(*right)) return "traversal LE3: native direction unavailable";
        // Preserve native direction/precedence; no temporary stick writes, storm/cover guarded above.
        if (std::abs(*right) > .707f || *up < -.707f) fn = gRoll.Get();
        else if (*up > .707f) fn = gForwardRoll.Get();
        else return "traversal LE3: hold a native movement direction before explicit evade";
    } else return "traversal LE3: request must be ladder, vault, climb or evade";
    if (!(ReadContext(link) == gContext)) return "traversal LE3: scene changed during admission";
    if (auto const* why = Guard(link)) return std::string("traversal LE3: refused before dispatch: ") + why;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || (node != nullptr && !p.Set("LadderNode", node))) return "traversal LE3: request parameters unavailable";
    if (!gLife.Request(gContext.generation, Now())) return "traversal LE3: request already pending";
    gRequested = kind;
    gActionName.clear(); gActionId = 0; gRecoveredAt = 0;
    gCameraYawStart.reset(); gCameraYawDelta = 0;
    if (auto const pov = player::CameraPov(player::Camera(gContext.pc)); pov && pov->rotation)
        gCameraYawStart = tv::SignedDegrees(static_cast<double>(pov->rotation->yaw) * 360 / 65536);
    gRecovered = false;
    if (!ue3::runtime::Call(receiver, fn, p)) { gLife.Cancel(); return "traversal LE3: dispatch failed"; }
    auto const returned = p.ReturnBool();
    gNote = kind + " dispatched" + (returned ? (*returned ? "; outer return true (not action acceptance)" : "; outer return false") : "");
    Observe();
    return "traversal LE3: " + gNote + "; " + tv::Name(gLife.phase);
}

// ---- The ladder adapter for the one climb driver (game/TraversalClimb) ----
namespace climb = traversal::climb;
std::optional<climb::Ladder> ClimbNearest(tv::Vec3 pawn, double within) {
    if (!gContext.world || !gContext.pawn) return std::nullopt;
    climb::Ladder best;
    double bestFlat = within;
    ue3::Object* bestNode = nullptr;
    auto consider = [&](ue3::Object* node) {
        if (!ue3::runtime::IsAlive(node) || !ue3::IsA(node, gLadderClass) || gLadderDisabled.ReadBool(node) == true) return;
        auto* dest = Object(gLadderDest, node);
        auto const at = player::Location(node);
        auto const to = dest ? player::Location(dest) : std::nullopt;
        if (!at || !to) return;
        // At the pawn's level: the node stands by the floor the pawn walks on (the pawn's place is its cylinder's centre).
        if (std::abs(static_cast<double>(at->z) - pawn.z) > 160.0) return;
        double const flat = std::hypot(static_cast<double>(at->x) - pawn.x, static_cast<double>(at->y) - pawn.y);
        if (flat >= bestFlat) return;
        bestFlat = flat;
        bestNode = node;
        best.approach = {at->x, at->y, at->z};
        best.exit = {to->x, to->y, to->z};
    };
    if (auto const nodes = gLadders.ElementsOf(gContext.world); nodes && nodes->stride == 8) {
        for (std::int32_t i = 0; i < nodes->count; ++i) consider(*static_cast<ue3::Object**>(nodes->At(i)));
    } else if (auto const ladder = FindLadder()) {
        consider(ladder->node);  // no BioWorldInfo.Ladders: the game's own discovery
    }
    if (!bestNode) return std::nullopt;
    best.id = reinterpret_cast<std::uintptr_t>(bestNode);
    best.name = ue3::runtime::FullName(bestNode);
    return best;
}
std::vector<climb::Ladder> ClimbAll() {
    std::vector<climb::Ladder> out;
    auto const nodes = gContext.world ? gLadders.ElementsOf(gContext.world) : std::nullopt;
    if (!nodes || nodes->stride != 8) return out;
    for (std::int32_t i = 0; i < nodes->count; ++i) {
        auto* node = *static_cast<ue3::Object**>(nodes->At(i));
        if (!ue3::runtime::IsAlive(node) || !ue3::IsA(node, gLadderClass)) continue;
        auto* dest = Object(gLadderDest, node);
        auto const at = player::Location(node);
        auto const to = dest ? player::Location(dest) : std::nullopt;
        if (!at || !to) continue;
        climb::Ladder l;
        l.id = reinterpret_cast<std::uintptr_t>(node);
        l.approach = {at->x, at->y, at->z};
        l.exit = {to->x, to->y, to->z};
        l.name = ue3::runtime::FullName(node) + (gLadderDisabled.ReadBool(node) == true ? " (disabled)" : "");
        out.push_back(std::move(l));
    }
    return out;
}
char const* ClimbGuard() { return Guard(gLink, false); }
char const* ClimbCommit(climb::Ladder const& ladder) {
    auto* node = reinterpret_cast<ue3::Object*>(ladder.id);
    if (!ue3::runtime::IsAlive(node) || !ue3::IsA(node, gLadderClass)) return "the ladder is gone";
    if (auto const* why = Guard(gLink, false)) return why;
    auto* can = gCanLadder.Get();
    ue3::Params p(ue3::runtime::Get(), can);
    if (!p.Valid() || !p.Set("LadderNode", node) || !ue3::runtime::Call(gContext.pc, can, p))
        return "the game's CanUseLadder couldn't be asked";
    if (p.ReturnBool() != true) return "the game's CanUseLadder said no (disabled, someone on it, or another action)";
    auto* use = gUseLadder.Get();
    ue3::Params u(ue3::runtime::Get(), use);
    if (!u.Valid() || !u.Set("LadderNode", node)) return "the game's TryUseLadder couldn't be asked";
    if (!gLife.Request(gContext.generation, Now())) return "a move is already pending";
    gRequested = "ladder";
    gTarget = ue3::runtime::FullName(node) + " -> " + ue3::runtime::FullName(Object(gLadderDest, node));
    gActionName.clear(); gActionId = 0; gRecoveredAt = 0;
    gCameraYawStart.reset(); gCameraYawDelta = 0;
    gRecovered = false;
    if (!ue3::runtime::Call(gContext.pc, use, u)) { gLife.Cancel(); return "the game's TryUseLadder failed"; }
    if (u.ReturnBool() != true) { gLife.Cancel(); return "the game's TryUseLadder refused"; }
    gNote = "ladder dispatched by a grip (TryUseLadder)";
    Observe();
    return nullptr;
}
void ClimbCancel() {
    if (gLife.phase == tv::ActionPhase::Requested) { gLife.Cancel(); gNote = "a grip's climb: no native start observed"; }
}
climb::Observed ClimbObserve() {
    climb::Observed o;
    o.requested = gLife.phase == tv::ActionPhase::Requested;
    o.kind = gLife.kind;
    o.runs = gLife.phase == tv::ActionPhase::Started && tv::IsLadder(gLife.kind);
    o.ended = gLife.phase == tv::ActionPhase::Completed || gLife.phase == tv::ActionPhase::Interrupted ||
        gLife.phase == tv::ActionPhase::EndedUnknown || gLife.phase == tv::ActionPhase::NoStartObserved ||
        gLife.phase == tv::ActionPhase::Cancelled;
    o.interrupted = gLife.phase == tv::ActionPhase::Interrupted || gLife.phase == tv::ActionPhase::Cancelled;
    o.recovered = gRecovered;
    if (o.runs) {
        auto* action = reinterpret_cast<ue3::Object*>(gLife.action);
        if (ue3::runtime::IsAlive(action) && gProceduralClass.Get() && ue3::IsA(action, gProceduralClass))
            if (auto const stage = gMoveStage.Read<std::uint8_t>(action)) o.stage = *stage;
    }
    return o;
}
std::optional<tv::Vec3> ClimbPawn() {
    auto const at = gContext.pawn ? player::Location(gContext.pawn) : std::nullopt;
    if (!at) return std::nullopt;
    return tv::Vec3{at->x, at->y, at->z};
}
ue3::Object* ClimbTracer() { return gContext.pawn; }
bool ClimbSetPace(double dilation) {
    auto* pawn = gContext.pawn;
    float* const value = pawn ? gTimeDilation.In<float>(pawn) : nullptr;
    if (!value || !std::isfinite(dilation)) return false;
    if (gPacedPawn.Live() != pawn) { gPacedPawn = ue3::Kept(pawn); gPacedOriginal = *value; }
    *value = static_cast<float>(dilation);
    write_journal::Wrote("Traversal.LE3.climbPace", value, sizeof(float));
    return true;
}
void ClimbRestorePace() {
    if (auto* pawn = gPacedPawn.Live()) {
        if (float* const value = gTimeDilation.In<float>(pawn)) {
            *value = gPacedOriginal;
            write_journal::Wrote("Traversal.LE3.climbPace", value, sizeof(float));
        }
    }
    gPacedPawn = ue3::Kept();
}
climb::Adapter const& ClimbAdapter() {
    static climb::Adapter const adapter = [] {
        climb::Adapter a;
        a.game = "LE3";
        a.nearest = &ClimbNearest;
        a.all = &ClimbAll;
        a.guard = &ClimbGuard;
        a.commit = &ClimbCommit;
        a.cancel = &ClimbCancel;
        a.observe = &ClimbObserve;
        a.pawn = &ClimbPawn;
        a.tracer = &ClimbTracer;
        a.setPace = &ClimbSetPace;
        a.restorePace = &ClimbRestorePace;
        return a;
    }();
    return adapter;
}

// ---- The double A at cover: the slot, the game's own tests, the commit, the step to the slot, the cue ----------------------------
// Lane BETA7 (research/81 section 9.5): ME2's vault and climb (game/Le2Traversal) on ME3's names. The slot is the cover the game's
// own FindCover(bWideCheck) finds (the one its vault and climb actions anchor on), else the nearest slot of the level's cover list
// that vaults or climbs (vr::traversal::PickSlot); the game's own tests in ME3's order (SFXGameModeDefault.TryCoverAction, read
// 2026-11-27): BioPlayerController.CanPerformClimb for FindCover's answer, then the mantle action's own admission
// (BioPawn.CanDoCustomAction(31): its CanPerformMantleSlow on the action's own MyMantleInfo, so no mod-owned MantleInfo with the
// engine's arrays in it is ever made); vr::traversal::ChooseCoverMove picks; the commit is the game's ClimbCover (custom action 33)
// or MantleCover (31). CanPerformClimb is asked as ME2 asks its CanPerformMantle/Climb out of cover: m_bCanMantleOutsideOfCover
// (ME3 has the same config flag) and the stick's forward push for that one call, and with [Traversal] facing = head the pawn's yaw
// the head's (the slot's during the step); the pawn is turned to the slot at the commit. Only with the double A on
// (Link::le3DoubleTap) and the requests on: with them off nothing here runs.
ue3::ClassRef gCoverLinkClass{"Engine.CoverLink", ue3::kEveryGame};
ue3::FieldRef gCoverList{"Engine.WorldInfo", "CoverList", ue3::kEveryGame};
ue3::FieldRef gNextCoverLink{"Engine.CoverLink", "NextCoverLink", ue3::kEveryGame};
ue3::FieldRef gLinkSlots{"Engine.CoverLink", "Slots", ue3::kEveryGame};
ue3::FieldRef gSlotCanMantle{gLinkSlots, "bCanMantle"};
ue3::FieldRef gSlotCanClimbUp{gLinkSlots, "bCanClimbUp"};
ue3::FieldRef gSlotEnabled{gLinkSlots, "bEnabled"};
ue3::FieldRef gSlotMantleTarget{gLinkSlots, "MantleTarget"};
ue3::FieldRef gTargetActor{gSlotMantleTarget, "Actor"};
ue3::FieldRef gTargetSlotIdx{gSlotMantleTarget, "SlotIdx"};
ue3::FunctionRef gSlotLocation{"Engine.CoverLink.GetSlotLocation", ue3::kEveryGame};
ue3::FunctionRef gSlotRotation{"Engine.CoverLink.GetSlotRotation", ue3::kEveryGame};
ue3::FieldRef gFoundLink{gFoundCover, "Link"};
ue3::FieldRef gFoundLt{gFoundCover, "LtSlotIdx"};
ue3::FieldRef gFoundRt{gFoundCover, "RtSlotIdx"};
ue3::FieldRef gFoundPct{gFoundCover, "LtToRtPct"};
ue3::FunctionRef gCanMantle{"SFXGame.BioPlayerController.CanPerformMantle", ue3::kEveryGame};
ue3::FieldRef gMantleCoverInfo{gCanMantle, "CoverInfo"};
ue3::FunctionRef gCanDoAction{"SFXGame.BioPawn.CanDoCustomAction", ue3::kEveryGame};
ue3::FieldRef gCanMantleOutside{"SFXGame.BioPlayerController", "m_bCanMantleOutsideOfCover", ue3::kEveryGame};
ue3::FieldRef gRemappedUp{"SFXGame.BioPlayerController", "RemappedJoyUp", ue3::kEveryGame};
ue3::FieldRef gRemappedRight{"SFXGame.BioPlayerController", "RemappedJoyRight", ue3::kEveryGame};
ue3::FieldRef gActorRotation{"Engine.Actor", "Rotation", ue3::kEveryGame};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};
// The step's stick, into the player's input right after BioPlayerInput.PlayerInput read the pad: it copies RawJoyUp/RawJoyRight
// into the controller's RemappedJoyUp/Right and into MoveStick/MoveStickMag (X up, Y right), which the native walk reads (ME2's).
ue3::FunctionRef gPlayerInputFn{"SFXGame.BioPlayerInput.PlayerInput", ue3::kEveryGame};
ue3::FieldRef gMoveStick{"SFXGame.BioPlayerInput", "MoveStick", ue3::kEveryGame};
ue3::FieldRef gMoveStickMag{"SFXGame.BioPlayerInput", "MoveStickMag", ue3::kEveryGame};
// In combat (BioPawn.bCombatPawn: ME3's prologue, Mars and Menae are fought on foot) PlayerWalking.PlayerMove takes
// PlayerMoveCombat, whose direction is PlayerInput.aForward * X + aStrafe * Y of the PAWN's axes, normalised (read from the
// game's script, lane BETA8, 2026-11-27: the step wrote only the explore walk's stick and Shepard walked 0 m in 32 writes). The
// step writes them too, in the pawn's frame (only the direction counts: the speed is the MoveMag above).
ue3::FieldRef gAForward{"Engine.PlayerInput", "aForward", ue3::kEveryGame};
ue3::FieldRef gAStrafe{"Engine.PlayerInput", "aStrafe", ue3::kEveryGame};
// The climb's own admission out of cover (SFXCustomAction_PlayerMantleUp.InternalCanDoCustomAction, read 2026-11-27) takes
// FindCover's slot only while the pawn has no valid anchor; the mantle action's ask (CanPerformMantleSlow) anchors the pawn on
// that slot's marker when it hasn't one, so after it the climb never found its slot ("ClimbCover was called, but no custom action
// began" with CanPerformClimb yes: lane BETA8's first run). The ask puts the pawn's anchor back as it was, and the climb's commit
// clears a valid anchor for its call (put back if no action began).
ue3::FieldRef gPawnAnchor{"Engine.Pawn", "Anchor", ue3::kEveryGame};
ue3::FunctionRef gSetAnchor{"Engine.Pawn.SetAnchor", ue3::kEveryGame};
ue3::FieldRef gSlotMarker{gLinkSlots, "SlotMarker"};  // the slot's CoverSlotMarker (a navigation point: the pawn's anchor in cover)
// The climb locked on the slot the game approved (2026-12-20, the owner: "it had a marker for climb", BioD_ProEar_400 CoverLink_7:
// three ClimbCovers began nothing right after CanPerformClimb said yes). The climb's own admission,
// SFXCustomAction_PlayerMantleUp.InternalCanDoCustomAction (each class package's script), returns TRUE at once when the action's
// MovementPath is set; else, out of cover and unanchored, it calls FindCover(TRUE) again at the commit and takes the slot left or
// right of the found point by LtToRtPct, and after the commit's turn to the slot that second search can find nothing or the slot
// next door. So the commit sets the action's MovementPath (and its StartingSlot, which its StopCustomAction clears) to the
// approved slot's reach spec, NavigationPoint.GetReachSpecTo(the slot's MantleTarget): what the action would compute itself from
// that slot. The game still runs its own move along the game's own reach spec; both are put back if no action began (a stale
// MovementPath would serve the next ClimbCover anywhere). The classes are in the class package the pawn loaded, so these resolve
// on first use and again after a miss.
ue3::FieldRef gPawnActions{"SFXGame.BioPawn", "CustomActions", ue3::kEveryGame};
ue3::ClassRef gMantleUpClass{"SFXGameContent.SFXCustomAction_PlayerMantleUp", ue3::kEveryGame};
ue3::FieldRef gMovePath{"SFXGameContent.SFXCustomAction_SimpleMoveBase", "MovementPath", ue3::kEveryGame};
ue3::FieldRef gStartingSlot{"SFXGameContent.SFXCustomAction_PlayerMantleUp", "StartingSlot", ue3::kEveryGame};
ue3::FunctionRef gReachSpecTo{"Engine.NavigationPoint.GetReachSpecTo", ue3::kEveryGame};
constexpr std::int32_t kActionMantle = 31;  // ECustomActionTypes: the player's mantle (SFXGameModeDefault.MantleCover)
constexpr std::int32_t kActionClimb = 33;   // ... the climb up (ClimbCover)
constexpr double kListEveryS = 1.0;       // the cover list walked again this often
constexpr double kAskEveryS = 0.10;       // the game's tests asked this often near a slot (ME2's)
constexpr double kStepAskEveryS = 0.05;   // ... and while the step walks
constexpr double kNearLogS = 1.0;         // a change of the near slot's verdict logged at most this often
constexpr double kListKeepM = 6.0;        // slots kept from the cover list within this of the pawn (flat)
constexpr std::size_t kListMax = 256;
bool gCoverReady = false;  // every name above resolved, with its shape (TryStartup)
bool gStepReady = false;   // ... and the step's stick

struct Pick {
    ue3::Object* link = nullptr;  // called only while alive and a CoverLink
    int index = -1;
    std::string name;             // "CoverLink_10 slot 0"
    tv::Vec3 at{};
    double yaw = 0.0;             // the slot's direction (into the cover), degrees
    tv::Kind kind = tv::Kind::None;
    bool enabled = true;
    bool fromGame = false;        // FindCover's
    std::string target;
    std::optional<tv::Vec3> targetAt;
    std::optional<double> topZ;   // the cover's top under the cue (one trace a pick)
    bool topTried = false;
    bool hasSpan = false;         // its stretch of the ledge (tv::LedgeSpans over its link's slots): reached from anywhere along it
    tv::Vec3 spanFrom{}, spanTo{};
    bool Same(Pick const& o) const { return link == o.link && index == o.index; }
    // What a refreshed copy of the same slot keeps from the old one (one trace a pick, the span from the list).
    void KeepFrom(Pick const& o) {
        topZ = o.topZ; topTried = o.topTried;
        if (!hasSpan && o.hasSpan) { hasSpan = true; spanFrom = o.spanFrom; spanTo = o.spanTo; }
    }
};
std::vector<Pick> gList;
double gListAt = -1e9;
ue3::Object* gListWorld = nullptr;
unsigned gListLinks = 0;
struct GameCover {
    bool found = false;                 // FindCover found cover near the pawn
    std::array<std::uint8_t, 56> info{};  // its CovPosInfo, the game's own output (a POD: no arrays or strings)
    std::optional<Pick> slot;           // the slot it chose (LtToRtPct under 0.5: the left one, as the game's actions pick)
};
struct NearCover {
    std::optional<Pick> pick;      // the slot the double A acts on
    GameCover cover;
    tv::CoverAnswers answers;
    tv::Kind admitted = tv::Kind::None;
    std::optional<double> headOffDeg;  // the head's yaw from the slot's direction, when asked with it
    double askedAt = -1e9;
    std::string loggedName;
    tv::Kind loggedAdmitted = tv::Kind::None;
    double loggedAt = -1e9;
    tv::StepReach reach;
    bool ladderNear = false;
    bool anchored = false;  // admitted on the cover list's slot itself, FindCover finding nothing: the vault with the pawn
                            // anchored on its marker, the climb by the slot's own reach spec (OnSlotMove)
};
NearCover gCoverNear;
struct CoverCounts {
    unsigned asks = 0, climbYes = 0, mantleYes = 0, doubleTaps = 0, commits = 0, commitsRefused = 0, wrongWrites = 0;
    unsigned steps = 0, stepMoves = 0, stepEnded = 0, ladderHandOffs = 0;
} gCoverCounts;
tv::StepWalk gStep;
std::optional<Pick> gStepPick;
double gStepAskedAt = -1e9;
tv::Kind gStepAdmitted = tv::Kind::None;
GameCover gStepCover;  // FindCover's answer at the step's last ask (the slot the game admitted)
bool gStepAnchored = false;  // ... or, FindCover finding nothing, admitted on the step's slot itself (OnSlotMove)
struct StepStick {
    bool active = false;
    tv::Stick stick;
    tv::Stick pawnStick;  // the same push in the pawn's frame (PlayerMoveCombat's aForward, aStrafe)
    double atS = -1e9;   // when the tick last set it (the input handler writes it only while fresh)
    unsigned writes = 0;
} gStepStick;
bool gCueShown = false;
std::string gCueWhy;
std::uint32_t gToldCueSerial = 0;
std::string gLastCover = "null";  // the last commit's line, for the status

std::string Fmt(tv::Vec3 const& v) { return std::format("({:.0f}, {:.0f}, {:.0f})", v.x, v.y, v.z); }
double Degrees(std::int32_t units) { return tv::SignedDegrees(static_cast<double>(units) * 360.0 / 65536.0); }
std::int32_t Units(double degrees) { return static_cast<std::int32_t>(std::lround(degrees * 65536.0 / 360.0)); }
bool IsCoverLink(ue3::Object* link) {
    return link != nullptr && ue3::runtime::IsAlive(link) && ue3::IsA(link, gCoverLinkClass);
}
std::optional<tv::Vec3> SlotPlace(ue3::Object* link, int index) {
    auto* fn = gSlotLocation.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!IsCoverLink(link) || !p.Valid() || !p.Set("SlotIdx", static_cast<std::int32_t>(index)) || !ue3::runtime::Call(link, fn, p))
        return std::nullopt;
    auto const v = p.Return<ue3::Vector>();
    if (!v || !std::isfinite(v->x) || !std::isfinite(v->y) || !std::isfinite(v->z)) return std::nullopt;
    return tv::Vec3{v->x, v->y, v->z};
}
std::optional<double> SlotFacing(ue3::Object* link, int index) {
    auto* fn = gSlotRotation.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!IsCoverLink(link) || !p.Valid() || !p.Set("SlotIdx", static_cast<std::int32_t>(index)) || !ue3::runtime::Call(link, fn, p))
        return std::nullopt;
    auto const r = p.Return<ue3::Rotator>();
    return r ? std::optional<double>(Degrees(r->yaw)) : std::nullopt;
}
// A slot of `link`: its flags, place, direction and target (the slot across the obstacle).
std::optional<Pick> PickOf(ue3::Object* link, int index, bool fromGame) {
    if (!IsCoverLink(link)) return std::nullopt;
    auto const slots = gLinkSlots.ElementsOf(link, 4096);
    void const* const slot = slots ? slots->At(index) : nullptr;
    if (slot == nullptr) return std::nullopt;
    Pick p;
    p.link = link;
    p.index = index;
    p.fromGame = fromGame;
    p.kind = tv::CoverSlotKind(gSlotCanMantle.ReadBool(slot).value_or(false), gSlotCanClimbUp.ReadBool(slot).value_or(false));
    p.enabled = gSlotEnabled.ReadBool(slot).value_or(true);
    auto const at = SlotPlace(link, index);
    auto const yaw = SlotFacing(link, index);
    if (!at || !yaw) return std::nullopt;
    p.at = *at;
    p.yaw = *yaw;
    p.name = std::format("{} slot {}", ue3::runtime::Get().NameText(link), index);
    void const* const target = gSlotMantleTarget.Address(slot);
    auto* targetLink = target != nullptr ? gTargetActor.Read<ue3::Object*>(target).value_or(nullptr) : nullptr;
    int const targetIndex = target != nullptr ? gTargetSlotIdx.Read<std::int32_t>(target).value_or(-1) : -1;
    if (IsCoverLink(targetLink) && targetIndex >= 0) {
        p.target = std::format("{} slot {}", ue3::runtime::Get().NameText(targetLink), targetIndex);
        p.targetAt = SlotPlace(targetLink, targetIndex);
    }
    return p;
}
// The level's cover list near the pawn: the slots that vault or climb within kListKeepM (a link prefiltered by its own place).
void RefreshList(tv::Vec3 pawn, double now) {
    if (gContext.world == gListWorld && now - gListAt < kListEveryS) return;
    gListAt = now;
    gListWorld = gContext.world;
    std::vector<Pick> list;
    unsigned links = 0;
    auto* link = gContext.world ? gCoverList.Read<ue3::Object*>(gContext.world).value_or(nullptr) : nullptr;
    while (link != nullptr && links < 8192 && list.size() < kListMax) {
        ++links;
        if (!IsCoverLink(link)) break;
        auto const linkAt = player::Location(link);
        bool const nearby = linkAt && std::hypot(linkAt->x - pawn.x, linkAt->y - pawn.y) < 3000.0 && std::abs(linkAt->z - pawn.z) < 1000.0;
        if (auto const slots = nearby ? gLinkSlots.ElementsOf(link, 4096) : std::nullopt) {
            // The link's slots that vault or climb, a gap's width past the kept distance so a kept slot's neighbour is known; the
            // others stay kind None in `ledge` and break the ledge there (tv::LedgeSpans).
            tv::LedgeRules const rules;
            std::vector<std::optional<Pick>> picks(static_cast<std::size_t>(slots->count));
            std::vector<tv::LedgeSlot> ledge(static_cast<std::size_t>(slots->count));
            bool any = false;
            for (std::int32_t i = 0; i < slots->count; ++i) {
                void const* const slot = slots->At(i);
                if (!gSlotCanMantle.ReadBool(slot).value_or(false) && !gSlotCanClimbUp.ReadBool(slot).value_or(false)) continue;
                auto const at = SlotPlace(link, i);
                if (!at || tv::LengthXY(*at - pawn) > (kListKeepM + rules.maxGapM) * 100.0) continue;
                auto& p = picks[static_cast<std::size_t>(i)] = PickOf(link, i, false);
                if (!p) continue;
                ledge[static_cast<std::size_t>(i)] = {p->at, p->yaw, p->kind, p->enabled};
                any = true;
            }
            std::vector<tv::LedgeSpan> const spans = any ? tv::LedgeSpans(ledge, rules) : std::vector<tv::LedgeSpan>{};
            for (std::size_t i = 0; i < picks.size() && list.size() < kListMax; ++i) {
                if (!picks[i] || tv::LengthXY(picks[i]->at - pawn) > kListKeepM * 100.0) continue;
                Pick p = std::move(*picks[i]);
                p.hasSpan = i < spans.size();
                if (p.hasSpan) { p.spanFrom = spans[i].from; p.spanTo = spans[i].to; }
                // Keep a slot's traced top across refreshes.
                for (Pick const& old : gList) if (old.Same(p)) { p.topZ = old.topZ; p.topTried = old.topTried; }
                list.push_back(std::move(p));
            }
        }
        link = gNextCoverLink.Read<ue3::Object*>(link).value_or(nullptr);
    }
    gList = std::move(list);
    gListLinks = links;
}
// The game's own FindCover(bWideCheck) on the default mode (the same call its vault and climb actions make), and its slot.
GameCover FindGameCover(ue3::Object* mode) {
    GameCover out;
    auto* fn = gFindCover.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (mode == nullptr || !p.Valid() || !p.SetBool("bWideCheck", true) || !ue3::runtime::Call(mode, fn, p) || p.ReturnBool() != true)
        return out;
    void const* const info = gFoundCover.Address(p.Data());
    if (info == nullptr) return out;
    std::memcpy(out.info.data(), info, out.info.size());
    out.found = true;
    auto* link = gFoundLink.Read<ue3::Object*>(info).value_or(nullptr);
    int const lt = gFoundLt.Read<std::int32_t>(info).value_or(-1);
    int const rt = gFoundRt.Read<std::int32_t>(info).value_or(-1);
    float const pct = gFoundPct.Read<float>(info).value_or(0.0f);
    out.slot = PickOf(link, pct < 0.5f ? lt : rt, true);
    return out;
}
// The head's flat yaw in the world (degrees), from the view the mod drew this tick (ME2's HeadYaw).
std::optional<double> HeadYaw() {
    auto const frame = view_anchor::Current();
    if (!frame) return std::nullopt;
    engine::Basis const axes = engine::OrientationToWorld(*frame, frame->head.orientation);
    if (std::hypot(axes.forward.x, axes.forward.y) < 1e-3) return std::nullopt;
    return std::atan2(axes.forward.y, axes.forward.x) * 180.0 / 3.14159265358979323846;
}
struct CoverCall {
    ue3::Object* object = nullptr;
    ue3::Function* function = nullptr;
    ue3::Params* params = nullptr;
};
void CoverThunk(void* context) {
    auto* const c = static_cast<CoverCall*>(context);
    ue3::runtime::Call(c->object, c->function, *c->params);
}
// A CovPosInfo test (CanPerformClimb, CanPerformMantle) for FindCover's answer, asked as ME2 asks out of cover: with
// `outOfCover`, m_bCanMantleOutsideOfCover set and the stick pushed forward (RemappedJoyUp 1, RemappedJoyRight 0) for the call;
// with `facingYaw`, the pawn's yaw that for the call. All journalled, all put back in one_call's __finally.
std::optional<bool> AskCoverTest(ue3::FunctionRef& test, ue3::FieldRef& infoField, GameCover const& cover, bool outOfCover,
    std::optional<double> facingYaw) {
    auto* fn = test.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    void* const info = p.Valid() ? infoField.Address(p.Data()) : nullptr;
    if (!cover.found || info == nullptr || gContext.pc == nullptr || gContext.pawn == nullptr) return std::nullopt;
    std::memcpy(info, cover.info.data(), cover.info.size());
    one_call::Writes writes;
    if (outOfCover) {
        auto const* flag = gCanMantleOutside.Get();
        if (flag == nullptr || flag->boolMask == 0) return std::nullopt;
        auto* const word = reinterpret_cast<std::uint8_t*>(gContext.pc) + flag->offset;
        float* const up = gRemappedUp.In<float>(gContext.pc);
        float* const right = gRemappedRight.In<float>(gContext.pc);
        if (up == nullptr || right == nullptr) return std::nullopt;
        writes.Add(word, flag->boolMask, flag->boolMask);
        writes.AddFloat(up, 1.0f);
        writes.AddFloat(right, 0.0f);
        write_journal::Wrote("Traversal.LE3.m_bCanMantleOutsideOfCover (one call)", word, 4);
        write_journal::Wrote("Traversal.LE3.RemappedJoyUp (one call)", up, sizeof(float));
        write_journal::Wrote("Traversal.LE3.RemappedJoyRight (one call)", right, sizeof(float));
    }
    if (facingYaw) {
        if (auto* const rotation = gActorRotation.In<ue3::Rotator>(gContext.pawn)) {
            writes.AddInt(&rotation->yaw, Units(*facingYaw));
            write_journal::Wrote("Traversal.LE3.Rotation.Yaw (one call)", &rotation->yaw, sizeof(std::int32_t));
        }
    }
    CoverCall call{gContext.pc, fn, &p};
    gCoverCounts.wrongWrites += static_cast<unsigned>(one_call::Call(writes, &CoverThunk, &call));
    return p.ReturnBool();
}
// The pawn's anchor (Engine.Pawn.Anchor) and Engine.Pawn.SetAnchor (the game's own native, which also keeps its bookkeeping).
ue3::Object* PawnAnchor() {
    return gContext.pawn != nullptr ? gPawnAnchor.Read<ue3::Object*>(gContext.pawn).value_or(nullptr) : nullptr;
}
bool SetPawnAnchor(ue3::Object* anchor, char const* why) {
    auto* fn = gSetAnchor.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (gContext.pawn == nullptr || !p.Valid() || (anchor != nullptr && !ue3::runtime::IsAlive(anchor)) ||
        !p.Set("NewAnchor", anchor) || !ue3::runtime::Call(gContext.pawn, fn, p))
        return false;
    write_journal::Wrote(why, gContext.pawn, 0);
    return true;
}
unsigned gAnchorsPutBack = 0, gAnchorsCleared = 0;
// The mantle action's own admission (BioPawn.CanDoCustomAction(31) -> SFXCustomAction_MantleOverCoverBase -> CanPerformMantleSlow
// on the action's MyMantleInfo, anchored on FindCover's slot when the pawn has no valid anchor): what MantleCover's start asks.
// Its anchor is put back as it was (an ask, not a move: the climb's admission needs the pawn unanchored, the squad's paths too).
std::optional<bool> AskMantleAction() {
    auto* fn = gCanDoAction.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (gContext.pawn == nullptr || !p.Valid() || !p.Set("CAction", kActionMantle)) return std::nullopt;
    ue3::Object* const anchor = PawnAnchor();
    if (!ue3::runtime::Call(gContext.pawn, fn, p)) return std::nullopt;
    if (PawnAnchor() != anchor && SetPawnAnchor(anchor, "Traversal.LE3.Anchor put back after the mantle's ask (SetAnchor)")) ++gAnchorsPutBack;
    return p.ReturnBool();
}
// The game's answers in ME3's order (climb, then the mantle): `facingYaw` for the climb's test (the head's, the slot's in the step).
tv::CoverAnswers AskCover(GameCover const& cover, std::optional<double> facingYaw) {
    tv::CoverAnswers a;
    ++gCoverCounts.asks;
    if (!cover.found || !cover.slot) return a;
    a.climb = AskCoverTest(gCanClimb, gClimbCoverInfo, cover, true, facingYaw);
    a.mantle = AskMantleAction();
    gCoverCounts.climbYes += a.climb.value_or(false) ? 1u : 0u;
    gCoverCounts.mantleYes += a.mantle.value_or(false) ? 1u : 0u;
    return a;
}
std::string Answer(std::optional<bool> const& v) { return !v ? "can't be asked" : *v ? "yes" : "no"; }
// FindCover finds nothing at some vault slots the cover list has, even with the pawn on the slot (Mars' parking from one side,
// the gondolas both ways: research/81 section 9.9), so the mantle action, which anchors on FindCover's slot, admits nothing. The
// game's other way in: CanPerformMantleSlow takes the slot from the pawn's anchor when that is valid (the anchor its LeaveCover
// leaves on the slot's marker). So for a vault slot of the cover list with the pawn within kAnchorOnSlotM of it, the pawn is
// anchored on the slot's marker for the ask: kept for the commit if the mantle is admitted, put back if not.
constexpr double kAnchorOnSlotM = 0.35;
ue3::Object* SlotMarkerOf(Pick const& p) {
    if (!IsCoverLink(p.link)) return nullptr;
    auto const slots = gLinkSlots.ElementsOf(p.link, 4096);
    void const* const slot = slots ? slots->At(p.index) : nullptr;
    auto* const marker = slot != nullptr ? gSlotMarker.Read<ue3::Object*>(slot).value_or(nullptr) : nullptr;
    return marker != nullptr && ue3::runtime::IsAlive(marker) ? marker : nullptr;
}
// ---- The climb locked on its slot (above, at gPawnActions) ----
// A handle the class package may not have loaded yet: resolved on use, retried after a miss.
template <class Ref>
auto* Resolved(Ref& ref) {
    auto* const got = ref.Get();
    if (got == nullptr) ref.Reset();
    return got;
}
// The slot's own climb: its marker's reach spec to its MantleTarget (the game's GetReachSpecTo), the path the climb action takes
// from that slot in cover. Null: the slot has no marker, no target or no authored reach spec between them.
ue3::Object* SlotClimbPath(Pick const& p, ue3::Object** markerOut = nullptr) {
    ue3::Object* const marker = SlotMarkerOf(p);
    auto const slots = marker != nullptr ? gLinkSlots.ElementsOf(p.link, 4096) : std::nullopt;
    void const* const slot = slots ? slots->At(p.index) : nullptr;
    void const* const target = slot != nullptr ? gSlotMantleTarget.Address(slot) : nullptr;
    ue3::Object* const dest = target != nullptr ? gTargetActor.Read<ue3::Object*>(target).value_or(nullptr) : nullptr;
    auto* fn = Resolved(gReachSpecTo);
    if (dest == nullptr || fn == nullptr || !ue3::runtime::IsAlive(dest)) return nullptr;
    ue3::Params params(ue3::runtime::Get(), fn);
    if (!params.Valid() || !params.Set("Nav", dest) || !ue3::runtime::Call(marker, fn, params)) return nullptr;
    ue3::Object* const spec = params.Return<ue3::Object*>().value_or(nullptr);
    if (spec == nullptr || !ue3::runtime::IsAlive(spec)) return nullptr;
    if (markerOut != nullptr) *markerOut = marker;
    return spec;
}
// Shepard's climb action (SFXCustomAction_PlayerMantleUp) among the pawn's custom actions, or null.
ue3::Object* ClimbAction() {
    if (gContext.pawn == nullptr || Resolved(gMantleUpClass) == nullptr) return nullptr;
    auto const list = gPawnActions.ElementsOf(gContext.pawn, 512);
    if (!list || list->stride != static_cast<std::int32_t>(sizeof(void*))) return nullptr;
    for (std::int32_t i = 0; i < list->count; ++i) {
        ue3::Object* const a = *static_cast<ue3::Object**>(list->At(i));
        if (a != nullptr && ue3::runtime::IsAlive(a) && ue3::IsA(a, gMantleUpClass)) return a;
    }
    return nullptr;
}
struct ClimbLock {
    ue3::Object* action = nullptr;  // set: the action's MovementPath and StartingSlot are ours until Release
    ue3::Object* path = nullptr;
    ue3::Object* slot = nullptr;
    ue3::Object* oldPath = nullptr;
    ue3::Object* oldSlot = nullptr;
    char const* why = "";           // when not locked
};
unsigned gClimbLocks = 0, gClimbLocksPutBack = 0;
ClimbLock LockClimbOn(Pick const& p) {
    ClimbLock lock;
    ue3::Object* marker = nullptr;
    ue3::Object* const path = SlotClimbPath(p, &marker);
    ue3::Object* const action = path != nullptr ? ClimbAction() : nullptr;
    ue3::Object** const pathField = action != nullptr && Resolved(gMovePath) != nullptr ? gMovePath.In<ue3::Object*>(action) : nullptr;
    ue3::Object** const slotField = action != nullptr && Resolved(gStartingSlot) != nullptr ? gStartingSlot.In<ue3::Object*>(action) : nullptr;
    if (path == nullptr) { lock.why = "the slot has no reach spec to its target"; return lock; }
    if (pathField == nullptr || slotField == nullptr) { lock.why = "the climb action or its fields not found"; return lock; }
    lock.oldPath = *pathField;
    lock.oldSlot = *slotField;
    *pathField = path;
    write_journal::Wrote("Traversal.LE3.climb action's MovementPath (the slot's reach spec)", pathField, sizeof(void*));
    *slotField = marker;
    write_journal::Wrote("Traversal.LE3.climb action's StartingSlot (the slot's marker)", slotField, sizeof(void*));
    lock.action = action;
    lock.path = path;
    lock.slot = marker;
    ++gClimbLocks;
    return lock;
}
// No action began: the action's fields as they were (only where they still hold ours).
void ReleaseClimbLock(ClimbLock const& lock) {
    if (lock.action == nullptr || !ue3::runtime::IsAlive(lock.action)) return;
    if (auto** const f = gMovePath.In<ue3::Object*>(lock.action); f != nullptr && *f == lock.path) {
        *f = lock.oldPath;
        write_journal::Wrote("Traversal.LE3.climb action's MovementPath put back", f, sizeof(void*));
    }
    if (auto** const f = gStartingSlot.In<ue3::Object*>(lock.action); f != nullptr && *f == lock.slot) {
        *f = lock.oldSlot;
        write_journal::Wrote("Traversal.LE3.climb action's StartingSlot put back", f, sizeof(void*));
    }
    ++gClimbLocksPutBack;
}
unsigned gAnchoredAsks = 0, gAnchoredYes = 0;
std::optional<bool> AskAnchoredMantle(Pick const& p) {
    auto const at = player::Location(gContext.pawn);
    if (p.kind != tv::Kind::Vault || !at || tv::LengthXY(p.at - tv::Vec3{at->x, at->y, at->z}) > kAnchorOnSlotM * 100.0) return std::nullopt;
    ue3::Object* const marker = SlotMarkerOf(p);
    ue3::Object* const old = PawnAnchor();
    if (marker == nullptr || !SetPawnAnchor(marker, "Traversal.LE3.Anchor on the cover list's slot marker (SetAnchor)")) return std::nullopt;
    ++gAnchoredAsks;
    auto const yes = AskMantleAction();
    if (yes.value_or(false)) ++gAnchoredYes;
    // Always restore after an ask: passive polling must not leave the pawn anchored to a slot the player never vaulted.
    if (PawnAnchor() != old) SetPawnAnchor(old, "Traversal.LE3.Anchor put back after ask (SetAnchor)");
    return yes;
}
// FindCover found nothing, the pawn on the cover list's slot (within kAnchorOnSlotM): the move admitted on the slot itself. The
// vault by the anchored ask (above); the climb up by the slot's own reach spec, the path the commit locks the climb action on (the
// climb's admission out of cover asks nothing else once its path is set; tonight's Earth climbs that FindCover missed from 0.5 m
// stood on such slots). Disabled slots never.
tv::Kind OnSlotMove(Pick const& p) {
    if (p.kind == tv::Kind::Vault) return AskAnchoredMantle(p).value_or(false) ? tv::Kind::Vault : tv::Kind::None;
    auto const at = player::Location(gContext.pawn);
    if (p.kind != tv::Kind::ClimbUp || !p.enabled || !at || tv::LengthXY(p.at - tv::Vec3{at->x, at->y, at->z}) > kAnchorOnSlotM * 100.0)
        return tv::Kind::None;
    return SlotClimbPath(p) != nullptr && ClimbAction() != nullptr ? tv::Kind::ClimbUp : tv::Kind::None;
}

// Where the player stands for the step's reach: the view's place (the pawn can sit 0.4 m from it), else the pawn's; facing: the head's.
tv::StepSettings StepSettingsNow() {
    tv::StepSettings s;
    s.enabled = gSettings.stepTo && gStepReady;
    s.reachM = gSettings.stepReachM;
    s.facingDeg = gSettings.stepFacingDeg;
    return s;
}
tv::StepReach ReachFor(Pick const& pick) {
    auto const frame = view_anchor::Current();
    auto const at = player::Location(gContext.pawn);
    auto const rot = player::Rotation(gContext.pawn);
    auto const head = HeadYaw();
    if ((!frame && !at) || (!head && !rot)) return {};
    tv::Vec3 const from = frame ? tv::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z} : tv::Vec3{at->x, at->y, at->z};
    double const yaw = head ? *head : Degrees(rot->yaw);
    // Anywhere along the slot's stretch of the ledge (2026-12-21): the step walks Shepard to the slot itself.
    return pick.hasSpan ? tv::MayStepAlong(from, yaw, pick.at, pick.yaw, pick.spanFrom, pick.spanTo, StepSettingsNow())
                        : tv::MayStepTo(from, yaw, pick.at, pick.yaw, StepSettingsNow());
}
bool LadderNear(tv::ClimbSettings const& climb) {
    if (FindLadder()) return true;
    auto const at = player::Location(gContext.pawn);
    return climb.climb != tv::Climb::Use && at &&
        ClimbNearest({at->x, at->y, at->z}, (std::max)(climb.climbReachM * 1.6, 1.6) * 100.0).has_value();
}
// The slot near the pawn, and (every kAskEveryS) the game's answers for FindCover's cover.
void UpdateCoverNear(tv::ClimbSettings const& climb, double now) {
    auto const at = player::Location(gContext.pawn);
    if (!at) { gCoverNear = {}; return; }
    tv::Vec3 const pawn{at->x, at->y, at->z};
    RefreshList(pawn, now);
    gCoverNear.ladderNear = LadderNear(climb);
    bool const asking = now - gCoverNear.askedAt >= kAskEveryS;
    if (asking) {
        gCoverNear.askedAt = now;
        gCoverNear.cover = FindGameCover(Mode());
        std::optional<double> facing;
        if (gSettings.headFacing) facing = HeadYaw();
        gCoverNear.answers = gCoverNear.cover.slot && gCoverNear.cover.slot->kind != tv::Kind::None
            ? AskCover(gCoverNear.cover, facing) : tv::CoverAnswers{};
        gCoverNear.admitted = tv::ChooseCoverMove(gCoverNear.answers);
        gCoverNear.headOffDeg.reset();
        if (facing && gCoverNear.cover.slot) gCoverNear.headOffDeg = std::abs(tv::SignedDegrees(*facing - gCoverNear.cover.slot->yaw));
    }
    std::vector<tv::SlotCandidate> candidates;
    std::vector<Pick const*> picks;
    if (gCoverNear.cover.slot) {
        // FindCover's slot takes its stretch of the ledge from the list's copy of it.
        for (Pick const& p : gList) if (p.Same(*gCoverNear.cover.slot)) gCoverNear.cover.slot->KeepFrom(p);
        Pick const& g = *gCoverNear.cover.slot;
        candidates.push_back({g.at, g.kind, g.enabled, true, g.hasSpan, g.spanFrom, g.spanTo});
        picks.push_back(&g);
    }
    for (Pick const& p : gList) {
        candidates.push_back({p.at, p.kind, p.enabled, false, p.hasSpan, p.spanFrom, p.spanTo});
        picks.push_back(&p);
    }
    int const best = tv::PickSlot(pawn, candidates, gSettings.reachM);
    std::optional<Pick> next = best >= 0 ? std::optional<Pick>(*picks[static_cast<std::size_t>(best)]) : std::nullopt;
    if (next && gCoverNear.pick && next->Same(*gCoverNear.pick)) next->KeepFrom(*gCoverNear.pick);
    else if (next) for (Pick const& p : gList) if (p.Same(*next)) next->KeepFrom(p);
    gCoverNear.pick = std::move(next);
    gCoverNear.reach = gCoverNear.pick ? ReachFor(*gCoverNear.pick) : tv::StepReach{};
    // FindCover found nothing: the cover list's slot under the pawn, its move admitted on the slot itself (OnSlotMove, above).
    if (asking) {
        tv::Kind const onSlot = !gCoverNear.cover.slot && gCoverNear.pick && gCoverNear.admitted == tv::Kind::None
            ? OnSlotMove(*gCoverNear.pick) : tv::Kind::None;
        gCoverNear.anchored = onSlot != tv::Kind::None;
        if (gCoverNear.anchored) gCoverNear.admitted = onSlot;
    }
    // Each change of the slot or the game's verdict, at most once a second: what was found, how far, and each test's answer (the
    // climb's test also as the game answers it alone, without ME2's out-of-cover writes, for the record).
    std::string const name = gCoverNear.pick ? gCoverNear.pick->name : std::string();
    if ((name != gCoverNear.loggedName || gCoverNear.admitted != gCoverNear.loggedAdmitted) && now - gCoverNear.loggedAt >= kNearLogS) {
        gCoverNear.loggedName = name;
        gCoverNear.loggedAdmitted = gCoverNear.admitted;
        gCoverNear.loggedAt = now;
        if (!gCoverNear.pick) {
            log::Info("traversal LE3: no slot that vaults or climbs within {:.1f} m (FindCover {}; {} slots of the cover list within "
                      "{:.0f} m, {} links walked)", gSettings.reachM, gCoverNear.cover.found ? "found cover that doesn't" : "found nothing",
                gList.size(), kListKeepM, gListLinks);
        } else {
            Pick const& p = *gCoverNear.pick;
            std::string game = !gCoverNear.anchored ? "FindCover found nothing"
                : gCoverNear.admitted == tv::Kind::ClimbUp ? "FindCover found nothing; on the slot, its own reach spec to its target climbs"
                : "FindCover found nothing; with the pawn anchored on the slot's marker the mantle action's CanPerformMantleSlow yes";
            if (gCoverNear.cover.slot) {
                auto const alone = AskCoverTest(gCanClimb, gClimbCoverInfo, gCoverNear.cover, false, std::nullopt);
                auto const mantle = AskCoverTest(gCanMantle, gMantleCoverInfo, gCoverNear.cover, true,
                    gSettings.headFacing ? HeadYaw() : std::nullopt);
                game = std::format("FindCover's slot {} ({}, {:.2f} m from the pawn): CanPerformClimb {} (alone {}), the mantle action's "
                    "CanPerformMantleSlow {}, CanPerformMantle {}{}", gCoverNear.cover.slot->name, tv::Name(gCoverNear.cover.slot->kind),
                    tv::LengthXY(gCoverNear.cover.slot->at - pawn) / 100.0, Answer(gCoverNear.answers.climb), Answer(alone),
                    Answer(gCoverNear.answers.mantle), Answer(mantle),
                    gCoverNear.headOffDeg ? std::format("; asked with the head's facing, {:.0f} deg off the slot", *gCoverNear.headOffDeg) : "");
            }
            log::Info("traversal LE3: next to {} ({}{}, {}): {:.2f} m from the pawn; {}; the game {}; the step {}", p.name, tv::Name(p.kind),
                p.target.empty() ? std::string() : " over to " + p.target, p.fromGame ? "the game's FindCover" : "the cover list",
                tv::LengthXY(p.at - pawn) / 100.0, game, gCoverNear.admitted != tv::Kind::None
                    ? std::format("admits the {} from here", tv::Name(gCoverNear.admitted)) : std::string("admits nothing from here"),
                gCoverNear.reach.ok ? std::format("may begin ({:.2f} m, the head {:.0f} deg off)", gCoverNear.reach.distanceM, gCoverNear.reach.offDeg)
                                    : std::format("can't ({}: {:.2f} m, the head {:.0f} deg off)", gCoverNear.reach.why, gCoverNear.reach.distanceM,
                                          gCoverNear.reach.offDeg));
        }
    }
}
// The pawn turned to the slot's direction before the move (ME2's rule with [Traversal] facing = head: admitted with the head's
// facing, the move plays along the pawn's).
bool SetPawnRotation(ue3::Rotator const& rotation, char const* why) {
    auto* fn = gSetRotation.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (fn == nullptr || !p.Valid() || !p.Set("NewRotation", rotation) || !ue3::runtime::Call(gContext.pawn, fn, p)) return false;
    write_journal::Wrote(why, gContext.pawn, 0);
    return true;
}
// Returns the rotation it had when it turned the pawn (to put back), nullopt when it didn't.
std::optional<ue3::Rotator> TurnPawnTo(Pick const& pick) {
    auto const was = player::Rotation(gContext.pawn);
    if (!gSettings.headFacing || gSetRotation.Get() == nullptr || !was) return std::nullopt;
    double const off = std::remainder(Degrees(was->yaw) - pick.yaw, 360.0);
    if (std::abs(off) <= 1.0) return std::nullopt;
    if (!SetPawnRotation(ue3::Rotator{0, Units(pick.yaw), 0}, "Traversal.LE3.turn (SetRotation)")) return std::nullopt;
    log::Info("traversal LE3: the pawn turned {:+.0f} deg to {}'s direction before the move", -off, pick.name);
    return was;
}
// The game's own move for the slot it admitted: ClimbCover (33) or MantleCover (31) on the default mode.
std::string CommitCover(tv::Kind kind, Pick const& pick, Link const& link, char const* how) {
    Refresh(link);
    char const* const call = kind == tv::Kind::ClimbUp ? "ClimbCover" : "MantleCover";
    if (auto const* why = Guard(link)) return std::format("traversal LE3: {}: {} refused: {}", how, call, why);
    auto* mode = Mode();
    if (!mode) return "traversal LE3: default mode missing/owner mismatch";
    ue3::Function* const fn = kind == tv::Kind::ClimbUp ? gClimb.Get() : gVault.Get();
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid()) return "traversal LE3: request parameters unavailable";
    if (!gLife.Request(gContext.generation, Now())) return "traversal LE3: request already pending";
    gRequested = kind == tv::Kind::ClimbUp ? "climb" : "vault";
    gTarget = pick.name + (pick.target.empty() ? std::string() : " -> " + pick.target);
    gActionName.clear(); gActionId = 0; gRecoveredAt = 0;
    gCameraYawStart.reset(); gCameraYawDelta = 0;
    if (auto const pov = player::CameraPov(player::Camera(gContext.pc)); pov && pov->rotation)
        gCameraYawStart = tv::SignedDegrees(static_cast<double>(pov->rotation->yaw) * 360 / 65536);
    gRecovered = false;
    std::optional<ue3::Rotator> const turnedFrom = TurnPawnTo(pick);
    ++gCoverCounts.commits;
    // Both moves locked on the slot the game approved, so the game's second search at the start (after the turn) can't lose it:
    // the climb's action is given that slot's path (LockClimbOn); the vault's admission (CanPerformMantleSlow) takes a valid
    // anchor's slot before it searches, so the pawn is anchored on that slot's marker. Both put back if no action began.
    // The climb's lock failing, the old way: its admission takes FindCover's slot only with no valid anchor, so an anchor (a
    // vault's landing, a script's) is cleared for the call.
    ClimbLock const lock = kind == tv::Kind::ClimbUp ? LockClimbOn(pick) : ClimbLock{};
    bool const oldClimb = kind == tv::Kind::ClimbUp && lock.action == nullptr;
    ue3::Object* const anchor = (oldClimb || kind == tv::Kind::Vault) ? PawnAnchor() : nullptr;
    bool const cleared = oldClimb && anchor != nullptr && SetPawnAnchor(nullptr, "Traversal.LE3.Anchor cleared for the climb (SetAnchor)");
    if (cleared) ++gAnchorsCleared;
    ue3::Object* const slotMarker = kind == tv::Kind::Vault ? SlotMarkerOf(pick) : nullptr;
    bool const anchored = slotMarker != nullptr && slotMarker != anchor &&
        SetPawnAnchor(slotMarker, "Traversal.LE3.Anchor on the approved slot's marker for commit (SetAnchor)");
    // The turn can lose the vault the game admitted as the pawn stood (Earth's tutorial barrier, CoverLink_10 slots 1 and 2,
    // 2026-12-20: CanPerformMantleSlow yes, then six MantleCovers each right after a +15 degree turn began nothing, while the
    // unturned vault at CoverLink_5 began at once). MantleCover's StartCustomAction(31) asks exactly the mantle action's
    // admission, so it is asked again after the turn; a no puts the pawn's rotation back for the call.
    if (kind == tv::Kind::Vault && turnedFrom && !AskMantleAction().value_or(false) &&
        SetPawnRotation(*turnedFrom, "Traversal.LE3.turn put back (SetRotation)")) {
        log::Info("traversal LE3: the mantle action refused the vault at {} with the pawn turned to the slot's direction: turned back, "
                  "it now says {}", pick.name, Answer(AskMantleAction()));
    }
    if (!ue3::runtime::Call(mode, fn, p)) {
        if (cleared || anchored) SetPawnAnchor(anchor, "Traversal.LE3.Anchor put back (SetAnchor)");
        ReleaseClimbLock(lock);
        gLife.Cancel(); ++gCoverCounts.commitsRefused; return "traversal LE3: dispatch failed";
    }
    Observe();
    bool const began = gLife.phase == tv::ActionPhase::Started;
    if (!began && cleared && PawnAnchor() == nullptr) SetPawnAnchor(anchor, "Traversal.LE3.Anchor put back (SetAnchor)");
    if (!began && anchored && PawnAnchor() == slotMarker) SetPawnAnchor(anchor, "Traversal.LE3.Anchor put back (SetAnchor)");
    if (!began) ReleaseClimbLock(lock);
    if (kind == tv::Kind::ClimbUp)
        log::Info("traversal LE3: the climb at {} {}{}", pick.name, lock.action != nullptr ? "locked on the slot's own path (its reach spec "
            "to its target, the action's MovementPath)" : std::format("not locked on the slot ({}): the action searches again", lock.why),
            began ? "" : std::format("; ClimbCover began nothing (the pawn's custom action {}){}",
                gCurrent.Read<std::int32_t>(gContext.pawn).value_or(-1), lock.action != nullptr ? ", the path put back" : ""));
    if (cleared) log::Info("traversal LE3: the pawn's anchor {} cleared for the climb's admission (it takes FindCover's slot only "
        "unanchored){}", ue3::runtime::Get().NameText(anchor), began ? "" : "; put back: no action began");
    if (!began) ++gCoverCounts.commitsRefused;
    // Why the game's start said no, asked at once: its admission (CanDoCustomAction) or the action running (the override rule).
    if (!began && kind == tv::Kind::Vault)
        log::Info("traversal LE3: MantleCover began nothing at {}: the mantle action now says {}, the pawn's custom action {}{}",
            pick.name, Answer(AskMantleAction()), gCurrent.Read<std::int32_t>(gContext.pawn).value_or(-1),
            turnedFrom ? " (turned to the slot for the call)" : "");
    gNote = std::format("{} dispatched by {}", gRequested, how);
    gLastCover = std::format("{}: {}({}) {}", how, call, gTarget, began ? std::format("began the game's custom action {} ({})", gActionId,
        gActionName) : std::format("was called, but no custom action began ({})", tv::Name(gLife.phase)));
    return "traversal LE3: " + gLastCover;
}
// ---- The step to the slot (vr::traversal::StepWalk, ME2's rule and settings) ----
void EndStep(char const* why, double now, std::optional<double> fromPawnM) {
    gStep.Cancel();
    gStepStick.active = false;
    ++gCoverCounts.stepEnded;
    std::string view;
    if (auto const frame = view_anchor::Current(); frame && gStepPick)
        view = std::format(", the view {:.2f} m", tv::LengthXY(gStepPick->at - tv::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z}) / 100.0);
    log::Info("traversal LE3: the step to {} ended after {:.2f} s, {:.2f} m walked{}{}, the stick written {} times: {}",
        gStepPick ? gStepPick->name : std::string("?"), gStep.Elapsed(now), gStep.Walked(),
        fromPawnM ? std::format(", the pawn {:.2f} m from the slot", *fromPawnM) : std::string(), view, gStepStick.writes, why);
}
bool StartStep(Pick const& pick, tv::StepReach const& reach, double now) {
    auto const at = player::Location(gContext.pawn);
    if (!reach.ok || !at) return false;
    double const fromPawn = tv::LengthXY(pick.at - tv::Vec3{at->x, at->y, at->z}) / 100.0;
    gStep.Start(now, fromPawn);
    gStepPick = pick;
    gStepAskedAt = -1e9;
    gStepAdmitted = tv::Kind::None;
    gStepCover = {};
    gStepAnchored = false;
    gStepStick = {};
    ++gCoverCounts.steps;
    log::Info("traversal LE3: double tap {:.2f} m from {} (the pawn {:.2f} m from it), the head {:.0f} deg off its direction: the game "
              "doesn't admit the {} from here, so Shepard steps to it first (the game's own walk, the mod's stick; yours takes over)",
        reach.distanceM, pick.name, fromPawn, reach.offDeg, tv::Name(pick.kind));
    return true;
}
void TickStep(Link const& link, double now) {
    if (!gStep.Active() || !gStepPick) { gStepStick.active = false; return; }
    char const* const cancel = link.authoredSeated ? (link.sceneWhy != nullptr ? link.sceneWhy : "the scene blocks it")
        : link.menuOpen ? "a menu opened"
        : gContext.mode != 0 ? "not on foot"
        : Moving() ? "a move began"
        : !link.headTrackedView ? "no head-tracked view"
        : nullptr;
    auto const at = player::Location(gContext.pawn);
    auto const camera = player::Rotation(gContext.pc);
    if (cancel != nullptr || !at || !camera) {
        EndStep(cancel != nullptr ? cancel : "Shepard's or the camera's place unknown", now, std::nullopt);
        return;
    }
    tv::Vec3 const pawn{at->x, at->y, at->z};
    double const fromPawn = tv::LengthXY(gStepPick->at - pawn) / 100.0;
    if (now - gStepAskedAt >= kStepAskEveryS) {
        gStepAskedAt = now;
        gStepCover = FindGameCover(Mode());
        // Facing the slot: the commit turns the pawn to it.
        gStepAdmitted = gStepCover.slot && gStepCover.slot->kind != tv::Kind::None
            ? tv::ChooseCoverMove(AskCover(gStepCover, gStepPick->yaw)) : tv::Kind::None;
        // FindCover found nothing: on the slot, its move admitted on the slot itself (OnSlotMove).
        tv::Kind const onSlot = !gStepCover.slot ? OnSlotMove(*gStepPick) : tv::Kind::None;
        gStepAnchored = onSlot != tv::Kind::None;
        if (gStepAnchored) gStepAdmitted = onSlot;
    }
    auto const controllers = vr::controllers::Latest();
    double const own = controllers.active ? std::hypot(controllers.left.stickX, controllers.left.stickY) : 0.0;
    tv::StepSettings const settings = StepSettingsNow();
    tv::StepEnd const end = gStep.Step(now, fromPawn, gStepAdmitted != tv::Kind::None, own, settings);
    if (end == tv::StepEnd::None) {
        gStepStick.active = true;
        gStepStick.stick = tv::StickToward(pawn, gStepPick->at, Degrees(camera->yaw), settings);
        auto const pawnRotation = player::Rotation(gContext.pawn);
        gStepStick.pawnStick = tv::StickToward(pawn, gStepPick->at, Degrees(pawnRotation ? pawnRotation->yaw : camera->yaw), settings);
        gStepStick.atS = now;
        return;
    }
    EndStep(tv::Name(end), now, fromPawn);
    if (end == tv::StepEnd::Admitted && gStepCover.slot) {
        ++gCoverCounts.stepMoves;
        log::Info("{}", CommitCover(gStepAdmitted, *gStepCover.slot, link, "the step's end"));
    } else if (end == tv::StepEnd::Admitted && gStepAnchored) {
        ++gCoverCounts.stepMoves;
        log::Info("{}", CommitCover(gStepAdmitted, *gStepPick, link, "the step's end (on the slot)"));
    }
}
// The step's stick into the player's input right after BioPlayerInput.PlayerInput read the pad (script calls it from PlayerTick,
// the engine through ProcessEvent). Only the local player's input, only while the step keeps it fresh.
void WriteStepStick(ue3::Object* input) {
    if (!gStepStick.active || Now() - gStepStick.atS > 0.25 || input == nullptr || gContext.pc == nullptr ||
        ue3::runtime::Get().OuterOf(input) != gContext.pc)
        return;
    float* const up = gJoyUp.In<float>(input);
    float* const right = gJoyRight.In<float>(input);
    ue3::Vector* const stick = gMoveStick.In<ue3::Vector>(input);
    float* const mag = gMoveStickMag.In<float>(input);
    float* const remappedUp = gRemappedUp.In<float>(gContext.pc);
    float* const remappedRight = gRemappedRight.In<float>(gContext.pc);
    if (up == nullptr || right == nullptr || remappedUp == nullptr || remappedRight == nullptr) return;
    *up = *remappedUp = gStepStick.stick.up;
    *right = *remappedRight = gStepStick.stick.right;
    write_journal::Wrote("Traversal.LE3.step RawJoyUp", up, sizeof(float));
    write_journal::Wrote("Traversal.LE3.step RawJoyRight", right, sizeof(float));
    write_journal::Wrote("Traversal.LE3.step RemappedJoyUp", remappedUp, sizeof(float));
    write_journal::Wrote("Traversal.LE3.step RemappedJoyRight", remappedRight, sizeof(float));
    if (stick != nullptr) {
        stick->x = gStepStick.stick.up;
        stick->y = gStepStick.stick.right;
        write_journal::Wrote("Traversal.LE3.step MoveStick", stick, sizeof(ue3::Vector));
    }
    if (mag != nullptr) {
        *mag = std::hypot(gStepStick.stick.up, gStepStick.stick.right);
        write_journal::Wrote("Traversal.LE3.step MoveStickMag", mag, sizeof(float));
    }
    // The combat walk's direction (PlayerMoveCombat: aForward * X + aStrafe * Y of the pawn's axes, normalised).
    if (float* const forward = gAForward.In<float>(input), *const strafe = gAStrafe.In<float>(input); forward != nullptr && strafe != nullptr) {
        *forward = gStepStick.pawnStick.up;
        *strafe = gStepStick.pawnStick.right;
        write_journal::Wrote("Traversal.LE3.step aForward", forward, sizeof(float));
        write_journal::Wrote("Traversal.LE3.step aStrafe", strafe, sizeof(float));
    }
    ++gStepStick.writes;
}
void OnPlayerInputCf(ue3::Object* context, ue3::Function*, void*) { WriteStepStick(context); }
void OnPlayerInputPe(ue3::Object* context, ue3::Function*, void*, void*) { WriteStepStick(context); }
// The cue over the slot the double A acts on (ME2's: the cover's top between the slot and its target), exactly where a double A
// would act: the game admits the move from here, the step to it would begin, or the step walks.
void CoverCue(Link const& link, bool useFirst, tv::Cue& cue) {
    if (!gCoverNear.pick) {
        if (gCueShown) { gCueShown = false; gCueWhy.clear(); log::Info("traversal LE3: the cue hides: no slot that vaults or climbs near"); }
        return;
    }
    Pick& p = *gCoverNear.pick;
    if (!p.topTried) {
        p.topTried = true;
        tv::Vec3 const mid = p.targetAt ? tv::Vec3{0.5 * (p.at.x + p.targetAt->x), 0.5 * (p.at.y + p.targetAt->y), p.at.z} : p.at;
        if (auto const hit = world_trace::Along(gContext.pawn, {static_cast<float>(mid.x), static_cast<float>(mid.y), static_cast<float>(mid.z + 150.0)},
                {static_cast<float>(mid.x), static_cast<float>(mid.y), static_cast<float>(mid.z - 40.0)}))
            p.topZ = hit->location.z;
        for (Pick& old : gList) if (old.Same(p)) { old.topZ = p.topZ; old.topTried = true; }
        log::Info("traversal LE3: {}'s cover top {}: the cue goes {}", p.name, p.topZ ? std::format("at z {:.0f}", *p.topZ)
            : std::string("not found by a trace"), Fmt(tv::CuePoint(p.at, p.targetAt, p.topZ)));
    }
    auto const frame = view_anchor::Current();
    if (!frame) return;
    tv::Vec3 const point = tv::CuePoint(p.at, p.targetAt, p.topZ);
    XrVector3f const at = engine::ToTracking(*frame, {point.x, point.y, point.z});
    XrVector3f const head = frame->head.position;
    double const distance = std::sqrt(std::pow(at.x - head.x, 2.0) + std::pow(at.y - head.y, 2.0) + std::pow(at.z - head.z, 2.0));
    tv::CueInput ci;
    ci.enabled = gSettings.cue;
    ci.onFoot = gContext.mode == 0;
    ci.focused = link.controllers;
    ci.menuOpen = link.menuOpen;
    ci.eligible = gCoverNear.admitted != tv::Kind::None || gCoverNear.reach.ok || gStep.Active();
    ci.useFirst = useFirst;
    ci.traversing = Moving();
    ci.distanceM = distance;
    ci.rangeM = gSettings.cueRangeM;
    cue.visible = tv::CueShows(ci);
    cue.kind = gCoverNear.admitted != tv::Kind::None ? gCoverNear.admitted : p.kind;
    cue.position = at;
    cue.heightDeg = gSettings.cueHeightDeg;
    cue.exitValid = p.targetAt.has_value();
    if (p.targetAt) cue.exit = engine::ToTracking(*frame, {p.targetAt->x, p.targetAt->y, p.targetAt->z});
    cue.serial = static_cast<std::uint32_t>(ue3::runtime::Get().IndexOf(p.link)) * 64u + static_cast<std::uint32_t>(p.index & 63);
    std::string const why = !cue.visible ? (!ci.eligible ? std::string(*gCoverNear.reach.why != '\0' ? gCoverNear.reach.why : "the game refuses it from here")
                                                        : std::string("not now (a menu, no focus, A uses something, a move, too far from the head)"))
        : gCoverNear.admitted != tv::Kind::None ? std::string("the game admits it from here")
        : gStep.Active() ? std::string("the step to it walks") : std::string("a double A steps to it first");
    if (cue.visible != gCueShown || (cue.visible && why != gCueWhy)) {
        gCueShown = cue.visible;
        gCueWhy = why;
        log::Info("traversal LE3: the cue over {} {}: {} (the slot {:.2f} m from where you stand, the head {:.0f} deg off its direction)",
            p.name, cue.visible ? "shows" : "hides", why, gCoverNear.reach.distanceM, gCoverNear.reach.offDeg);
    }
    if (cue.visible && cue.serial != gToldCueSerial) {
        gToldCueSerial = cue.serial;
        log::Info("traversal LE3: the cue '{}' shows over {}: the world point {} is ({:+.2f}, {:+.2f}, {:+.2f}) m from the head, {:.2f} m away",
            tv::Label(cue.kind), p.name, Fmt(point), at.x - head.x, at.y - head.y, at.z - head.z, distance);
    }
}
std::string CoverJson() {
    namespace json = vr::test_request;
    std::string pick = "null";
    if (gCoverNear.pick) {
        Pick const& p = *gCoverNear.pick;
        pick = std::format("{{\"slot\":{},\"kind\":{},\"target\":{},\"fromGame\":{},\"at\":[{:.0f},{:.0f},{:.0f}],\"yaw\":{}}}",
            json::JsonString(p.name), json::JsonString(tv::Name(p.kind)), json::JsonString(p.target), p.fromGame ? "true" : "false",
            p.at.x, p.at.y, p.at.z, json::JsonNumber(p.yaw));
    }
    auto const answer = [](std::optional<bool> const& v) { return !v ? std::string("null") : *v ? std::string("true") : std::string("false"); };
    return std::format("{{\"ready\":{},\"stepReady\":{},\"pick\":{},\"found\":{},\"climb\":{},\"mantle\":{},\"admitted\":{},"
        "\"stepOk\":{},\"stepWhy\":{},\"ladderNear\":{},\"listSlots\":{},\"stepping\":{},\"doubleTaps\":{},\"commits\":{},"
        "\"commitsRefused\":{},\"steps\":{},\"stepMoves\":{},\"stepEnded\":{},\"ladderHandOffs\":{},\"asks\":{},\"wrongWrites\":{},"
        "\"onSlot\":{},\"climbLocks\":{},\"climbLocksPutBack\":{},\"last\":{}}}",
        gCoverReady ? "true" : "false", gStepReady ? "true" : "false", pick, gCoverNear.cover.found ? "true" : "false",
        answer(gCoverNear.answers.climb), answer(gCoverNear.answers.mantle), json::JsonString(tv::Name(gCoverNear.admitted)),
        gCoverNear.reach.ok ? "true" : "false", json::JsonString(gCoverNear.reach.why), gCoverNear.ladderNear ? "true" : "false",
        gList.size(), gStep.Active() ? "true" : "false", gCoverCounts.doubleTaps, gCoverCounts.commits, gCoverCounts.commitsRefused,
        gCoverCounts.steps, gCoverCounts.stepMoves, gCoverCounts.stepEnded, gCoverCounts.ladderHandOffs, gCoverCounts.asks,
        gCoverCounts.wrongWrites, gCoverNear.anchored ? "true" : "false", gClimbLocks, gClimbLocksPutBack, json::JsonString(gLastCover));
}
// What a double A does now (vr::traversal::DecideDoubleTap): the ladder (the grip's, or the game's with climb = use), the cover move
// the game admits, the step, or nothing; each logged.
void DoubleTapAtCover(Link const& link, tv::ClimbSettings const& climb, double now) {
    ++gCoverCounts.doubleTaps;
    // The answers fresh for the press (the tick's may be up to kAskEveryS old).
    gCoverNear.askedAt = -1e9;
    UpdateCoverNear(climb, now);
    tv::DoubleTapFacts f;
    f.ladderNear = gCoverNear.ladderNear;
    f.climb = climb.climb;
    f.admitted = gCoverNear.admitted;
    f.stepOk = gCoverNear.pick.has_value() && gCoverNear.reach.ok;
    f.headTracked = link.headTrackedView;
    tv::DoubleTap const what = tv::DecideDoubleTap(f);
    switch (what) {
    case tv::DoubleTap::Ladder:
        log::Info("{}", Request("ladder", link));
        break;
    case tv::DoubleTap::LadderByGrip:
        ++gCoverCounts.ladderHandOffs;
        log::Info("traversal LE3: double tap next to a ladder: [Traversal] climb = {}, so a grip on a rung climbs it (game/TraversalClimb); "
                  "the double A leaves it", tv::Name(climb.climb));
        break;
    case tv::DoubleTap::CoverMove:
        if (gCoverNear.cover.slot) log::Info("{}", CommitCover(gCoverNear.admitted, *gCoverNear.cover.slot, link, "double tap"));
        else if (gCoverNear.anchored && gCoverNear.pick) log::Info("{}", CommitCover(gCoverNear.admitted, *gCoverNear.pick, link, "double tap (on the slot)"));
        break;
    case tv::DoubleTap::Step:
        StartStep(*gCoverNear.pick, gCoverNear.reach, now);
        break;
    case tv::DoubleTap::Nothing:
        log::Info("traversal LE3: double tap with nothing the game admits here{}{}", link.headTrackedView ? "" : " (no head-tracked view)",
            gCoverNear.pick && *gCoverNear.reach.why != '\0' ? std::format(" (no step to {}: {}, {:.2f} m from where you stand, the head {:.0f} "
                "deg off its direction)", gCoverNear.pick->name, gCoverNear.reach.why, gCoverNear.reach.distanceM, gCoverNear.reach.offDeg)
                : std::string());
        break;
    }
}
void ResetCover() {
    gCoverNear = {};
    gList.clear();
    gListAt = -1e9;
    gListWorld = nullptr;
    gListLinks = 0;
    gStep.Cancel();
    gStepPick.reset();
    gStepStick = {};
    gStepAdmitted = tv::Kind::None;
    gStepCover = {};
    gStepAnchored = false;
    gCueShown = false;
    gCueWhy.clear();
    gToldCueSerial = 0;
}
#endif
} // namespace

#if defined(MEVR_GAME_LE3)
namespace {
bool OnRollAsked(ue3::Object*, ue3::Function* function, ue3::Function* caller, std::uint8_t*, void* result) {
    std::uint64_t const now = GetTickCount64();
    if (!gRollRule || !gRefuseRollNow || now - gRefuseRollMs > 250 || caller == nullptr) return false;
    if (result != nullptr) {
        *static_cast<std::uint32_t*>(result) = 0;
        write_journal::Wrote("Traversal.LE3.roll", result, 4);
    }
    ++gRollsRefused;
    if (now - gRollRefusedLogMs > 2000) {
        gRollRefusedLogMs = now;
        log::Info("traversal LE3: refused the game's {} from {} (A on foot in VR: no roll, as no cover snap; research/76 section 10.3), "
                  "{} so far", ue3::runtime::Get().NameText(function), ue3::runtime::Get().NameText(caller), gRollsRefused);
    }
    return true;
}

// The game's walk-in (PlayerTick's TickJumpDown: the stick pushed into a ladder climbs it) and sprint-in (AutoUseFromStorm's
// ladder branch) stand down in VR on foot while the climb is the player's grip (D2 (a), research/81 section 3.2): walking past a
// ladder never climbs it. TickJumpDown does nothing but the ladder walk-in, so it is skipped whole; AutoUseFromStorm only with a
// ladder near (its jump-point branch, the gap jump from a sprint, runs as before).
bool OnTickJumpDown(ue3::Object* context, ue3::Function*, ue3::Function*) {
    if (context != gContext.pc || !traversal::climb::NativeStartRule()) return false;
    ++gWalkInsRefused;
    std::uint64_t const now = GetTickCount64();
    if (traversal::climb::RefuseNativeStart() && now - gWalkInLogMs > 60000) {
        gWalkInLogMs = now;
        log::Info("traversal climb: the game's walk-in onto the ladder stands down in VR on foot (a grip climbs it), {} ticks so far",
            gWalkInsRefused);
    }
    return true;
}
bool OnAutoUseFromStorm(ue3::Object* context, ue3::Function*, ue3::Function*, std::uint8_t*, void* result) {
    if (context != gContext.pc || !traversal::climb::RefuseNativeStart()) return false;
    if (result != nullptr) {
        *static_cast<std::uint32_t*>(result) = 0;
        write_journal::Wrote("Traversal.LE3.sprintIn", result, 4);
    }
    ++gSprintInsRefused;
    log::Info("traversal climb: the game's sprint-in onto the ladder refused in VR on foot ({} so far)", gSprintInsRefused);
    return true;
}
bool gWalkInHooked = false;
bool gSprintInHooked = false;
void const* gOptionalWorld = nullptr;

void ResetCoreHandles() {
    for (auto* cls : {&gModeClass, &gInputClass, &gWeaponClass, &gLadderClass, &gSpecClass, &gActionClass}) cls->Reset();
    for (auto* field : {&gWorld, &gCurrent, &gActionPawn, &gCoverType, &gCoverAction, &gStorming, &gCombatPawn, &gWeapon, &gPhysics,
        &gCollision, &gInput, &gJoyUp, &gJoyRight, &gSpecStart, &gSpecEnd, &gEndActor, &gLadderDest,
        &gSelection, &gSelectionTarget, &gSelectionCombat}) field->Reset();
    for (auto* fn : {&gGetAction, &gGetMode, &gIgnored, &gDead, &gReload, &gZoom, &gWeaponState, &gFindLadder, &gCanLadder,
        &gUseLadder, &gVault, &gClimb, &gFindCover, &gCanClimb, &gRoll, &gForwardRoll, &gStart, &gEnd, &gActionInterrupt, &gCameraUpdate}) fn->Reset();
}

void ProbeOptionalCapabilities(bool logAlways) {
    using K = ue3::Kind;
    if (!gWalkInHooked) gTickJumpDown.Reset();
    if (!gSprintInHooked) gAutoUseFromStorm.Reset();
    if (!gCoverReady) {
        gCoverLinkClass.Reset(); gSlotCanMantle.Reset(); gSlotCanClimbUp.Reset(); gSlotEnabled.Reset();
        gSlotMantleTarget.Reset(); gTargetActor.Reset(); gTargetSlotIdx.Reset(); gLinkSlots.Reset();
        gCoverList.Reset(); gNextCoverLink.Reset(); gFoundLink.Reset(); gFoundLt.Reset(); gFoundRt.Reset(); gFoundPct.Reset();
        gRemappedUp.Reset(); gRemappedRight.Reset(); gActorRotation.Reset(); gCanMantleOutside.Reset();
        gSlotLocation.Reset(); gSlotRotation.Reset(); gCanMantle.Reset(); gCanDoAction.Reset(); gSetRotation.Reset();
        gPawnAnchor.Reset(); gSetAnchor.Reset();
    }
    if (!gStepReady) {
        gPlayerInputFn.Reset(); gMoveStick.Reset(); gMoveStickMag.Reset(); gAForward.Reset(); gAStrafe.Reset();
    }
    bool const prevWalkIn = gWalkInHooked, prevSprintIn = gSprintInHooked, prevCover = gCoverReady, prevStep = gStepReady;
    bool const ladders = gLadders.Get() != nullptr && gLadders.Get()->kind == ue3::Kind::Array;
    bool const stage = gProceduralClass.Get() != nullptr && FieldShape(gMoveStage, ue3::Kind::Byte, 1);
    bool const pace = FieldShape(gTimeDilation, ue3::Kind::Float, 4);
    bool const walkIn = gTickJumpDown.Get() != nullptr && Signature(gTickJumpDown, 0, {});
    bool const sprintIn = gAutoUseFromStorm.Get() != nullptr && Signature(gAutoUseFromStorm, 4, {{"ReturnValue", K::Bool, 0, 4}});
    if (walkIn) { engine::call_function::AddSkipHandler(gTickJumpDown.Get(), &OnTickJumpDown); gWalkInHooked = true; }
    if (sprintIn) { engine::call_function::AddAnswerHandler(gAutoUseFromStorm.Get(), &OnAutoUseFromStorm); gSprintInHooked = true; }
    (void)gLadderDisabled.Get();
    if (logAlways || gWalkInHooked != prevWalkIn || gSprintInHooked != prevSprintIn) {
        log::Info("traversal climb: LE3 adapter: ladders {}, move stage {}, pace {}, walk-in rule {}, sprint-in rule {}",
            ladders ? "from BioWorldInfo.Ladders" : "by FindLadderNode (BioWorldInfo.Ladders missing)", stage ? "read" : "unknown",
            pace ? "on" : "off (no CustomTimeDilation)", walkIn ? "on" : "off", sprintIn ? "on" : "off");
    }
    bool cover = gCoverLinkClass.Get() && gSlotCanMantle.Get() && gSlotCanClimbUp.Get() && gSlotEnabled.Get() &&
        gSlotMantleTarget.Get() && gTargetActor.Get() && gTargetSlotIdx.Get() && gLinkSlots.Inner() != nullptr &&
        FieldShape(gCoverList, K::Object, 8) && FieldShape(gNextCoverLink, K::Object, 8) && FieldShape(gFoundLink, K::Object, 8) &&
        FieldShape(gFoundLt, K::Int, 4) && FieldShape(gFoundRt, K::Int, 4) && FieldShape(gFoundPct, K::Float, 4) &&
        FieldShape(gTargetActor, K::Object, 8) && FieldShape(gTargetSlotIdx, K::Int, 4) &&
        FieldShape(gRemappedUp, K::Float, 4) && FieldShape(gRemappedRight, K::Float, 4) && FieldShape(gActorRotation, K::Struct, 12);
    auto const* flag = gCanMantleOutside.Get();
    cover = cover && flag != nullptr && flag->kind == K::Bool && flag->boolMask != 0;
    for (auto* f : {&gSlotLocation, &gSlotRotation})
        cover = cover && Signature(*f, 20, {{"SlotIdx", K::Int, 0, 4}, {"bForceUseOffset", K::Bool, 4, 4}, {"ReturnValue", K::Struct, 8, 12}});
    cover = cover && Signature(gCanMantle, 60, {{"CoverInfo", K::Struct, 0, 56}, {"ReturnValue", K::Bool, 56, 4}}) &&
        Signature(gCanDoAction, 24, {{"CAction", K::Int, 0, 4}, {"Sync", K::Object, 4, 8}, {"bForced", K::Bool, 12, 4},
            {"PowerCustomAction", K::Int, 16, 4}, {"ReturnValue", K::Bool, 20, 4}}) &&
        Signature(gSetRotation, 16, {{"NewRotation", K::Struct, 0, 12}, {"ReturnValue", K::Bool, 12, 4}});
    gCoverReady = cover;
    gStepReady = cover && gPlayerInputFn.Get() != nullptr && FieldShape(gMoveStick, K::Struct, 12) && FieldShape(gMoveStickMag, K::Float, 4) &&
        FieldShape(gAForward, K::Float, 4) && FieldShape(gAStrafe, K::Float, 4);
    if (gStepReady) {
        engine::call_function::AddPostHandler(gPlayerInputFn.Get(), &OnPlayerInputCf);
        engine::process_event::AddPostHandler(gPlayerInputFn.Get(), &OnPlayerInputPe);
    }
    if (logAlways || gCoverReady != prevCover || gStepReady != prevStep) {
        bool const anchors = FieldShape(gPawnAnchor, K::Object, 8) && Signature(gSetAnchor, 8, {{"NewAnchor", K::Object, 0, 8}});
        log::Info("traversal LE3: the double A at cover {} (FindCover's slot or the cover list's, CanPerformClimb then the mantle action's "
                  "CanPerformMantleSlow, ClimbCover 33 / MantleCover 31), the step to the slot {}, the pawn's anchor {}; the double A "
                  "itself {} by default",
            gCoverReady ? "ready" : "unavailable (a name or shape missing: the double A asks a ladder or MantleCover, as before)",
            gStepReady ? "ready" : "unavailable", anchors ? "kept by the asks and cleared for the climb" : "NOT handled (Pawn.Anchor or "
            "SetAnchor missing: a climb after a vault or an ask may not start)", kDoubleTapByDefault ? "on" : "off");
    }
}
} // namespace
#endif

bool TryStartup() {
#if defined(MEVR_GAME_LE3)
    if (gStarted) return true;
    if (!ue3::runtime::Up()) return false;
    auto const fail = [] { ResetCoreHandles(); return false; };
    for (auto* cls : {&gModeClass, &gInputClass, &gWeaponClass, &gLadderClass, &gSpecClass, &gActionClass})
        if (!cls->Get()) return fail();
    for (auto* field : {&gWorld, &gCurrent, &gActionPawn, &gCoverType, &gCoverAction, &gStorming, &gCombatPawn, &gWeapon, &gPhysics,
        &gCollision, &gInput, &gJoyUp, &gJoyRight, &gSpecStart, &gSpecEnd, &gEndActor, &gLadderDest,
        &gSelection, &gSelectionTarget, &gSelectionCombat})
        if (!field->Get()) return fail();
    for (auto* fn : {&gGetAction, &gGetMode, &gIgnored, &gDead, &gReload, &gZoom, &gWeaponState, &gFindLadder, &gCanLadder,
        &gUseLadder, &gVault, &gClimb, &gFindCover, &gCanClimb, &gRoll, &gForwardRoll, &gStart, &gEnd, &gActionInterrupt, &gCameraUpdate})
        if (!fn->Get()) return fail();
    auto const* current = gCurrent.Get();
    if (current->kind != ue3::Kind::Int || current->elementSize != 4 || current->arrayDim != 1) return fail();
    for (auto* f : {&gWorld, &gActionPawn, &gWeapon, &gInput, &gSpecStart, &gEndActor, &gLadderDest, &gSelection, &gSelectionTarget})
        if (!FieldShape(*f, ue3::Kind::Object, 8)) return fail();
    for (auto* f : {&gCoverType, &gCoverAction, &gPhysics}) if (!FieldShape(*f, ue3::Kind::Byte, 1)) return fail();
    for (auto* f : {&gStorming, &gCombatPawn, &gCollision, &gSelectionCombat}) if (!FieldShape(*f, ue3::Kind::Bool, 4)) return fail();
    for (auto* f : {&gJoyUp, &gJoyRight}) if (!FieldShape(*f, ue3::Kind::Float, 4)) return fail();
    if (!FieldShape(gSpecEnd, ue3::Kind::Struct, 24)) return fail();
    using K = ue3::Kind;
    for (auto* f : {&gIgnored, &gDead, &gReload, &gZoom, &gRoll, &gForwardRoll})
        if (!Signature(*f, 4, {{"ReturnValue", K::Bool, 0, 4}})) return fail();
    for (auto* f : {&gVault, &gClimb, &gEnd, &gActionInterrupt}) if (!Signature(*f, 0, {})) return fail();
    if (!Signature(gGetAction, 12, {{"pAction", K::Object, 0, 8}, {"ReturnValue", K::Bool, 8, 4}}) ||
        !Signature(gGetMode, 8, {{"ReturnValue", K::Object, 0, 8}}) ||
        !Signature(gWeaponState, 8, {{"ReturnValue", K::Name, 0, 8}}) ||
        !Signature(gFindLadder, 16, {{"out_LadderSpec", K::Object, 0, 8}, {"MinDistance", K::Float, 8, 4}, {"ReturnValue", K::Bool, 12, 4}}))
        return fail();
    for (auto* f : {&gCanLadder, &gUseLadder})
        if (!Signature(*f, 12, {{"LadderNode", K::Object, 0, 8}, {"ReturnValue", K::Bool, 8, 4}})) return fail();
    if (!Signature(gFindCover, 64, {{"FoundCover", K::Struct, 0, 56}, {"bWideCheck", K::Bool, 56, 4}, {"ReturnValue", K::Bool, 60, 4}}) ||
        !Signature(gCanClimb, 60, {{"CoverInfo", K::Struct, 0, 56}, {"ReturnValue", K::Bool, 56, 4}})) return fail();
    engine::call_function::AddAnswerHandler(gRoll.Get(), &OnRollAsked);  // both without parameters (Signature above)
    engine::call_function::AddAnswerHandler(gForwardRoll.Get(), &OnRollAsked);
    ProbeOptionalCapabilities(true);
    engine::call_function::AddPostHandler(gStart.Get(), &OnStart);
    engine::process_event::AddPostHandler(gStart.Get(), &OnStartPe);
    engine::call_function::AddPostHandler(gEnd.Get(), &OnEnd);
    engine::process_event::AddPostHandler(gEnd.Get(), &OnEndPe);
    engine::call_function::AddPostHandler(gActionInterrupt.Get(), &OnInterrupt);
    engine::process_event::AddPostHandler(gActionInterrupt.Get(), &OnInterruptPe);
    engine::process_event::AddPostHandler(gCameraUpdate.Get(), &OnCamera);
    gStarted = true;
    gOptionalWorld = engine::World();
    gNote = "observer ready; requests off; native/VR acceptance pending";
#endif
    return gStarted;
}
void Tick(Link const& link, tv::Settings const& settings) {
    gLink = link;
    gSettings = settings;
#if defined(MEVR_GAME_LE3)
    if (!gStarted || !ue3::runtime::Up()) return;
    Refresh(link);
    if (gContext.world != gOptionalWorld && (!gWalkInHooked || !gSprintInHooked || !gCoverReady || !gStepReady)) {
        gOptionalWorld = gContext.world;
        ProbeOptionalCapabilities(false);
    }
    RefreshPresentation();
    Observe();
    if (!gLife.Busy() && gLife.action != 0 && !gRecovered && gCurrent.Read<std::int32_t>(gContext.pawn) == 0 &&
        Bool(gContext.pc, gIgnored) == false && gPhysics.Read<std::uint8_t>(gContext.pawn) == 1) {
        gRecovered = true;
        gRecoveredAt = Now();
        auto const at = player::Location(gContext.pawn);
        log::Info("traversal LE3: #{} {} over: walking again {:.2f} s after its end, the pawn at {}", gLife.serial, tv::Name(gLife.kind),
            gLife.endedAt > 0 ? gRecoveredAt - gLife.endedAt : -1.0, at ? Fmt({at->x, at->y, at->z}) : std::string("?"));
    }
    // The roll refused on foot in VR (OnRollAsked): the head-tracked view, on foot.
    gRefuseRollNow = link.headTrackedView && gContext.mode == 0;
    gRefuseRollMs = GetTickCount64();
    char const* const refused = Guard(link);
    bool const allowed = refused == nullptr;
    // Why the double A stands down, each change at most once a second while it is on (the run's evidence: research/81 9.9).
    {
        static std::string told;
        static double toldAt = -1e9;
        std::string const now = link.le3DoubleTap && gRequests ? std::string(refused != nullptr ? refused : "") : std::string("-");
        if (now != told && Now() - toldAt >= 1.0) {
            if (now != "-") log::Info("traversal LE3: the double A {}", now.empty() ? std::string("is admitted again") : "stands down: " + now);
            told = now;
            toldAt = Now();
        }
    }
    tv::ClimbSettings const climbSettings = traversal::climb::ReadSettings();
    // The double A at cover (lane BETA7): the slot near the pawn, the game's answers and the step's reach, only with the double A and
    // the requests on (nothing of it runs otherwise).
    if (gCoverReady && link.le3DoubleTap && allowed && gContext.mode == 0 && !Moving() && !gStep.Active()) {
        UpdateCoverNear(climbSettings, Now());
    } else if (!gStep.Active()) {
        gCoverNear.pick.reset();
        gCoverNear.admitted = tv::Kind::None;
        gCoverNear.reach = {};
        gCoverNear.ladderNear = false;
    }
    tv::PressInput input;
    input.nowS = Now(); input.down = link.controllers && link.rightA; input.focused = link.controllers && allowed;
    input.menuOpen = link.menuOpen; input.onFoot = gContext.mode == 0; input.authoredSeated = link.authoredSeated;
    // Eligibility of a REQUEST (the native owns the action's admission): with the double A at cover as ME2's, where the game admits
    // a move from here, a step to a slot would begin, or a ladder is near.
    input.traversing = Moving();
    input.eligible = allowed && (!gCoverReady || gCoverNear.admitted != tv::Kind::None || gCoverNear.reach.ok ||
        gCoverNear.ladderNear || gStep.Active());
    auto* selection = Object(gSelection, gContext.pc);
    auto* target = Object(gSelectionTarget, selection);
    input.useFirst = selection == nullptr || (target != nullptr && !ue3::IsA(target, gLadderClass) &&
        gSelectionCombat.ReadBool(selection) != true);
    auto const tap = gPresses.Step(input, gSettings.doubleTapS);
    if (tap == tv::Tap::Double && link.le3DoubleTap && allowed && gSettings.commit) {
        if (gCoverReady) {
            DoubleTapAtCover(link, climbSettings, Now());
        } else {
            auto const ladder = FindLadder();
            log::Info("{}", Request(ladder ? "ladder" : "vault", link));
        }
    }
    TickStep(link, Now());
    bool const evadeEdge = link.evadeDown && !gEvadeDown;
    gEvadeDown = allowed ? link.evadeDown : true; // release after interrupted ownership, never replay a menu-held evade
    if (evadeEdge && allowed) log::Info("{}", Request("evade", link));
    tv::Cue cue;
    float const mask = tv::MaskAmount(gSettings.mask, gSettings, gLife.phase == tv::ActionPhase::Started,
        Now() - gLife.startedAt, Now() - gLife.endedAt);
    bool const maskActive = gSettings.enabled && gLife.action != 0 && link.headTrackedView && !link.menuOpen && !link.authoredSeated;
    if (maskActive) {
        cue.blink = gSettings.mask == tv::Mask::Blink ? mask : 0;
    }
    shared::PublishVignette(link, maskActive && gSettings.mask == tv::Mask::Vignette,
        maskActive && gSettings.mask == tv::Mask::Vignette ? mask : 0.0f);
    // A ladder cue promises a discovered approach, not an admitted action. Native use rechecks collision at commit.
    // Only where a double A would act (the cue on by default since 2026-11-19: never a promise the opt-in double tap can't keep):
    // with a climb setting other than use the grip climbs the ladder and the climb driver shows its own cue.
    if (gSettings.cue && link.le3DoubleTap && allowed && !Moving() && !input.useFirst &&
        (!gCoverReady || climbSettings.climb == tv::Climb::Use)) {
        auto const ladder = FindLadder();
        auto const frame = view_anchor::Current();
        if (ladder && frame) {
            auto const at = player::Location(ladder->node), exit = player::Location(ladder->end);
            if (at && exit) {
                cue.visible = true;
                cue.kind = tv::Kind::Ladder;
                cue.position = engine::ToTracking(*frame, {at->x, at->y, at->z + 80.0});
                cue.exit = engine::ToTracking(*frame, {exit->x, exit->y, exit->z + 80.0});
                cue.exitValid = true; cue.heightDeg = gSettings.cueHeightDeg;
                cue.serial = static_cast<std::uint32_t>(ue3::runtime::Get().IndexOf(ladder->node));
            }
        }
    }
    // The vault's or climb's cue over the slot (ME2's), where no ladder is near.
    if (gCoverReady && link.le3DoubleTap && (allowed || gStep.Active()) && !cue.visible && !gCoverNear.ladderNear) {
        CoverCue(link, input.useFirst, cue);
    } else if (gCueShown) {
        gCueShown = false;
        gCueWhy.clear();
        log::Info("traversal LE3: the cue hides: {}", gCoverNear.ladderNear ? "a ladder is near" : "the double A isn't admitted now "
            "(a move, a menu or scene, a control held, or the double A off)");
    }
    // Ladders: the one climb driver (game/TraversalClimb): the grip, the game's start, the dip; its cue over the opt-in's.
    traversal::climb::Tick(ClimbAdapter(), link, climbSettings, gSettings, cue);
    shared::PublishCue(link, cue, true);
#endif
}
bool Moving() { return gLife.Busy() || (gLife.action != 0 && !gRecovered); }
bool FloorMoving() { return Moving() && gLife.kind != tv::Kind::Evade; }
#if defined(MEVR_GAME_LE3)
bool Stepping() { return gStep.Active(); }
#endif
std::string StatusJson() {
    namespace json = vr::test_request;
#if defined(MEVR_GAME_LE3)
    std::string const climbJson = std::format(",\"cover\":{},\"climb\":{},\"walkInsRefused\":{},\"sprintInsRefused\":{}}}",
        CoverJson(), traversal::climb::StatusJson(), gWalkInsRefused, gSprintInsRefused);
#define MEVR_LE3_CLOSE ""
#else
#define MEVR_LE3_CLOSE "}}"
#endif
    auto const sample = gRecord.Current();
    return std::format("{{\"adapter\":\"LE3\",\"started\":{},\"requests\":{},\"phase\":{},\"serial\":{},\"kind\":{},"
        "\"recovered\":{},\"target\":{},\"note\":{},\"samples\":{},\"horizontalM\":{},\"riseM\":{},\"collisionOffS\":{},"
        "\"action\":{},\"actionId\":{},\"request\":{},\"recoveryAfterEndS\":{},\"cameraYawTurnDeg\":{},\"cameraPitchMin\":{},\"cameraPitchMax\":{},"
        "\"viewAccepted\":{},\"viewWrites\":{},\"yawOffsetDeg\":{}" MEVR_LE3_CLOSE,
        gStarted ? "true" : "false", gRequests ? "true" : "false", json::JsonString(tv::Name(gLife.phase)), gLife.serial,
        json::JsonString(tv::Name(gLife.kind)), gRecovered ? "true" : "false", json::JsonString(gTarget), json::JsonString(gNote),
        sample.samples, json::JsonNumber(sample.horizontalM), json::JsonNumber(sample.riseM), json::JsonNumber(sample.collisionOffS),
        json::JsonString(gActionName), gActionId, json::JsonString(gRequested),
        json::JsonNumber(gRecovered && gLife.endedAt > 0 ? gRecoveredAt - gLife.endedAt : -1),
        json::JsonNumber(gCameraYawDelta), json::JsonNumber(sample.pitchMinDeg), json::JsonNumber(sample.pitchMaxDeg),
        gViewAccepted ? "true" : "false", gViewWrites, json::JsonNumber(gYaw.Offset()))
#if defined(MEVR_GAME_LE3)
        + climbJson
#endif
        ;
}
#undef MEVR_LE3_CLOSE
std::string Command(std::string const& args, Link const& link) {
    std::istringstream words(args);
    std::string verb, value;
    words >> verb >> value;
    if (verb == "requests" && (value == "on" || value == "off")) {
        gRequests = value == "on";
        gPresses.Reset(); gEvadeDown = true;
#if defined(MEVR_GAME_LE3)
        tv::PressInput held;
        held.nowS = Now(); held.down = link.controllers && link.rightA; held.focused = false; held.onFoot = false;
        gPresses.Step(held);
#endif
        return "traversal LE3: requests " + value;
    }
    if (verb.empty() || verb == "status") return StatusJson();
#if defined(MEVR_GAME_LE3)
    if (verb == "roll") {
        if (value == "on" || value == "off") gRollRule = value == "off";
        return std::format("traversal LE3: the game's roll from A on foot in VR {} ({} refused so far; `roll on` lets it through for this "
                           "session: the broken run)", gRollRule ? "refused" : "let through", gRollsRefused);
    }
    if (!gStarted || !ue3::runtime::Up()) return "traversal LE3: adapter not ready";
    gLink = link;
    if (verb == "climb") {
        if (value.empty()) return Request("climb", link);  // bare `climb` -> cover climb (matches usage; no ladder shadowing)
        std::string rest;
        std::getline(words, rest);
        return traversal::climb::Command(value + rest, ClimbAdapter(), link);
    }
    if (verb == "coverclimb") return Request("climb", link);
    if (verb == "ladder") {
        if (!value.empty()) {
            std::string rest;
            std::getline(words, rest);
            return traversal::climb::Command(value + rest, ClimbAdapter(), link);
        }
        return Request("ladder", link);
    }
    if (verb == "vault" || verb == "evade") return Request(verb, link);
    // The double A at cover without controllers (lane BETA7): what it finds (near), what it would do (go), the cover list (slots).
    if (verb == "near" || verb == "go" || verb == "slots") {
        Refresh(link);
        if (!gCoverReady) return "traversal LE3: the double A at cover is unavailable (see the startup line)";
        if (auto const* why = Guard(link)) return std::string("traversal LE3: ") + why;
        tv::ClimbSettings const climbSettings = traversal::climb::ReadSettings();
        if (verb == "go") {
            DoubleTapAtCover(link, climbSettings, Now());
            return "traversal LE3: go (as a double A): " + gLastCover + "; " + CoverJson();
        }
        gCoverNear.askedAt = -1e9;
        gCoverNear.loggedName = "?";
        gListAt = -1e9;
        UpdateCoverNear(climbSettings, Now());
        if (verb == "near") return "traversal LE3: " + CoverJson();
        auto const at = player::Location(gContext.pawn);
        std::string out = std::format("traversal LE3: {} slots that vault or climb within {:.0f} m ({} links walked)", gList.size(), kListKeepM,
            gListLinks);
        for (Pick const& p : gList) {
            out += std::format("\n  {}: {} at {} yaw {:.0f}{}{}", p.name, tv::Name(p.kind), Fmt(p.at), p.yaw,
                p.target.empty() ? std::string() : " -> " + p.target + (p.targetAt ? " at " + Fmt(*p.targetAt) : std::string()),
                at ? std::format(", {:.2f} m from the pawn", tv::LengthXY(p.at - tv::Vec3{at->x, at->y, at->z}) / 100.0) : std::string());
        }
        return out;
    }
    if (verb == "probe") {
        Refresh(link);
        if (auto const* why = Guard(link)) return std::string("traversal LE3: ") + why;
        auto const ladder = FindLadder();
        return ladder ? "traversal LE3: native ladder " + ue3::runtime::FullName(ladder->node) + " -> " + ue3::runtime::FullName(ladder->end)
            : "traversal LE3: no nearby native ladder; mantle admission is evaluated only on an intentional vault request";
    }
#else
    (void)link;
#endif
#if defined(MEVR_GAME_LE3)
#define MEVR_LE3_VERBS " | near | go | slots (the double A at cover)"
#else
#define MEVR_LE3_VERBS ""
#endif
    return "traversal LE3: status | requests on/off | probe | ladder | vault | climb | evade (uses native movement direction)" MEVR_LE3_VERBS;
}
#undef MEVR_LE3_VERBS
void Shutdown() {
#if defined(MEVR_GAME_LE3)
    traversal::climb::Shutdown(ClimbAdapter());
    ClearPresentation(true);
    gViewContext = {};
    ResetCover();
    gCoverReady = gStepReady = false;
    gWalkInHooked = gSprintInHooked = false;
    gOptionalWorld = nullptr;
    gCoverCounts = {};
    gLastCover = "null";
#endif
    gViewGeneration = gViewWrites = 0;
    gStarted = gRequests = false;
    shared::ResetPresentation(gLink);
    tv::Reset();
    gLife = {}; gRecord = {}; gPresses.Reset(); gLink = {}; gEvadeDown = true; gRecovered = false; gTarget.clear(); gRequested.clear();
    gActionName.clear(); gActionId = 0; gRecoveredAt = 0;
    gCameraYawStart.reset(); gCameraYawDelta = 0;
    gNote = "LE3 traversal off";
#if defined(MEVR_GAME_LE3)
    gContext = {};
    gRequests = kDoubleTapByDefault;  // the next startup's (a hot reload's) default
#endif
}
} // namespace mevr::game::traversal::le3
