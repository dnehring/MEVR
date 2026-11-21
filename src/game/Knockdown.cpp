// SPDX-License-Identifier: MIT
#include "game/Knockdown.hpp"

#include "core/Log.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/Knockdown.hpp"
#include "core/vr/TestRequest.hpp"
#include "game/HeadTracking.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <sstream>
#include <unordered_map>

namespace mevr::game::knockdown {
namespace {

namespace kd = vr::knockdown;

// Every game.
ue3::FieldRef gPhysics{"Engine.Actor", "Physics", ue3::kEveryGame};  // PHYS_RigidBody (10): ragdolled
ue3::FieldRef gHealth{"Engine.Pawn", "Health", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};
ue3::FunctionRef gForceSkel{"Engine.SkeletalMeshComponent.ForceSkelUpdate", ue3::kEveryGame};
ue3::FunctionRef gInitRagdoll{"SFXGame.BioPawn.InitRagdoll", ue3::kEveryGame};  // `mevr knockdown ragdoll` (a test)
ue3::FunctionRef gTermRagdoll{"SFXGame.BioPawn.TermRagdoll", ue3::kEveryGame};
constexpr std::uint8_t kRigidBody = 10;
// The get-up after a ragdoll: ME1's and ME2's on the pawn's behaviour, ME3's on the pawn (EBioAnimGetUpState: 0 idle, 1 start,
// 2 processing); ME1's ragdoll recovery (EBioRagdollRecoverState: 2 starting, 3 blending from physics, 4 its animation).
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2)
ue3::FieldRef gBehavior{"SFXGame.BioPawn", "m_oBehavior", ue3::kEveryGame};
ue3::FieldRef gGetUp{"SFXGame.BioPawnBehavior", "m_eGetUpState", ue3::kEveryGame};
#endif
#if defined(MEVR_GAME_LE1)
ue3::FieldRef gRecover{"SFXGame.BioPawn", "m_eRagdollRecoverState", ue3::kEveryGame};
#endif
#if defined(MEVR_GAME_LE3)
ue3::FieldRef gGetUp{"SFXGame.BioPawn", "m_eGetUpState", ue3::kEveryGame};
ue3::FieldRef gPlayerInRagdoll{"SFXGame.BioPawn", "bPlayerInRagdoll", ue3::kEveryGame};
ue3::FieldRef gInRecovery{"SFXGame.BioPawn", "bIsInRagdollRecovery", ue3::kEveryGame};
#endif
// The custom action that runs (ME2: the controller's byte, ME3: the pawn's int; 0 none) and its object (BioPawn's own query).
#if defined(MEVR_GAME_LE2)
ue3::FieldRef gActionId{"SFXGame.SFXPlayerController", "CurrentCustomAction", ue3::kEveryGame};
ue3::FieldRef gActions{"SFXGame.BioPlayerController", "CustomActions", ue3::kEveryGame};
ue3::FunctionRef gStartAction{"SFXGame.SFXPlayerController.DoCustomAction", ue3::kEveryGame};
#endif
#if defined(MEVR_GAME_LE3)
ue3::FieldRef gActionId{"SFXGame.BioPawn", "CurrentCustomAction", ue3::kEveryGame};
ue3::FieldRef gActions{"SFXGame.BioPawn", "CustomActions", ue3::kEveryGame};
ue3::FunctionRef gStartAction{"SFXGame.BioPawn.StartCustomAction", ue3::kEveryGame};
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::FunctionRef gGetAction{"SFXGame.BioPawn.GetCurrentCustomAction", ue3::kEveryGame};
#endif

kd::State gState;
bool gOn = true;
std::uint64_t gTestUntilMs = 0;    // `mevr knockdown test <s>`: the facts forced until then
std::uint64_t gRagdollEndMs = 0;   // `mevr knockdown ragdoll <s>`: TermRagdoll then
ue3::Kept gHiddenMesh;             // the body mesh this module hid (shown again through Live())
bool gBlinkSent = false;           // a blink was sent: one more with 0 ends it
std::string gCause;                // what knocked him down (the log, the snapshot)
std::string gLastAction;           // the last custom action's class seen (ME2, ME3)
std::uint64_t gDownMs = 0;
double gLongestS = 0.0;
unsigned gHides = 0, gShows = 0;
struct Verdict {
    bool done = false;
    std::string name;
};
std::unordered_map<ue3::Class*, Verdict> gActionVerdicts;  // each custom action class judged once (classes outlive levels)

bool SetMeshHidden(ue3::Object* mesh, bool hidden) {
    ue3::Function* const fn = gSetHidden.Get();
    if (mesh == nullptr || fn == nullptr || !ue3::runtime::IsAlive(mesh)) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Valid() && p.SetBool("NewHidden", hidden) && ue3::runtime::Call(mesh, fn, p);
}

void ShowBody(char const* why) {
    if (!gHiddenMesh) return;
    if (ue3::Object* const mesh = gHiddenMesh.Live()) {
        SetMeshHidden(mesh, false);
        ++gShows;
        log::Info("knockdown: Shepard's body shown again ({})", why);
    }
    gHiddenMesh = ue3::Kept();
}

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
// The running custom action's object, when an action runs (its id non-zero), else null. ProcessEvent only while one runs.
ue3::Object* CurrentAction(ue3::Object* controller, ue3::Object* pawn) {
#if defined(MEVR_GAME_LE2)
    std::int32_t const id = gActionId.Read<std::uint8_t>(controller).value_or(0);
#else
    (void)controller;
    std::int32_t const id = gActionId.Read<std::int32_t>(pawn).value_or(0);
#endif
    ue3::Function* const fn = gGetAction.Get();
    if (id == 0 || fn == nullptr || pawn == nullptr) return nullptr;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !ue3::runtime::Call(pawn, fn, p) || p.ReturnBool() != true) return nullptr;
    ue3::Object* const action = p.Get<ue3::Object*>("pAction").value_or(nullptr);
    return action != nullptr && ue3::runtime::IsAlive(action) ? action : nullptr;
}
#endif

