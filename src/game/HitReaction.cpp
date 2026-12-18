// SPDX-License-Identifier: MIT
#include "game/HitReaction.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/HitReaction.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/Knockdown.hpp"
#include "core/vr/TestRequest.hpp"
#include "engine/CallFunction.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/SettingsFile.hpp"
#include "game/HeadTracking.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace mevr::game::hit_reaction {
namespace {

namespace hr = vr::hit_reaction;

// Every game (each has a row in engine/ReflectCheck's CheckHitReaction).
ue3::FieldRef gHealth{"Engine.Pawn", "Health", ue3::kEveryGame};
ue3::FieldRef gPawnController{"Engine.Pawn", "Controller", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gPawnList{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gLocation{"Engine.Actor", "Location", ue3::kEveryGame};

#if defined(MEVR_GAME_LE1)
// ME1: the flinch is the behaviour's flag the AnimTree's AddDamage0/1 nodes play (research/38's tree: [Posture] AddDamage0 >
// AddDamage1), set by BioPawnBehavior.PlayDamageAnim from ProxyTakeDamage on every hit that doesn't ragdoll.
ue3::FieldRef gBehavior{"SFXGame.BioPawn", "m_oBehavior"};
ue3::FunctionRef gPlayDamageAnim{"SFXGame.BioPawnBehavior.PlayDamageAnim"};
ue3::FieldRef gPlayDamageAnimFlag{"SFXGame.BioPawnBehavior", "m_bPlayDamageAnim"};
ue3::FieldRef gDamageAnimMag{"SFXGame.BioPawnBehavior", "m_fDamageAnimMag"};
#else
// ME2, ME3: every custom action's start asks the action's own CanDoCustomAction (BioCustomAction's, final: ME2 without parameters,
// ME3 with SyncPawn and bForced); its answer false starts nothing (SFXPawn_Player.PlayAnimatedReaction, BioPawn.StartCustomAction).
ue3::FunctionRef gCanDo{"SFXGame.BioCustomAction.CanDoCustomAction", ue3::kEveryGame};
ue3::FieldRef gActionPawn{"SFXGame.BioCustomAction", engine::adapter::kCustomActionPawn, ue3::kEveryGame};
ue3::ClassRef gDamageReaction{"SFXGame.SFXCustomAction_DamageReaction", ue3::kEveryGame};
ue3::FunctionRef gGetAction{"SFXGame.BioPawn.GetCurrentCustomAction", ue3::kEveryGame};
ue3::FunctionRef gTakeDamage{"Engine.Actor.TakeDamage", ue3::kEveryGame};  // `mevr flinch hit` (a test): the pawn's class override
ue3::FieldRef gWeapon{"Engine.Pawn", "Weapon", ue3::kEveryGame};
ue3::FieldRef gHitTypes{"Engine.Weapon", "InstantHitDamageTypes", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2)
ue3::FieldRef gActionId{"SFXGame.SFXPlayerController", "CurrentCustomAction", ue3::kEveryGame};
ue3::FieldRef gPhysicsHits{"SFXGame.BioPawn", "bCanPlayPhysicsHitReactions", ue3::kEveryGame};
ue3::FunctionRef gPlayReaction{"SFXGame.SFXPawn_Player.PlayAnimatedReaction", ue3::kEveryGame};  // `mevr flinch play`
#else
ue3::FieldRef gActionId{"SFXGame.BioPawn", "CurrentCustomAction", ue3::kEveryGame};
ue3::FunctionRef gStartAction{"SFXGame.BioPawn.StartCustomAction", ue3::kEveryGame};  // `mevr flinch play`
#endif
#endif

bool gStarted = false;
std::string gWhy = "not started";
std::optional<bool> gOverride;  // `mevr flinch refuse|game` (this session)
bool gRefuseFile = true;        // [Body] hitReactions = 0 (the default)
bool gHapticFile = true;        // [Body] hitHaptic = 1 (the default)
std::uint64_t gSettingsMs = 0;
bool gFirstPerson = false;      // the tick's facts, for the handlers (all on the game thread)
ue3::Kept gPawn;
ue3::Kept gController;
std::uint64_t gRefused = 0, gLetThrough = 0, gGotThrough = 0, gPulses = 0;
std::uint64_t gPendingPulses = 0;
std::uint64_t gLastPulseMs = 0;
std::uint64_t gLastRefusedMs = 0;
std::string gLastRefused;  // what was refused last (the log, the snapshot)
#if !defined(MEVR_GAME_LE1)
struct Verdict {
    bool flinch = false;
    bool logged = false;
    std::string name;
};
std::unordered_map<ue3::Class*, Verdict> gVerdicts;  // each custom action class judged once (classes outlive levels)
std::string gLastGotThrough;
#endif
#if defined(MEVR_GAME_LE2)
ue3::Kept gPhysicsOff;  // the pawn whose bCanPlayPhysicsHitReactions we cleared (put back through Live())
#endif

bool Refusing() {
    return gOverride.value_or(gRefuseFile);
}

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 1000) return;
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    gRefuseFile = ini::GetNumber(loaded.file, "Body", "hitReactions").value_or(0.0) == 0.0;
    gHapticFile = ini::GetNumber(loaded.file, "Body", "hitHaptic").value_or(1.0) != 0.0;
}

void NoteRefused(std::string what) {
    ++gRefused;
    ++gPendingPulses;
    gLastRefusedMs = GetTickCount64();
    gLastRefused = std::move(what);
}

#if defined(MEVR_GAME_LE1)
// After BioPawnBehavior.PlayDamageAnim (from ProxyTakeDamage): the player's flag cleared before the AnimTree's next tick reads it.
void OnPlayDamageAnim(ue3::Object* context, ue3::Function*, void*) {
    ue3::Object* const pawn = gPawn.Live();
    if (context == nullptr || pawn == nullptr) return;
    if (gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr) != context) return;  // another pawn's
    hr::Facts const facts{.refuse = Refusing(), .firstPerson = gFirstPerson, .players = true};
    if (!hr::Refuse(facts)) {
        ++gLetThrough;
        return;
    }
    float const mag = gDamageAnimMag.Read<float>(context).value_or(0.0f);
    bool const cleared = gPlayDamageAnimFlag.WriteBool(context, false);  // journalled by FieldRef
    if (gRefused == 0) {
        log::Info("hit reaction: the game's flinch on Shepard (BioPawnBehavior.PlayDamageAnim, magnitude {:.2f}) refused in VR first "
                  "person: m_bPlayDamageAnim {}; the damage stays the game's",
            mag, cleared ? "cleared" : "NOT cleared (the write failed)");
    }
    NoteRefused(std::format("PlayDamageAnim (magnitude {:.2f})", mag));
}
#else
Verdict& Judge(ue3::Object* action) {
    ue3::Class* const cls = ue3::runtime::Get().ClassOf(action);
    auto found = gVerdicts.find(cls);
    if (found == gVerdicts.end()) {
        Verdict v;
        v.name = ue3::runtime::Get().NameText(reinterpret_cast<ue3::Object const*>(cls));
        bool const family = ue3::IsA(action, gDamageReaction);
        v.flinch = hr::IsFlinch(v.name, family);
        log::Info("hit reaction: Shepard's custom action {}: {}", v.name,
            v.flinch ? (hr::IsStagger(v.name) ? "a stagger (refused in VR first person with the flinches)"
                                              : "a flinch (refused in VR first person)")
                     : (family ? "a damage reaction the knockdowns take (game/Knockdown)" : "not a hit reaction"));
        found = gVerdicts.emplace(cls, std::move(v)).first;
    }
    return found->second;
}

