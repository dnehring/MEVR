// SPDX-License-Identifier: MIT
// Offline tests for the walk's guard and audit, one for the three games (core/vr/WalkGuard, lane WALK2): what a step may do against
// a synthetic level (floors, walls, doors, triggers), the ledge fix (a drop just ahead of the step and of the drawn eyes), and the
// equivalence with the two copies it replaced (game/SequelWalk.inc's GuardStep and JudgeWalkStretch for ME2 and ME3,
// game/ConversationWalkLe1.inc's and ME1's walk before the rule), transcribed below as they stood on main 55fddafa and fed the same
// random steps.

#include "core/vr/WalkGuard.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/WalkGuardTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Near(double a, double b) { return std::abs(a - b) < 1e-6; }

namespace cw = mevr::vr::conversation_world;

// ---- A synthetic level -------------------------------------------------------------------------------------------------------
struct Box {
    double x0, y0, x1, y1;
    double z;            // the floor's top
    bool actor = false;  // found only by a trace that takes actors (a lift's floor)
    bool Contains(double x, double y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};
struct Wall {
    double ax, ay, bx, by;
    std::string name;
    bool actor = false;  // a closed door: only a line that takes actors sees it
};
struct TriggerBox {
    double x0, y0, x1, y1;
    std::string name;
    bool listened = false;  // the level's script listens to its touch
    bool Contains(cw::Vec3 const& p) const { return p.x >= x0 && p.x < x1 && p.y >= y0 && p.y < y1; }
};

// The flat crossing of two segments: the fraction along the first, or nullopt.
std::optional<double> Cross(double ax, double ay, double bx, double by, double cx, double cy, double dx, double dy) {
    double const rx = bx - ax, ry = by - ay, sx = dx - cx, sy = dy - cy;
    double const den = rx * sy - ry * sx;
    if (std::abs(den) < 1e-12) return std::nullopt;
    double const t = ((cx - ax) * sy - (cy - ay) * sx) / den;
    double const u = ((cx - ax) * ry - (cy - ay) * rx) / den;
    if (t < 0.0 || t > 1.0 || u < 0.0 || u > 1.0) return std::nullopt;
    return t;
}

class FakeWorld final : public cw::WalkWorld {
public:
    std::vector<Box> floors;
    std::vector<Wall> walls;
    std::vector<TriggerBox> triggers;
    int mode = 2;  // the guard's trigger list: 1 every trigger, 2 the script's
    int floorCalls = 0;

