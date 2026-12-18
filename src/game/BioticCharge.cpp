// SPDX-License-Identifier: MIT
#include "game/BioticCharge.hpp"

#if defined(MEVR_GAME_LE2)
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Reflect.hpp"
#include "ue3/Runtime.hpp"

#include <excpt.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <sstream>
#include <utility>
#endif

namespace mevr::game::biotic_charge {

#if defined(MEVR_GAME_LE2)
namespace {

constexpr char kCharge[] = "SFXGameContent_Powers.SFXPowerScript_BioticCharge";
constexpr double kStandInS = 1.5;           // how long after our cast its check may still run and find the lock's target
constexpr float kImpactAfterMoveS = 0.05f;  // the hit this long after the move (on the caster's clock, as the game's timers)
constexpr float kRenderedWithinS = 0.5f;    // ValidateTarget's own threshold

// The Charge's functions (its class arrives with the level's powers package, BioP_Char; research/86 section 9.10).
ue3::FunctionRef gCanStartFn{"SFXGameContent_Powers.SFXPowerScript_BioticCharge.CanStartPower", ue3::kEveryGame};
ue3::FieldRef gCanStartReturn{gCanStartFn, "ReturnValue"};
ue3::FunctionRef gValidateFn{"SFXGameContent_Powers.SFXPowerScript_BioticCharge.ValidateTarget", ue3::kEveryGame};
ue3::FunctionRef gStartPhaseFn{"SFXGameContent_Powers.SFXPowerScript_BioticCharge.StartPhase", ue3::kEveryGame};
ue3::FunctionRef gImpactFn{"SFXGameContent_Powers.SFXPowerScript_BioticCharge.Impact", ue3::kEveryGame};
ue3::FieldRef gCaster{kCharge, "Caster", ue3::kEveryGame};
ue3::FieldRef gCachedTarget{kCharge, "CachedTarget", ue3::kEveryGame};
ue3::FieldRef gLineEnd{kCharge, "FailedLineCheckEnd", ue3::kEveryGame};  // the camera's place at a failed line check
ue3::FieldRef gTeleportDelay{kCharge, "TeleportDelay", ue3::kEveryGame};
ue3::FieldRef gImpactDelay{kCharge, "ImpactDelay", ue3::kEveryGame};
ue3::FieldRef gCounterScale{kCharge, "CounterTimeScaleValue", ue3::kEveryGame};
// The engine's and the game's (engine/ReflectCheck: CheckLe2BioticCharge).
ue3::FunctionRef gChargeableFn{"SFXGame.BioPawn.CanBeBioticCharged", ue3::kEveryGame};
ue3::FunctionRef gHumanFn{"Engine.Pawn.IsHumanControlled", ue3::kEveryGame};
ue3::FunctionRef gSetTimerFn{"Engine.Actor.SetTimer", ue3::kEveryGame};
ue3::FieldRef gLastRender{"Engine.Actor", "LastRenderTime", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gTimeSeconds{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};
ue3::FieldRef gGame{"Engine.WorldInfo", "Game", ue3::kEveryGame};
ue3::FieldRef gCustomDilation{"Engine.Actor", "CustomTimeDilation", ue3::kEveryGame};
ue3::FieldRef gDilations{"SFXGame.SFXGame", "TimeDilationCurves", ue3::kEveryGame};
ue3::FieldRef gDilationTotal{gDilations, "TotalTime"};
ue3::FieldRef gDilationTime{gDilations, "Time"};
ue3::FieldRef gSelection{"SFXGame.BioPlayerController", "m_oPlayerSelection", ue3::kEveryGame};
ue3::FieldRef gSelectionTarget{"SFXGame.BioPlayerSelection", "m_oCurrentSelectionTarget", ue3::kEveryGame};

bool gImpactOnArrival = true;
int gImpactOverride = -1;  // `mevr powerwheel charge impact on|off` (this session)
double gHookCheckAtS = 0.0;
std::uint32_t gHookEpoch = 0;
ue3::Function* gHookedCanStart = nullptr;
ue3::Function* gHookedValidate = nullptr;
ue3::Function* gHookedStartPhase = nullptr;
ue3::Function* gHookedImpact = nullptr;
bool gHookedHuman = false;
ue3::Function* gHookedCanStartScope = nullptr;
bool gToldNoSetTimer = false;

// Our last cast.
struct Pending {
    ue3::Kept target;
    ue3::Kept controller;
    double atS = -1e9;
    bool inside = false;   // inside our ActivatePower call now
    bool checked = false;  // the Charge's check ran for it
};
Pending gPending;
std::optional<std::string> gInsideVerdict;

// The check running now, as ValidateTarget answered it (called only for a hostile target).
struct Check {
    ue3::Kept script;
    bool validated = false;
    bool valid = false;
    float renderAge = -1.0f;
};
Check gCheck;

// The lock's target standing in for the game's selection during a check that ran after our call.
struct StandIn {
    ue3::Kept selection;
    ue3::Kept game;
    ue3::Kept target;
    bool active = false;
    bool hadGame = false;
};
StandIn gStandIn;

// The last hit moved to the arrival.
struct Retime {
    double startS = -1.0;
    float gameImpact = 0.0f;
    float impact = 0.0f;
};
Retime gRetime;

enum class Reason : std::uint8_t { NotTheLock, NoTarget, NotHostile, NotDrawn, NotChargeable, NoLanding, NoLine, kCount };
constexpr std::array<char const*, static_cast<std::size_t>(Reason::kCount)> kReasonNames{
    "not the lock's target", "no target", "not hostile", "not drawn", "not chargeable", "no place to land", "no line of sight"};

unsigned gChecks = 0;
unsigned gAdmitted = 0;
unsigned gLateChecks = 0;
unsigned gStoodIn = 0;
unsigned gRetimed = 0;
unsigned gImpacts = 0;
std::array<unsigned, static_cast<std::size_t>(Reason::kCount)> gRefusedBy{};
std::string gLastVerdict = "none";

double NowS() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

bool ImpactOnArrival() {
    return gImpactOverride >= 0 ? gImpactOverride == 1 : gImpactOnArrival;
}

// A Charge field: resolved again after a failure (a level can load the class again).
template <class T>
T* In(ue3::FieldRef& field, ue3::Object const* object) {
    if (object == nullptr) {
        return nullptr;
    }
    T* p = field.In<T>(object);
    if (p == nullptr) {
        field.Reset();
        p = field.In<T>(object);
    }
    return p;
}

ue3::Object* ReadObject(ue3::FieldRef& field, ue3::Object const* object) {
    ue3::Object** const p = In<ue3::Object*>(field, object);
    return p != nullptr ? *p : nullptr;
}

std::string Short(ue3::Object const* object) {
    return object != nullptr ? ue3::runtime::Get().NameText(object) : std::string("nothing");
}

ue3::Object* PlayerPawn() {
    return player::Pawn(player::Controller());
}

std::optional<float> WorldTime(ue3::Object const* actor) {
    ue3::Object* const world = actor != nullptr ? gWorldInfo.Read<ue3::Object*>(actor).value_or(nullptr) : nullptr;
    return world != nullptr ? gTimeSeconds.Read<float>(world) : std::nullopt;
}

std::optional<bool> Chargeable(ue3::Object* target) {
    ue3::Function* const fn = gChargeableFn.Get();
    if (fn == nullptr || !ue3::runtime::IsAlive(target)) {
        return std::nullopt;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!ue3::runtime::Call(target, fn, p)) {
        return std::nullopt;
    }
    return p.ReturnBool();
}

void PutBackBody() {
    if (!gStandIn.active || !ue3::runtime::Up()) {
        gStandIn = {};
        return;
    }
    if (ue3::Object* const selection = gStandIn.selection.Live()) {
        if (ue3::Object** const slot = gSelectionTarget.In<ue3::Object*>(selection);
            slot != nullptr && *slot == gStandIn.target.Raw()) {
            *slot = gStandIn.hadGame ? gStandIn.game.Live() : nullptr;
            write_journal::Wrote("BioticCharge.SelectionTarget", slot, sizeof(*slot));
        }
    }
    gStandIn = {};
}

void PutBack() noexcept {
    __try {
        PutBackBody();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gStandIn = {};
    }
}

std::uint64_t EnterCanStart(ue3::Object* /*script*/, ue3::Function* /*function*/) {
    return 1;
}

void LeaveCanStart(ue3::Object* /*script*/, ue3::Function* /*function*/, std::uint64_t /*token*/) noexcept {
    PutBack();
}

// A check of the Charge that runs after our call returned (the cast went on a tick later): the lock's target is the selection it
// reads, as inside the call (game/PowerWheel's Cast), and put back in CanStartPower's __finally scope.
void StandInForLateCheck() {
    if (gPending.inside || gPending.checked || NowS() - gPending.atS > kStandInS || gStandIn.active) {
        return;
    }
    ue3::Object* const target = gPending.target.Live();
    ue3::Object* const controller = gPending.controller.Live();
    ue3::Object* const selection = controller != nullptr ? gSelection.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    ue3::Object** const slot = selection != nullptr ? gSelectionTarget.In<ue3::Object*>(selection) : nullptr;
    if (target == nullptr || slot == nullptr || *slot == target) {
        return;
    }
    ue3::Object* const prior = *slot;
    gStandIn = {ue3::Kept(selection), prior != nullptr ? ue3::Kept(prior) : ue3::Kept(), ue3::Kept(target), true, prior != nullptr};
    *slot = target;
    write_journal::Wrote("BioticCharge.SelectionTarget", slot, sizeof(*slot));
    ++gStoodIn;
}

// Pawn.IsHumanControlled is the first thing CanStartPower asks, before it reads the selection.
std::uint64_t EnterHuman(ue3::Object* /*pawn*/, ue3::Function* /*function*/) {
    if (gHookedCanStart != nullptr && engine::call_function::ScopedCallerFunction() == gHookedCanStart) {
        StandInForLateCheck();
    }
    return 0;
}

void LeaveHuman(ue3::Object* /*pawn*/, ue3::Function* /*function*/, std::uint64_t /*token*/) noexcept {}

// ValidateTarget has answered (inside CanStartPower, before its line checks).
void OnValidate(ue3::Object* script, ue3::Function* /*function*/, void* result) {
    ue3::Object* const pawn = PlayerPawn();
    if (script == nullptr || result == nullptr || pawn == nullptr || ReadObject(gCaster, script) != pawn) {
        return;
    }
    gCheck.script = ue3::Kept(script);
    gCheck.validated = true;
    gCheck.valid = *static_cast<std::uint32_t const*>(result) != 0;
    ue3::Object* const target = ReadObject(gCachedTarget, script);
    auto const now = WorldTime(pawn);
    auto const drawn = target != nullptr ? gLastRender.Read<float>(target) : std::nullopt;
    gCheck.renderAge = now && drawn ? *now - *drawn : -1.0f;
    // A failed line check leaves the camera's place here: cleared now, so a value at the verdict is this check's.
    if (ue3::Vector* const end = In<ue3::Vector>(gLineEnd, script)) {
        *end = {};
        write_journal::Wrote("BioticCharge.FailedLineCheckEnd", end, sizeof(*end));
    }
}

void Verdict(ue3::Object* script, bool admitted) {
    bool const stoodIn = gStandIn.active;
    PutBack();  // the stand-in ends with the check
    ue3::Object* const pawn = PlayerPawn();
    if (script == nullptr || pawn == nullptr || ReadObject(gCaster, script) != pawn) {
        gCheck = {};
        return;
    }
    Check const check = gCheck.script.Live() == script ? gCheck : Check{};
    gCheck = {};
    ++gChecks;
    double const since = NowS() - gPending.atS;
    bool const ours = since >= 0.0 && since < kStandInS && !gPending.checked;
    bool const inside = ours && gPending.inside;
    ue3::Object* const wanted = ours ? gPending.target.Live() : nullptr;
    if (ours) {
        gPending.checked = true;
        gLateChecks += inside ? 0u : 1u;
    }
    ue3::Object* const target = ReadObject(gCachedTarget, script);
    std::string const who = Short(target);
    std::string why;
    Reason reason = Reason::NoLine;
    if (!admitted) {
        if (target == nullptr) {
            reason = Reason::NoTarget;
            why = "it took no target (the game's selection was empty)";
        } else if (!check.validated) {
            reason = Reason::NotHostile;
            why = std::format("{} isn't hostile to Shepard (BioPawn.IsHostile)", who);
        } else if (!check.valid) {
            std::optional<bool> const chargeable = check.renderAge > kRenderedWithinS ? std::nullopt : Chargeable(target);
            if (check.renderAge > kRenderedWithinS) {
                reason = Reason::NotDrawn;
                why = std::format("{} wasn't drawn in the last {:.1f} s (last drawn {:.2f} s before): hidden from the view", who,
                    kRenderedWithinS, check.renderAge);
            } else if (chargeable && !*chargeable) {
                reason = Reason::NotChargeable;
                why = std::format("{} can't be charged (its class says no: CanBeBioticCharged)", who);
            } else {
                reason = Reason::NoLanding;
                why = std::format("no place to land beside {} (the game's three spots, short of it, at it and half-way, were blocked)", who);
            }
        } else {
            reason = Reason::NoLine;
            std::string camera;
            if (auto const end = gLineEnd.Read<ue3::Vector>(script); end && (end->x != 0.0f || end->y != 0.0f || end->z != 0.0f)) {
                if (auto const frame = view_anchor::Current()) {
                    double const dx = end->x - frame->headWorld.x, dy = end->y - frame->headWorld.y, dz = end->z - frame->headWorld.z;
                    camera = std::format("; the camera it looked from {:.2f} m from your eyes", std::sqrt(dx * dx + dy * dy + dz * dz) / 100.0);
                }
            }
            why = std::format("no clear line from the camera to {}'s head or chest{}", who, camera);
        }
        if (wanted != nullptr && target != wanted) {
            reason = Reason::NotTheLock;
            why = std::format("the check took {}, not the lock's {}: {}", who, Short(wanted), why);
        }
        ++gRefusedBy[static_cast<std::size_t>(reason)];
    } else {
        ++gAdmitted;
    }
    std::string const when = inside ? "inside our cast's call"
                             : ours ? std::format("{:.2f} s after our cast's call ({})", since,
                                          stoodIn ? "the lock's target stood in" : "the game's own selection")
                                    : "(not a cast of the hand's)";
    gLastVerdict = admitted ? std::format("admitted at {} {}", who, when) : std::format("refused {}: {}", when, why);
    log::Info("biotic charge: the game {} the Charge at {} {}{}", admitted ? "admitted" : "refused", who, when,
        admitted ? std::string() : ": " + why);
    if (inside) {
        gInsideVerdict = admitted ? std::string() : why;
    }
}

void OnCanStartEvent(ue3::Object* script, ue3::Function* /*function*/, void* parms, void* /*result*/) {
    Verdict(script, parms != nullptr && gCanStartReturn.ReadBool(parms).value_or(false));
}

void OnCanStartCall(ue3::Object* script, ue3::Function* /*function*/, void* result) {
    Verdict(script, result != nullptr && *static_cast<std::uint32_t const*>(result) != 0);
}

// The casting phase has begun (StartPhase set the timers: the move at TeleportDelay, the hit at ImpactDelay): the hit moved to
// just after the move, and the slow motion it asked for ended with it, as the game ends it at its own hit.
void Retime(ue3::Object* script) {
    ue3::Object* const pawn = PlayerPawn();
    if (!ImpactOnArrival() || script == nullptr || pawn == nullptr || ReadObject(gCaster, script) != pawn) {
        return;
    }
    float const* const counterField = In<float>(gCounterScale, script);
    float const counter = counterField != nullptr ? *counterField : 5.0f;
    float const dilation = gCustomDilation.Read<float>(pawn).value_or(1.0f);
    if (counter <= 1.0f || dilation < 0.5f * (1.0f + counter)) {
        return;  // not the casting phase (it sets the caster's dilation), or a refused one
    }
    float const* const teleport = In<float>(gTeleportDelay, script);
    float* const impact = In<float>(gImpactDelay, script);
    if (teleport == nullptr || impact == nullptr) {
        return;
    }
    float const was = *impact;
    float const now = *teleport + kImpactAfterMoveS;
    if (now >= was - 0.01f) {
        return;  // already moved (the phase's other report), or nothing to gain
    }
    ue3::Function* const setTimer = gSetTimerFn.Get();
    ue3::Function* const impactFn = gHookedImpact != nullptr ? gHookedImpact : gImpactFn.Get();
    ue3::Params p(ue3::runtime::Get(), setTimer);
    bool const ready = setTimer != nullptr && impactFn != nullptr && p.Set("InRate", now) && p.SetBool("inbLoop", false) &&
                       p.Set("inTimerFunc", ue3::runtime::Get().NameOf(impactFn)) && p.Set("inObj", script);
    if (!ready || !ue3::runtime::Call(pawn, setTimer, p)) {
        if (!gToldNoSetTimer) {
            gToldNoSetTimer = true;
            log::Warn("biotic charge: Actor.SetTimer or the Charge's Impact not callable: the hit stays the game's (its projectile's arrival)");
        }
        return;
    }
    *impact = now;
    write_journal::Wrote("BioticCharge.ImpactDelay", impact, sizeof(*impact));
    // SFXGame.RequestTimeDilation(TimeCurve, ImpactDelay / CounterTimeScaleValue): the newest entry of that length.
    bool dilationMoved = false;
    ue3::Object* const world = gWorldInfo.Read<ue3::Object*>(pawn).value_or(nullptr);
    ue3::Object* const game = world != nullptr ? gGame.Read<ue3::Object*>(world).value_or(nullptr) : nullptr;
    if (auto const list = game != nullptr ? gDilations.ElementsOf(game, 64) : std::nullopt) {
        for (std::int32_t i = list->count - 1; i >= 0 && !dilationMoved; --i) {
            void* const entry = list->At(i);
            float* const total = gDilationTotal.In<float>(entry);
            auto const time = gDilationTime.Read<float>(entry);
            if (total != nullptr && time && *time <= 0.05f && std::abs(*total - was / counter) < 0.01f) {
                *total = now / counter;
                write_journal::Wrote("BioticCharge.TimeDilationTotal", total, sizeof(*total));
                dilationMoved = true;
            }
        }
    }
    gRetime = {NowS(), was, now};
    ++gRetimed;
    log::Info("biotic charge: the hit on arrival: at {:.3f} s, {:.2f} s after the move (the game's {:.3f} s, when its projectile "
              "arrives); the slow motion {}", now, kImpactAfterMoveS, was, dilationMoved ? "ends with it" : "as the game asked (its entry not found)");
}

void OnStartPhaseEvent(ue3::Object* script, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    Retime(script);
}

void OnStartPhaseCall(ue3::Object* script, ue3::Function* /*function*/, void* /*result*/) {
    Retime(script);
}

void OnImpact(ue3::Object* script) {
    ue3::Object* const pawn = PlayerPawn();
    if (script == nullptr || pawn == nullptr || ReadObject(gCaster, script) != pawn) {
        return;
    }
    ++gImpacts;
    if (gRetime.startS >= 0.0 && NowS() - gRetime.startS < 5.0) {
        log::Info("biotic charge: the hit came {:.3f} s after the casting phase began (asked {:.3f}; the game's own {:.3f})",
            NowS() - gRetime.startS, gRetime.impact, gRetime.gameImpact);
    }
    gRetime.startS = -1.0;
}

void OnImpactEvent(ue3::Object* script, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    OnImpact(script);
}

void OnImpactCall(ue3::Object* script, ue3::Function* /*function*/, void* /*result*/) {
    OnImpact(script);
}

// Both hooks: native code calls these through ProcessEvent (the timers, ActivatePower), script through CallFunction.
// Returns the live UFunction* resolved on this check (or nullptr if its streamed class is unloaded).
ue3::Function* HookOne(ue3::FunctionRef& ref, ue3::Function*& hooked, engine::process_event::Handler event, engine::call_function::Handler call) {
    ref.Reset();
    ue3::Function* const fn = ref.Get();
    if (fn == nullptr || fn == hooked) {
        return fn;
    }
    if (event != nullptr) {
        engine::process_event::AddPostHandler(fn, event);
    }
    engine::call_function::AddPostHandler(fn, call);
    hooked = fn;
    log::Info("biotic charge: watching {}", ref.Path());
    return fn;
}

void Hook() {
    std::uint32_t const epoch = ue3::detail::HandleEpoch();
    if (gHookEpoch != epoch) {
        gHookEpoch = epoch;
        gHookedCanStart = nullptr;
        gHookedValidate = nullptr;
        gHookedStartPhase = nullptr;
        gHookedImpact = nullptr;
        gHookedCanStartScope = nullptr;
    }
    if (!gHookedHuman) {
        if (ue3::Function* const human = gHumanFn.Get()) {
            gHookedHuman = engine::call_function::AddScopedHandler(human, &EnterHuman, &LeaveHuman);
            if (!gHookedHuman) {
                log::Warn("biotic charge: the CallFunction hook refused a bracket on Pawn.IsHumanControlled: a Charge checked after "
                          "our cast's call takes the game's own selection");
                gHookedHuman = true;  // not asked again
            }
        }
    }
    ue3::Function* const canStart = HookOne(gCanStartFn, gHookedCanStart, &OnCanStartEvent, &OnCanStartCall);
    if (canStart != nullptr && gHookedCanStartScope != canStart) {
        if (engine::call_function::AddScopedHandler(canStart, &EnterCanStart, &LeaveCanStart)) {
            gHookedCanStartScope = canStart;
        }
    }
    (void)HookOne(gValidateFn, gHookedValidate, nullptr, &OnValidate);
    (void)HookOne(gStartPhaseFn, gHookedStartPhase, &OnStartPhaseEvent, &OnStartPhaseCall);
    (void)HookOne(gImpactFn, gHookedImpact, &OnImpactEvent, &OnImpactCall);
}

} // namespace

void Configure(bool impactOnArrival) {
    gImpactOnArrival = impactOnArrival;
}

void Tick() {
    if (!ue3::runtime::Up()) {
        return;
    }
    if (gStandIn.active) {
        PutBack();  // a check that never reported
    }
    double const now = NowS();
    if (now < gHookCheckAtS) {
        return;
    }
    gHookCheckAtS = now + 2.0;
    Hook();
}

void BeforeCast(ue3::Object* controller, ue3::Object* target) {
    gPending = {ue3::Kept(target), ue3::Kept(controller), NowS(), true, false};
    gInsideVerdict.reset();
}

std::optional<std::string> AfterCast() {
    gPending.inside = false;
    return std::exchange(gInsideVerdict, std::nullopt);
}

void LogStats() {
    if (gChecks == 0 && gRetimed == 0) {
        return;
    }
    std::string refused;
    for (std::size_t i = 0; i < gRefusedBy.size(); ++i) {
        if (gRefusedBy[i] > 0) {
            refused += std::format("{}{} {}", refused.empty() ? "" : ", ", kReasonNames[i], gRefusedBy[i]);
        }
    }
    log::Info("biotic charge: {} checks of the player's ({} admitted; refused: {}), {} after our cast's call ({} with the lock's target "
              "standing in); the hit on arrival {}: {} moved, {} hits; last: {}", gChecks, gAdmitted, refused.empty() ? "none" : refused,
        gLateChecks, gStoodIn, ImpactOnArrival() ? "on" : "off", gRetimed, gImpacts, gLastVerdict);
}

std::string Command(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string what, state;
    words >> what >> state;
    if (what == "impact") {
        if (state == "on" || state == "off") {
            gImpactOverride = state == "on" ? 1 : 0;
        }
        return std::format("biotic charge: the hit on arrival {} (this session)", ImpactOnArrival() ? "on" : "off");
    }
    return std::format("biotic charge: hooks {}{}{}{}; {} checks ({} admitted), {} after the call ({} stood in); the hit on arrival {}: "
                       "{} moved, {} hits; last: {}", gHookedCanStart != nullptr ? "CanStartPower " : "", gHookedValidate != nullptr ? "ValidateTarget " : "",
        gHookedStartPhase != nullptr ? "StartPhase " : "", gHookedImpact != nullptr ? "Impact" : "", gChecks, gAdmitted, gLateChecks, gStoodIn,
        ImpactOnArrival() ? "on" : "off", gRetimed, gImpacts, gLastVerdict);
}

void Shutdown() {
    PutBack();
    gPending = {};
    gCheck = {};
    gHookEpoch = 0;
    gHookedCanStart = nullptr;
    gHookedValidate = nullptr;
    gHookedStartPhase = nullptr;
    gHookedImpact = nullptr;
    gHookedCanStartScope = nullptr;
    gHookedHuman = false;
}

#else  // ME1 has no Charge; ME3's is its own (game/Le3Powers)

void Configure(bool) {}
void Tick() {}
void BeforeCast(ue3::Object*, ue3::Object*) {}
std::optional<std::string> AfterCast() {
    return std::nullopt;
}
void LogStats() {}
std::string Command(std::string_view) {
    return "biotic charge: ME2 only";
}
void Shutdown() {}

#endif

} // namespace mevr::game::biotic_charge
