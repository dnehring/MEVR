// SPDX-License-Identifier: MIT
// The walk's guard and audit in first-person scenes, the engine side for the three games (game/ConversationWalk.hpp).
#include "game/ConversationWalk.hpp"

#include "core/Log.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace mevr::game::conversation_walk {
namespace {

ue3::FunctionRef gTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::FunctionRef gFastTrace{"Engine.Actor.FastTrace", ue3::kEveryGame};
ue3::FunctionRef gPointCheck{"Engine.Actor.PointCheckComponent", ue3::kEveryGame};
ue3::FieldRef gCollision{"Engine.Actor", "CollisionComponent", ue3::kEveryGame};
ue3::ClassRef gPawnClass{"Engine.Pawn", ue3::kEveryGame};
ue3::FieldRef gPawnCylinder{"Engine.Pawn", "CylinderComponent", ue3::kEveryGame};
ue3::FieldRef gCylinderRadius{"Engine.CylinderComponent", "CollisionRadius", ue3::kEveryGame};
ue3::FieldRef gCylinderHeight{"Engine.CylinderComponent", "CollisionHeight", ue3::kEveryGame};
ue3::ClassRef gTriggerClass{"Engine.Trigger", ue3::kEveryGame};
ue3::ClassRef gTriggerVolumeClass{"Engine.TriggerVolume", ue3::kEveryGame};
ue3::ClassRef gTouchClass{"Engine.SeqEvent_Touch", ue3::kEveryGame};
ue3::FieldRef gTouchOriginator{"Engine.SequenceEvent", "Originator", ue3::kEveryGame};
ue3::FieldRef gTouchEnabled{"Engine.SequenceEvent", "bEnabled", ue3::kEveryGame};
ue3::FieldRef gTouchCount{"Engine.SequenceEvent", "TriggerCount", ue3::kEveryGame};
ue3::FieldRef gTouchMax{"Engine.SequenceEvent", "MaxTriggerCount", ue3::kEveryGame};

Switches gSwitches;
bool gNoFloorLogged = false;  // (the floor trace found nothing under his place: logged once a launch)

ue3::Vector E(cw::Vec3 const& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

double Distance3(cw::Vec3 const& a, cw::Vec3 const& b) {
    double const dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

} // namespace

// The floor under a point: a trace straight down from 1 m above to 3 m below it, level geometry first, then (`actors`) actors too: a
// lift's or a shuttle's floor is an InterpActor, not level geometry (ME3's prologue elevator: "no floor under it" for every step,
// research/97 section 3).
std::optional<double> FloorZ(ue3::Object* tracer, cw::Vec3 const& at, bool actors, bool box) {
    ue3::Function* const fn = gTrace.Get();
    if (fn == nullptr || tracer == nullptr) return std::nullopt;
    constexpr float kBox = 4.0f;  // the box's half size (units): its hit is the box's centre, kBox over the floor
    for (int pass = 0; pass < 3; ++pass) {
        bool const withActors = pass >= 1;
        bool const withBox = pass == 2;
        if ((withActors && !actors) || (withBox && !box)) continue;
        ue3::Params p(ue3::runtime::Get(), fn);
        if (!p.Valid()) return std::nullopt;
        p.Set("TraceStart", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z + 100.0)});
        p.Set("TraceEnd", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z - 300.0)});
        p.SetBool("bTraceActors", withActors);
        if (withBox && !p.Set("Extent", ue3::Vector{kBox, kBox, kBox})) continue;
        if (!ue3::runtime::Call(tracer, fn, p) || p.Return<ue3::Object*>().value_or(nullptr) == nullptr) continue;
        if (auto const hit = p.Get<ue3::Vector>("HitLocation")) return withBox ? hit->z - kBox : hit->z;
    }
    return std::nullopt;
}

