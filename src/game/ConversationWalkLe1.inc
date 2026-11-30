// SPDX-License-Identifier: MIT
// The walking rule on ME1 (lane ME1CONT, 2026-11-30; included by game/ConversationWorld.cpp before MovePlayer). The owner approved
// the sequels' rule for conversations (research/97 section 5.6, game/SequelWalk.inc) on ME2 and ME3 on 2026-11-28, and for ME1 on
// 2026-11-30 ("We can try the new walking rule"). The sequels' rule was ME1's walk (MovePlayer) with these added, which ME1 now has
// too, through the same shared core (cw::DecideWalk, cw::StickLatch, cw::WalkFacts, cw::FollowSceneWalk, cw::StepPlayer,
// cw::KeepClear) and this adapter:
//   - the walk held, besides the wheel up, the stick latched after a pick or a cut, and a seat (ME1's): during the game's black screen
//     or fade (and 1.5 s after), while what Shepard stands on moves (a lift, a ride), and while a scene action has his hands
//     (cw::DecideWalk); before, ME1 walked in those;
//   - the circle (worldMoveLeashM, 4 m) follows a walk-and-talk: its centre moves with where the scene wants Shepard (his withheld
//     move track, else the stage's withheld asks) while that place moves continuously (cw::FollowSceneWalk); before, it stayed where
//     the conversation began;
//   - only a trigger the level's script listens to (an armed Engine.SeqEvent_Touch whose Originator it is) stops a step that would
//     begin or end its touch (worldMoveTriggers 2, the default; 1: every trigger and trigger volume, ME1's before; 0 none);
//   - the walls' line takes actors too (a closed door), from the step's start to 35 units past it, people passed (BlockerBetween);
//     before, level geometry only (`mevr convo walkguard doors off` is that line);
//   - the floor's trace takes actors too (a lift's floor is an InterpActor); no floor found under where he stands either keeps the
//     step's height (the walls judge it); a floor here and none there is an edge; a rise or drop past 60 units refused (ME1's);
//   - people kept clear of the drawn eyes, not the pawn (worldMoveClearM 0.7);
//   - the walk measured (WalkStats: the seconds pushed and walked or held and why) and audited apart from the guard (each 0.25 m
//     walked traced end to end: walk-through-wall, walk-off-ledge, walk-across-trigger in the live audit, the summary, the records'
//     `player.walk.audit`).
// Unchanged: 1.4 m/s with the wheel down (worldMoveSpeedMS), within 4 m (worldMoveLeashM), the player never moved by the game (the
// guided walk-in stays off, worldWalkInS -1; the steer after a black screen and the view's walk-in by the view are ME1's own), and
// no walk-in ring (the sequels' worldStartPlace = scene is not ME1's). `mevr convo walkrule new|old|auto` is the A/B (old: ME1's walk
// before); `walkguard [floor|walls|doors] on|off`, `walktriggers all|script|off|auto`, `walk toward <yaw> [s]`, `walk to <x> <y> [s]`,
// `walking` as on the sequels.

std::string P3(ik::Vec3 const& v);  // (with the stances, below)

ue3::ClassRef gWalkTouchClass{"Engine.SeqEvent_Touch"};
ue3::FieldRef gWalkTouchOriginator{"Engine.SequenceEvent", "Originator"};
ue3::FieldRef gWalkTouchEnabled{"Engine.SequenceEvent", "bEnabled"};
ue3::FieldRef gWalkTouchCount{"Engine.SequenceEvent", "TriggerCount"};
ue3::FieldRef gWalkTouchMax{"Engine.SequenceEvent", "MaxTriggerCount"};

int gWalkTriggerSetting = 2;            // worldMoveTriggers: 0 none, 1 every trigger and volume (ME1's before), 2 the script's (the rule)
std::optional<bool> gWalkRuleOverride;  // `mevr convo walkrule new|old|auto`
std::optional<int> gWalkTriggersOverride;  // `mevr convo walktriggers all|script|off|auto`
bool gWalkGuardOn = true;   // `mevr convo walkguard on|off`: off, a broken run: no floor, wall or trigger judged
bool gWalkDoorsOn = true;   // `walkguard doors on|off`: the walls' line takes actors (a closed door) or level geometry only
bool gWalkFloorOn = true;   // `walkguard floor on|off` (the walk audit's broken run: walk-off-ledge)
bool gWalkWallsOn = true;   // `walkguard walls on|off` (walk-through-wall)