kd::Facts ReadFacts(ue3::Object* controller, ue3::Object* pawn, Link const& link) {
    kd::Facts f;
    auto const mode = head_tracking::GameMode();
    bool const alive = pawn != nullptr && ue3::runtime::IsAlive(pawn) && gHealth.Read<std::int32_t>(pawn).value_or(1) > 0;
    f.firstPerson = gOn && link.vr && vr::host_view::Latest().valid && mode && *mode == 0 && alive;
    if (!alive) return f;
    std::string cause;
    if (gPhysics.Read<std::uint8_t>(pawn).value_or(0) == kRigidBody) {
        f.ragdoll = true;
        cause = "ragdolled (PHYS_RigidBody)";
    }
#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE2)
    if (ue3::Object* const behavior = gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr)) {
        std::uint8_t const up = gGetUp.Read<std::uint8_t>(behavior).value_or(0);
        if (up == 1 || up == 2) {
            f.gettingUp = true;
            if (cause.empty()) cause = "getting up (m_eGetUpState)";
        }
    }
#endif
#if defined(MEVR_GAME_LE1)
    std::uint8_t const recover = gRecover.Read<std::uint8_t>(pawn).value_or(0);
    if (recover >= 2 && recover <= 4) {
        f.gettingUp = true;
        if (cause.empty()) cause = std::format("recovering from the ragdoll (m_eRagdollRecoverState {})", recover);
    }
#endif
#if defined(MEVR_GAME_LE3)
    std::uint8_t const up = gGetUp.Read<std::uint8_t>(pawn).value_or(0);
    if (up == 1 || up == 2 || gInRecovery.ReadBool(pawn).value_or(false)) {
        f.gettingUp = true;
        if (cause.empty()) cause = "getting up";
    }
    if (gPlayerInRagdoll.ReadBool(pawn).value_or(false)) {
        f.ragdoll = true;
        if (cause.empty()) cause = "ragdolled (bPlayerInRagdoll)";
    }
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (ue3::Object* const action = CurrentAction(controller, pawn)) {
        ue3::Class* const cls = ue3::runtime::Get().ClassOf(action);
        auto found = gActionVerdicts.find(cls);
        if (found == gActionVerdicts.end()) {
            std::string const name = ue3::runtime::Get().NameText(cls);
            bool const done = kd::ActsOnPlayer(name);
            found = gActionVerdicts.emplace(cls, Verdict{done, name}).first;
            log::Info("knockdown: Shepard's custom action {}: {}", name, done ? "done to him (core ActsOnPlayer)" : "his own or a flinch");
        }
        gLastAction = found->second.name;
        if (found->second.done) {
            f.actedOn = true;
            if (cause.empty()) cause = "the custom action " + gLastAction;
        }
    }