namespace {

// Level geometry alone on the line (Actor.FastTrace; true: clear, and when it can't be asked).
bool LevelLineClear(ue3::Object* tracer, cw::Vec3 const& from, cw::Vec3 const& to) {
    ue3::Function* const fn = gFastTrace.Get();
    if (tracer == nullptr || fn == nullptr) return true;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("TraceEnd", E(to)) || !p.Set("TraceStart", E(from))) return true;
    ue3::runtime::Call(tracer, fn, p);
    return p.ReturnBool().value_or(true);
}

// ---- The level's triggers near the circle ----------------------------------------------------------------------------------------
struct Trigger {
    ue3::Object* actor = nullptr;
    ue3::Object* component = nullptr;
    std::string name;
};
struct Gathered {
    bool valid = false;
    std::vector<Trigger> list;
    std::uint64_t ms = 0;
    std::uint32_t scene = 0;
    cw::Vec3 at;
    int mode = -1;
};
Gathered gGuard;   // the guard's (the trigger mode's)
Gathered gAudit;   // the audit's (the script's), when the guard's is another mode's
bool gLoggedAny = false;
std::uint32_t gLoggedScene = 0;

bool Overlaps(Trigger const& t, ue3::Vector const& at, ue3::Vector const& extent) {
    ue3::Function* const fn = gPointCheck.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("InComponent", t.component) || !p.Set("PointLocation", at) || !p.Set("PointExtent", extent)) return false;
    ue3::runtime::Call(t.actor, fn, p);
    return p.ReturnBool().value_or(false);
}

// The pawn's collision cylinder as a point check's extent.
ue3::Vector Extent(ue3::Object* pawn) {
    ue3::Object* const cylinder = pawn != nullptr ? gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    float const radius = cylinder != nullptr ? gCylinderRadius.Read<float>(cylinder).value_or(34.0f) : 34.0f;
    float const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder).value_or(90.0f) : 90.0f;
    return {radius, radius, half};
}

// The triggers and trigger volumes within `reach` of `anchor` (a box, 400 units up and down; the engine's own point check, a
// component not in the world answers no): all, or only those an armed touch event of the level's script names (an enabled
// Engine.SeqEvent_Touch with a touch left whose Originator it is: research/97 found 13% of ME3's placed triggers so, 2% of its
// streaming volumes). `all`: how many were placed there.
void Collect(std::vector<Trigger>& out, cw::Vec3 const& anchor, double reach, bool scriptOnly, unsigned& all) {
    out.clear();
    all = 0;
    if (gPointCheck.Get() == nullptr || gCollision.Get() == nullptr) return;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Vector const box{static_cast<float>(reach), static_cast<float>(reach), 400.0f};
    std::int32_t const n = r.ObjectCount();
    std::vector<ue3::Object*> listened;
    if (scriptOnly && gTouchClass.Get() != nullptr) {
        for (std::int32_t i = 0; i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || !ue3::IsA(o, gTouchClass) || r.NameText(o).rfind("Default__", 0) == 0) continue;
            if (!gTouchEnabled.ReadBool(o).value_or(false)) continue;
            std::int32_t const count = gTouchCount.Read<std::int32_t>(o).value_or(0);
            std::int32_t const most = gTouchMax.Read<std::int32_t>(o).value_or(0);
            if (most > 0 && count >= most) continue;  // used up: its touch fires nothing more
            if (ue3::Object* const t = gTouchOriginator.Read<ue3::Object*>(o).value_or(nullptr)) listened.push_back(t);
        }
    }
    ue3::Vector const at = E(anchor);
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !(ue3::IsA(o, gTriggerClass) || ue3::IsA(o, gTriggerVolumeClass)) ||
            r.NameText(o).rfind("Default__", 0) == 0) {
            continue;
        }
        ue3::Object* const component = gCollision.Read<ue3::Object*>(o).value_or(nullptr);
        if (component == nullptr || !r.IsAlive(component)) continue;
        Trigger t{o, component, r.NameText(o)};
        if (!Overlaps(t, at, box)) continue;
        ++all;
        if (scriptOnly && std::find(listened.begin(), listened.end(), o) == listened.end()) continue;
        out.push_back(std::move(t));
    }
}