    std::optional<double> FloorZ(cw::Vec3 const& at, bool actors) override {
        ++floorCalls;
        // A trace straight down from 100 units above to 300 below: the highest top in that span (level geometry first, then actors).
        for (bool const withActors : {false, true}) {
            if (withActors && !actors) break;
            std::optional<double> best;
            for (Box const& b : floors) {
                if (b.actor != withActors || !b.Contains(at.x, at.y) || b.z > at.z + 100.0 || b.z < at.z - 300.0) continue;
                if (!best || b.z > *best) best = b.z;
            }
            if (best) return best;
        }
        return std::nullopt;
    }
    cw::WalkBlocker BlockerOnLine(cw::Vec3 const& from, cw::Vec3 const& to) override {
        cw::WalkBlocker out;
        double bestT = 2.0;
        for (Wall const& w : walls) {
            if (auto const t = Cross(from.x, from.y, to.x, to.y, w.ax, w.ay, w.bx, w.by); t && *t < bestT) {
                bestT = *t;
                out.name = w.name;
                out.units = *t * std::sqrt((to.x - from.x) * (to.x - from.x) + (to.y - from.y) * (to.y - from.y) + (to.z - from.z) * (to.z - from.z));
            }
        }
        return out;
    }
    bool LevelLineClear(cw::Vec3 const& from, cw::Vec3 const& to) override {
        for (Wall const& w : walls) {
            if (!w.actor && Cross(from.x, from.y, to.x, to.y, w.ax, w.ay, w.bx, w.by)) return false;
        }
        return true;
    }
    std::optional<cw::WalkTriggerEdge> TriggerEdge(cw::Vec3 const& from, cw::Vec3 const& to, bool scriptOnly) override {
        for (TriggerBox const& t : triggers) {
            if ((scriptOnly || mode == 2) && !t.listened) continue;
            bool const before = t.Contains(from), after = t.Contains(to);
            if (before != after) return cw::WalkTriggerEdge{t.name, after};
        }
        return std::nullopt;
    }
};

// ---- The two copies as they stood on main 55fddafa (the engine calls replaced by the same world's answers) ---------------------
constexpr int kNoFloor = 0, kLedge = 1, kWall = 2, kTrigger = 3;

struct OldSwitches {
    bool floor = true, walls = true, doors = true;
};

// game/SequelWalk.inc GuardStep (called with the guard on). The floor is WalkFloorZ's (level geometry, then actors).
std::optional<int> OldSequelGuard(FakeWorld& w, OldSwitches const& s, cw::Vec3 const& from, cw::Vec3& to, bool triggers, int mode,
    std::string& which) {
    auto const floorHere = s.floor ? w.FloorZ(from, true) : std::nullopt;
    auto const floorThere = s.floor ? w.FloorZ(to, true) : std::nullopt;
    if (floorHere && !floorThere) {
        which = "under the step";
        return kNoFloor;
    }
    if (floorHere && floorThere) {
        if (std::abs(*floorThere - *floorHere) > 60.0) return kLedge;
        to.z = from.z + (*floorThere - *floorHere);
    }
    if (!s.walls) {
    } else if (s.doors) {
        double const dx = to.x - from.x, dy = to.y - from.y;
        double const len = std::hypot(dx, dy);
        cw::Vec3 const ahead = len > 0.01 ? cw::Vec3{to.x + dx / len * 35.0, to.y + dy / len * 35.0, to.z} : to;
        if (cw::WalkBlocker const b = w.BlockerOnLine(from, ahead); !b.name.empty()) {
            which = b.name;
            return kWall;
        }
    } else if (!w.LevelLineClear(from, to)) {
        return kWall;
    }
    if (!triggers || mode == 0) return std::nullopt;
    if (auto const edge = w.TriggerEdge(from, to, false)) {
        which = edge->name;
        return kTrigger;
    }
    return std::nullopt;
}

// game/ConversationWalkLe1.inc GuardStep (the rule, the guard on): the same checks in ME1's words (ahead = to + d * (35 / len)).
std::optional<int> OldMe1Guard(FakeWorld& w, OldSwitches const& s, cw::Vec3 const& from, cw::Vec3& to, bool triggers, int mode,
    std::string& which) {
    auto const floorHere = s.floor ? w.FloorZ(from, true) : std::nullopt;
    auto const floorThere = s.floor ? w.FloorZ(to, true) : std::nullopt;
    if (floorHere && !floorThere) {
        which = "under the step";
        return kNoFloor;
    }
    if (floorHere && floorThere) {
        if (std::abs(*floorThere - *floorHere) > 60.0) return kLedge;
        to.z = from.z + (*floorThere - *floorHere);
    }
    if (s.walls && s.doors) {
        cw::Vec3 const d{to.x - from.x, to.y - from.y, 0.0};
        double const len = std::hypot(d.x, d.y);
        cw::Vec3 const ahead = len > 0.01 ? cw::Vec3{to.x + d.x * (35.0 / len), to.y + d.y * (35.0 / len), to.z + d.z * (35.0 / len)} : to;
        if (cw::WalkBlocker const b = w.BlockerOnLine(from, ahead); !b.name.empty()) {
            which = b.name;
            return kWall;
        }
    } else if (s.walls && !w.LevelLineClear(from, to)) {
        return kWall;
    }
    if (triggers && mode != 0) {
        if (auto const edge = w.TriggerEdge(from, to, false)) {
            which = edge->name;
            return kTrigger;
        }
    }
    return std::nullopt;
}

// ME1's MovePlayer before the rule (`walkrule old`): FloorZ of level geometry, no floor anywhere refused, FastTrace, every trigger
// (worldMoveTriggers) for a step of his pawn. Returns refused, and whether by a trigger.
std::optional<bool> OldMe1Before(FakeWorld& w, cw::Vec3 const& from, cw::Vec3& to, bool triggers) {
    auto const floorHere = w.FloorZ(from, false);
    auto const floorThere = w.FloorZ(to, false);
    if (!floorHere || !floorThere || std::abs(*floorThere - *floorHere) > 60.0) return false;
    to.z = from.z + (*floorThere - *floorHere);
    if (!w.LevelLineClear(from, to)) return false;
    if (triggers && w.TriggerEdge(from, to, false)) return true;
    return std::nullopt;
}

// game/SequelWalk.inc JudgeWalkStretch (ME1's the same, in its words): the counts and the trips.
void OldJudgeStretch(cw::WalkAudit& a, FakeWorld& w, cw::Vec3 const& from, cw::Vec3 const& to, bool movesPawn, double atS,
    std::vector<cw::AuditTrip>& trips) {
    auto const flat = [](cw::Vec3 const& v) { return std::format("({:.0f}, {:.0f}, {:.0f})", v.x, v.y, v.z); };
    ++a.stretches;
    a.auditedUnits += std::hypot(to.x - from.x, to.y - from.y);
    if (cw::WalkBlocker const b = w.BlockerOnLine(from, to); !b.name.empty() && a.wall++ == 0) {
        a.wallBy = b.name;
        a.wallAtS = atS;
        trips.push_back({"walk-through-wall", std::format("the walk passed {} {:.2f} m along a stretch {} -> {} (the guard {})", b.name,
            b.units / 100.0, flat(from), flat(to), "on")});
    }
    if (auto const here = w.FloorZ(from, true)) {
        auto const there = w.FloorZ(to, true);
        double const rise = there ? *there - *here : -300.0;
        if (std::abs(rise) > 60.0) {
            a.ledgeUnits = std::max(a.ledgeUnits, std::abs(rise));
            if (a.ledge++ == 0) {
                a.ledgeAtS = atS;
                trips.push_back({"walk-off-ledge", std::format("the floor {} along a stretch {} -> {} (the guard {}, its floor {})",
                    there ? std::format("{} {:.2f} m", rise > 0.0 ? "rose" : "dropped", std::abs(rise) / 100.0) : std::string("ended (none 3 m below)"),
                    flat(from), flat(to), "on", "on")});
            }
        }
    }
    if (!movesPawn) return;
    if (auto const edge = w.TriggerEdge(from, to, true); edge && a.trigger++ == 0) {
        a.triggerBy = edge->name;
        a.triggerAtS = atS;
        trips.push_back({"walk-across-trigger", std::format("the walk {} {}, whose touch the level's script listens to, along a stretch {} -> {} "
            "(the guard {}, triggers {})", edge->enters ? "stepped into" : "stepped out of", edge->name, flat(from), flat(to), "on", "the script's")});
    }
}

// ---- Random levels and steps --------------------------------------------------------------------------------------------------
struct Random {
    std::uint64_t s = 0x9E3779B97F4A7C15ull;
    double Unit() {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<double>((s >> 11) & ((1ull << 53) - 1)) / static_cast<double>(1ull << 53);
    }
    double Range(double a, double b) { return a + (b - a) * Unit(); }
    int Int(int n) { return static_cast<int>(Unit() * n) % n; }
};

// A level of 60-unit tiles: mostly floor at 0, some steps, raised floors, drops, holes, a lift's floor; walls and doors; triggers.
FakeWorld RandomLevel(Random& r) {
    FakeWorld w;
    for (int ix = -6; ix < 6; ++ix) {
        for (int iy = -6; iy < 6; ++iy) {
            double const x0 = ix * 60.0, y0 = iy * 60.0;
            int const kind = r.Int(12);
            if (kind == 11) continue;  // a hole: no floor
            double const z = kind < 5 ? 0.0 : kind == 5 ? 20.0 : kind == 6 ? 45.0 : kind == 7 ? 70.0 : kind == 8 ? -50.0 : kind == 9 ? -150.0 : -10.0;
            w.floors.push_back({x0, y0, x0 + 60.0, y0 + 60.0, z, kind == 10});
        }
    }
    for (int i = 0; i < 6; ++i) {
        double const ax = r.Range(-300.0, 300.0), ay = r.Range(-300.0, 300.0);
        double const a = r.Range(0.0, 6.283);
        double const len = r.Range(30.0, 200.0);
        w.walls.push_back({ax, ay, ax + std::cos(a) * len, ay + std::sin(a) * len, std::format("Wall_{}", i), r.Int(2) == 0});
    }
    for (int i = 0; i < 4; ++i) {
        double const x0 = r.Range(-300.0, 250.0), y0 = r.Range(-300.0, 250.0);
        w.triggers.push_back({x0, y0, x0 + r.Range(20.0, 150.0), y0 + r.Range(20.0, 150.0), std::format("Trigger_{}", i), r.Int(2) == 0});
    }
    w.mode = 1 + r.Int(2);
    return w;
}

cw::Vec3 RandomPlace(Random& r, FakeWorld& w) {
    cw::Vec3 p{r.Range(-280.0, 280.0), r.Range(-280.0, 280.0), 90.0};
    if (auto const f = w.FloorZ({p.x, p.y, 200.0}, true)) p.z = *f + 90.0;
    return p;
}

cw::Vec3 StepFrom(Random& r, cw::Vec3 const& from) {
    double const a = r.Range(0.0, 6.283);
    double const len = r.Range(1.0, 12.0);
    return {from.x + std::cos(a) * len, from.y + std::sin(a) * len, from.z};
}

std::optional<cw::Vec3> RandomEyes(Random& r) {
    switch (r.Int(4)) {
    case 0: return std::nullopt;
    case 1: return cw::Vec3{0.0, 0.0, 0.0};
    case 2: {
        double const a = r.Range(0.0, 6.283);
        return cw::Vec3{std::cos(a) * 43.0, std::sin(a) * 43.0, 0.0};  // ME1's: 0.43 m from the pawn
    }
    default: {
        double const a = r.Range(0.0, 6.283), d = r.Range(0.0, 120.0);
        return cw::Vec3{std::cos(a) * d, std::sin(a) * d, 0.0};
    }
    }
}

// ---- Equivalence -----------------------------------------------------------------------------------------------------------------
void TestGuardEquivalence() {
    Random r;
    int compared = 0, refusedOld = 0, aheadRefused = 0, mismatches = 0;
    for (int level = 0; level < 200; ++level) {
        FakeWorld w = RandomLevel(r);
        for (int i = 0; i < 200; ++i) {
            cw::Vec3 const from = RandomPlace(r, w);
            cw::Vec3 const target = StepFrom(r, from);
            OldSwitches s;
            s.floor = r.Int(8) != 0;
            s.walls = r.Int(8) != 0;
            s.doors = r.Int(4) != 0;
            bool const triggers = r.Int(3) != 0;
            int const mode = r.Int(4) == 0 ? 0 : w.mode;
            std::optional<cw::Vec3> const eyes = RandomEyes(r);
            cw::GuardRules rules;
            rules.floor = s.floor;
            rules.walls = s.walls;
            rules.doors = s.doors;
            rules.triggers = triggers && mode != 0;
            rules.stepUpUnits = 60.0;  // (the old copies' rule: a rise judged as a drop; TestStepUp has the step-up rule)
            // The sequels' and ME1's rule with the drop ahead off: the same verdict, reason, name and height as each copy.
            cw::Vec3 toOldSequel = target, toOldMe1 = target, toNew = target;
            std::string whichSequel, whichMe1;
            auto const oldSequel = OldSequelGuard(w, s, from, toOldSequel, triggers, mode, whichSequel);
            auto const oldMe1 = OldMe1Guard(w, s, from, toOldMe1, triggers, mode, whichMe1);
            rules.dropAhead = false;
            cw::GuardVerdict const v = cw::GuardStep(w, rules, from, toNew, eyes);
            ++compared;
            bool const sameSequel = oldSequel.has_value() == v.refused.has_value() &&
                                    (!oldSequel || (*oldSequel == static_cast<int>(*v.refused) && whichSequel == v.which)) &&
                                    (oldSequel || std::abs(toOldSequel.z - toNew.z) < 1e-9);
            bool const sameMe1 = oldMe1 == oldSequel && whichMe1 == whichSequel && std::abs(toOldMe1.z - toOldSequel.z) < 1e-9;
            if (!sameSequel || !sameMe1) ++mismatches;
            // The drop ahead on: what either copy refused, refused the same; what they let through walks, or is a drop ahead.
            cw::Vec3 toAhead = target;
            rules.dropAhead = true;
            cw::GuardVerdict const va = cw::GuardStep(w, rules, from, toAhead, eyes);
            if (oldSequel) {
                ++refusedOld;
                if (!va.refused || static_cast<int>(*va.refused) != *oldSequel || va.which != whichSequel) ++mismatches;
            } else if (va.refused) {
                ++aheadRefused;
                if (*va.refused != cw::WalkRefusal::DropAhead || std::abs(toAhead.z - toOldSequel.z) > 1e-9) ++mismatches;
            } else if (std::abs(toAhead.z - toOldSequel.z) > 1e-9) {
                ++mismatches;
            }
            // ME1's walk before the rule through the same guard's rules of then.
            cw::GuardRules before = rules;
            before.floor = before.walls = true;
            before.floorActors = false;
            before.noFloorKeepsHeight = false;
            before.doors = false;
            before.dropAhead = false;
            before.triggers = triggers;
            FakeWorld all = w;
            all.mode = 1;
            cw::Vec3 toBefore = target, toBeforeNew = target;
            auto const oldBefore = OldMe1Before(all, from, toBefore, triggers);
            cw::GuardVerdict const vb = cw::GuardStep(all, before, from, toBeforeNew, eyes);
            bool const sameBefore = oldBefore.has_value() == vb.refused.has_value() &&
                                    (!oldBefore || *oldBefore == (*vb.refused == cw::WalkRefusal::Trigger)) &&
                                    (oldBefore || std::abs(toBefore.z - toBeforeNew.z) < 1e-9);
            if (!sameBefore) ++mismatches;
        }
    }
    std::printf("walk guard equivalence: %d steps, %d refused by the old guards (each the same), %d more by the drop ahead, %d mismatches\n",
        compared, refusedOld, aheadRefused, mismatches);
    CHECK(mismatches == 0);
    CHECK(refusedOld > 1000 && aheadRefused > 0);
}

void TestAuditEquivalence() {
    Random r;
    r.s = 12345;
    int mismatches = 0, trips = 0;
    for (int level = 0; level < 100; ++level) {
        FakeWorld w = RandomLevel(r);
        cw::WalkAudit oldAudit, newAudit;
        cw::AuditNotes notes;
        notes.triggerMode = 2;
        std::vector<cw::AuditTrip> oldTrips, newTrips;
        for (int i = 0; i < 40; ++i) {
            cw::Vec3 const from = RandomPlace(r, w);
            cw::Vec3 const to = StepFrom(r, from);
            bool const moves = r.Int(2) == 0;
            OldJudgeStretch(oldAudit, w, from, to, moves, i * 0.1, oldTrips);
            cw::JudgeWalkStretch(newAudit, w, from, to, std::nullopt, moves, i * 0.1, notes, newTrips);
        }
        bool same = oldAudit.stretches == newAudit.stretches && oldAudit.wall == newAudit.wall && oldAudit.ledge == newAudit.ledge &&
                    oldAudit.trigger == newAudit.trigger && oldAudit.wallBy == newAudit.wallBy && oldAudit.triggerBy == newAudit.triggerBy &&
                    oldAudit.ledgeUnits == newAudit.ledgeUnits && std::abs(oldAudit.auditedUnits - newAudit.auditedUnits) < 1e-9 &&
                    oldTrips.size() == newTrips.size() && newAudit.eyesDrop == 0;
        for (std::size_t k = 0; same && k < oldTrips.size(); ++k) {
            same = std::string(oldTrips[k].rule) == newTrips[k].rule && oldTrips[k].detail == newTrips[k].detail;
        }
        trips += static_cast<int>(newTrips.size());
        if (!same) ++mismatches;
    }
    std::printf("walk audit equivalence: 100 levels, %d trips, %d mismatches\n", trips, mismatches);
    CHECK(mismatches == 0);
    CHECK(trips > 50);
}

// cw::KeepClearAtEyes against both adapters' old clearance (the eyes' offset added, cw::KeepClear, taken off; past 80 units none).
void TestClearAtEyesEquivalence() {
    Random r;
    r.s = 777;
    int mismatches = 0;
    for (int i = 0; i < 20000; ++i) {
        cw::Vec3 const from{r.Range(-100.0, 100.0), r.Range(-100.0, 100.0), 90.0};
        cw::Vec3 const next = StepFrom(r, from);
        std::vector<cw::Vec3> people;
        for (int k = r.Int(4); k > 0; --k) people.push_back({r.Range(-150.0, 150.0), r.Range(-150.0, 150.0), 90.0});
        std::optional<cw::Vec3> const eyes = RandomEyes(r);
        cw::Vec3 eye{0.0, 0.0, 0.0};
        if (eyes) eye = {eyes->x, eyes->y, 0.0};
        if (std::hypot(eye.x, eye.y) > 80.0) eye = {0.0, 0.0, 0.0};
        cw::ClearStep old = cw::KeepClear({from.x + eye.x, from.y + eye.y, from.z}, {next.x + eye.x, next.y + eye.y, next.z}, people, 70.0);
        old.place = {old.place.x - eye.x, old.place.y - eye.y, old.place.z};
        cw::ClearStep const now = cw::KeepClearAtEyes(from, next, eyes, people, 70.0);
        if (old.moved != now.moved || old.held != now.held || old.place.x != now.place.x || old.place.y != now.place.y || old.place.z != now.place.z) {
            ++mismatches;
        }
    }
    CHECK(mismatches == 0);
}

// cw::EyesFromPlace: a tick with no drawn eyes judges at the held view plus the head's last offset, not at the pawn. The refugee
// leader's walk (research/120): the host's view missing on alternate ticks let the eyes 0.37-0.45 m from its owner, the pawn kept 0.70.
void TestEyesWhenNotDrawn() {
    cw::DrawnEyesMemo memo;
    // Before anything was drawn: the held view itself.
    std::optional<cw::Vec3> e = cw::EyesFromPlace(std::nullopt, cw::Vec3{33.0, 4.0, 90.0}, {0.0, 0.0, 0.0}, memo);
    CHECK(e && Near(e->x, 33.0) && Near(e->y, 4.0) && Near(e->z, 0.0));
    // Drawn: the drawn eyes; the head 5 units right of the held view is remembered.
    e = cw::EyesFromPlace(cw::Vec3{38.0, 4.0, 160.0}, cw::Vec3{33.0, 4.0, 90.0}, {0.0, 0.0, 0.0}, memo);
    CHECK(e && Near(e->x, 38.0) && Near(e->y, 4.0));
    // Not drawn the next tick, the pawn 4 units on: the held view moved with it, plus the remembered head.
    e = cw::EyesFromPlace(std::nullopt, cw::Vec3{37.0, 4.0, 90.0}, {4.0, 0.0, 0.0}, memo);
    CHECK(e && Near(e->x, 38.0) && Near(e->y, 4.0));
    // Neither: none (the place's own clearance).
    CHECK(!cw::EyesFromPlace(std::nullopt, std::nullopt, {0.0, 0.0, 0.0}, memo));

    // The walk past a person at 1 m/s with the eyes 33 units ahead, every other tick not drawn: the eyes keep the clearance.
    cw::DrawnEyesMemo walk;
    std::vector<cw::Vec3> const people{{197.0, 23.0, 90.0}};
    cw::Vec3 pin{0.0, 0.0, 90.0};
    double closest = 1e9;
    for (int tick = 0; tick < 93; ++tick) {
        cw::Vec3 const held{pin.x + 33.0, pin.y + 4.0, pin.z};
        std::optional<cw::Vec3> const drawn = tick % 2 == 0 ? std::optional<cw::Vec3>(held) : std::nullopt;
        std::optional<cw::Vec3> const eyes = cw::EyesFromPlace(drawn, held, pin, walk);
        cw::ClearStep const clear = cw::KeepClearAtEyes(pin, {pin.x + 100.0 / 31.0, pin.y, pin.z}, eyes, people, 70.0);
        pin = clear.place;
        closest = std::min(closest, std::hypot(pin.x + 33.0 - people[0].x, pin.y + 4.0 - people[0].y));
    }
    std::printf("eyes when not drawn: the walk past a person, the eyes at least %.1f units from them\n", closest);
    CHECK(closest > 69.0);
}

// ---- The ledge fix --------------------------------------------------------------------------------------------------------------
// A floor at 0 for x < 0 and a drop of `drop` units past x = 0 (none at all for a drop past 300).
FakeWorld Ledge(double drop) {
    FakeWorld w;
    w.floors.push_back({-1000.0, -1000.0, 0.0, 1000.0, 0.0});
    if (drop < 300.0) w.floors.push_back({0.0, -1000.0, 1000.0, 1000.0, -drop});
    return w;
}

struct WalkResult {
    double pawnX = 0.0;   // where the walk stopped (the pawn's centre)
    double eyesX = 0.0;   // ... and the drawn eyes
    std::optional<cw::WalkRefusal> by;
};

// The stick walks the pawn along +X from x = -300 at 1.4 m/s (4.7 units a tick at 30 fps) until a step is refused.
WalkResult WalkToward(FakeWorld& w, cw::GuardRules const& rules, cw::Vec3 const& eyes) {
    cw::Vec3 at{-300.0, 0.0, 90.0};
    for (int tick = 0; tick < 150; ++tick) {  // (700 units: the synthetic floor ends 1000 units past the edge)
        cw::Vec3 to{at.x + 140.0 / 30.0, at.y, at.z};
        cw::GuardVerdict const v = cw::GuardStep(w, rules, at, to, eyes);
        if (v.refused) return {at.x, at.x + eyes.x, v.refused};
        at = to;
    }
    return {at.x, at.x + eyes.x, std::nullopt};
}

void TestLedge() {
    cw::GuardRules before;
    before.dropAhead = false;
    cw::GuardRules now;
    // Wrex at Fist's (ME1, research/69 item 49): walking backward, the drawn eyes 0.43 m ahead of the pawn in the walk's way, a 1.9 m
    // drop. Before: the step refused with the pawn's centre at the edge and the eyes 0.43 m over the drop; now the eyes stop a step
    // short of 35 units before it.
    {
        FakeWorld w = Ledge(190.0);
        WalkResult const old = WalkToward(w, before, {43.0, 0.0, 0.0});
        WalkResult const fixed = WalkToward(w, now, {43.0, 0.0, 0.0});
        std::printf("walk guard ledge (eyes 0.43 m ahead, a 1.90 m drop): before the pawn %.0f, the eyes %+.0f units from the edge (%s); "
                    "now the pawn %.0f, the eyes %+.0f (%s)\n", old.pawnX, old.eyesX, old.by ? cw::Name(*old.by) : "walked",
            fixed.pawnX, fixed.eyesX, fixed.by ? cw::Name(*fixed.by) : "walked");
        CHECK(old.by == cw::WalkRefusal::Ledge && old.pawnX > -5.0 && old.eyesX > 35.0);
        CHECK(fixed.by == cw::WalkRefusal::DropAhead && fixed.eyesX <= -35.0 + 0.01 && fixed.eyesX > -35.0 - 5.0);
    }
    // The sequels: ME3's eyes 0.3 m ahead walking forward; no floor at all past the edge (a platform's).
    {
        FakeWorld w = Ledge(400.0);
        WalkResult const old = WalkToward(w, before, {30.0, 0.0, 0.0});
        WalkResult const fixed = WalkToward(w, now, {30.0, 0.0, 0.0});
        CHECK(old.by == cw::WalkRefusal::NoFloor && old.eyesX > 25.0);
        CHECK(fixed.by == cw::WalkRefusal::DropAhead && fixed.eyesX <= -35.0 + 0.01);
    }
    // The eyes behind the pawn (ME1 walking forward): the pawn's own lead stops it 35 units before the edge, the eyes 78.
    {
        FakeWorld w = Ledge(190.0);
        WalkResult const fixed = WalkToward(w, now, {-43.0, 0.0, 0.0});
        CHECK(fixed.by == cw::WalkRefusal::DropAhead && fixed.pawnX <= -35.0 + 0.01 && fixed.pawnX > -40.0);
    }
    // A step down within the limit (0.5 m) is walked as before (the eyes over it for a moment, as on a stair).
    {
        FakeWorld w = Ledge(50.0);
        WalkResult const fixed = WalkToward(w, now, {43.0, 0.0, 0.0});
        CHECK(!fixed.by);
    }
    // Stairs down (20 units a 30-unit tread, about 34 degrees) for 3 m: walked, the eyes 0.43 m ahead.
    {
        FakeWorld w;
        w.floors.push_back({-1000.0, -1000.0, 0.0, 1000.0, 0.0});
        for (int i = 0; i < 10; ++i) w.floors.push_back({i * 30.0, -1000.0, i * 30.0 + 30.0, 1000.0, -20.0 * (i + 1)});
        w.floors.push_back({300.0, -1000.0, 2000.0, 1000.0, -200.0});
        cw::Vec3 at{-100.0, 0.0, 90.0};
        int refused = 0;
        for (int tick = 0; tick < 120; ++tick) {
            cw::Vec3 to{at.x + 140.0 / 30.0, at.y, at.z};
            if (cw::GuardStep(w, now, at, to, cw::Vec3{43.0, 0.0, 0.0}).refused) {
                ++refused;
                break;
            }
            at = to;
        }
        CHECK(refused == 0 && at.x > 300.0);
    }
    // A table in the way of the lead (80 units high, below the walls' line): its top is passed over, the floor past it is no drop.
    {
        FakeWorld w = Ledge(0.0);
        w.floors.push_back({-110.0, -1000.0, -80.0, 1000.0, 80.0});
        cw::Vec3 at{-150.0, 0.0, 90.0};
        cw::Vec3 to{-145.0, 0.0, 90.0};
        CHECK(!cw::GuardStep(w, now, at, to, cw::Vec3{43.0, 0.0, 0.0}).refused);
    }
    // Eyes already over a drop where he stands (the scene put him at the edge facing away): the walk away from it is never trapped,
    // and the pawn's own lead still keeps the pawn from the edge.
    {
        FakeWorld w = Ledge(190.0);
        cw::Vec3 const at{-10.0, 0.0, 90.0};
        cw::Vec3 away{-14.7, 0.0, 90.0};
        CHECK(!cw::GuardStep(w, now, at, away, cw::Vec3{43.0, 0.0, 0.0}).refused);
        cw::Vec3 sideways{-10.0, 4.7, 90.0};
        CHECK(!cw::GuardStep(w, now, at, sideways, cw::Vec3{43.0, 0.0, 0.0}).refused);
        cw::Vec3 toward{-5.3, 0.0, 90.0};
        CHECK(cw::GuardStep(w, now, at, toward, cw::Vec3{43.0, 0.0, 0.0}).refused == cw::WalkRefusal::DropAhead);
    }
    // Walking along the edge with the eyes toward it (0.43 m to the side): held where the eyes would cross, never past.
    {
        FakeWorld w = Ledge(190.0);
        cw::Vec3 at{-60.0, -300.0, 90.0};
        for (int tick = 0; tick < 200; ++tick) {
            cw::Vec3 to{at.x + 1.0, at.y + 4.6, at.z};
            if (cw::GuardStep(w, now, at, to, cw::Vec3{43.0, 0.0, 0.0}).refused) break;
            at = to;
        }
        CHECK(at.x + 43.0 < 0.0);
    }
    // No floor found anywhere (ME2's Normandy deck): not judged, as before.
    {
        FakeWorld w;
        cw::Vec3 at{0.0, 0.0, 90.0};
        cw::Vec3 to{4.7, 0.0, 90.0};
        cw::GuardVerdict const v = cw::GuardStep(w, now, at, to, cw::Vec3{43.0, 0.0, 0.0});
        CHECK(!v.refused && v.noFloorHere);
    }
    // A view walking apart (the eyes past 0.8 m): the pawn's own lead only.
    {
        FakeWorld w = Ledge(190.0);
        cw::Vec3 at{-100.0, 0.0, 90.0};
        cw::Vec3 to{-95.3, 0.0, 90.0};
        CHECK(!cw::GuardStep(w, now, at, to, cw::Vec3{120.0, 0.0, 0.0}).refused);
    }
}

// The step-up rule (lane HEIGHT2): stairs up are walked, a bench's or a kiosk's top is not climbed.
void TestStepUp() {
    cw::GuardRules now;
    auto const walkUp = [&](FakeWorld& w) {
        cw::Vec3 at{-100.0, 0.0, 90.0};
        for (int tick = 0; tick < 120; ++tick) {
            cw::Vec3 to{at.x + 140.0 / 30.0, at.y, at.z};
            if (cw::GuardVerdict const v = cw::GuardStep(w, now, at, to, std::nullopt); v.refused) return std::pair{at, v};
            at = to;
        }
        return std::pair{at, cw::GuardVerdict{}};
    };
    // Stairs up (a 20-unit riser, a 30-unit tread) for 2 m: walked to the top, his height with them.
    {
        FakeWorld w;
        w.floors.push_back({-1000.0, -1000.0, 0.0, 1000.0, 0.0});
        for (int i = 0; i < 10; ++i) w.floors.push_back({i * 30.0, -1000.0, i * 30.0 + 30.0, 1000.0, 20.0 * (i + 1)});
        w.floors.push_back({300.0, -1000.0, 2000.0, 1000.0, 200.0});
        auto const [at, v] = walkUp(w);
        CHECK(!v.refused && at.x > 300.0 && std::abs(at.z - 290.0) < 1e-6);
    }
    // A bench (45 units) and a kiosk's counter (99 units): stopped at the edge, never on top.
    for (double const top : {45.0, 54.0, 99.0}) {
        FakeWorld w = Ledge(0.0);
        w.floors.push_back({0.0, -1000.0, 1000.0, 1000.0, top});
        auto const [at, v] = walkUp(w);
        CHECK(v.refused == cw::WalkRefusal::Ledge && at.x <= 0.0 && std::abs(at.z - 90.0) < 1e-6);
        CHECK(v.which == (top > 60.0 ? std::string() : std::string("a rise")));
    }
    // Off it again (a drop of 45): walked, as a step down within the ledge.
    {
        FakeWorld w = Ledge(45.0);
        cw::Vec3 at{-10.0, 0.0, 90.0};
        cw::Vec3 to{10.0, 0.0, 90.0};
        cw::GuardRules plain = now;
        plain.dropAhead = false;
        CHECK(!cw::GuardStep(w, plain, at, to, std::nullopt).refused && std::abs(to.z - 45.0) < 1e-6);
    }
}

void TestDropAlong() {
    FakeWorld w = Ledge(190.0);
    CHECK(!cw::DropAlong(w, true, {-100.0, 0.0, 90.0}, {-10.0, 0.0, 90.0}, 0.0, 60.0, 25.0));
    CHECK(cw::DropAlong(w, true, {-100.0, 0.0, 90.0}, {10.0, 0.0, 90.0}, 0.0, 60.0, 25.0).value_or(0.0) == 190.0);
    FakeWorld hole = Ledge(400.0);
    CHECK(cw::DropAlong(hole, true, {-100.0, 0.0, 90.0}, {10.0, 0.0, 90.0}, 0.0, 60.0, 25.0).value_or(0.0) == 300.0);
    // A lift's floor (an actor) is a floor when the trace takes actors, none when it doesn't.
    FakeWorld lift = Ledge(400.0);
    lift.floors.push_back({0.0, -50.0, 100.0, 50.0, 0.0, true});
    CHECK(!cw::DropAlong(lift, true, {-50.0, 0.0, 90.0}, {50.0, 0.0, 90.0}, 0.0, 60.0, 25.0));
    CHECK(cw::DropAlong(lift, false, {-50.0, 0.0, 90.0}, {50.0, 0.0, 90.0}, 0.0, 60.0, 25.0).has_value());
}

// The audit's new rule: a stretch that ends with the drawn eyes over a drop past 60 units.
void TestEyesOverDropAudit() {
    FakeWorld w = Ledge(190.0);
    cw::WalkAudit a;
    cw::AuditNotes notes;
    std::vector<cw::AuditTrip> trips;
    cw::JudgeWalkStretch(a, w, {-40.0, 0.0, 90.0}, {-5.0, 0.0, 90.0}, cw::Vec3{43.0, 0.0, 0.0}, true, 2.5, notes, trips);
    CHECK(a.eyesDrop == 1 && a.eyesDropUnits == 190.0 && a.eyesDropAtS == 2.5 && a.ledge == 0);
    CHECK(trips.size() == 1 && std::string(trips[0].rule) == "walk-eyes-over-drop");
    cw::JudgeWalkStretch(a, w, {-100.0, 0.0, 90.0}, {-75.0, 0.0, 90.0}, cw::Vec3{43.0, 0.0, 0.0}, true, 3.0, notes, trips);
    CHECK(a.eyesDrop == 1 && trips.size() == 1);
    // A step (0.5 m) under the eyes is no drop.
    FakeWorld step = Ledge(50.0);
    cw::WalkAudit b;
    cw::JudgeWalkStretch(b, step, {-40.0, 0.0, 90.0}, {-5.0, 0.0, 90.0}, cw::Vec3{43.0, 0.0, 0.0}, true, 1.0, notes, trips);
    CHECK(b.eyesDrop == 0);
    std::string const json = cw::WalkAuditJson(a);
    CHECK(json.find("\"eyesOverDrop\": 1, \"eyesDropM\": 1.90, \"eyesDropAtS\": 2.5}") != std::string::npos);
}

void TestStickToward() {
    auto const [x, y] = cw::StickToward(90.0, 90.0);
    CHECK(std::abs(x) < 1e-9 && std::abs(y - 1.0) < 1e-9);
    auto const [bx, by] = cw::StickToward(0.0, 180.0);  // world yaw 0 while facing 180: straight back
    CHECK(std::abs(bx) < 1e-9 && std::abs(by + 1.0) < 1e-9);
    auto const [rx, ry] = cw::StickToward(90.0, 0.0);  // cw::StepPlayer's right is (-sin, cos) of the yaw: +Y for yaw 0
    CHECK(std::abs(rx - 1.0) < 1e-9 && std::abs(ry) < 1e-9);
}

void TestSummary() {
    cw::WalkStats w;
    w.heldS = 12.0;
    w.stickS = 3.0;
    w.walkedS = 1.5;
    w.walkedUnits = 206.0;
    w.holdS[static_cast<int>(cw::WalkHold::Wheel)] = 1.1;
    w.refusedS[static_cast<int>(cw::WalkRefusal::DropAhead)] = 1.4;
    w.audit.stretches = 7;
    w.audit.auditedUnits = 181.0;
    std::string const line = cw::WalkSummary(w, "conversation 1641 (the rule)", "on", "the script's", 0.0);
    CHECK(line == "walk: conversation 1641 (the rule): held 12.0 s (the wheel up 0.0 s); the stick pushed 3.0 s, walked 1.5 s (2.06 m, 0.00 m of "
                  "it with the wheel up); held: the wheel is up 1.1 s, a drop just ahead 1.4 s (guard on; triggers the script's); the circle "
                  "followed 0.00 m; audited 1.81 m in 7 stretches: through a wall or door 0, off a ledge 0, across the script's trigger 0, the "
                  "eyes over a drop 0");
    CHECK(cw::HeldJson(w) == "\"the wheel is up\": 1.10, \"a drop just ahead\": 1.40");
}

} // namespace

int RunWalkGuardTests() {
    gFailures = 0;
    TestGuardEquivalence();
    TestAuditEquivalence();
    TestClearAtEyesEquivalence();
    TestEyesWhenNotDrawn();
    TestLedge();
    TestStepUp();
    TestDropAlong();
    TestEyesOverDropAudit();
    TestStickToward();
    TestSummary();
    return gFailures;
}