// After BioCustomAction.CanDoCustomAction: a flinch the player's pawn would start answers false.
void OnCanDo(ue3::Object* context, ue3::Function*, void* result) {
    ue3::Object* const pawn = gPawn.Live();
    if (context == nullptr || result == nullptr || pawn == nullptr) return;
    auto* const answer = static_cast<std::uint32_t*>(result);
    if ((*answer & 1u) == 0) return;  // the game said no already
    if (gActionPawn.Read<ue3::Object*>(context).value_or(nullptr) != pawn) return;  // another pawn's action
    Verdict& v = Judge(context);
    if (!v.flinch) return;
    hr::Facts const facts{.refuse = Refusing(), .firstPerson = gFirstPerson, .players = true};
    if (!hr::Refuse(facts)) {
        ++gLetThrough;
        return;
    }
    *answer = 0;
    write_journal::Wrote("HitReaction.canDo", answer, sizeof(*answer));
    if (!v.logged) {
        v.logged = true;
        log::Info("hit reaction: the game's flinch {} refused for Shepard in VR first person (BioCustomAction.CanDoCustomAction answered "
                  "false: nothing starts); the damage stays the game's", v.name);
    }
    // One start asks more than once in a tick (the controller's, then the action's own): one refusal a tick counts.
    if (GetTickCount64() - gLastRefusedMs > 30 || gLastRefused != v.name) NoteRefused(v.name);
}