void ReadWalkRule(ini::File const& file) {
    auto const v = ini::GetNumber(file, "Cinematics", "worldMoveTriggers");
    gWalkTriggerSetting = v ? std::clamp(static_cast<int>(*v + 0.5), 0, 2) : 2;
}
bool WalkRuleOn() {
    return gWalkRuleOverride.value_or(true);
}
int WalkTriggerMode() {
    if (gWalkTriggersOverride) return *gWalkTriggersOverride;
    if (!WalkRuleOn()) return gSettings.moveTriggers ? 1 : 0;  // ME1's before: every trigger, or none
    return gWalkTriggerSetting;
}

constexpr int kNoFloor = 0, kLedge = 1, kWall = 2, kTrigger = 3;
char const* const kRefusedNames[4] = {"no floor under it", "a ledge or a step past 60 units", "a wall", "a trigger's edge"};
constexpr double kWalkLedgeUnits = 60.0;
constexpr double kWalkAuditUnits = 25.0;

// The walk's measures, per conversation (the sequels' WalkStats; `mevr convo walking`, the summary's `audit.walk`, the records'
// `player.walk`).
struct WalkStats {
    std::uint32_t number = 0;
    double heldS = 0.0, wheelUpS = 0.0, stickS = 0.0, walkedS = 0.0, walkedUnits = 0.0, wheelUpWalkedUnits = 0.0;
    double holdS[7] = {};
    bool logged[7] = {};
    double refusedS[4] = {};
    unsigned refusals[4] = {};
    double leashS = 0.0, peopleS = 0.0;
    std::string trigger;
    int triggers = -1;
    // The circle's walk-and-talk (cw::FollowSceneWalk): its state, and where it began (its centre is the boundary's place plus what
    // it followed, so a ride's move of the boundary carries it).
    cw::CircleFollow follow;
    bool haveStart = false;
    ik::Vec3 start;
    struct Audit {
        bool have = false;
        ik::Vec3 from, last;
        double units = 0.0;
        std::uint64_t lastMs = 0;
        unsigned stretches = 0, wall = 0, ledge = 0, trigger = 0;
        double auditedUnits = 0.0, ledgeUnits = 0.0;
        std::string wallBy, triggerBy;
        double wallAtS = -1.0, ledgeAtS = -1.0, triggerAtS = -1.0;
    } audit;
};
WalkStats gWalk;

WalkStats& WalkNow() {
    if (gWalk.number != gC.number) {
        gWalk = {};
        gWalk.number = gC.number;
    }
    return gWalk;
}

// The floor under a point: level geometry first (FloorZ), then actors too (a lift's or a shuttle's floor is an InterpActor).
std::optional<double> WalkFloorZ(ue3::Object* tracer, ik::Vec3 const& at) {
    if (auto const z = FloorZ(tracer, at)) {
        return z;
    }
    ue3::Function* const fn = gTrace.Get();
    if (fn == nullptr || tracer == nullptr) {
        return std::nullopt;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid()) {
        return std::nullopt;
    }
    p.Set("TraceStart", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z + 100.0)});
    p.Set("TraceEnd", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z - 300.0)});
    p.SetBool("bTraceActors", true);
    if (!ue3::runtime::Call(tracer, fn, p) || p.Return<ue3::Object*>().value_or(nullptr) == nullptr) {
        return std::nullopt;
    }
    auto const hit = p.Get<ue3::Vector>("HitLocation");
    return hit ? std::optional<double>(hit->z) : std::nullopt;
}