bool Fresh(Gathered const& g, Step const& s, std::uint64_t now) {
    return g.valid && g.scene == s.scene && now - g.ms <= 5000 && Distance3(s.anchor, g.at) <= 300.0;
}

// The guard's triggers (the trigger mode's), gathered per scene at most every 5 s or when the circle moved 3 m.
std::vector<Trigger> const& GuardTriggers(Step const& s) {
    std::uint64_t const now = GetTickCount64();
    if (Fresh(gGuard, s, now) && gGuard.mode == s.triggerMode) return gGuard.list;
    bool const scriptOnly = s.triggerMode == 2;
    unsigned all = 0;
    Collect(gGuard.list, s.anchor, s.reachUnits, scriptOnly, all);
    gGuard.valid = true;
    gGuard.ms = now;
    gGuard.scene = s.scene;
    gGuard.at = s.anchor;
    gGuard.mode = s.triggerMode;
    if (!gLoggedAny || gLoggedScene != s.scene) {
        gLoggedAny = true;
        gLoggedScene = s.scene;
        std::string names;
        for (Trigger const& t : gGuard.list) names += (names.empty() ? "" : ", ") + t.name;
        log::Info("{} the walk's triggers: {} within the circle{} ({} placed there; worldMoveTriggers {}){}{}", s.log, gGuard.list.size(),
            scriptOnly ? " whose touch the level's script listens to" : "", all, s.triggerMode, names.empty() ? "" : ": ",
            names.size() > 600 ? names.substr(0, 600) + " ..." : names);
    }
    return gGuard.list;
}

// The audit's (the script's): the guard's list when it gathered the same for this scene and place, else its own.
std::vector<Trigger> const& AuditTriggers(Step const& s) {
    std::uint64_t const now = GetTickCount64();
    if (s.triggerMode == 2 && gGuard.mode == 2 && Fresh(gGuard, s, now)) return gGuard.list;
    if (!Fresh(gAudit, s, now)) {
        unsigned all = 0;
        Collect(gAudit.list, s.anchor, s.reachUnits, true, all);
        gAudit.valid = true;
        gAudit.ms = now;
        gAudit.scene = s.scene;
        gAudit.at = s.anchor;
        gAudit.mode = 2;
    }
    return gAudit.list;
}

// What the rules ask of the level, answered by the engine's traces from Shepard's pawn.
class EngineWorld final : public cw::WalkWorld {
public:
    explicit EngineWorld(Step const& step) : step_(step) {}
    std::optional<double> FloorZ(cw::Vec3 const& at, bool actors) override {
        return conversation_walk::FloorZ(step_.tracer, at, actors);
    }
    cw::WalkBlocker BlockerOnLine(cw::Vec3 const& from, cw::Vec3 const& to) override {
        Blocker const b = BlockerBetween(step_.tracer, E(from), E(to));
        return {b.name, b.units};
    }
    bool LevelLineClear(cw::Vec3 const& from, cw::Vec3 const& to) override {
        return conversation_walk::LevelLineClear(step_.tracer, from, to);
    }
    std::optional<cw::WalkTriggerEdge> TriggerEdge(cw::Vec3 const& from, cw::Vec3 const& to, bool scriptOnly) override {
        std::vector<Trigger> const& list = scriptOnly ? AuditTriggers(step_) : GuardTriggers(step_);
        if (list.empty()) return std::nullopt;
        ue3::Vector const extent = Extent(step_.tracer);
        ue3::Vector const a = E(from), b = E(to);
        for (Trigger const& t : list) {
            if (!ue3::runtime::IsAlive(t.actor) || !ue3::runtime::IsAlive(t.component)) continue;
            bool const before = Overlaps(t, a, extent);
            bool const after = Overlaps(t, b, extent);
            if (before != after) return cw::WalkTriggerEdge{t.name, after};
        }
        return std::nullopt;
    }

private:
    Step const& step_;
};