ue3::Object* CurrentAction() {
    ue3::Object* const pawn = gPawn.Live();
    if (pawn == nullptr) return nullptr;
#if defined(MEVR_GAME_LE2)
    ue3::Object* const controller = gController.Live();
    std::int32_t const id = controller != nullptr ? gActionId.Read<std::uint8_t>(controller).value_or(0) : 0;
#else
    std::int32_t const id = gActionId.Read<std::int32_t>(pawn).value_or(0);
#endif
    ue3::Function* const fn = gGetAction.Get();
    if (id == 0 || fn == nullptr) return nullptr;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !ue3::runtime::Call(pawn, fn, p) || p.ReturnBool() != true) return nullptr;
    ue3::Object* const action = p.Get<ue3::Object*>("pAction").value_or(nullptr);
    return action != nullptr && ue3::runtime::IsAlive(action) ? action : nullptr;
}
#endif

std::vector<ue3::Object*> OtherPawns() {
    std::vector<ue3::Object*> out;
    ue3::Object* const pawn = gPawn.Live();
    if (pawn == nullptr) return out;
    ue3::Object* const world = gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr);
    if (world == nullptr) return out;
    int guard = 0;
    for (ue3::Object* p = gPawnList.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        if (!ue3::runtime::IsAlive(p)) break;  // a torn-down level's freed pawn: its NextPawn is garbage
        if (p != pawn) out.push_back(p);
    }
    return out;
}

} // namespace

bool TryStartup() {
    if (gStarted) return true;
    if (!ue3::runtime::Up()) {
        gWhy = "the reflection layer is off";
        return false;
    }
#if defined(MEVR_GAME_LE1)
    ue3::Function* const fn = gPlayDamageAnim.Get();
    if (fn == nullptr || gBehavior.Get() == nullptr || gPlayDamageAnimFlag.Get() == nullptr) {
        gWhy = "BioPawnBehavior.PlayDamageAnim or m_bPlayDamageAnim not found";
        log::Warn("hit reaction: {}: the game's flinch stays", gWhy);
        return false;
    }
    engine::call_function::AddPostHandler(fn, &OnPlayDamageAnim);
    gWhy = "ready (BioPawnBehavior.PlayDamageAnim's post-handler)";
#else
    ue3::Function* const fn = gCanDo.Get();
    if (fn == nullptr || gActionPawn.Get() == nullptr) {
        gWhy = "BioCustomAction.CanDoCustomAction or its pawn field not found";
        log::Warn("hit reaction: {}: the game's flinch stays", gWhy);
        return false;
    }
    engine::call_function::AddPostHandler(fn, &OnCanDo);
    gWhy = std::format("ready (BioCustomAction.CanDoCustomAction's post-handler; the damage-reaction family {})",
        gDamageReaction.Get() != nullptr ? "found" : "NOT found: judged by name");
#endif
    gStarted = true;
    log::Info("hit reaction: {}", gWhy);
    return true;
}