// What stands on the line from `from` to `to`: level geometry or an actor (a closed door), people passed (KeepClear walks round
// them); empty name: nothing.
struct WalkBlocker {
    std::string name;
    double units = 0.0;
};
WalkBlocker BlockerBetween(ue3::Object* tracer, ik::Vec3 const& from, ik::Vec3 const& to) {
    WalkBlocker out;
    ue3::Function* const fn = gTrace.Get();
    if (tracer == nullptr || fn == nullptr || !(Dist(from, to) > 1.0)) {
        return out;
    }
    ik::Vec3 start = from;
    for (int pass = 0; pass < 4; ++pass) {
        ue3::Params p(ue3::runtime::Get(), fn);
        if (!p.Valid() || !p.Set("TraceStart", EnginePoint(start)) || !p.Set("TraceEnd", EnginePoint(to))) {
            return out;
        }
        p.SetBool("bTraceActors", true);
        if (!ue3::runtime::Call(tracer, fn, p)) {
            return out;
        }
        ue3::Object* const actor = p.Return<ue3::Object*>().value_or(nullptr);
        std::optional<ue3::Vector> const hit = p.Get<ue3::Vector>("HitLocation");
        if (actor == nullptr || !hit) {
            return out;
        }
        if (ue3::IsA(actor, gWalkPawnClass)) {
            // A person: on past them (2 units beyond where the line met them).
            ik::Vec3 const d = to - V(*hit);
            double const left = ik::Length(d);
            if (left < 4.0) {
                return out;
            }
            start = V(*hit) + d * (2.0 / left);
            continue;
        }
        out.name = ShortName(actor);
        out.units = Dist(from, V(*hit));
        return out;
    }
    return out;
}

// The triggers whose touch the level's script listens to: an enabled Engine.SeqEvent_Touch, not used up, whose Originator it is.
std::vector<TriggerNear> ScriptListened(std::vector<TriggerNear> const& all) {
    std::vector<TriggerNear> out;
    if (all.empty() || gWalkTouchClass.Get() == nullptr) {
        return out;
    }
    std::vector<ue3::Object*> listened;
    ue3::Reflection& r = ue3::runtime::Get();
    std::int32_t const n = r.ObjectCount();
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !ue3::IsA(o, gWalkTouchClass) || r.NameText(o).rfind("Default__", 0) == 0) {
            continue;
        }
        if (!gWalkTouchEnabled.ReadBool(o).value_or(false)) {
            continue;
        }
        std::int32_t const count = gWalkTouchCount.Read<std::int32_t>(o).value_or(0);
        std::int32_t const most = gWalkTouchMax.Read<std::int32_t>(o).value_or(0);
        if (most > 0 && count >= most) {
            continue;  // used up: its touch fires nothing more
        }
        if (ue3::Object* const t = gWalkTouchOriginator.Read<ue3::Object*>(o).value_or(nullptr)) {
            listened.push_back(t);
        }
    }
    for (TriggerNear const& t : all) {
        if (std::find(listened.begin(), listened.end(), t.actor) != listened.end()) {
            out.push_back(t);
        }
    }
    return out;
}

// The walk's own audit (the sequels' JudgeWalkStretch, lane RULES1): the path walked, judged after the fact apart from the guard's
// verdict, each stretch of 0.25 m traced end to end. A measure only: nothing here changes where he walks.
std::vector<TriggerNear> gAuditTriggers;
std::uint64_t gAuditTriggersMs = 0;
std::uint32_t gAuditTriggersFor = 0;
ik::Vec3 gAuditTriggersAt;

