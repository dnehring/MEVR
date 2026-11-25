// SPDX-License-Identifier: MIT
#include "game/PowerArc.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "game/Player.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Reflect.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>

namespace mevr::game::power_arc {
namespace {

namespace arc = vr::power_arc;

arc::Settings MakeDefaults() {
    arc::Settings s;
    s.unitsPerMeter = engine::kUnitsPerMeter;
    return s;
}
arc::Settings gSettings = MakeDefaults();

constexpr double kExtentUnits = 12.0;    // the projectile's size, as a box round the traced line
constexpr double kTakeWithinS = 1.5;     // a projectile spawned this long after the cast is the cast's
constexpr double kTakeWithinM = 4.0;     // ... and this near the player (an enemy's or a squadmate's isn't)
constexpr double kPastEndS = 0.5;        // a flight past the arc's end this long without going off is let go
constexpr double kLongestS = 4.0;
constexpr double kCheckAfterS = 0.6;     // the target's physics read this long after the hit (thrown, lifted?)

ue3::FunctionRef gTraceFn{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::FieldRef gVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
ue3::FieldRef gHidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gPhysics{"Engine.Actor", "Physics", ue3::kEveryGame};
ue3::FieldRef gDilation{"Engine.Actor", "CustomTimeDilation", ue3::kEveryGame};
ue3::FieldRef gWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
ue3::FieldRef gTimeSeconds{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};
ue3::FieldRef gMaxSpeed{"Engine.Projectile", "MaxSpeed", ue3::kEveryGame};
ue3::FieldRef gSpeed{"Engine.Projectile", "Speed", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2)
ue3::FunctionRef gSpawnFn{"SFXGame.BioActivePower.SpawnProjectile", ue3::kEveryGame};
ue3::FunctionRef gExplodeFn{"SFXGame.SFXProjectile_Power.Explode", ue3::kEveryGame};
constexpr char const* kSeekingField = "AcquiredTarget";   // SFXGameContent_Powers.SFXProjectile_Power_Seeking (BioP_Char)
#elif defined(MEVR_GAME_LE3)
ue3::FunctionRef gSpawnFn{"SFXGame.SFXPowerCustomAction.ReleaseProjectilePower", ue3::kEveryGame};
ue3::FunctionRef gExplodeFn{"SFXGame.SFXProjectile_PowerCustomAction.Explode", ue3::kEveryGame};
constexpr char const* kSeekingField = "bSeekingEnabled";  // SFXGameContent.SFXProjectile_PowerCustomAction_Seeking (each power's package)
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
ue3::FieldRef gSpawnReturn{gSpawnFn, "ReturnValue"};
// The sequels' target's health and shields, before and after a cast (the watch below).
ue3::FunctionRef gHealthFn{"SFXGame.BioPawn.GetCurrentHealth", ue3::kEveryGame};
ue3::FunctionRef gShieldsFn{"SFXGame.BioPawn.GetCurrentShields", ue3::kEveryGame};
#endif

double NowS() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

arc::Vec ToArc(engine::UnrealVector const& v) { return {v.x, v.y, v.z}; }
arc::Vec ToArc(ue3::Vector const& v) { return {v.x, v.y, v.z}; }
ue3::Vector ToGame(arc::Vec const& v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }
double Distance(arc::Vec a, arc::Vec b) {
    double const x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

std::optional<double> WorldSeconds(ue3::Object const* actor) {
    ue3::Object* const world = actor != nullptr ? gWorldInfo.Read<ue3::Object*>(actor).value_or(nullptr) : nullptr;
    auto const t = world != nullptr ? gTimeSeconds.Read<float>(world) : std::nullopt;
    return t ? std::optional<double>(static_cast<double>(*t)) : std::nullopt;
}

std::string NameOf(ue3::Object const* object) {
    return object != nullptr ? ue3::runtime::Get().NameText(object) : std::string("nothing");
}
std::string ClassNameOf(ue3::Object const* object) {
    if (object == nullptr) return "none";
    ue3::Reflection& r = ue3::runtime::Get();
    return r.NameText(reinterpret_cast<ue3::Object const*>(r.ClassOf(object)));
}

// A field of the object's own class by name (a content package's projectile class: its package loads with the power, so it is
// never resolved at start), or nullopt.
std::optional<ue3::PropertyInfo> OwnField(ue3::Object* object, char const* name) {
    ue3::Reflection& r = ue3::runtime::Get();
    if (object == nullptr) return std::nullopt;
    return r.PropertyOf(static_cast<ue3::Struct const*>(r.ClassOf(object)), name);
}

struct Armed {
    bool set = false;
    Plan plan;
    ue3::Kept target;
    engine::UnrealVector endOffset{};   // the arc's end from the target's location (its chest)
    std::string power;
    double atS = 0.0;
    double atWorldS = -1.0;             // the game's clock at the cast (a pause or a test's freeze stops it)
    std::uint32_t serial = 0;
};
Armed gArmed;

// The armed cast's age on the game's clock (else real time).
double ArmedAgeS() {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    if (auto const now = WorldSeconds(pawn); now && gArmed.atWorldS >= 0.0) {
        return *now - gArmed.atWorldS;
    }
    return NowS() - gArmed.atS;
}

struct Steered {
    bool active = false;
    std::uint32_t serial = 0;
    std::string power;
    ue3::Kept projectile;
    ue3::Kept target;
    engine::UnrealVector endOffset{};
    arc::Arc arc;
    arc::Flight flight;
    double speed = 2000.0;
    double lastWorldS = -1.0;
    double age = 0.0;                   // game seconds since it was taken
    double doneAt = -1.0;               // past the arc's end since (age)
    double wentOffAt = -1.0;            // its Explode (age)
    double wentOffRealS = 0.0;          // ... and on the steady clock
    double nearestM = 1e9;              // the nearest it came to the target's chest
    std::string seekingWas;             // "AcquiredTarget" / "bSeekingEnabled" switched off, or empty
    ue3::Object* seekTarget = nullptr;  // ME2: the AcquiredTarget it had
    bool seekWas = false;               // ME3: the bSeekingEnabled it had (false for a cast at a place)
    bool handedBack = false;            // at the way's end: the game's own arrival (a target) or its Explode called (a place)
    bool seekRestored = false;
    int ticks = 0;
    std::uint8_t physicsBefore = 255;
    float health = -1.0f, shields = -1.0f;  // the target's in the last tick before the Explode (the squad's fire apart)
    std::string hit;                        // what the Explode's own call did to them
    std::string result;
};
std::array<Steered, 2> gFlights;
std::uint32_t gSerial = 0;

// Every cast's target watched a moment (ME1 flies nothing of the game's: this is how its result shows): its physics before and
// 1.2 s after (thrown or lifted, a body; else the power didn't take), logged with the way it was cast along.
struct Watch {
    bool active = false;
    ue3::Kept target;
    std::string power, way;
    std::uint8_t before = 255;
    float health = -1.0f, shields = -1.0f;
    double atS = 0.0;
    double atWorldS = -1.0;  // the game's clock at the cast (-1: unknown, the real clock instead)
};

#if !defined(MEVR_GAME_LE2) && !defined(MEVR_GAME_LE3)
// ME1's: the behaviour's attributes and shield (game/VrCover's chain for Shepard; a field refused on another class reads -1).
ue3::FieldRef gVitalBehavior{"SFXGame.BioPawn", "m_oBehavior"};
ue3::FieldRef gVitalAttributes{"SFXGame.BioEpicPawnBehavior", "m_PawnAttributes"};
ue3::FieldRef gVitalHealth{"SFXGame.BioAttributesEpicPawn", "m_HealthCurrent"};
ue3::FieldRef gVitalShield{"SFXGame.BioActorBehavior", "m_oShield"};
ue3::FieldRef gVitalShieldAttributes{"SFXGame.BioShield", "m_pAttributes"};
ue3::FieldRef gVitalShieldCapacity{"SFXGame.BioAttributesShield", "m_DamageCapacity"};
#endif

// The target's health or shields, or -1.
float Vital(ue3::Object* pawn, bool shields) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Function* const fn = shields ? gShieldsFn.Get() : gHealthFn.Get();
    if (pawn == nullptr || fn == nullptr || !player::IsBioPawn(pawn)) {
        return -1.0f;
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    ue3::runtime::Call(pawn, fn, parms);
    return parms.Return<float>().value_or(-1.0f);
#else
    if (pawn == nullptr || !player::IsBioPawn(pawn)) {
        return -1.0f;
    }
    ue3::Object* const behavior = gVitalBehavior.Read<ue3::Object*>(pawn).value_or(nullptr);
    if (behavior == nullptr) {
        return -1.0f;
    }
    if (shields) {
        ue3::Object* const shield = gVitalShield.Read<ue3::Object*>(behavior).value_or(nullptr);
        ue3::Object* const attributes = shield != nullptr ? gVitalShieldAttributes.Read<ue3::Object*>(shield).value_or(nullptr) : nullptr;
        return attributes != nullptr ? gVitalShieldCapacity.Read<float>(attributes).value_or(-1.0f) : -1.0f;
    }
    ue3::Object* const attributes = gVitalAttributes.Read<ue3::Object*>(behavior).value_or(nullptr);
    return attributes != nullptr ? gVitalHealth.Read<float>(attributes).value_or(-1.0f) : -1.0f;
#endif
}
std::array<Watch, 4> gWatches;
std::uint64_t gWatched = 0, gMoved = 0, gWatchSerial = 0, gSeeks = 0;

std::uint64_t gPlans = 0, gStraight = 0, gCurved = 0, gNoWay = 0, gTraces = 0, gGaveUp = 0;
std::uint64_t gExplodeCalls = 0;
std::uint64_t gArmedCount = 0, gTaken = 0, gNotTaken = 0, gWentOff = 0, gOnTarget = 0, gRestored = 0, gNoSeekingField = 0;
double gWorstMs = 0.0;
std::string gLastPlan = "none", gLastFlight = "none", gLastSeek = "none", gLastWatch = "none";
bool gStarted = false;
bool gHooked = false;
bool gForced = false;              // `arc force` (tests)
arc::Side gForceSide = arc::Side::Left;
float gForceBend = 0.3f;

void SwitchSeeking(Steered& f, ue3::Object* projectile, bool on) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    std::optional<ue3::PropertyInfo> const info = OwnField(projectile, kSeekingField);
    if (!info) {
        if (!on) ++gNoSeekingField;
        return;
    }
    auto* const base = reinterpret_cast<std::uint8_t*>(projectile) + info->offset;
#if defined(MEVR_GAME_LE2)
    auto* const target = reinterpret_cast<ue3::Object**>(base);
    if (!on) {
        f.seekTarget = *target;
        *target = nullptr;
    } else {
        *target = f.seekTarget;
    }
    write_journal::Wrote("PowerArc.AcquiredTarget", target, sizeof(*target));
#else
    if (info->boolMask == 0) {
        return;
    }
    auto* const word = reinterpret_cast<std::uint32_t*>(base);
    if (!on) {
        f.seekWas = (*word & info->boolMask) != 0;
    }
    bool const value = on && f.seekWas;  // put back as it was (a cast at a place had it off)
    *word = value ? (*word | info->boolMask) : (*word & ~info->boolMask);
    write_journal::Wrote("PowerArc.bSeekingEnabled", word, sizeof(*word));
#endif
    f.seekingWas = on ? std::string() : std::string(kSeekingField);
#else
    (void)f, (void)projectile, (void)on;
#endif
}

void EndFlight(Steered& f, std::string const& why) {
    if (!f.active) return;
    f.result = why;
    gLastFlight = std::format("{} {} ({}): {}{}; {} ticks steered, nearest {:.2f} m from the target's chest", f.serial, f.power,
        arc::Name(f.arc.side), why, f.hit.empty() ? std::string() : "; " + f.hit, f.ticks, f.nearestM < 1e8 ? f.nearestM : -1.0);
    log::Info("power arc: flight {}", gLastFlight);
    f = {};
}

// A projectile the game just spawned (game thread, inside the spawn's call): the armed cast's if it starts near the player.
void NoteSpawned(ue3::Object* projectile) {
    if (projectile == nullptr || !gArmed.set) {
        return;
    }
    if (ArmedAgeS() > kTakeWithinS) {
        ++gNotTaken;
        log::Info("power arc: cast {} ({}): no projectile of the player's within {:.1f} s: not steered", gArmed.serial, gArmed.power, kTakeWithinS);
        gArmed = {};
        return;
    }
    ue3::Object* const pawn = player::Pawn(player::Controller());
    auto const at = player::Location(projectile);
    auto const me = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    if (!at || !me) {
        return;
    }
    double const metres = Distance(ToArc(*at), ToArc(*me)) / engine::kUnitsPerMeter;
    if (metres > kTakeWithinM) {
        return;  // another caster's
    }
    Steered* slot = nullptr;
    for (Steered& f : gFlights) {
        if (!f.active) {
            slot = &f;
            break;
        }
    }
    if (slot == nullptr) {
        slot = &gFlights[0];
        EndFlight(*slot, "its slot taken by a newer flight");
    }
    Steered& f = *slot;
    f = {};
    f.active = true;
    f.serial = gArmed.serial;
    f.power = gArmed.power;
    f.projectile = ue3::Kept(projectile);
    f.target = gArmed.target;
    f.endOffset = gArmed.endOffset;
    f.arc = gArmed.plan.arc;
    f.arc.start = ToArc(*at);  // the curve from where the game started it (the palm on ME2 once the bolt moved it; ME3's wrist)
    float const maxSpeed = gMaxSpeed.Read<float>(projectile).value_or(0.0f);
    float const speed = gSpeed.Read<float>(projectile).value_or(0.0f);
    f.speed = std::max<double>({maxSpeed, speed, 500.0});
    f.lastWorldS = WorldSeconds(projectile).value_or(-1.0);
    if (ue3::Object* const t = f.target.Live()) {
        f.physicsBefore = gPhysics.Read<std::uint8_t>(t).value_or(255);
    }
    SwitchSeeking(f, projectile, false);
    ++gTaken;
    log::Info("power arc: cast {} ({}): the game's projectile {} steered {} at {:.0f} units/s ({}; its seeking {})", f.serial, f.power,
        ClassNameOf(projectile), arc::Name(f.arc.side), f.speed, gArmed.plan.Describe(),
        f.seekingWas.empty() ? std::string("isn't a field of its class: left alone") : std::format("({}) off for the flight", f.seekingWas));
    gArmed = {};
}

void OnSpawnEvent(ue3::Object*, ue3::Function*, void* parms, void*) {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Object** const p = parms != nullptr ? gSpawnReturn.In<ue3::Object*>(parms) : nullptr;
    NoteSpawned(p != nullptr ? *p : nullptr);
#else
    (void)parms;
#endif
}
void OnSpawnCall(ue3::Object*, ue3::Function*, void* result) {
    NoteSpawned(result != nullptr ? *static_cast<ue3::Object**>(result) : nullptr);
}

void OnExplode(ue3::Object* context, ue3::Function*, void*) {
    for (Steered& f : gFlights) {
        if (!f.active || f.wentOffAt >= 0.0 || f.projectile.Raw() != context || f.projectile.Live() == nullptr) {
            continue;
        }
        f.wentOffAt = f.age;
        f.wentOffRealS = NowS();
        ++gWentOff;
        double fromTarget = -1.0;
        if (auto const at = player::Location(context)) {
            if (ue3::Object* const t = f.target.Live()) {
                if (auto const tl = player::Location(t)) {
                    arc::Vec const chest{tl->x + f.endOffset.x, tl->y + f.endOffset.y, tl->z + f.endOffset.z};
                    fromTarget = Distance(ToArc(*at), chest) / engine::kUnitsPerMeter;
                }
            }
        }
        if (fromTarget < 0.0) {
            if (auto const at = player::Location(context)) {
                fromTarget = Distance(ToArc(*at), f.arc.end) / engine::kUnitsPerMeter;  // a place: from the way's end
            }
        }
        bool const onTarget = fromTarget >= 0.0 && fromTarget < 1.2;
        gOnTarget += onTarget ? 1 : 0;
        // What the hit itself did (the tick before against right after the Explode's call: the squad's fire in between is
        // at most a frame's).
        if (ue3::Object* const t = f.target.Live(); t != nullptr && (f.health >= 0.0f || f.shields >= 0.0f)) {
            float const health = Vital(t, false);
            float const shields = Vital(t, true);
            f.hit = std::format("in the Explode's call its target's shields {:.0f} -> {:.0f}, health {:.0f} -> {:.0f}", f.shields, shields,
                f.health, health);
            log::Info("power arc: flight {} ({}): {}", f.serial, f.power, f.hit);
        }
        log::Info("power arc: flight {} ({}, {}): the projectile went off {:.2f} s after it was taken, {}", f.serial, f.power,
            arc::Name(f.arc.side), f.age,
            fromTarget < 0.0 ? std::string("(its target gone)")
                             : std::format("{:.2f} m from the {} ({})", fromTarget, f.target ? "target's chest" : "way's end",
                                   onTarget ? "on its target" : "short of it: what it hit was in the way"));
    }
}
void OnExplodeEvent(ue3::Object* context, ue3::Function* function, void*, void*) {
    OnExplode(context, function, nullptr);
}

void TickFlight(Steered& f) {
    ue3::Object* const p = f.projectile.Live();
    // After the hit: only the target's physics, a moment later (thrown or lifted: a body; else the power didn't take).
    if (f.wentOffAt >= 0.0) {
        if (NowS() - f.wentOffRealS >= kCheckAfterS) {
            ue3::Object* const t = f.target.Live();
            std::uint8_t const now = t != nullptr ? gPhysics.Read<std::uint8_t>(t).value_or(255) : 255;
            EndFlight(f, std::format("went off; the target's physics {} -> {} {:.1f} s later", static_cast<int>(f.physicsBefore),
                             static_cast<int>(now), kCheckAfterS));
        }
        return;
    }
    if (p == nullptr || gHidden.ReadBool(p).value_or(false)) {
        EndFlight(f, "the projectile is gone (hidden or freed) without an Explode seen");
        return;
    }
    if (ue3::Object* const t = f.target.Live()) {
        f.health = Vital(t, false);
        f.shields = Vital(t, true);
    }
    // The projectile's clock: the world's, times its own dilation (physics moves it by the same).
    std::optional<double> const world = WorldSeconds(p);
    double dt = 1.0 / 90.0;
    if (world && f.lastWorldS >= 0.0) {
        dt = std::clamp(*world - f.lastWorldS, 0.0, 0.1) * static_cast<double>(gDilation.Read<float>(p).value_or(1.0f));
    }
    if (world) f.lastWorldS = *world;
    if (dt <= 1e-5) {
        return;  // paused
    }
    f.age += dt;
    if (ue3::Object* const t = f.target.Live()) {
        if (auto const tl = player::Location(t)) {
            f.arc.end = {tl->x + f.endOffset.x, tl->y + f.endOffset.y, tl->z + f.endOffset.z};
        }
    }
    auto const at = player::Location(p);
    ue3::Vector* const velocity = gVelocity.In<ue3::Vector>(p);
    if (!at || velocity == nullptr) {
        EndFlight(f, "its place or velocity can't be read");
        return;
    }
    f.nearestM = std::min(f.nearestM, Distance(ToArc(*at), f.arc.end) / engine::kUnitsPerMeter);
    if (f.doneAt >= 0.0 && f.age - f.doneAt > kPastEndS) {
        if (!f.seekingWas.empty() && !f.seekRestored) {
            SwitchSeeking(f, p, true);
            f.seekRestored = true;
            ++gRestored;
        }
        EndFlight(f, std::format("past the arc's end {:.1f} s without going off: let go", kPastEndS));
        return;
    }
    if (f.doneAt >= 0.0 && !f.handedBack && f.age - f.doneAt > 0.03) {
        // Not gone off at the way's end: a target's flight gets the game's own seeking back (its arrival touches the target: ME3's
        // Timer, ME2's bExplodeNextFrame), a place's projectile its own Explode there (ME3's steered one hovered at the point).
        f.handedBack = true;
        if (f.target) {
            if (!f.seekingWas.empty() && !f.seekRestored) {
                SwitchSeeking(f, p, true);
                f.seekRestored = true;
                ++gRestored;
            }
            log::Info("power arc: flight {} ({}): at the way's end: the game's own seeking takes it in", f.serial, f.power);
        } else {
            ue3::Reflection& r = ue3::runtime::Get();
            ue3::Function* const explode = r.FindFunction(static_cast<ue3::Struct const*>(r.ClassOf(p)), "Explode");
            if (explode != nullptr) {
                arc::Vec const in = arc::TangentAt(f.arc, 1.0);
                ue3::Params parms(r, explode);
                parms.Set("HitLocation", ToGame(f.arc.end));
                parms.Set("HitNormal", ue3::Vector{static_cast<float>(-in.x), static_cast<float>(-in.y), static_cast<float>(-in.z)});
                ue3::runtime::Call(p, explode, parms);
                ++gExplodeCalls;
                log::Info("power arc: flight {} ({}): at the way's end (a place): its own {} called there", f.serial, f.power,
                    r.PathName(reinterpret_cast<ue3::Object const*>(explode)));
            }
        }
        return;
    }
    if (f.age > kLongestS) {
        if (!f.seekingWas.empty() && !f.seekRestored) {
            SwitchSeeking(f, p, true);
            ++gRestored;
        }
        EndFlight(f, "too long");
        return;
    }
    arc::Vec const v = arc::Steer(f.arc, f.flight, ToArc(*at), f.speed, dt);
    if (f.flight.done && f.doneAt < 0.0) {
        f.doneAt = f.age;
    }
    *velocity = ToGame(v);
    write_journal::Wrote("PowerArc.Velocity", velocity, sizeof(*velocity));
    ++f.ticks;
}

}  // namespace

std::string Plan::Describe() const {
    if (!found) {
        return std::format("no clear way ({} arcs, {} traces{}, {:.1f} ms): flown straight", tried, traces, gaveUp ? ", the budget spent" : "", ms);
    }
    if (!arc.curved()) {
        return std::format("straight ({} trace{}, {:.1f} ms)", traces, traces == 1 ? "" : "s", ms);
    }
    return std::format("round {} (bend {:.2f}{}; {} arcs, {} traces, {:.1f} ms)", arc::Name(arc.side), arc.bend, arc.late ? ", late" : "",
        tried, traces, ms);
}

namespace {
// A level-only line (no actors): where it meets the level, or nullopt.
std::optional<arc::Vec> LevelHit(ue3::Object* pawn, arc::Vec const& a, arc::Vec const& b) {
    ue3::Function* const fn = gTraceFn.Get();
    if (pawn == nullptr || fn == nullptr) return std::nullopt;
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("TraceEnd", ToGame(b));
    parms.Set("TraceStart", ToGame(a));
    parms.SetBool("bTraceActors", false);
    ue3::runtime::Call(pawn, fn, parms);
    if (parms.Return<ue3::Object*>().value_or(nullptr) == nullptr) return std::nullopt;
    return ToArc(parms.Get<ue3::Vector>("HitLocation").value_or(ue3::Vector{}));
}
}  // namespace

std::string FindBehindCover(ue3::Object* pawn, engine::UnrealVector const& from, double maxM) {
    double const upm = engine::kUnitsPerMeter;
    arc::Vec const a = ToArc(from);
    int blocked = 0, open = 0, searched = 0;
    struct Best {
        double bend = 1e9;
        double yaw = 0.0;
        double distanceM = 0.0;
        arc::Vec at;
        Plan plan;
        bool set = false;
    } best;
    // Points round the player every 15 degrees, 4 m out to maxM, at the bolt's height and 0.6 m lower (a crouched enemy): one whose
    // straight line meets the level, in open air (nothing within 0.4 m round it, a floor within 3 m below), with a way round.
    for (int step = 0; step < 24 && searched < 30; ++step) {
        double const yaw = step * 15.0;
        double const r = yaw * 3.14159265358979 / 180.0;
        arc::Vec const dir{std::cos(r), std::sin(r), 0.0};
        for (double m = 4.0; m <= maxM + 1e-6 && searched < 30; m += maxM > 16.0 ? 3.0 : 2.0) {
            for (double drop : {0.0, 60.0}) {
                // Chest height (1.2 m, or 0.6 m: crouched) over the ground there (traced down from 6 m above the bolt's height).
                arc::Vec const over{a.x + dir.x * m * upm, a.y + dir.y * m * upm, a.z + 600.0};
                auto const ground = LevelHit(pawn, over, {over.x, over.y, a.z - 1500.0});
                if (!ground) continue;
                arc::Vec const at{ground->x, ground->y, ground->z + 120.0 - drop};
                bool hidden = true;
                for (arc::Vec const off : {arc::Vec{0, 0, 0}, arc::Vec{0, 0, 50}, arc::Vec{0, 0, -50}, arc::Vec{-dir.y * 50, dir.x * 50, 0},
                         arc::Vec{dir.y * 50, -dir.x * 50, 0}}) {
                    arc::Vec const s0{a.x + off.x, a.y + off.y, a.z + off.z};
                    hidden = hidden && LevelHit(pawn, s0, at).has_value() && LevelHit(pawn, s0, {at.x, at.y, at.z + 40.0}).has_value();
                    if (!hidden) break;
                }
                if (!hidden) continue;
                ++blocked;
                if (LevelHit(pawn, at, {at.x, at.y, at.z + 60.0})) continue;  // under a ledge: no room to stand
                ++open;
                ++searched;
                Plan plan = Find(pawn, from, {at.x, at.y, at.z}, nullptr, {dir.x, dir.y, 0.0});
                if (plan.found && plan.arc.curved() && plan.arc.bend < best.bend) {
                    best.bend = plan.arc.bend;
                    best.yaw = yaw;
                    best.distanceM = m;
                    best.at = at;
                    best.plan = plan;
                    best.set = true;
                }
            }
        }
    }
    if (!best.set) {
        return std::format("power arc: find: {} points 4-{:.0f} m round the player hidden by the level, {} of them in open air, none with a way "
                           "round ({} searched)", blocked, maxM, open, searched);
    }
    return std::format("power arc: find: yaw {:.0f} deg, the point ({:.0f}, {:.0f}, {:.0f}) {:.1f} m out behind cover: {} ({} points hidden by "
                       "the level, {} in open air, {} searched)", best.yaw, best.at.x, best.at.y, best.at.z, best.distanceM, best.plan.Describe(),
        blocked, open, searched);
}

std::string Force(std::string const& side, float bend) {
    if (side == "off" || side.empty()) {
        gForced = false;
        return "power arc: no forced curve";
    }
    gForceSide = side == "right" ? arc::Side::Right : side == "over" ? arc::Side::Over : arc::Side::Left;
    gForceBend = std::clamp(bend, 0.05f, 1.0f);
    gForced = true;
    return std::format("power arc: every way planned is the curve {} (bend {:.2f}) where it is clear (tests)", arc::Name(gForceSide), gForceBend);
}

void Configure(arc::Settings const& settings) {
    gSettings = settings;
    gSettings.unitsPerMeter = engine::kUnitsPerMeter;
}

arc::Settings const& Current() {
    return gSettings;
}

Plan Find(ue3::Object* pawn, engine::UnrealVector const& from, engine::UnrealVector const& to, ue3::Object* target,
    engine::UnrealVector const& prefer) {
    Plan plan;
    ue3::Function* const fn = gTraceFn.Get();
    if (pawn == nullptr || fn == nullptr) {
        plan.arc.start = ToArc(from);
        plan.arc.end = ToArc(to);
        plan.arc.control = {(from.x + to.x) * 0.5, (from.y + to.y) * 0.5, (from.z + to.z) * 0.5};
        return plan;
    }
    auto const started = std::chrono::steady_clock::now();
    arc::Vec const end = ToArc(to);
    auto clear = [&](arc::Vec const& a, arc::Vec const& b) {
        ue3::Params parms(ue3::runtime::Get(), fn);
        parms.Set("TraceEnd", ToGame(b));
        parms.Set("TraceStart", ToGame(a));
        parms.SetBool("bTraceActors", true);
        parms.Set("Extent", ue3::Vector{static_cast<float>(kExtentUnits), static_cast<float>(kExtentUnits), static_cast<float>(kExtentUnits)});
        ue3::runtime::Call(pawn, fn, parms);
        ue3::Object* const hit = parms.Return<ue3::Object*>().value_or(nullptr);
        if (hit == nullptr || (target != nullptr && hit == target)) {
            return true;
        }
        // Meeting the level right at the way's end is the arrival (a place lies on a surface), not cover.
        auto const at = parms.Get<ue3::Vector>("HitLocation");
        return at.has_value() && Distance(ToArc(*at), end) <= 2.0 * kExtentUnits + 5.0;
    };
    arc::Search search;
    if (gForced) {
        arc::Arc forced;
        forced.start = ToArc(from);
        forced.end = ToArc(to);
        forced.side = gForceSide;
        forced.bend = gForceBend;
        forced.control = arc::ControlFor(forced.start, forced.end, {0.0, 0.0, 1.0}, gForceSide, gForceBend, false);
        bool ok = true;
        arc::Vec piece = forced.start;
        for (int i = 1; i <= gSettings.segments && ok; ++i) {
            arc::Vec const next = arc::PointAt(forced, static_cast<double>(i) / gSettings.segments);
            ok = clear(piece, next);
            ++search.traces;
            piece = next;
        }
        search.tried = 1;
        if (ok) {
            forced.clear = true;
            search.arc = forced;
        }
    }
    if (!search.arc) {
        search = arc::Find(ToArc(from), ToArc(to), {0.0, 0.0, 1.0}, gSettings, clear, ToArc(prefer));
    }
    plan.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    plan.traces = search.traces;
    plan.tried = search.tried;
    plan.gaveUp = search.gaveUp;
    if (search.arc) {
        plan.found = true;
        plan.arc = *search.arc;
    } else {
        plan.arc.start = ToArc(from);
        plan.arc.end = ToArc(to);
        plan.arc.control = {(from.x + to.x) * 0.5, (from.y + to.y) * 0.5, (from.z + to.z) * 0.5};
    }
    ++gPlans;
    gTraces += static_cast<std::uint64_t>(plan.traces);
    gGaveUp += plan.gaveUp ? 1 : 0;
    gWorstMs = std::max(gWorstMs, plan.ms);
    if (!plan.found) {
        ++gNoWay;
    } else if (plan.arc.curved()) {
        ++gCurved;
    } else {
        ++gStraight;
    }
    gLastPlan = std::format("{} to {} {:.1f} m away: {}", target != nullptr ? "a cast" : "a cast at a place", NameOf(target),
        Distance(ToArc(from), ToArc(to)) / engine::kUnitsPerMeter, plan.Describe());
    if (plan.arc.curved() || !plan.found) {
        log::Info("power arc: {}", gLastPlan);
    }
    return plan;
}

void Fly(Plan const& plan, ue3::Object* target, std::string const& power) {
    if (target != nullptr) {
        Watch* slot = &gWatches[0];
        for (Watch& w : gWatches) {
            if (!w.active) {
                slot = &w;
                break;
            }
        }
        *slot = {};
        slot->active = true;
        slot->target = ue3::Kept(target);
        slot->power = power;
        slot->way = plan.Describe();
        slot->before = gPhysics.Read<std::uint8_t>(target).value_or(255);
        slot->health = Vital(target, false);
        slot->shields = Vital(target, true);
        slot->atS = NowS();
        // On the game's clock (the fixtures pause the game for snapshots mid-flight: 1.2 s of real time came before the hit).
        slot->atWorldS = WorldSeconds(player::Pawn(player::Controller())).value_or(-1.0);
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (!plan.found || !plan.arc.curved() || !gHooked) {
        return;  // the game's own flight: straight, or its seeking onto a target it can see
    }
    gArmed = {};
    gArmed.set = true;
    gArmed.plan = plan;
    gArmed.target = ue3::Kept(target);
    gArmed.power = power;
    gArmed.atS = NowS();
    gArmed.atWorldS = WorldSeconds(player::Pawn(player::Controller())).value_or(-1.0);
    gArmed.serial = ++gSerial;
    if (target != nullptr) {
        if (auto const tl = player::Location(target)) {
            gArmed.endOffset = {plan.arc.end.x - tl->x, plan.arc.end.y - tl->y, plan.arc.end.z - tl->z};
        }
    }
    ++gArmedCount;
#else
    (void)plan, (void)target, (void)power;
#endif
}

bool TryStartup() {
    if (gStarted) {
        return true;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
    gStarted = true;
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    ue3::Function* const spawn = gSpawnFn.Get();
    ue3::Function* const explode = gExplodeFn.Get();
    if (spawn == nullptr) {
        log::Info("power arc: {} not found: the game's projectiles fly their own way (the bolt still draws the arc)", gSpawnFn.Path());
        return true;
    }
    engine::process_event::AddPostHandler(spawn, &OnSpawnEvent);
    engine::call_function::AddPostHandler(spawn, &OnSpawnCall);
    if (explode != nullptr) {
        engine::process_event::AddPostHandler(explode, &OnExplodeEvent);
        engine::call_function::AddPostHandler(explode, &OnExplode);
    }
    gHooked = true;
    log::Info("power arc: the player's projectiles can be steered round cover ({}, the hit at {}; [PowerWheel] arc = {})", gSpawnFn.Path(),
        explode != nullptr ? gExplodeFn.Path() : "its end", gSettings.on ? 1 : 0);
#else
    log::Info("power arc: ME1 flies nothing of the game's: the way round cover is the bolt's ([PowerWheel] arc = {})", gSettings.on ? 1 : 0);
#endif
    return true;
}

bool WatchesGame() {
    return gHooked && gSettings.on;
}

void Tick(double) {
    if (gArmed.set && ArmedAgeS() > kTakeWithinS) {
        ++gNotTaken;
        log::Info("power arc: cast {} ({}): no projectile of the player's within {:.1f} s: not steered", gArmed.serial, gArmed.power, kTakeWithinS);
        gArmed = {};
    }
    for (Steered& f : gFlights) {
        if (f.active) {
            TickFlight(f);
        }
    }
    std::optional<double> const worldNow = WorldSeconds(player::Pawn(player::Controller()));
    for (Watch& w : gWatches) {
        if (!w.active) {
            continue;
        }
        double const age = worldNow && w.atWorldS >= 0.0 ? *worldNow - w.atWorldS : NowS() - w.atS;
        if (age < 1.2 && NowS() - w.atS < 120.0) {
            continue;
        }
        ue3::Object* const t = w.target.Live();
        std::uint8_t const now = t != nullptr ? gPhysics.Read<std::uint8_t>(t).value_or(255) : 255;
        float const health = t != nullptr ? Vital(t, false) : -1.0f;
        float const shields = t != nullptr ? Vital(t, true) : -1.0f;
        bool const reacted = t == nullptr || now != w.before || (w.health >= 0.0f && health < w.health - 0.01f) ||
                             (w.shields >= 0.0f && shields < w.shields - 0.01f);
        ++gWatched;
        gMoved += reacted ? 1 : 0;
        gLastWatch = std::format("{} cast {}: its target {} physics {} -> {}{}{} 1.2 s later ({})", w.power, w.way, NameOf(t),
            static_cast<int>(w.before), static_cast<int>(now),
            w.health >= 0.0f ? std::format(", health {:.0f} -> {:.0f}", w.health, health) : std::string(),
            w.shields >= 0.0f ? std::format(", shields {:.0f} -> {:.0f}", w.shields, shields) : std::string(),
            t == nullptr ? "it's gone" : reacted ? "it reacted" : "no change");
        ++gWatchSerial;
        log::Info("power arc: {}", gLastWatch);
        w = {};
    }
}

std::string StatusJson() {
    std::string flights;
    for (Steered const& f : gFlights) {
        if (!f.active) continue;
        flights += std::format("{}{{\"serial\": {}, \"power\": \"{}\", \"side\": \"{}\", \"age\": {:.2f}, \"travelled\": {:.0f}, \"done\": {}, "
                               "\"wentOff\": {:.2f}, \"nearestM\": {:.2f}, \"seekingOff\": \"{}\"}}",
            flights.empty() ? "" : ", ", f.serial, f.power, arc::Name(f.arc.side), f.age, f.flight.travelled, f.flight.done ? "true" : "false",
            f.wentOffAt, f.nearestM < 1e8 ? f.nearestM : -1.0, f.seekingWas);
    }
    return std::format("{{\"on\": {}, \"over\": {}, \"maxBendM\": {:.1f}, \"hooked\": {}, \"plans\": {}, \"straight\": {}, \"curved\": {}, "
                       "\"noWay\": {}, \"traces\": {}, \"gaveUp\": {}, \"worstMs\": {:.2f}, \"armed\": {}, \"taken\": {}, \"notTaken\": {}, "
                       "\"wentOff\": {}, \"onTarget\": {}, \"seekingRestored\": {}, \"noSeekingField\": {}, \"watched\": {}, \"reacted\": {}, \"lastPlan\": \"{}\", "
                       "\"lastFlight\": \"{}\", \"seeks\": {}, \"lastSeek\": \"{}\", \"watchSerial\": {}, \"lastWatch\": \"{}\", \"flights\": [{}]}}",
        gSettings.on ? "true" : "false", gSettings.over ? "true" : "false", gSettings.maxBendM, gHooked ? "true" : "false", gPlans, gStraight,
        gCurved, gNoWay, gTraces, gGaveUp, gWorstMs, gArmedCount, gTaken, gNotTaken, gWentOff, gOnTarget, gRestored, gNoSeekingField,
        gWatched, gMoved, gLastPlan, gLastFlight, gSeeks, gLastSeek, gWatchSerial, gLastWatch, flights);
}

void NoteSeek(std::string const& line) {
    ++gSeeks;
    gLastSeek = line;
}

void LogStats() {
    static std::uint64_t loggedPlans = 0;
    if (gPlans == 0 || gPlans == loggedPlans) {
        return;
    }
    loggedPlans = gPlans;
    log::Info("power arc: {} ways planned ({} straight, {} round cover, {} with no clear way; {} traces, the slowest {:.1f} ms); {} "
              "projectiles steered of {} armed ({} never came), {} went off ({} on their target), {} given their seeking back; last: {}",
        gPlans, gStraight, gCurved, gNoWay, gTraces, gWorstMs, gTaken, gArmedCount, gNotTaken, gWentOff, gOnTarget, gRestored, gLastPlan);
}

void Shutdown() {
    for (Steered& f : gFlights) {
        if (f.active && f.wentOffAt < 0.0 && !f.seekingWas.empty()) {
            if (ue3::Object* const p = f.projectile.Live()) {
                SwitchSeeking(f, p, true);
            }
        }
        f = {};
    }
    gArmed = {};
    gWatches = {};
}

}  // namespace mevr::game::power_arc