cw::AuditNotes Notes(Step const& step) {
    Switches const& t = gSwitches;
    cw::AuditNotes n;
    n.guard = !t.guard ? "off" : !t.walls ? "on, its walls off" : !t.doors ? "on, its doors off" : "on";
    n.guardOn = t.guard;
    n.floorOn = t.floor;
    n.aheadOn = t.ahead;
    n.triggerMode = step.triggerMode;
    return n;
}

void Report(std::vector<cw::AuditTrip> const& trips, Trip const& trip) {
    if (!trip) return;
    for (cw::AuditTrip const& t : trips) trip(t.rule, t.detail);
}

char const* OnOff(bool on) {
    return on ? "true" : "false";
}

} // namespace

Switches& Test() {
    return gSwitches;
}

int TriggerMode(int settingMode) {
    return gSwitches.triggers.value_or(settingMode);
}

Blocker BlockerBetween(ue3::Object* tracer, ue3::Vector const& from, ue3::Vector const& to, std::optional<ue3::Vector> extent) {
    Blocker out;
    ue3::Function* const fn = gTrace.Get();
    double const dx0 = static_cast<double>(to.x) - from.x, dy0 = static_cast<double>(to.y) - from.y, dz0 = static_cast<double>(to.z) - from.z;
    if (tracer == nullptr || fn == nullptr || !(std::sqrt(dx0 * dx0 + dy0 * dy0 + dz0 * dz0) > 1.0)) return out;
    ue3::Vector start = from;
    for (int pass = 0; pass < 4; ++pass) {
        ue3::Params p(ue3::runtime::Get(), fn);
        if (!p.Valid() || !p.Set("TraceStart", start) || !p.Set("TraceEnd", to)) return out;
        p.SetBool("bTraceActors", true);
        if (extent && !p.Set("Extent", *extent)) return out;
        if (!ue3::runtime::Call(tracer, fn, p)) return out;
        ue3::Object* const actor = p.Return<ue3::Object*>().value_or(nullptr);
        std::optional<ue3::Vector> const hit = p.Get<ue3::Vector>("HitLocation");
        if (actor == nullptr || !hit) return out;
        if (ue3::IsA(actor, gPawnClass)) {
            // A person: on past them (2 units beyond where the line met them).
            double const dx = to.x - hit->x, dy = to.y - hit->y, dz = to.z - hit->z;
            double const left = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (left < 4.0) return out;
            start = {static_cast<float>(hit->x + dx / left * 2.0), static_cast<float>(hit->y + dy / left * 2.0),
                static_cast<float>(hit->z + dz / left * 2.0)};
            continue;
        }
        out.name = ue3::runtime::Get().NameText(actor);
        double const hx = static_cast<double>(hit->x) - from.x, hy = static_cast<double>(hit->y) - from.y, hz = static_cast<double>(hit->z) - from.z;
        out.units = std::sqrt(hx * hx + hy * hy + hz * hz);
        return out;
    }
    return out;
}

std::optional<std::string> GuardedEdgeOnWay(Step const& step, cw::Vec3 const& from, cw::Vec3 const& to) {
    if (!gSwitches.guard || !step.movesPawn || step.triggerMode == 0 || step.tracer == nullptr) return std::nullopt;
    double const length = Distance3(from, to);
    cw::Vec3 const middle{(from.x + to.x) * 0.5, (from.y + to.y) * 0.5, (from.z + to.z) * 0.5};
    std::vector<Trigger> list;
    unsigned all = 0;
    Collect(list, middle, length * 0.5 + 300.0, step.triggerMode == 2, all);
    if (list.empty()) return std::nullopt;
    ue3::Vector const extent = Extent(step.tracer);
    int const samples = std::max(1, static_cast<int>(std::ceil(length / 50.0)));
    for (Trigger const& t : list) {
        if (!ue3::runtime::IsAlive(t.actor) || !ue3::runtime::IsAlive(t.component)) continue;
        bool inside = Overlaps(t, E(from), extent);
        for (int i = 1; i <= samples; ++i) {
            double const f = static_cast<double>(i) / samples;
            cw::Vec3 const p{from.x + (to.x - from.x) * f, from.y + (to.y - from.y) * f, from.z + (to.z - from.z) * f};
            if (Overlaps(t, E(p), extent) != inside) return t.name;
        }
    }
    return std::nullopt;
}