void JudgeWalkStretch(ue3::Object* pawn, ik::Vec3 const& from, ik::Vec3 const& to, bool movesPawn, ik::Vec3 const& anchor) {
    WalkStats::Audit& a = WalkNow().audit;
    ++a.stretches;
    a.auditedUnits += std::hypot(to.x - from.x, to.y - from.y);
    char const* const guard = !gWalkGuardOn ? "off" : !gWalkWallsOn ? "on, its walls off" : !gWalkDoorsOn ? "on, its doors off" : "on";
    double const atS = Seconds();
    // (The pawn's places: the line at its centre's height, as the guard's.)
    if (WalkBlocker const b = BlockerBetween(pawn, from, to); !b.name.empty() && a.wall++ == 0) {
        a.wallBy = b.name;
        a.wallAtS = atS;
        AuditTrip("walk-through-wall", std::format("the walk passed {} {:.2f} m along a stretch {} -> {} (the guard {})", b.name,
            b.units / kUnitsPerMeter, F(from), F(to), guard));
    }
    if (auto const here = WalkFloorZ(pawn, from)) {
        auto const there = WalkFloorZ(pawn, to);
        double const rise = there ? *there - *here : -300.0;
        if (std::abs(rise) > kWalkLedgeUnits) {
            a.ledgeUnits = std::max(a.ledgeUnits, std::abs(rise));
            if (a.ledge++ == 0) {
                a.ledgeAtS = atS;
                AuditTrip("walk-off-ledge", std::format("the floor {} along a stretch {} -> {} (the guard {}, its floor {})",
                    there ? std::format("{} {:.2f} m", rise > 0.0 ? "rose" : "dropped", std::abs(rise) / kUnitsPerMeter) : std::string("ended (none 3 m below)"),
                    F(from), F(to), gWalkGuardOn ? "on" : "off", gWalkFloorOn ? "on" : "off"));
            }
        }
    }
    if (!movesPawn) {
        return;
    }
    std::uint64_t const now = GetTickCount64();
    if (gAuditTriggersFor != gC.number || now - gAuditTriggersMs > 5000 || Dist(anchor, gAuditTriggersAt) > 300.0) {
        gAuditTriggers = ScriptListened(TriggersNear(anchor, gSettings.moveLeashM * kUnitsPerMeter + 300.0));
        gAuditTriggersMs = now;
        gAuditTriggersFor = gC.number;
        gAuditTriggersAt = anchor;
    }
    ik::Vec3 const extent = PawnExtent(pawn);
    for (TriggerNear const& t : gAuditTriggers) {
        if (!ue3::runtime::IsAlive(t.actor) || !ue3::runtime::IsAlive(t.component)) {
            continue;
        }
        bool const inside = Overlaps(t, to, extent);
        if (Overlaps(t, from, extent) == inside) {
            continue;
        }
        if (a.trigger++ == 0) {
            a.triggerBy = t.name;
            a.triggerAtS = atS;
            AuditTrip("walk-across-trigger", std::format("the walk {} {}, whose touch the level's script listens to, along a stretch {} -> {} "
                "(the guard {}, triggers {})", inside ? "stepped into" : "stepped out of", t.name, F(from), F(to), gWalkGuardOn ? "on" : "off",
                WalkTriggerMode() == 0 ? "none" : WalkTriggerMode() == 2 ? "the script's" : "all"));
        }
        break;
    }
}

void AuditWalkStep(ue3::Object* pawn, ik::Vec3 const& from, ik::Vec3 const& to, bool movesPawn, ik::Vec3 const& anchor) {
    WalkStats::Audit& a = WalkNow().audit;
    if (!a.have || Dist(a.last, from) > 2.0) {
        a.have = true;
        a.from = from;
        a.units = 0.0;
    }
    a.units += std::hypot(to.x - from.x, to.y - from.y);
    a.last = to;
    a.lastMs = GetTickCount64();
    if (a.units < kWalkAuditUnits) {
        return;
    }
    JudgeWalkStretch(pawn, a.from, to, movesPawn, anchor);
    a.from = to;
    a.units = 0.0;
}

void WalkAuditStop(ue3::Object* pawn, bool movesPawn, ik::Vec3 const& anchor) {
    WalkStats::Audit& a = WalkNow().audit;
    if (!a.have || a.units < 2.0 || GetTickCount64() - a.lastMs < 200) {
        return;
    }
    JudgeWalkStretch(pawn, a.from, a.last, movesPawn, anchor);
    a.from = a.last;
    a.units = 0.0;
}

// ---- The rule's decision and the guard's checks (MovePlayer) --------------------------------------------------------------------
// When the stick walks (cw::DecideWalk): the wheel up keeps it, the stick that picked (or crossed a cut: MovePlayer's latch) walks only
// once let go, and the black, a ride and a scene action hold it. ME1's before (walkrule old): the wheel and the latch only. The seat
// is MovePlayer's own (it stops every walk, guided or not).
cw::WalkDecision DecideWalkNow(double pushed) {
    cw::WalkDecision d;
    if (!WalkRuleOn()) {
        d.walks = gStickLatchOff ? !gC.wheel : cw::StickWalks(gC.wheelStick, gC.wheel, pushed);
        d.hold = d.walks ? cw::WalkHold::None : gC.wheel ? cw::WalkHold::Wheel : cw::WalkHold::Latched;
        return d;
    }
    cw::WalkFacts f;
    f.wheelUp = gC.wheel;
    f.magnitude = pushed;
    f.black = UnderGameBlack();
    f.riding = gRide.movedMs != 0 && GetTickCount64() - gRide.movedMs < 300;
    f.action = scene_action::OwnsArms();
    if (gStickLatchOff) {
        cw::StickLatch free;  // (the broken run: no latch kept, it walks as soon as the wheel is down)
        return cw::DecideWalk(free, f);
    }
    return cw::DecideWalk(gC.wheelStick, f);
}