void Tick(float deltaSeconds, Link const& link) {
    (void)deltaSeconds;
    if (!gStarted || !ue3::runtime::Up()) return;
    RefreshSettings();
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    gController = controller != nullptr ? ue3::Kept(controller) : ue3::Kept();
    gPawn = pawn != nullptr ? ue3::Kept(pawn) : ue3::Kept();
    auto const mode = head_tracking::GameMode();
    bool const alive = pawn != nullptr && ue3::runtime::IsAlive(pawn) && gHealth.Read<std::int32_t>(pawn).value_or(1) > 0;
    gFirstPerson = link.vr && vr::host_view::Latest().valid && mode && *mode == 0 && alive;
    bool const refusing = Refusing() && gFirstPerson;
    (void)refusing;  // ME1 reads it in its handler, not here
#if defined(MEVR_GAME_LE2)
    // The partial physics blend at a hit (BioPawn.DoPhysicsBodyImpact: SetRigidBodyMode and an impulse on the hit bone) off on the
    // player's pawn while refusing; put back otherwise.
    if (refusing && pawn != nullptr) {
        if (!gPhysicsOff || gPhysicsOff.Live() != pawn) {
            if (gPhysicsHits.ReadBool(pawn).value_or(false) && gPhysicsHits.WriteBool(pawn, false)) {
                gPhysicsOff = ue3::Kept(pawn);
                log::Info("hit reaction: ME2's physics hit reactions off on Shepard's pawn (BioPawn.bCanPlayPhysicsHitReactions)");
            }
        }
    } else if (gPhysicsOff) {
        if (ue3::Object* const kept = gPhysicsOff.Live()) {
            gPhysicsHits.WriteBool(kept, true);
            log::Info("hit reaction: ME2's physics hit reactions back on Shepard's pawn");
        }
        gPhysicsOff = ue3::Kept();
    }
#endif
#if !defined(MEVR_GAME_LE1)
    // A flinch that started anyway (a start that never asks CanDoCustomAction): counted and named, the fix's own check.
    // A flinch already running when the refusal began (the broken run switched off mid-flinch) is not one that got through.
    static bool wasRefusing = false;
    if (refusing && !wasRefusing) {
        ue3::Object* const action = CurrentAction();
        gLastGotThrough = action != nullptr && Judge(action).flinch ? Judge(action).name : std::string();
    }
    wasRefusing = refusing;
    if (refusing) {
        if (ue3::Object* const action = CurrentAction()) {
            Verdict& v = Judge(action);
            if (v.flinch && gLastGotThrough != v.name) {
                ++gGotThrough;
                gLastGotThrough = v.name;
                log::Warn("hit reaction: the flinch {} started on Shepard although refused (a start that doesn't ask CanDoCustomAction)",
                    v.name);
            }
        } else {
            gLastGotThrough.clear();
        }
    }
#endif
    std::uint64_t const now = GetTickCount64();
    if (gPendingPulses > 0) {
        gPendingPulses = 0;
        if (gHapticFile && link.haptic != nullptr && hr::PulseDue(gLastPulseMs, now)) {
            hr::PulseShape const shape;
            link.haptic(0, shape.seconds, shape.amplitude);
            link.haptic(1, shape.seconds, shape.amplitude);
            gLastPulseMs = now;
            ++gPulses;
        }
    }
}