#else
    (void)controller;
#endif
    if (gTestUntilMs != 0) {
        if (GetTickCount64() < gTestUntilMs) {
            f.actedOn = true;
            if (cause.empty()) cause = "mevr knockdown test";
        } else {
            gTestUntilMs = 0;
        }
    }
    if (!cause.empty()) gCause = cause;
    return f;
}

} // namespace

void TickGame(float deltaSeconds, Link const& link);

void Tick(float deltaSeconds, Link const& link) {
#if defined(MEVR_GAME_LE1)
    // ME1's in its own commit, with its host's dip (the traversal cue's blink on LE1's host).
    (void)deltaSeconds;
    (void)link;
#else
    TickGame(deltaSeconds, link);
#endif
}

void TickGame(float deltaSeconds, Link const& link) {
    if (!ue3::runtime::Up()) return;
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    if (gRagdollEndMs != 0 && GetTickCount64() >= gRagdollEndMs) {
        gRagdollEndMs = 0;
        if (ue3::Function* const term = gTermRagdoll.Get(); term != nullptr && pawn != nullptr) {
            ue3::Params p(ue3::runtime::Get(), term);
            bool const called = p.Valid() && ue3::runtime::Call(pawn, term, p);
            log::Info("knockdown: mevr knockdown ragdoll: BioPawn.TermRagdoll {} (returned {})", called ? "called" : "not called",
                p.ReturnBool().value_or(false));
        }
    }
    kd::Facts const facts = ReadFacts(controller, pawn, link);
    kd::Step const step = kd::Advance(gState, facts, deltaSeconds);
    std::uint64_t const now = GetTickCount64();
    if (step.down) {
        gDownMs = now;
        log::Info("knockdown: Shepard knocked down in first person ({}): his body hidden under a dip from black, both hands pulsed; the "
                  "view stays the game's", gCause.empty() ? "?" : gCause);
        if (link.haptic != nullptr) {
            link.haptic(0, 0.25f, 0.9f);
            link.haptic(1, 0.25f, 0.9f);
        }
    }
    if (step.hide && pawn != nullptr) {
        ue3::Object* const mesh = player::Mesh(pawn);
        if (SetMeshHidden(mesh, true)) {
            gHiddenMesh = ue3::Kept(mesh);
            ++gHides;
            log::Info("knockdown: Shepard's body hidden at the dip's black");
        }
    }
    if (step.up && gDownMs != 0) {
        double const s = static_cast<double>(now - gDownMs) / 1000.0;
        gLongestS = std::max(gLongestS, s);
        log::Info("knockdown: Shepard up again after {:.2f} s{}", s, facts.firstPerson ? ": shown under a dip" : " (out of first person: shown at once)");
        gDownMs = 0;
    }
    if (step.show) ShowBody(facts.firstPerson ? "at the dip's black, he is up" : "out of first person");
    if (gHiddenMesh) {
        // A hidden mesh isn't posed by itself (the game's camera on ME1 hangs on its bones): posed each tick while hidden.
        if (ue3::Object* const mesh = gHiddenMesh.Live()) {
            if (ue3::Function* const force = gForceSkel.Get()) {
                ue3::Params parms(ue3::runtime::Get(), force);
                ue3::runtime::Call(mesh, force, parms);
            }
        } else {
            gHiddenMesh = ue3::Kept();  // the mesh went away (a load): nothing to show again
        }
    }
    if (link.setCue != nullptr && (step.blink > 0.0f || gBlinkSent)) {
        vr::traversal::Cue cue;
        cue.blink = step.blink;
        link.setCue(&cue);
        gBlinkSent = step.blink > 0.0f;
    }
}