// A hold the test stick (`mevr convo walk`, which goes round the latch) still obeys: the black, a ride, a scene action.
bool HoldsTestStick(cw::WalkDecision const& d) {
    return WalkRuleOn() && (d.hold == cw::WalkHold::Black || d.hold == cw::WalkHold::Ride || d.hold == cw::WalkHold::Action);
}

void NoteWalkHeld(cw::WalkHold hold, double dt) {
    WalkStats& w = WalkNow();
    int const i = static_cast<int>(hold);
    if (i <= 0 || i >= 7) {
        return;
    }
    w.holdS[i] += dt;
    if (!w.logged[i]) {
        w.logged[i] = true;
        log::Info("convo: at {:.1f} s the stick is pushed and doesn't walk: {}", Seconds(), cw::Name(hold));
    }
}

void NoteWalkRefused(int refused, std::string const& which, double dt) {
    WalkStats& w = WalkNow();
    w.refusedS[refused] += dt;
    if (w.refusals[refused]++ == 0) {
        log::Info("convo: at {:.1f} s the walk stops: {}{} (the walk's guard)", Seconds(), kRefusedNames[refused],
            which.empty() ? std::string() : ": " + which);
    }
    if (refused == kTrigger && w.trigger.empty()) {
        w.trigger = which;
    }
}

// The circle's centre (the leash's anchor) where the conversation began, following a walk-and-talk (cw::FollowSceneWalk): where the
// scene wants Shepard (his withheld move track's place while fresh, else the stage's last withheld ask).
ik::Vec3 WalkCentre(ik::Vec3 const& boundary) {
    if (!WalkRuleOn()) {
        return boundary;
    }
    WalkStats& w = WalkNow();
    if (!w.haveStart) {
        w.haveStart = true;
        w.start = boundary;
    }
    std::optional<cw::Vec3> wants;
    float track[3] = {};
    std::uint64_t trackMs = 0;
    if (authored_moment::PlayerTrackPlace(track, &trackMs) && trackMs != 0 && GetTickCount64() - trackMs < 300 && trackMs >= gC.startMs) {
        wants = cw::Vec3{track[0], track[1], track[2]};
    } else if (gC.shepardAsk) {
        wants = WalkPoint(*gC.shepardAsk);
    }
    cw::Vec3 const centre = cw::FollowSceneWalk(w.follow, WalkPoint(w.start), wants);
    return boundary + (WalkPoint(centre) - w.start);
}

// The rule's checks of one step that moves the pawn or the view: the floor (actors too; no floor here either keeps the height), the
// walls' line (a closed door too), the script's triggers (worldMoveTriggers). nullopt walks (`to.z` set to the floor's rise), else
// what refused it.
std::optional<int> GuardStep(ue3::Object* pawn, ik::Vec3 const& anchor, ik::Vec3 const& from, ik::Vec3& to, bool triggers,
    std::string& which) {
    if (!gWalkGuardOn) {
        return std::nullopt;
    }
    auto const floorHere = gWalkFloorOn ? WalkFloorZ(pawn, from) : std::nullopt;
    auto const floorThere = gWalkFloorOn ? WalkFloorZ(pawn, to) : std::nullopt;
    if (floorHere && !floorThere) {
        which = "under the step";
        return kNoFloor;
    }
    if (floorHere && floorThere) {
        if (std::abs(*floorThere - *floorHere) > kWalkLedgeUnits) {
            return kLedge;
        }
        to.z = from.z + (*floorThere - *floorHere);
    }
    if (gWalkWallsOn && gWalkDoorsOn) {
        ik::Vec3 const d{to.x - from.x, to.y - from.y, 0.0};
        double const len = std::hypot(d.x, d.y);
        ik::Vec3 const ahead = len > 0.01 ? to + d * (35.0 / len) : to;
        if (WalkBlocker const b = BlockerBetween(pawn, from, ahead); !b.name.empty()) {
            which = b.name;
            return kWall;
        }
    } else if (gWalkWallsOn && !LineOfSight(pawn, from, to)) {
        return kWall;
    }
    if (triggers && WalkTriggerMode() != 0) {
        bool enters = false;
        if (StepChangesTouch(pawn, anchor, from, to, which, enters)) {
            return kTrigger;
        }
    }
    return std::nullopt;
}