cw::GuardVerdict GuardStep(Step const& step, cw::Vec3 const& from, cw::Vec3& to) {
    Switches const& t = gSwitches;
    if (!t.guard) return {};
    cw::GuardRules rules;
    rules.floor = t.floor;
    rules.walls = t.walls;
    rules.doors = t.doors;
    rules.dropAhead = t.ahead;
    if (!t.stepUp) rules.stepUpUnits = rules.ledgeUnits;
    rules.triggers = step.movesPawn && step.triggerMode != 0;
    if (step.before) {
        rules.floorActors = false;
        rules.noFloorKeepsHeight = false;
        rules.doors = false;
        rules.dropAhead = false;
    }
    EngineWorld world(step);
    cw::GuardVerdict const verdict = cw::GuardStep(world, rules, from, to, step.eyeOffset);
    if (verdict.noFloorHere && !gNoFloorLogged) {
        gNoFloorLogged = true;
        log::Info("{} the walk's floor trace finds no floor under Shepard's place here: steps keep their height (the walls still judge them)",
            step.log);
    }
    return verdict;
}

void AuditStep(cw::WalkStats& w, Step const& step, cw::Vec3 const& from, cw::Vec3 const& to, double atS, Trip const& trip) {
    EngineWorld world(step);
    std::vector<cw::AuditTrip> trips;
    cw::AuditWalkStep(w.audit, world, from, to, step.eyeOffset, step.movesPawn, GetTickCount64(), atS, Notes(step), trips);
    Report(trips, trip);
}

void AuditStop(cw::WalkStats& w, Step const& step, double atS, Trip const& trip) {
    cw::WalkAudit const& a = w.audit;
    if (!a.have || a.units < 2.0) return;  // (cw::AuditWalkStop's own test, before the world is built)
    EngineWorld world(step);
    std::vector<cw::AuditTrip> trips;
    cw::AuditWalkStop(w.audit, world, step.eyeOffset, step.movesPawn, GetTickCount64(), atS, Notes(step), trips);
    Report(trips, trip);
}

void NoteRefused(cw::WalkStats& w, cw::GuardVerdict const& verdict, double dt, std::string_view who) {
    if (!verdict.refused) return;
    int const i = static_cast<int>(*verdict.refused);
    w.refusedS[i] += dt;
    if (w.refusals[i]++ == 0) {
        log::Info("{} the walk stops: {}{} (the walk's guard)", who, cw::Name(*verdict.refused),
            verdict.which.empty() ? std::string() : ": " + verdict.which);
    }
    if (*verdict.refused == cw::WalkRefusal::Trigger && w.trigger.empty()) w.trigger = verdict.which;
}

void NoteHeld(cw::WalkStats& w, cw::WalkHold hold, double dt, std::string_view who) {
    int const i = static_cast<int>(hold);
    if (i <= 0 || i >= 7) return;
    w.holdS[i] += dt;
    if (!w.logged[i]) {
        w.logged[i] = true;
        log::Info("{} the stick is pushed and doesn't walk: {}", who, cw::Name(hold));
    }
}

std::string GuardText() {
    Switches const& t = gSwitches;
    if (!t.guard) return "off";
    if (t.floor && t.walls && t.doors && t.ahead && t.stepUp) return "on";
    return std::format("on, but {}{}{}{}{}off", t.floor ? "" : "the floor ", t.walls ? "" : "the walls ", t.doors ? "" : "the doors ",
        t.ahead ? "" : "the drop ahead ", t.stepUp ? "" : "the step up ");
}