void Shutdown(bool exiting) {
    if (!exiting) ShowBody("the module stopped");
    gHiddenMesh = ue3::Kept();
    gState = {};
    gActionVerdicts.clear();
    gTestUntilMs = gRagdollEndMs = 0;
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "on" || verb == "off") {
        gOn = verb == "on";
        if (!gOn) ShowBody("mevr knockdown off");
        return std::format("knockdown: {} (this session; off is the broken run)", gOn ? "on" : "off");
    }
    if (verb == "test") {
        double s = 3.0;
        words >> s;
        gTestUntilMs = GetTickCount64() + static_cast<std::uint64_t>(std::clamp(s, 0.1, 30.0) * 1000.0);
        return std::format("knockdown: the facts forced for {:.1f} s (a knockdown without the game's)", s);
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    if (verb == "ragdoll") {
        double s = 3.0;
        words >> s;
        ue3::Function* const init = gInitRagdoll.Get();
        if (init == nullptr || pawn == nullptr) return "knockdown: BioPawn.InitRagdoll or the pawn not found";
        ue3::Params p(ue3::runtime::Get(), init);
        bool const called = p.Valid() && ue3::runtime::Call(pawn, init, p);
        gRagdollEndMs = GetTickCount64() + static_cast<std::uint64_t>(std::clamp(s, 0.5, 20.0) * 1000.0);
        return std::format("knockdown: BioPawn.InitRagdoll {} (returned {}); TermRagdoll in {:.1f} s", called ? "called" : "not called",
            p.ReturnBool().value_or(false), s);
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (verb == "actions") {
#if defined(MEVR_GAME_LE2)
        ue3::Object* const owner = controller;
#else
        ue3::Object* const owner = pawn;
#endif
        auto const list = owner != nullptr ? gActions.ElementsOf(owner, 512) : std::nullopt;
        if (!list || list->stride != static_cast<std::int32_t>(sizeof(void*))) return "knockdown: no custom actions to list";
        std::string out = std::format("knockdown: {} custom actions:", list->count);
        for (std::int32_t i = 0; i < list->count; ++i) {
            ue3::Object* const a = *static_cast<ue3::Object**>(list->At(i));
            if (a == nullptr || !ue3::runtime::IsAlive(a)) continue;
            std::string const name = ue3::runtime::Get().NameText(ue3::runtime::Get().ClassOf(a));
            out += std::format(" {}={}{}", i, name, kd::ActsOnPlayer(name) ? "*" : "");
        }
        return out + " (* done to him)";
    }
    if (verb == "start") {
        int id = -1;
        words >> id;
        ue3::Function* const fn = gStartAction.Get();
        if (fn == nullptr || id < 0) return "knockdown: mevr knockdown start <id> (an id from `mevr knockdown actions`)";
        ue3::Params p(ue3::runtime::Get(), fn);
#if defined(MEVR_GAME_LE2)
        bool const set = p.Valid() && p.Set("NewAction", static_cast<std::uint8_t>(id));
        bool const called = set && ue3::runtime::Call(controller, fn, p);
#else
        bool const set = p.Valid() && p.Set("NewAction", static_cast<std::int32_t>(id)) && p.SetBool("bForced", true);
        bool const called = set && ue3::runtime::Call(pawn, fn, p);
#endif
        return std::format("knockdown: the game's custom action {} {} (returned {})", id, called ? "started" : "not started",
            p.ReturnBool().value_or(false));
    }
#endif
    return std::format("knockdown: {}; {} down now ({}), {} knockdowns this session, hidden {} / shown {}, the longest {:.2f} s; the last "
                       "custom action {}; usage: mevr knockdown [on|off|test <s>|ragdoll <s>|actions|start <id>]",
        gOn ? "on" : "off", gState.down ? "knocked" : "not", gCause.empty() ? "-" : gCause, gState.downs, gHides, gShows, gLongestS,
        gLastAction.empty() ? "-" : gLastAction);
}

std::string SnapshotJson() {
    namespace json = vr::test_request;
    return std::format("{{\"on\":{},\"down\":{},\"hidden\":{},\"downs\":{},\"cause\":{},\"lastAction\":{}}}", gOn ? "true" : "false",
        gState.down ? "true" : "false", gHiddenMesh ? "true" : "false", gState.downs, json::JsonString(gCause), json::JsonString(gLastAction));
}

void LogStats() {
    if (gState.downs == 0) return;
    log::Info("knockdown: {} this session (hidden {}, shown {}, the longest {:.2f} s){}", gState.downs, gHides, gShows, gLongestS,
        gState.down ? "; down now" : "");
}

} // namespace mevr::game::knockdown
