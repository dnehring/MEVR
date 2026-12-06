// SPDX-License-Identifier: MIT
#include "core/vr/WalkGuard.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace mevr::vr::conversation_world {

namespace {

double Flat(Vec3 const& a, Vec3 const& b) {
    return std::hypot(b.x - a.x, b.y - a.y);
}

double Distance3(Vec3 const& a, Vec3 const& b) {
    double const dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::string Place(Vec3 const& v) {
    return std::format("({:.0f}, {:.0f}, {:.0f})", v.x, v.y, v.z);
}

std::string Json(std::string_view s) {
    std::string out;
    for (char const c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (static_cast<unsigned char>(c) < 32) {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

// The eye offset judged: flat, within reach of the pawn (past `farUnits` a view walking apart).
std::optional<Vec3> EyesNear(std::optional<Vec3> const& eyeOffset, double farUnits) {
    if (!eyeOffset || !(std::hypot(eyeOffset->x, eyeOffset->y) <= farUnits)) {
        return std::nullopt;
    }
    return Vec3{eyeOffset->x, eyeOffset->y, 0.0};
}

} // namespace

char const* Name(WalkRefusal refusal) {
    switch (refusal) {
    case WalkRefusal::NoFloor: return "no floor under it";
    case WalkRefusal::Ledge: return "a ledge or a step past 60 units";
    case WalkRefusal::Wall: return "a wall";
    case WalkRefusal::Trigger: return "a trigger's edge";
    case WalkRefusal::DropAhead: return "a drop just ahead";
    }
    return "?";
}

char const* TriggerModeName(int mode) {
    return mode == 0 ? "none" : mode == 2 ? "the script's" : "all";
}

std::optional<double> DropAlong(WalkWorld& world, bool actors, std::span<Vec3 const> path, double level, double ledgeUnits,
    double probeUnits) {
    double walkable = level;
    for (std::size_t i = 1; i < path.size(); ++i) {
        Vec3 const& a = path[i - 1];
        Vec3 const& b = path[i];
        double const length = Flat(a, b);
        int const probes = std::max(1, static_cast<int>(std::ceil(length / std::max(probeUnits, 1.0))));
        for (int k = 1; k <= probes; ++k) {
            double const t = static_cast<double>(k) / probes;
            Vec3 const at{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
            std::optional<double> const floor = world.FloorZ(at, actors);
            if (!floor) {
                return 300.0;
            }
            if (*floor < walkable - ledgeUnits) {
                return walkable - *floor;
            }
            if (*floor <= walkable + ledgeUnits) {
                walkable = *floor;  // walkable from the last: followed (a stair, a ramp); above it (a table's top): passed over
            }
        }
    }
    return std::nullopt;
}

std::optional<double> DropAlong(WalkWorld& world, bool actors, Vec3 const& a, Vec3 const& b, double level, double ledgeUnits,
    double probeUnits) {
    Vec3 const path[2] = {a, b};
    return DropAlong(world, actors, std::span<Vec3 const>(path), level, ledgeUnits, probeUnits);
}

GuardVerdict GuardStep(WalkWorld& world, GuardRules const& rules, Vec3 const& from, Vec3& to, std::optional<Vec3> const& eyeOffset) {
    GuardVerdict out;
    // 1. The floor.
    std::optional<double> here, there;
    if (rules.floor) {
        here = world.FloorZ(from, rules.floorActors);
        there = world.FloorZ(to, rules.floorActors);
        if (!rules.noFloorKeepsHeight && (!here || !there)) {
            out.refused = WalkRefusal::NoFloor;
            out.which = !here ? "under his place" : "under the step";
            return out;
        }
        // No floor found under where he stands either: the trace can't judge this floor (ME2's Normandy deck answered no hit for
        // every step, here and there: research/97 section 3.2), so the step keeps its height and only the walls judge it. A floor
        // here and none there is an edge.
        if (here && !there) {
            out.refused = WalkRefusal::NoFloor;
            out.which = "under the step";
            return out;
        }
        if (here && there) {
            if (std::abs(*there - *here) > rules.ledgeUnits) {
                out.refused = WalkRefusal::Ledge;
                return out;
            }
            if (*there - *here > rules.stepUpUnits) {  // up onto furniture (a bench, a kiosk's top): not a stair's riser
                out.refused = WalkRefusal::Ledge;
                out.which = "a rise";
                return out;
            }
            to.z = from.z + (*there - *here);
        } else {
            out.noFloorHere = true;
        }
    }
    // 2. Walls, and a closed door (research/96 section 4): a door is an actor, which level geometry's line misses, so the line takes
    // actors (people passed) from his centre to `aheadUnits` past the step, the eyes being ahead of it.
    double const dx = to.x - from.x, dy = to.y - from.y;
    double const len = std::hypot(dx, dy);
    if (rules.walls) {
        if (rules.doors) {
            Vec3 const ahead = len > 0.01 ? Vec3{to.x + dx / len * rules.aheadUnits, to.y + dy / len * rules.aheadUnits, to.z} : to;
            if (WalkBlocker const b = world.BlockerOnLine(from, ahead); !b.name.empty()) {
                out.refused = WalkRefusal::Wall;
                out.which = b.name;
                return out;
            }
        } else if (!world.LevelLineClear(from, to)) {
            out.refused = WalkRefusal::Wall;
            return out;
        }
    }
    // 3. A trigger's edge (the step moves his pawn: SetLocation fires touches).
    if (rules.triggers) {
        if (std::optional<WalkTriggerEdge> const edge = world.TriggerEdge(from, to, false)) {
            out.refused = WalkRefusal::Trigger;
            out.which = edge->name;
            out.enters = edge->enters;
            return out;
        }
    }
    // 4. A drop just ahead (lane WALK2): the pawn's lead, then the eyes'.
    if (rules.dropAhead && here && there && len > 0.01) {
        Vec3 const dir{dx / len, dy / len, 0.0};
        Vec3 const lead{to.x + dir.x * rules.aheadUnits, to.y + dir.y * rules.aheadUnits, to.z};
        if (DropAlong(world, rules.floorActors, to, lead, *there, rules.ledgeUnits, rules.probeUnits)) {
            out.refused = WalkRefusal::DropAhead;
            out.which = "past the step";
            return out;
        }
        if (std::optional<Vec3> const eyes = EyesNear(eyeOffset, rules.eyesFarUnits); eyes && std::hypot(eyes->x, eyes->y) >= rules.eyesNearUnits) {
            Vec3 const eyesThen{to.x + eyes->x, to.y + eyes->y, to.z};
            Vec3 const path[3] = {to, eyesThen, {eyesThen.x + dir.x * rules.aheadUnits, eyesThen.y + dir.y * rules.aheadUnits, to.z}};
            if (DropAlong(world, rules.floorActors, std::span<Vec3 const>(path), *there, rules.ledgeUnits, rules.probeUnits)) {
                // Eyes already over a drop where he stands (the scene put him there, or he leans): not judged, so no place traps him.
                Vec3 const eyesNow{from.x + eyes->x, from.y + eyes->y, from.z};
                if (!DropAlong(world, rules.floorActors, from, eyesNow, *here, rules.ledgeUnits, rules.probeUnits)) {
                    out.refused = WalkRefusal::DropAhead;
                    out.which = "under the eyes";
                    return out;
                }
            }
        }
    }
    return out;
}

ClearStep KeepClearAtEyes(Vec3 const& place, Vec3 const& next, std::optional<Vec3> const& eyeOffset, std::span<Vec3 const> people,
    double clearUnits, double farUnits) {
    Vec3 const eye = EyesNear(eyeOffset, farUnits).value_or(Vec3{0.0, 0.0, 0.0});
    ClearStep clear = KeepClear({place.x + eye.x, place.y + eye.y, place.z}, {next.x + eye.x, next.y + eye.y, next.z}, people, clearUnits);
    clear.place = {clear.place.x - eye.x, clear.place.y - eye.y, clear.place.z};
    return clear;
}

std::optional<Vec3> EyesFromPlace(std::optional<Vec3> const& drawn, std::optional<Vec3> const& held, Vec3 const& place,
    DrawnEyesMemo& memo) {
    if (drawn) {
        if (held) memo.headFromHeld = Vec3{drawn->x - held->x, drawn->y - held->y, 0.0};
        return Vec3{drawn->x - place.x, drawn->y - place.y, 0.0};
    }
    if (!held) return std::nullopt;
    Vec3 const head = memo.headFromHeld.value_or(Vec3{0.0, 0.0, 0.0});
    return Vec3{held->x + head.x - place.x, held->y + head.y - place.y, 0.0};
}

std::pair<double, double> StickToward(double worldYawDeg, double headYawDeg) {
    double const r = (worldYawDeg - headYawDeg) * (3.14159265358979323846 / 180.0);
    return {std::sin(r), std::cos(r)};
}

void JudgeWalkStretch(WalkAudit& a, WalkWorld& world, Vec3 const& from, Vec3 const& to, std::optional<Vec3> const& eyeOffset,
    bool movesPawn, double atS, AuditNotes const& notes, std::vector<AuditTrip>& trips, double ledgeUnits, double eyesFarUnits) {
    ++a.stretches;
    a.auditedUnits += Flat(from, to);
    if (WalkBlocker const b = world.BlockerOnLine(from, to); !b.name.empty() && a.wall++ == 0) {
        a.wallBy = b.name;
        a.wallAtS = atS;
        trips.push_back({"walk-through-wall", std::format("the walk passed {} {:.2f} m along a stretch {} -> {} (the guard {})", b.name,
            b.units / 100.0, Place(from), Place(to), notes.guard)});
    }
    std::optional<double> there;
    bool thereTraced = false;
    if (std::optional<double> const here = world.FloorZ(from, true)) {
        there = world.FloorZ(to, true);
        thereTraced = true;
        double const rise = there ? *there - *here : -300.0;
        if (std::abs(rise) > ledgeUnits) {
            a.ledgeUnits = std::max(a.ledgeUnits, std::abs(rise));
            if (a.ledge++ == 0) {
                a.ledgeAtS = atS;
                trips.push_back({"walk-off-ledge", std::format("the floor {} along a stretch {} -> {} (the guard {}, its floor {})",
                    there ? std::format("{} {:.2f} m", rise > 0.0 ? "rose" : "dropped", std::abs(rise) / 100.0) : std::string("ended (none 3 m below)"),
                    Place(from), Place(to), notes.guardOn ? "on" : "off", notes.floorOn ? "on" : "off")});
            }
        }
    }
    // The drawn eyes where the stretch ends (lane WALK2): over a floor more than a ledge below the pawn's, or over none.
    if (std::optional<Vec3> const eyes = EyesNear(eyeOffset, eyesFarUnits)) {
        if (!thereTraced) {
            there = world.FloorZ(to, true);
        }
        if (there) {
            Vec3 const at{to.x + eyes->x, to.y + eyes->y, to.z};
            std::optional<double> const under = world.FloorZ(at, true);
            double const drop = under ? *there - *under : 300.0;
            if (drop > ledgeUnits) {
                a.eyesDropUnits = std::max(a.eyesDropUnits, drop);
                if (a.eyesDrop++ == 0) {
                    a.eyesDropAtS = atS;
                    trips.push_back({"walk-eyes-over-drop", std::format("the drawn eyes {:.2f} m from the pawn over {} at the end of a stretch {} -> "
                        "{} (the guard {}, its drop ahead {})", std::hypot(eyes->x, eyes->y) / 100.0,
                        under ? std::format("a floor {:.2f} m below his", drop / 100.0) : std::string("no floor (none 3 m below)"), Place(from),
                        Place(to), notes.guardOn ? "on" : "off", notes.aheadOn ? "on" : "off")});
                }
            }
        }
    }
    if (!movesPawn) {
        return;
    }
    if (std::optional<WalkTriggerEdge> const edge = world.TriggerEdge(from, to, true); edge && a.trigger++ == 0) {
        a.triggerBy = edge->name;
        a.triggerAtS = atS;
        trips.push_back({"walk-across-trigger", std::format("the walk {} {}, whose touch the level's script listens to, along a stretch {} -> {} "
            "(the guard {}, triggers {})", edge->enters ? "stepped into" : "stepped out of", edge->name, Place(from), Place(to),
            notes.guardOn ? "on" : "off", TriggerModeName(notes.triggerMode))});
    }
}

void AuditWalkStep(WalkAudit& a, WalkWorld& world, Vec3 const& from, Vec3 const& to, std::optional<Vec3> const& eyeOffset, bool movesPawn,
    std::uint64_t nowMs, double atS, AuditNotes const& notes, std::vector<AuditTrip>& trips) {
    if (!a.have || Distance3(a.last, from) > 2.0) {
        a.have = true;
        a.from = from;
        a.units = 0.0;
    }
    a.units += Flat(from, to);
    a.last = to;
    a.lastMs = nowMs;
    if (a.units < kWalkAuditUnits) {
        return;
    }
    JudgeWalkStretch(a, world, a.from, to, eyeOffset, movesPawn, atS, notes, trips);
    a.from = to;
    a.units = 0.0;
}

void AuditWalkStop(WalkAudit& a, WalkWorld& world, std::optional<Vec3> const& eyeOffset, bool movesPawn, std::uint64_t nowMs, double atS,
    AuditNotes const& notes, std::vector<AuditTrip>& trips) {
    if (!a.have || a.units < 2.0 || nowMs - a.lastMs < 200) {
        return;
    }
    JudgeWalkStretch(a, world, a.from, a.last, eyeOffset, movesPawn, atS, notes, trips);
    a.from = a.last;
    a.units = 0.0;
}

std::string WalkAuditJson(WalkAudit const& a) {
    return std::format("{{\"stretches\": {}, \"auditedM\": {:.2f}, \"throughWall\": {}, \"wallBy\": \"{}\", \"wallAtS\": {:.1f}, \"offLedge\": {}, "
                       "\"ledgeM\": {:.2f}, \"ledgeAtS\": {:.1f}, \"acrossTrigger\": {}, \"triggerBy\": \"{}\", \"triggerAtS\": {:.1f}, "
                       "\"eyesOverDrop\": {}, \"eyesDropM\": {:.2f}, \"eyesDropAtS\": {:.1f}}}",
        a.stretches, a.auditedUnits / 100.0, a.wall, Json(a.wallBy), a.wallAtS, a.ledge, a.ledgeUnits / 100.0, a.ledgeAtS, a.trigger,
        Json(a.triggerBy), a.triggerAtS, a.eyesDrop, a.eyesDropUnits / 100.0, a.eyesDropAtS);
}

std::string HeldText(WalkStats const& w) {
    std::string held;
    for (int i = 1; i < 7; ++i) {
        if (w.holdS[i] > 0.0) held += std::format("{}{} {:.1f} s", held.empty() ? "" : ", ", Name(static_cast<WalkHold>(i)), w.holdS[i]);
    }
    for (int i = 0; i < kWalkRefusals; ++i) {
        if (w.refusedS[i] > 0.0) held += std::format("{}{} {:.1f} s", held.empty() ? "" : ", ", Name(static_cast<WalkRefusal>(i)), w.refusedS[i]);
    }
    if (w.leashS > 0.0) held += std::format("{}the circle's edge {:.1f} s", held.empty() ? "" : ", ", w.leashS);
    if (w.peopleS > 0.0) held += std::format("{}a person in the way {:.1f} s", held.empty() ? "" : ", ", w.peopleS);
    return held;
}

std::string HeldJson(WalkStats const& w) {
    std::string holds;
    for (int i = 1; i < 7; ++i) {
        if (w.holdS[i] > 0.0) holds += std::format("{}\"{}\": {:.2f}", holds.empty() ? "" : ", ", Name(static_cast<WalkHold>(i)), w.holdS[i]);
    }
    for (int i = 0; i < kWalkRefusals; ++i) {
        if (w.refusedS[i] > 0.0) holds += std::format("{}\"{}\": {:.2f}", holds.empty() ? "" : ", ", Name(static_cast<WalkRefusal>(i)), w.refusedS[i]);
    }
    if (w.leashS > 0.0) holds += std::format("{}\"the circle's edge\": {:.2f}", holds.empty() ? "" : ", ", w.leashS);
    if (w.peopleS > 0.0) holds += std::format("{}\"a person in the way\": {:.2f}", holds.empty() ? "" : ", ", w.peopleS);
    return holds;
}

std::string WalkSummary(WalkStats const& w, std::string const& head, std::string const& guard, std::string const& triggers,
    std::optional<double> followedUnits) {
    // (`m of it with the wheel up` is a check: the wheel up keeps the stick, so it reads 0. The audit's part: the walked path judged
    // apart from the guard; through 0 / off 0 / across 0 / over 0 is what the guard promises.)
    std::string const held = HeldText(w);
    WalkAudit const& a = w.audit;
    return std::format("walk: {}: held {:.1f} s (the wheel up {:.1f} s); the stick pushed {:.1f} s, walked {:.1f} s ({:.2f} m, {:.2f} m of it with "
                       "the wheel up); held: {}{} (guard {}; triggers {}){}; audited {:.2f} m in {} stretches: through a wall or door {}{}, off a "
                       "ledge {}, across the script's trigger {}{}, the eyes over a drop {}",
        head, w.heldS, w.wheelUpS, w.stickS, w.walkedS, w.walkedUnits / 100.0, w.wheelUpWalkedUnits / 100.0, held.empty() ? std::string("never") : held,
        w.trigger.empty() ? std::string() : " (the trigger " + w.trigger + ")", guard, triggers,
        followedUnits ? std::format("; the circle followed {:.2f} m", *followedUnits / 100.0) : std::string(), a.auditedUnits / 100.0, a.stretches,
        a.wall, a.wallBy.empty() ? std::string() : " (" + a.wallBy + ")", a.ledge, a.trigger, a.triggerBy.empty() ? std::string() : " (" + a.triggerBy + ")",
        a.eyesDrop);
}

} // namespace mevr::vr::conversation_world