std::string WalkAuditJson() {
    WalkStats::Audit const& a = WalkNow().audit;
    return std::format("{{\"stretches\": {}, \"auditedM\": {:.2f}, \"throughWall\": {}, \"wallBy\": \"{}\", \"wallAtS\": {:.1f}, \"offLedge\": {}, "
                       "\"ledgeM\": {:.2f}, \"ledgeAtS\": {:.1f}, \"acrossTrigger\": {}, \"triggerBy\": \"{}\", \"triggerAtS\": {:.1f}}}",
        a.stretches, a.auditedUnits / kUnitsPerMeter, a.wall, JsonText(a.wallBy), a.wallAtS, a.ledge, a.ledgeUnits / kUnitsPerMeter, a.ledgeAtS,
        a.trigger, JsonText(a.triggerBy), a.triggerAtS);
}

// The records' `player.walk` and the summary's `audit.walk` (the sequels' WalkJson).
std::string WalkJson() {
    WalkStats const& w = WalkNow();
    std::string holds;
    for (int i = 1; i < 7; ++i) {
        if (w.holdS[i] > 0.0) holds += std::format("{}\"{}\": {:.2f}", holds.empty() ? "" : ", ", cw::Name(static_cast<cw::WalkHold>(i)), w.holdS[i]);
    }
    for (int i = 0; i < 4; ++i) {
        if (w.refusedS[i] > 0.0) holds += std::format("{}\"{}\": {:.2f}", holds.empty() ? "" : ", ", kRefusedNames[i], w.refusedS[i]);
    }
    if (w.leashS > 0.0) holds += std::format("{}\"the circle's edge\": {:.2f}", holds.empty() ? "" : ", ", w.leashS);
    if (w.peopleS > 0.0) holds += std::format("{}\"a person in the way\": {:.2f}", holds.empty() ? "" : ", ", w.peopleS);
    ik::Vec3 const centre = w.haveStart && gC.boundaryAt ? *gC.boundaryAt + (WalkPoint(w.follow.centre) - w.start)
                                                         : gC.boundaryAt.value_or(ik::Vec3{});
    return std::format("{{\"rule\": {}, \"guard\": {}, \"guardChecks\": {{\"floor\": {}, \"walls\": {}, \"doors\": {}, \"triggers\": {}}}, "
                       "\"heldS\": {:.2f}, \"wheelUpS\": {:.2f}, \"stickS\": {:.2f}, \"walkedS\": {:.2f}, \"walkedM\": {:.2f}, "
                       "\"wheelUpWalkedM\": {:.2f}, \"held\": {{{}}}, \"circle\": {}, \"followedM\": {:.2f}, \"audit\": {}}}",
        WalkRuleOn() ? "true" : "false", gWalkGuardOn ? "true" : "false", gWalkFloorOn ? "true" : "false", gWalkWallsOn ? "true" : "false",
        gWalkDoorsOn ? "true" : "false", WalkTriggerMode(), w.heldS, w.wheelUpS, w.stickS, w.walkedS, w.walkedUnits / kUnitsPerMeter,
        w.wheelUpWalkedUnits / kUnitsPerMeter, holds, gC.boundaryAt ? P3(centre) : std::string("null"), w.follow.followedUnits / kUnitsPerMeter,
        WalkAuditJson());
}