std::string GuardJson(int triggerMode) {
    Switches const& t = gSwitches;
    return std::format("\"guard\": {}, \"guardChecks\": {{\"floor\": {}, \"walls\": {}, \"doors\": {}, \"ahead\": {}, \"stepUp\": {}, "
                       "\"triggers\": {}}}",
        OnOff(t.guard), OnOff(t.floor), OnOff(t.walls), OnOff(t.doors), OnOff(t.ahead), OnOff(t.stepUp), triggerMode);
}

std::string WalkJson(cw::WalkStats const& w, std::optional<bool> ruleOn, int triggerMode, std::string const& circle, double followedUnits) {
    // (`guardChecks`: the guard's checks a test switch left on; `audit`: the walk audit's verdicts, lane RULES1.)
    return std::format("{{{}{}, \"heldS\": {:.2f}, \"wheelUpS\": {:.2f}, \"stickS\": {:.2f}, \"walkedS\": {:.2f}, \"walkedM\": {:.2f}, "
                       "\"wheelUpWalkedM\": {:.2f}, \"held\": {{{}}}, \"circle\": {}, \"followedM\": {:.2f}, \"audit\": {}}}",
        ruleOn ? std::format("\"rule\": {}, ", OnOff(*ruleOn)) : std::string(), GuardJson(triggerMode), w.heldS, w.wheelUpS, w.stickS, w.walkedS,
        w.walkedUnits / 100.0, w.wheelUpWalkedUnits / 100.0, cw::HeldJson(w), circle, followedUnits / 100.0, cw::WalkAuditJson(w.audit));
}

std::optional<std::string> Console(std::string_view verb, std::string_view value, std::string_view prefix, int settingMode) {
    Switches& t = gSwitches;
    if (verb == "walktriggers") {
        if (value == "all") t.triggers = 1;
        else if (value == "script") t.triggers = 2;
        else if (value == "off") t.triggers = 0;
        else if (value == "auto") t.triggers.reset();
        ForgetTriggers();
        int const mode = TriggerMode(settingMode);
        return std::format("{} the walk's triggers: {} ({})", prefix, mode == 0 ? "none" : mode == 2 ? "only those the level's script listens to"
            : "every trigger and volume (ME1's before)", t.triggers ? "mevr convo walktriggers" : "[Cinematics] worldMoveTriggers");
    }
    if (verb == "walkguard") {
        if (value == "on" || value == "off") t.guard = value == "on";
        // `walkguard doors on|off` (research/96 section 4): the walls' line counts a closed door (an actor) or level geometry only.
        if (value == "doors on" || value == "doors off") t.doors = value == "doors on";
        // `walkguard floor|walls on|off` (lane RULES1): one of the guard's checks off, the broken runs of the walk audit's rules.
        if (value == "floor on" || value == "floor off") t.floor = value == "floor on";
        if (value == "walls on" || value == "walls off") t.walls = value == "walls on";
        // `walkguard ahead on|off` (lane WALK2): the drop just ahead (the ledge fix) off, the guard before it (walk-eyes-over-drop).
        if (value == "ahead on" || value == "ahead off") t.ahead = value == "ahead on";
        // `walkguard stepup on|off` (lane HEIGHT2): a rise past 35 units (furniture) refused, or judged as a drop (60) as before.
        if (value == "stepup on" || value == "stepup off") t.stepUp = value == "stepup on";
        return std::format("{} the walk's guard {} (floor {}, walls {}, the drop just ahead {}, the step up {}, triggers {})", prefix,
            t.guard ? "on" : "off", t.floor ? "judged" : "not judged (walkguard floor off)",
            !t.walls ? "not judged (walkguard walls off)" : t.doors ? "and closed doors" : "of level geometry only (walkguard doors off)",
            t.ahead ? "judged" : "not judged (walkguard ahead off)", t.stepUp ? "35 units" : "60 units (walkguard stepup off)",
            TriggerMode(settingMode) == 0 ? "free" : "kept");
    }
    return std::nullopt;
}

void ForgetTriggers() {
    gGuard.valid = false;
    gAudit.valid = false;
}

} // namespace mevr::game::conversation_walk