void Shutdown(bool exiting) {
#if defined(MEVR_GAME_LE2)
    if (!exiting) {
        if (ue3::Object* const kept = gPhysicsOff.Live()) gPhysicsHits.WriteBool(kept, true);
    }
    gPhysicsOff = ue3::Kept();
#else
    (void)exiting;
#endif
#if !defined(MEVR_GAME_LE1)
    gVerdicts.clear();
#endif
    gPawn = ue3::Kept();
    gController = ue3::Kept();
    gFirstPerson = false;
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    if (verb == "refuse" || verb == "game" || verb == "auto") {
        gOverride = verb == "auto" ? std::nullopt : std::optional<bool>(verb == "refuse");
        return std::format("hit reaction: {} (this session; `game` is the broken run)", Refusing() ? "the flinch refused" : "the game's flinch");
    }
    ue3::Object* const pawn = gPawn.Live();
    if (verb == "pawns") {
        std::string out = "hit reaction: pawns:";
        auto const pawns = OtherPawns();
        auto const self = pawn != nullptr ? gLocation.Read<ue3::Vector>(pawn) : std::nullopt;
        for (std::size_t i = 0; i < pawns.size(); ++i) {
            auto const at = gLocation.Read<ue3::Vector>(pawns[i]);
            double const d = self && at ? std::hypot(at->x - self->x, at->y - self->y, at->z - self->z) / 100.0 : -1.0;
            out += std::format("\n  [{}] {} at {:.1f} m{}", i, ue3::runtime::Get().NameText(pawns[i]), d,
                gPawnController.Read<ue3::Object*>(pawns[i]).value_or(nullptr) != nullptr ? "" : " (no controller)");
        }
        return out;
    }
#if defined(MEVR_GAME_LE1)
    if (verb == "hit" || verb == "play") {
        return "hit reaction: on ME1 use `mevr cover hit <damage> <n>` (the game's own BioActorBehavior.TakeDamage on Shepard)";
    }
#else
    if (verb == "hit") {
        // The pawn's own TakeDamage (its class's override: SFXPawn_Player's, which calls PlayHit), from pawn n with its weapon's damage
        // type: the game's whole path to the flinch, health and shields included.
        double damage = 0.0;
        std::size_t index = 0;
        std::string typePath;  // optional: a damage type class ("SFXGame.SFXDamageType_AssaultRifle"; ME3's weapons list none)
        words >> damage >> index >> typePath;
        auto const pawns = OtherPawns();
        if (damage <= 0.0 || index >= pawns.size() || pawn == nullptr) {
            return std::format("usage: mevr flinch hit <damage> <n> [damage type class] (n of the {} pawns `mevr flinch pawns` lists)", pawns.size());
        }
        ue3::Object* const shooter = pawns[index];
        ue3::Object* const instigator = gPawnController.Read<ue3::Object*>(shooter).value_or(nullptr);
        ue3::Function* const take = gTakeDamage.Get() != nullptr
            ? ue3::runtime::Get().FindFunction(reinterpret_cast<ue3::Struct const*>(ue3::runtime::Get().ClassOf(pawn)), "TakeDamage")
            : nullptr;
        ue3::Object* type = nullptr;
        if (ue3::Object* const weapon = gWeapon.Read<ue3::Object*>(shooter).value_or(nullptr)) {
            auto const list = gHitTypes.ElementsOf(weapon, 8);
            if (list && list->count > 0 && list->stride == static_cast<std::int32_t>(sizeof(void*))) {
                type = *static_cast<ue3::Object**>(list->At(0));
            }
        }
        if (!typePath.empty()) {
            type = reinterpret_cast<ue3::Object*>(ue3::runtime::Get().FindClass(typePath));
            if (type == nullptr) return std::format("hit reaction: no class {}", typePath);
        }
        auto const self = gLocation.Read<ue3::Vector>(pawn);
        auto const from = gLocation.Read<ue3::Vector>(shooter);
        if (take == nullptr || instigator == nullptr || !self || !from) {
            return std::format("hit reaction: missing {}", take == nullptr ? "TakeDamage on Shepard's class"
                                                           : instigator == nullptr ? "the shooter's controller" : "a location");
        }
        float const dx = self->x - from->x, dy = self->y - from->y, dz = self->z - from->z;
        float const len = std::max(1.0f, std::sqrt(dx * dx + dy * dy + dz * dz));
        ue3::Vector const momentum{dx / len * 500.0f, dy / len * 500.0f, dz / len * 500.0f};
        std::uint64_t const refusedBefore = gRefused;
        ue3::Params p(ue3::runtime::Get(), take);
        bool const set = p.Valid() && p.Set("DamageAmount", static_cast<float>(damage)) && p.Set("EventInstigator", instigator) &&
                         p.Set("HitLocation", *self) && p.Set("Momentum", momentum) && p.Set("DamageCauser", shooter);
        if (type != nullptr) p.Set("DamageType", type);
        float const healthBefore = static_cast<float>(gHealth.Read<std::int32_t>(pawn).value_or(-1));
        bool const called = set && ue3::runtime::Call(pawn, take, p);
        return std::format("hit reaction: {}.TakeDamage({:.0f}) from [{}] {} with {} {}; health {:.0f} -> {}; flinches refused {}",
            ue3::runtime::Get().NameText(ue3::runtime::Get().OuterOf(reinterpret_cast<ue3::Object const*>(take))), damage, index,
            ue3::runtime::Get().NameText(shooter), type != nullptr ? ue3::runtime::Get().NameText(type) : std::string("no damage type"),
            called ? "called" : "NOT called", healthBefore, gHealth.Read<std::int32_t>(pawn).value_or(-1), gRefused - refusedBefore);
    }
    if (verb == "play") {
        int id = -1;
        words >> id;
        if (id <= 0 || pawn == nullptr) return "usage: mevr flinch play <id> (a custom action id: `mevr knockdown actions`)";
        std::uint64_t const refusedBefore = gRefused;
#if defined(MEVR_GAME_LE2)
        ue3::Object* const controller = gController.Live();
        ue3::Function* const fn = gPlayReaction.Get();
        if (fn == nullptr) return "hit reaction: SFXPawn_Player.PlayAnimatedReaction not found";
        ue3::Params p(ue3::runtime::Get(), fn);
        bool const set = p.Valid() && p.Set("CustomAction", static_cast<std::uint8_t>(id)) && p.Set("InstigatedBy", controller) &&
                         p.SetBool("bPlayImpact", true);
        bool const called = set && ue3::runtime::Call(pawn, fn, p);
        char const* const what = "SFXPawn_Player.PlayAnimatedReaction";
#else
        ue3::Function* const fn = gStartAction.Get();
        if (fn == nullptr) return "hit reaction: BioPawn.StartCustomAction not found";
        ue3::Params p(ue3::runtime::Get(), fn);
        bool const set = p.Valid() && p.Set("NewAction", static_cast<std::int32_t>(id));
        bool const called = set && ue3::runtime::Call(pawn, fn, p);
        char const* const what = "BioPawn.StartCustomAction";
#endif
        return std::format("hit reaction: {}({}) {} (returned {}); flinches refused {}", what, id, called ? "called" : "NOT called",
            p.ReturnBool().value_or(false), gRefused - refusedBefore);
    }
#endif
    return std::format("hit reaction: {}; {} ({}), first person {}; refused {}, let through {}, got through anyway {}, pulses {}; the "
                       "last refused {}; usage: mevr flinch [refuse|game|auto|pawns|hit <damage> <n> [type]|play <id>]",
        gWhy, Refusing() ? "the flinch refused" : "the game's flinch", gOverride ? "this session" : "[Body] hitReactions",
        gFirstPerson ? "yes" : "no", gRefused, gLetThrough, gGotThrough, gPulses, gLastRefused.empty() ? "-" : gLastRefused);
}

std::string SnapshotJson() {
    namespace json = vr::test_request;
    return std::format("{{\"started\":{},\"refusing\":{},\"firstPerson\":{},\"refused\":{},\"letThrough\":{},\"gotThrough\":{},"
                       "\"pulses\":{},\"lastRefused\":{}}}",
        gStarted ? "true" : "false", Refusing() ? "true" : "false", gFirstPerson ? "true" : "false", gRefused, gLetThrough, gGotThrough,
        gPulses, json::JsonString(gLastRefused));
}

void LogStats() {
    if (gRefused == 0 && gLetThrough == 0 && gGotThrough == 0) return;
    log::Info("hit reaction: refused {} flinches (the last {}), let through {}, got through anyway {}, pulses {}", gRefused,
        gLastRefused.empty() ? "-" : gLastRefused, gLetThrough, gGotThrough, gPulses);
}

} // namespace mevr::game::hit_reaction