std::string WalkSummary() {
    WalkStats const& w = WalkNow();
    std::string held;
    for (int i = 1; i < 7; ++i) {
        if (w.holdS[i] > 0.0) held += std::format("{}{} {:.1f} s", held.empty() ? "" : ", ", cw::Name(static_cast<cw::WalkHold>(i)), w.holdS[i]);
    }
    for (int i = 0; i < 4; ++i) {
        if (w.refusedS[i] > 0.0) held += std::format("{}{} {:.1f} s", held.empty() ? "" : ", ", kRefusedNames[i], w.refusedS[i]);
    }
    if (w.leashS > 0.0) held += std::format("{}the circle's edge {:.1f} s", held.empty() ? "" : ", ", w.leashS);
    if (w.peopleS > 0.0) held += std::format("{}a person in the way {:.1f} s", held.empty() ? "" : ", ", w.peopleS);
    WalkStats::Audit const& a = w.audit;
    int const mode = WalkTriggerMode();
    return std::format("walk: conversation {} ({}): held {:.1f} s (the wheel up {:.1f} s); the stick pushed {:.1f} s, walked {:.1f} s ({:.2f} m, "
                       "{:.2f} m of it with the wheel up); held: {}{} (guard {}; triggers {}); the circle followed {:.2f} m; audited {:.2f} m in {} "
                       "stretches: through a wall or door {}{}, off a ledge {}, across the script's trigger {}{}",
        gC.number, WalkRuleOn() ? "the rule" : "ME1's walk before it", w.heldS, w.wheelUpS, w.stickS, w.walkedS, w.walkedUnits / kUnitsPerMeter,
        w.wheelUpWalkedUnits / kUnitsPerMeter, held.empty() ? std::string("never") : held,
        w.trigger.empty() ? std::string() : " (the trigger " + w.trigger + ")",
        !gWalkGuardOn ? "off" : gWalkFloorOn && gWalkWallsOn && gWalkDoorsOn ? "on"
            : std::format("on, but {}{}{}off", gWalkFloorOn ? "" : "the floor ", gWalkWallsOn ? "" : "the walls ", gWalkDoorsOn ? "" : "the doors "),
        mode == 0 ? "none" : mode == 2 ? "the script's" : "all", w.follow.followedUnits / kUnitsPerMeter, a.auditedUnits / kUnitsPerMeter,
        a.stretches, a.wall, a.wallBy.empty() ? std::string() : " (" + a.wallBy + ")", a.ledge, a.trigger,
        a.triggerBy.empty() ? std::string() : " (" + a.triggerBy + ")");
}

// `mevr convo walkrule|walkguard|walktriggers|walking` (Command; `walk toward|to` is Command's `walk`).
std::optional<std::string> WalkConsole(std::string const& verb, std::string const& v) {
    if (verb == "walkrule") {
        if (v == "new" || v == "on") gWalkRuleOverride = true;
        else if (v == "old" || v == "off") gWalkRuleOverride = false;
        else if (v == "auto") gWalkRuleOverride.reset();
        gTriggersFor = 0;  // gathered again at the next step (the triggers' mode may differ)
        return std::format("convo: the walking rule {} ({}): the black, a ride and a scene action hold the stick, the circle follows a "
                           "walk-and-talk, the script's triggers only, closed doors, the floor of actors, people clear of the eyes",
            WalkRuleOn() ? "on" : "off (ME1's walk before it)", gWalkRuleOverride ? "mevr convo walkrule" : "the rule");
    }
    if (verb == "walktriggers") {
        if (v == "all") gWalkTriggersOverride = 1;
        else if (v == "script") gWalkTriggersOverride = 2;
        else if (v == "off") gWalkTriggersOverride = 0;
        else if (v == "auto") gWalkTriggersOverride.reset();
        gTriggersFor = 0;
        int const mode = WalkTriggerMode();
        return std::format("convo: the walk's triggers: {} ({})", mode == 0 ? "none" : mode == 2 ? "only those the level's script listens to"
            : "every trigger and volume (ME1's before)", gWalkTriggersOverride ? "mevr convo walktriggers" : "[Cinematics] worldMoveTriggers");
    }
    if (verb == "walkguard") {
        if (v == "on" || v == "off") gWalkGuardOn = v == "on";
        if (v == "doors on" || v == "doors off") gWalkDoorsOn = v == "doors on";
        if (v == "floor on" || v == "floor off") gWalkFloorOn = v == "floor on";
        if (v == "walls on" || v == "walls off") gWalkWallsOn = v == "walls on";
        return std::format("convo: the walk's guard {} (floor {}, walls {}, triggers {})", gWalkGuardOn ? "on" : "off",
            gWalkFloorOn ? "judged" : "not judged (walkguard floor off)",
            !gWalkWallsOn ? "not judged (walkguard walls off)" : gWalkDoorsOn ? "and closed doors" : "of level geometry only (walkguard doors off)",
            WalkTriggerMode() == 0 ? "free" : "kept");
    }
    if (verb == "walking") {
        return std::format("convo: {}; the circle {:.1f} m, {:.2f} m/s with the wheel down, {:.2f} m clear of people",
            gC.on ? WalkSummary() : std::string("no conversation"), gSettings.moveLeashM, gSettings.moveSpeedMS, gSettings.moveClearM);
    }
    return std::nullopt;
}
