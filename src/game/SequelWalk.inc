// SPDX-License-Identifier: MIT
// game/SequelConversationWorld's walk in a scene held in the world (included by SequelConversationWorld.cpp after SequelCircle.inc;
// research/97, lane AUD3, 2026-11-28).
//
// The rule is ME1's (research/59 "Walking during conversations", research/69 items 5 and 38; game/ConversationWorld's MovePlayer):
// the left stick walks Shepard's pawn (in a conversation: the pin) or the view alone (in a moment) along the head's facing at
// worldMoveSpeedMS inside worldMoveLeashM of the circle's centre (cw::StepPlayer), never within worldMoveClearM of the scene's people,
// the squad or the owner (cw::KeepClear), on the floor (a drop or rise past 60 units refused), not through a wall, and never across a
// level trigger's edge in a step that moves his pawn (worldMoveTriggers: a trigger's touch belongs to the level's script). The sequels
// had the circle and the people of the conversation only, with the keys hard-coded (research/97 "Sequel-only gaps"); `mevr convo
// walkguard off` is that old walk for an A/B (the broken run).
// When the stick walks is cw::DecideWalk's, the one rule the owner approved on 2026-11-28 (research/97 section 5.6): the wheel up
// keeps the stick, latched after a pick (and through a cut) until let go, and no walk while seated, during the game's black (and
// 1.5 s after), on a moving lift or ride, or while a scene action has his hands; the circle follows a walk-and-talk
// (cw::FollowSceneWalk).
// What the player met is measured (WalkStats: the seconds he pushed the stick and it walked, or was held and why), logged at each
// scene's end, carried in the records from above (`player.walk`) and printed by `mevr convo walking`.

ue3::FunctionRef gWalkTrace{"Engine.Actor.Trace", ue3::kEveryGame};
ue3::FunctionRef gWalkPointCheck{"Engine.Actor.PointCheckComponent", ue3::kEveryGame};
ue3::FieldRef gWalkCollision{"Engine.Actor", "CollisionComponent", ue3::kEveryGame};
ue3::FieldRef gWalkCylinderRadius{"Engine.CylinderComponent", "CollisionRadius", ue3::kEveryGame};
ue3::ClassRef gWalkTriggerClass{"Engine.Trigger", ue3::kEveryGame};
ue3::ClassRef gWalkTriggerVolumeClass{"Engine.TriggerVolume", ue3::kEveryGame};

bool gWalkGuardOn = true;  // `mevr convo walkguard on|off`: ME1's guard (on) or the sequels' walk before research/97 (off)
bool gWalkDoorsOn = true;  // `mevr convo walkguard doors on|off`: the walls' line takes actors (a closed door) or level geometry only
// The walk audit's broken runs (lane RULES1, research/98 section 10): one of the guard's checks off for this session, the rest kept,
// so the audit's rule for it must find the walk that passes (`walk-off-ledge`, `walk-through-wall`). Test switches, on by default.
bool gWalkFloorOn = true;  // `mevr convo walkguard floor on|off`: the floor rule (no floor, a ledge or rise past 60 units)
bool gWalkWallsOn = true;  // `mevr convo walkguard walls on|off`: the walls' line (both kinds)
// `mevr convo walkpin hold|follow` (lane RUNS2, research/98 section 12): eyes-off-body's broken run. Held, the stick walks the view
// alone in a conversation and Shepard's pawn stays on the pin (his body left behind, as a view walking apart from him would leave it);
// follow (the rule) walks the pin. A test switch, follow by default.
bool gWalkPinHeld = false;
ue3::Vector gWalkApart{};         // how far the view walked off the pin while held, this conversation
std::uint32_t gWalkApartFor = 0;  // the conversation it is for
// `mevr convo bodyaway on|off` (lane RUNS2; ME1's broken run of the same name): off, the body follower stands down in held scenes
// (SequelConversationWorld's BodyAway: no body slid to where the view stands), so a view apart from the pawn leaves his body
// there. With `walkpin hold` it is the body left behind that eyes-off-body must catch. A test switch, on by default.
bool gBodyAwayTestOff = false;
struct WalkOverride {
    float x = 0.0f;
    float y = 0.0f;
    std::uint64_t untilMs = 0;
    // `mevr convo walk toward <yaw> [s]` / `walk to <x> <y> [s]` (lane RULES1's broken runs): the stick turned each tick so the walk
    // goes that world way, or straight at that place, whatever the head faces.
    std::optional<double> worldYawDeg;
    std::optional<std::pair<double, double>> worldTo;
};
WalkOverride gWalkOverride;  // `mevr convo walk <x> <y> [seconds] | off`: ME1's test aid, the stick without controllers
bool WalkOverrideOn() {
    return gWalkOverride.untilMs > GetTickCount64();
}

constexpr int kNoFloor = 0, kLedge = 1, kWall = 2, kTrigger = 3;
char const* const kRefusedNames[4] = {"no floor under it", "a ledge or a step past 60 units", "a wall", "a trigger's edge"};
constexpr double kWalkLedgeUnits = 60.0;   // ME1's: a drop or rise past it refused
bool gWalkNoFloorLogged = false;           // (the floor trace found nothing under his place: logged once a launch)
constexpr double kWalkPushed = 0.3;        // a push the player means (ME1's stickUsed)

// The floor under a point: a trace straight down from 1 m above to 3 m below it, level geometry first (ME1's FloorZ), then actors
// too: a lift's or a shuttle's floor is an InterpActor, not level geometry (ME3's prologue elevator: "no floor under it" for every
// step, research/97 section 3).
std::optional<double> WalkFloorZ(ue3::Object* tracer, ue3::Vector const& at) {
    ue3::Function* const fn = gWalkTrace.Get();
    if (fn == nullptr || tracer == nullptr) return std::nullopt;
    for (bool const actors : {false, true}) {
        ue3::Params p(ue3::runtime::Get(), fn);
        if (!p.Valid()) return std::nullopt;
        p.Set("TraceStart", ue3::Vector{at.x, at.y, at.z + 100.0f});
        p.Set("TraceEnd", ue3::Vector{at.x, at.y, at.z - 300.0f});
        p.SetBool("bTraceActors", actors);
        if (!ue3::runtime::Call(tracer, fn, p) || p.Return<ue3::Object*>().value_or(nullptr) == nullptr) continue;
        if (auto const hit = p.Get<ue3::Vector>("HitLocation")) return hit->z;
    }
    return std::nullopt;
}

// The level's triggers and trigger volumes near the circle (ME1's TriggersNear: a box `reach` wide and 400 units up and down, the
// engine's own point check; a component not in the world answers no), gathered per scene at most every 5 s or when the circle moved.
struct WalkTrigger {
    ue3::Object* actor = nullptr;
    ue3::Object* component = nullptr;
    std::string name;
};
std::vector<WalkTrigger> gWalkTriggers;
std::uint64_t gWalkTriggersMs = 0;
std::uint32_t gWalkTriggersFor = 0;
ue3::Vector gWalkTriggersAt{};
bool gWalkTriggersLogged = false;

bool WalkOverlaps(WalkTrigger const& t, ue3::Vector const& at, ue3::Vector const& extent) {
    ue3::Function* const fn = gWalkPointCheck.Get();
    if (fn == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("InComponent", t.component) || !p.Set("PointLocation", at) || !p.Set("PointExtent", extent)) return false;
    ue3::runtime::Call(t.actor, fn, p);
    return p.ReturnBool().value_or(false);
}

// Which triggers guard the walk (worldMoveTriggers; `mevr convo walktriggers all|script|off|auto`): 1 every trigger and trigger
// volume (ME1's rule), 2 only those whose touch the level's script listens to (an enabled Engine.SeqEvent_Touch with a touch left
// whose Originator it is: research/97 found 13% of ME3's placed triggers so, 2% of its streaming volumes), 0 none.
ue3::ClassRef gWalkTouchClass{"Engine.SeqEvent_Touch", ue3::kEveryGame};
ue3::FieldRef gWalkTouchOriginator{"Engine.SequenceEvent", "Originator", ue3::kEveryGame};
ue3::FieldRef gWalkTouchEnabled{"Engine.SequenceEvent", "bEnabled", ue3::kEveryGame};
ue3::FieldRef gWalkTouchCount{"Engine.SequenceEvent", "TriggerCount", ue3::kEveryGame};
ue3::FieldRef gWalkTouchMax{"Engine.SequenceEvent", "MaxTriggerCount", ue3::kEveryGame};
std::optional<int> gWalkTriggersOverride;
int WalkTriggerMode() {
    return gWalkTriggersOverride.value_or(gSettings.moveTriggers ? gSettings.moveTriggerMode : 0);
}

// The triggers and trigger volumes within `reach` of `anchor` (all, or only those the level's script listens to) into `out`; `all`:
// how many were placed there.
void CollectWalkTriggers(std::vector<WalkTrigger>& out, ue3::Vector const& anchor, double reach, bool scriptOnly, unsigned& all) {
    out.clear();
    all = 0;
    if (gWalkPointCheck.Get() == nullptr || gWalkCollision.Get() == nullptr) return;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Vector const box{static_cast<float>(reach), static_cast<float>(reach), 400.0f};
    std::int32_t const n = r.ObjectCount();
    std::vector<ue3::Object*> listened;  // the triggers an armed touch event of the level's script names
    if (scriptOnly && gWalkTouchClass.Get() != nullptr) {
        for (std::int32_t i = 0; i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || !ue3::IsA(o, gWalkTouchClass) || r.NameText(o).rfind("Default__", 0) == 0) continue;
            if (!gWalkTouchEnabled.ReadBool(o).value_or(false)) continue;
            std::int32_t const count = gWalkTouchCount.Read<std::int32_t>(o).value_or(0);
            std::int32_t const most = gWalkTouchMax.Read<std::int32_t>(o).value_or(0);
            if (most > 0 && count >= most) continue;  // used up: its touch fires nothing more
            if (ue3::Object* const t = gWalkTouchOriginator.Read<ue3::Object*>(o).value_or(nullptr)) listened.push_back(t);
        }
    }
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !(ue3::IsA(o, gWalkTriggerClass) || ue3::IsA(o, gWalkTriggerVolumeClass)) ||
            r.NameText(o).rfind("Default__", 0) == 0) {
            continue;
        }
        ue3::Object* const component = gWalkCollision.Read<ue3::Object*>(o).value_or(nullptr);
        if (component == nullptr || !r.IsAlive(component)) continue;
        WalkTrigger t{o, component, ShortName(o)};
        if (!WalkOverlaps(t, anchor, box)) continue;
        ++all;
        if (scriptOnly && std::find(listened.begin(), listened.end(), o) == listened.end()) continue;
        out.push_back(std::move(t));
    }
}

void GatherWalkTriggers(ue3::Vector const& anchor, double reach, std::uint32_t scene) {
    gWalkTriggersMs = GetTickCount64();
    gWalkTriggersAt = anchor;
    bool const first = gWalkTriggersFor != scene;
    gWalkTriggersFor = scene;
    gWalkTriggers.clear();
    if (gWalkPointCheck.Get() == nullptr || gWalkCollision.Get() == nullptr) return;
    bool const scriptOnly = WalkTriggerMode() == 2;
    unsigned all = 0;
    CollectWalkTriggers(gWalkTriggers, anchor, reach, scriptOnly, all);
    if (first) {
        std::string names;
        for (WalkTrigger const& t : gWalkTriggers) names += (names.empty() ? "" : ", ") + t.name;
        log::Info("conversation world: scene {}: the walk's triggers: {} within the circle{} ({} placed there; worldMoveTriggers {}){}{}",
            scene, gWalkTriggers.size(), scriptOnly ? " whose touch the level's script listens to" : "", all, WalkTriggerMode(),
            names.empty() ? "" : ": ", names.size() > 600 ? names.substr(0, 600) + " ..." : names);
    }
}

ue3::Vector WalkExtent(ue3::Object* pawn) {
    ue3::Object* const cylinder = pawn != nullptr ? gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    float const radius = cylinder != nullptr ? gWalkCylinderRadius.Read<float>(cylinder).value_or(34.0f) : 34.0f;
    float const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder).value_or(90.0f) : 90.0f;
    return {radius, radius, half};
}

// ME1's checks on one step from `from` to `to` (a pawn's location: the floor 1 m above to 3 m below; `to.z` set to the floor's rise):
// nullopt walks, else what refused it. `triggers`: the step moves his pawn (a conversation), so a trigger's edge refuses it.
std::optional<int> GuardStep(ue3::Object* pawn, ue3::Vector const& anchor, ue3::Vector const& from, ue3::Vector& to, bool triggers,
    std::uint32_t scene, std::string& which) {
    // (`walkguard floor off`, a broken run: no floor judged, the step keeps its height.)
    auto const floorHere = gWalkFloorOn ? WalkFloorZ(pawn, from) : std::nullopt;
    auto const floorThere = gWalkFloorOn ? WalkFloorZ(pawn, to) : std::nullopt;
    // No floor found under where he stands either: the trace can't judge this floor (ME2's Normandy deck answered no hit for every
    // step, here and there: research/97 section 3.2), so the step keeps its height and only the walls judge it. A floor here and
    // none there is an edge.
    if (floorHere && !floorThere) {
        which = "under the step";
        return kNoFloor;
    }
    if (floorHere && floorThere) {
        if (std::abs(*floorThere - *floorHere) > kWalkLedgeUnits) return kLedge;
        to.z = static_cast<float>(from.z + (*floorThere - *floorHere));
    } else if (gWalkFloorOn && !gWalkNoFloorLogged) {
        gWalkNoFloorLogged = true;
        log::Info("conversation world: scene {}: the walk's floor trace finds no floor under Shepard's place here: steps keep their height "
                  "(the walls still judge them)", scene);
    }
    // Walls, and a closed door (research/96 section 4): a door is an actor, which FastTrace's level geometry misses, so the step's line
    // is BlockerBetween's (actors too, people passed: cw::KeepClear walks round them) from his centre to 35 units past the step, the
    // eyes being ahead of it. `mevr convo walkguard doors off` is the world-only line (FastTrace: it walked through a closed door).
    if (!gWalkWallsOn) {
        // (`walkguard walls off`, a broken run: no wall judged.)
    } else if (gWalkDoorsOn) {
        double const dx = static_cast<double>(to.x) - from.x, dy = static_cast<double>(to.y) - from.y;
        double const len = std::hypot(dx, dy);
        ue3::Vector const ahead = len > 0.01 ? ue3::Vector{static_cast<float>(to.x + dx / len * 35.0), static_cast<float>(to.y + dy / len * 35.0), to.z} : to;
        if (Blocker const b = BlockerBetween(pawn, from, ahead); !b.name.empty()) {
            which = b.name;
            return kWall;
        }
    } else if (!LineOfSight(pawn, from, to)) {
        return kWall;
    }
    if (!triggers || WalkTriggerMode() == 0) return std::nullopt;
    std::uint64_t const now = GetTickCount64();
    if (gWalkTriggersFor != scene || now - gWalkTriggersMs > 5000 || Distance(anchor, gWalkTriggersAt) > 300.0) {
        GatherWalkTriggers(anchor, gSettings.leashUnits + 300.0, scene);
    }
    ue3::Vector const extent = WalkExtent(pawn);
    for (WalkTrigger const& t : gWalkTriggers) {
        if (!ue3::runtime::IsAlive(t.actor) || !ue3::runtime::IsAlive(t.component)) continue;
        if (WalkOverlaps(t, from, extent) != WalkOverlaps(t, to, extent)) {
            which = t.name;
            return kTrigger;
        }
    }
    return std::nullopt;
}

// The walk's own audit (lane RULES1; docs/scene-confidence-plan.md step 2, research/98 section 10): the path the player walked,
// judged after the fact and apart from the guard's verdict, so a guard that fails (or one of its checks switched off) shows. Each
// stretch of kWalkAuditUnits he walked (and the rest of one where the walk stops for 0.2 s): the line from its start to its end
// through a wall or a closed door (BlockerBetween: level geometry and actors, people passed), the floor under its end more than 60
// units above or below the floor under its start, or none there with one here (WalkFloorZ), and, where the walk moves his pawn (a
// conversation), the edge of a trigger the level's script listens to crossed, whatever worldMoveTriggers says (such a touch fires the
// level's script). Counted per scene (WalkStats::Audit), carried in the records (`player.walk.audit`), the scene's walk line and the
// live audit (`audit: walk-through-wall: ...`); judged by tools/scene_audit.py's walk-through-wall, walk-off-ledge and
// walk-across-trigger. A measure only: nothing here changes where he walks.
constexpr double kWalkAuditUnits = 25.0;
std::vector<WalkTrigger> gWalkAuditTriggers;  // the script's triggers near the circle, when the guard's list is another mode's
std::uint64_t gWalkAuditTriggersMs = 0;
std::uint32_t gWalkAuditTriggersFor = 0;
ue3::Vector gWalkAuditTriggersAt{};

std::string Flat(ue3::Vector const& v) {
    return std::format("({:.0f}, {:.0f}, {:.0f})", v.x, v.y, v.z);
}

void JudgeWalkStretch(WalkStats& w, ue3::Object* pawn, ue3::Vector const& from, ue3::Vector const& to, bool movesPawn,
    ue3::Vector const& anchor, std::uint32_t scene, double atS, bool moment, std::uint32_t serial) {
    WalkStats::Audit& a = w.audit;
    ++a.stretches;
    a.auditedUnits += std::hypot(static_cast<double>(to.x) - from.x, static_cast<double>(to.y) - from.y);
    char const* const guard = !gWalkGuardOn ? "off" : !gWalkWallsOn ? "on, its walls off" : !gWalkDoorsOn ? "on, its doors off" : "on";
    if (Blocker const b = BlockerBetween(pawn, from, to); !b.name.empty() && a.wall++ == 0) {
        a.wallBy = b.name;
        a.wallAtS = atS;
        AuditWalkTrip(moment, serial, "walk-through-wall", std::format("the walk passed {} {:.2f} m along a stretch {} -> {} (the guard {})",
            b.name, b.units / 100.0, Flat(from), Flat(to), guard), atS);
    }
    if (auto const here = WalkFloorZ(pawn, from)) {
        auto const there = WalkFloorZ(pawn, to);
        double const rise = there ? *there - *here : -300.0;
        if (std::abs(rise) > kWalkLedgeUnits) {
            a.ledgeUnits = std::max(a.ledgeUnits, std::abs(rise));
            if (a.ledge++ == 0) {
                a.ledgeAtS = atS;
                AuditWalkTrip(moment, serial, "walk-off-ledge", std::format("the floor {} along a stretch {} -> {} (the guard {}, its floor {})",
                    there ? std::format("{} {:.2f} m", rise > 0.0 ? "rose" : "dropped", std::abs(rise) / 100.0) : std::string("ended (none 3 m below)"),
                    Flat(from), Flat(to), gWalkGuardOn ? "on" : "off", gWalkFloorOn ? "on" : "off"), atS);
            }
        }
    }
    if (!movesPawn) return;
    // The script's triggers: the guard's list when it gathered the same (worldMoveTriggers 2) for this scene and place, else our own.
    std::uint64_t const now = GetTickCount64();
    bool const guardList = WalkTriggerMode() == 2 && gWalkTriggersFor == scene && now - gWalkTriggersMs <= 5000 &&
        Distance(anchor, gWalkTriggersAt) <= 300.0;
    if (!guardList && (gWalkAuditTriggersFor != scene || now - gWalkAuditTriggersMs > 5000 || Distance(anchor, gWalkAuditTriggersAt) > 300.0)) {
        unsigned all = 0;
        CollectWalkTriggers(gWalkAuditTriggers, anchor, gSettings.leashUnits + 300.0, true, all);
        gWalkAuditTriggersMs = now;
        gWalkAuditTriggersFor = scene;
        gWalkAuditTriggersAt = anchor;
    }
    ue3::Vector const extent = WalkExtent(pawn);
    for (WalkTrigger const& t : guardList ? gWalkTriggers : gWalkAuditTriggers) {
        if (!ue3::runtime::IsAlive(t.actor) || !ue3::runtime::IsAlive(t.component)) continue;
        bool const inside = WalkOverlaps(t, to, extent);
        if (WalkOverlaps(t, from, extent) == inside) continue;
        if (a.trigger++ == 0) {
            a.triggerBy = t.name;
            a.triggerAtS = atS;
            AuditWalkTrip(moment, serial, "walk-across-trigger", std::format("the walk {} {}, whose touch the level's script listens to, along a "
                "stretch {} -> {} (the guard {}, triggers {})", inside ? "stepped into" : "stepped out of", t.name, Flat(from), Flat(to),
                gWalkGuardOn ? "on" : "off", WalkTriggerMode() == 0 ? "none" : WalkTriggerMode() == 2 ? "the script's" : "all"), atS);
        }
        break;
    }
}

// One walked step into the audit: stretches of kWalkAuditUnits judged as they fill (a step that doesn't start where the last ended,
// the scene having moved him, starts a new one). `WalkAuditStop` judges the rest of one where the walk stopped.
void AuditWalkStep(WalkStats& w, ue3::Object* pawn, ue3::Vector const& from, ue3::Vector const& to, bool movesPawn, ue3::Vector const& anchor,
    std::uint32_t scene, double atS, bool moment, std::uint32_t serial) {
    WalkStats::Audit& a = w.audit;
    if (!a.have || Distance(a.last, from) > 2.0) {
        a.have = true;
        a.from = from;
        a.units = 0.0;
    }
    a.units += std::hypot(static_cast<double>(to.x) - from.x, static_cast<double>(to.y) - from.y);
    a.last = to;
    a.lastMs = GetTickCount64();
    if (a.units < kWalkAuditUnits) return;
    JudgeWalkStretch(w, pawn, a.from, to, movesPawn, anchor, scene, atS, moment, serial);
    a.from = to;
    a.units = 0.0;
}

void WalkAuditStop(WalkStats& w, ue3::Object* pawn, bool movesPawn, ue3::Vector const& anchor, std::uint32_t scene, double atS, bool moment,
    std::uint32_t serial) {
    WalkStats::Audit& a = w.audit;
    if (!a.have || a.units < 2.0 || GetTickCount64() - a.lastMs < 200) return;
    JudgeWalkStretch(w, pawn, a.from, a.last, movesPawn, anchor, scene, atS, moment, serial);
    a.from = a.last;
    a.units = 0.0;
}

std::string WalkAuditJson(WalkStats const& w) {
    WalkStats::Audit const& a = w.audit;
    return std::format("{{\"stretches\": {}, \"auditedM\": {:.2f}, \"throughWall\": {}, \"wallBy\": \"{}\", \"wallAtS\": {:.1f}, \"offLedge\": {}, "
                       "\"ledgeM\": {:.2f}, \"ledgeAtS\": {:.1f}, \"acrossTrigger\": {}, \"triggerBy\": \"{}\", \"triggerAtS\": {:.1f}}}",
        a.stretches, a.auditedUnits / 100.0, a.wall, JsonText(a.wallBy), a.wallAtS, a.ledge, a.ledgeUnits / 100.0, a.ledgeAtS, a.trigger,
        JsonText(a.triggerBy), a.triggerAtS);
}

// The stick now: `mevr convo walk` while it lasts, else the left controller's. `headYawDeg` and `from` (where the walk stands) turn a
// world-aimed test push into the stick that walks that way (cw::StepPlayer: forward (cos, sin) of the head's yaw, right (-sin, cos)).
std::pair<double, double> WalkStick(vr::controllers::State const& pads, double headYawDeg, ue3::Vector const& from) {
    if (WalkOverrideOn()) {
        std::optional<double> world = gWalkOverride.worldYawDeg;
        if (gWalkOverride.worldTo) {
            double const dx = gWalkOverride.worldTo->first - from.x, dy = gWalkOverride.worldTo->second - from.y;
            if (std::hypot(dx, dy) < 10.0) return {0.0, 0.0};  // there
            world = std::atan2(dy, dx) * (180.0 / 3.14159265358979323846);
        }
        if (world) {
            double const r = (*world - headYawDeg) * (3.14159265358979323846 / 180.0);
            return {std::sin(r), std::cos(r)};
        }
        return {gWalkOverride.x, gWalkOverride.y};
    }
    return pads.active ? std::pair<double, double>{pads.left.stickX, pads.left.stickY} : std::pair<double, double>{0.0, 0.0};
}

// The facts of cw::DecideWalk that every held scene shares; the scene's measures note the trigger mode they were taken under.
cw::WalkFacts SharedWalkFacts(WalkStats& w, double magnitude, std::uint32_t& cutSeen) {
    w.triggers = WalkTriggerMode();
    std::uint64_t const now = GetTickCount64();
    cw::WalkFacts f;
    f.magnitude = magnitude;
    f.black = gBlackMs != 0 && now - gBlackMs < 1500;  // the game's black now or within 1.5 s (the black move's own window)
    f.riding = gRide.movedMs != 0 && now - gRide.movedMs < 300;
    f.action = scene_action::OwnsArms();
    f.cut = gCutSerial != cutSeen;
    cutSeen = gCutSerial;
    return f;
}

// The seconds the walk was held (by the rule's hold), logged once per hold and scene.
void NoteWalkHeld(WalkStats& w, cw::WalkHold hold, double dt, char const* what, std::uint32_t serial) {
    int const i = static_cast<int>(hold);
    w.holdS[i] += dt;
    if (!w.logged[i]) {
        w.logged[i] = true;
        log::Info("conversation world: {} {}: the stick is pushed and doesn't walk: {}", what, serial, cw::Name(hold));
    }
}

void NoteWalkRefused(WalkStats& w, int refused, std::string const& which, double dt, char const* what, std::uint32_t serial) {
    w.refusedS[refused] += dt;
    if (w.refusals[refused]++ == 0) {
        log::Info("conversation world: {} {}: the walk stops: {}{} (ME1's worldMove guard)", what, serial, kRefusedNames[refused],
            which.empty() ? std::string() : ": " + which);
    }
    if (refused == kTrigger && w.trigger.empty()) w.trigger = which;
}

// A conversation held in the world: the stick walks the pin (Shepard's pawn, put there each camera update).
void WalkConversationTick(ue3::Object* controller, ue3::Object* pawn, vr::controllers::State const& pads, double yawDeg, double dt) {
    WalkStats& w = gC.walk;
    w.heldS += dt;
    bool const wheelUp = WheelUp(controller);
    if (wheelUp) w.wheelUpS += dt;
    if (gWalkApartFor != gC.serial) {
        gWalkApartFor = gC.serial;
        gWalkApart = {};
    }
    // Where the walk stands: the pin, or with `walkpin hold` the view's own place off it (the pin itself stays).
    ue3::Vector const walker = gWalkPinHeld ? ue3::Vector{gC.pin.x + gWalkApart.x, gC.pin.y + gWalkApart.y, gC.pin.z} : gC.pin;
    auto const [sx, sy] = WalkStick(pads, yawDeg, walker);
    double const magnitude = std::hypot(sx, sy);
    bool const pushed = magnitude > kWalkPushed;
    if (pushed) w.stickS += dt;
    // The circle: around where the conversation began, following where the scene walks him (a walk-and-talk). Followed every tick,
    // the walk held or not: a scene that walks him while the wheel is up or the walk is held is still one continuous walk.
    std::optional<cw::Vec3> const wants = gC.sceneWantsShepard ? std::optional<cw::Vec3>(cw::Vec3{gC.sceneWants.x, gC.sceneWants.y, gC.sceneWants.z})
                                                               : std::nullopt;
    cw::Vec3 const anchor = cw::FollowSceneWalk(gC.circleFollow, {gC.start.x, gC.start.y, gC.start.z}, wants);
    ue3::Vector const centre{static_cast<float>(anchor.x), static_cast<float>(anchor.y), static_cast<float>(anchor.z)};
    double const atS = static_cast<double>(GetTickCount64() - gC.startMs) / 1000.0;
    WalkAuditStop(w, pawn, true, centre, gC.serial, atS, false, gC.serial);  // (the rest of a stretch where the walk stopped)
    cw::WalkFacts facts = SharedWalkFacts(w, magnitude, gC.walkCutSeen);
    facts.wheelUp = wheelUp;
    facts.seated = SeatStick(gC.seat, gC.seatPlace);
    cw::WalkDecision const d = cw::DecideWalk(gC.latch, facts);
    if (!d.walks) {
        ++gC.wheelHeld;
        if (pushed) NoteWalkHeld(w, d.hold, dt, "conversation", gC.serial);
        return;
    }
    cw::Vec3 const from{walker.x, walker.y, walker.z};
    cw::PlayerStep const step = cw::StepPlayer(from, anchor, gSettings.leashUnits, sx, sy, yawDeg, gSettings.speedUnitsPerS, dt);
    if (!step.moved) {
        // (on the edge, StepPlayer's slide can leave him a hair outside it: a step outward is then refused without atLeash)
        if (pushed && (step.atLeash || std::hypot(from.x - anchor.x, from.y - anchor.y) >= gSettings.leashUnits - 1.0)) w.leashS += dt;
        return;
    }
    // Not through people: the conversation's, and since research/97 the squad and the owner too (ME1's).
    std::vector<cw::Vec3> people;
    ue3::Object* const player = gPlayer.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    auto add = [&](ue3::Object* actor) {
        if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor)) return;
        if (auto const at = player::Location(actor)) people.push_back({at->x, at->y, at->z});
    };
    for (ue3::Object* const actor : Speakers(gC.controller, player)) add(actor);
    if (gWalkGuardOn) {
        for (ue3::Object* const m : SquadPawns()) add(m);
        add(gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr));
    }
    // The clearance is the drawn eyes' (with the guard): ME3 draws the eyes about 0.3 m ahead of his pawn (research/le2-conversations-
    // in-world.md 9.3), so 0.7 m from the pin put the eyes 0.41 m from Avina's face (research/97 section 3, `too-close`).
    cw::Vec3 eye{0.0, 0.0, 0.0};
    if (gWalkGuardOn && gDrawnEyes) eye = {gDrawnEyes->x - walker.x, gDrawnEyes->y - walker.y, 0.0};
    if (std::hypot(eye.x, eye.y) > 80.0) eye = {0.0, 0.0, 0.0};  // (a view walking apart: the pin's own clearance)
    cw::ClearStep clear = cw::KeepClear({from.x + eye.x, from.y + eye.y, from.z}, {step.place.x + eye.x, step.place.y + eye.y, from.z}, people,
        gSettings.clearUnits);
    clear.place = {clear.place.x - eye.x, clear.place.y - eye.y, clear.place.z};
    if (!clear.moved) {
        if (pushed) w.peopleS += dt;
        return;
    }
    ue3::Vector to{static_cast<float>(clear.place.x), static_cast<float>(clear.place.y), gC.pin.z};
    if (gWalkGuardOn) {
        std::string which;
        // (the step moves his pawn: the triggers count, by WalkTriggerMode: the key or `mevr convo walktriggers`)
        if (std::optional<int> const refused = GuardStep(pawn, centre, walker, to, true, gC.serial, which)) {
            NoteWalkRefused(w, *refused, which, dt, "conversation", gC.serial);
            return;
        }
    }
    double const moved = std::hypot(static_cast<double>(to.x) - walker.x, static_cast<double>(to.y) - walker.y);
    gC.walkedUnits += moved;
    w.walkedUnits += moved;
    if (wheelUp) w.wheelUpWalkedUnits += moved;
    if (pushed) w.walkedS += dt;
    if (moved > 0.5) gC.walkMovedMs = GetTickCount64();
    AuditWalkStep(w, pawn, walker, to, true, centre, gC.serial, atS, false, gC.serial);
    if (gWalkPinHeld) {
        // The broken run: the view walks (WalkViewApart, added to the held place), his pawn stays where it is.
        gWalkApart.x += to.x - walker.x;
        gWalkApart.y += to.y - walker.y;
        return;
    }
    gC.pin = to;
}

// The view's place off the pin under `mevr convo walkpin hold` (zero by the rule): SequelConversationWorld adds it to the held place
// (pin + the eyes' offset), apart from the eyes' offset, which the opening and the seat set again as they go.
ue3::Vector WalkViewApart() {
    return gWalkPinHeld && gWalkApartFor == gC.serial ? gWalkApart : ue3::Vector{};
}

// A moment held in the world: the stick walks the view alone (the script's Shepard is his), inside the circle round his place.
void WalkMomentTick(ue3::Object* pawn, ue3::Vector const& shepardAt, vr::controllers::State const& pads, double yawDeg, double dt) {
    WalkStats& w = gM.walk;
    w.heldS += dt;
    auto const [sx, sy] = WalkStick(pads, yawDeg, gM.feet);
    double const magnitude = std::hypot(sx, sy);
    bool const pushed = magnitude > kWalkPushed;
    if (pushed) w.stickS += dt;
    double const atS = static_cast<double>(GetTickCount64() - gM.startMs) / 1000.0;
    WalkAuditStop(w, pawn, false, shepardAt, 0x10000u + gM.serial, atS, true, gM.serial);  // (the view walks alone: no trigger is touched)
    cw::WalkFacts facts = SharedWalkFacts(w, magnitude, gM.walkCutSeen);
    // ME1's "the stick walks everywhere but a seat" (its MovePlayer), in moments too since research/97 (the walk guard's).
    facts.seated = gWalkGuardOn && SeatHolding(gM.seat, gM.seatPlace);
    cw::WalkDecision const d = cw::DecideWalk(gM.latch, facts);
    if (!d.walks) {
        if (pushed) NoteWalkHeld(w, d.hold, dt, "moment", gM.serial);
        return;
    }
    cw::Vec3 const from{gM.feet.x, gM.feet.y, gM.feet.z};
    cw::PlayerStep const step = cw::StepPlayer(from, {shepardAt.x, shepardAt.y, shepardAt.z}, gSettings.leashUnits, sx, sy, yawDeg,
        gSettings.speedUnitsPerS, dt);
    if (!step.moved) {
        if (pushed && (step.atLeash || std::hypot(from.x - shepardAt.x, from.y - shepardAt.y) >= gSettings.leashUnits - 1.0)) w.leashS += dt;
        return;
    }
    cw::Vec3 next = step.place;
    if (gWalkGuardOn) {
        // ME1's moment walk keeps clear of the people shown near the player and their heads (research/69 item 38).
        std::vector<cw::Vec3> people;
        for (ue3::Object* const o : NearPawns(player::Controller(), V(gM.feet), 400.0, 8)) {
            if (o == pawn) continue;
            if (auto const at = player::Location(o)) people.push_back({at->x, at->y, at->z});
        }
        cw::ClearStep const clear = cw::KeepClear(from, {next.x, next.y, from.z}, people, gSettings.clearUnits);
        if (!clear.moved) {
            if (pushed) w.peopleS += dt;
            return;
        }
        next = clear.place;
    }
    ue3::Vector to{static_cast<float>(next.x), static_cast<float>(next.y), gM.feet.z};
    if (gWalkGuardOn) {
        std::string which;
        if (std::optional<int> const refused = GuardStep(pawn, shepardAt, gM.feet, to, false, 0x10000u + gM.serial, which)) {
            NoteWalkRefused(w, *refused, which, dt, "moment", gM.serial);
            return;
        }
    }
    double const moved = std::hypot(static_cast<double>(to.x) - gM.feet.x, static_cast<double>(to.y) - gM.feet.y);
    gM.walkedUnits += moved;
    w.walkedUnits += moved;
    if (pushed) w.walkedS += dt;
    AuditWalkStep(w, pawn, gM.feet, to, false, shepardAt, 0x10000u + gM.serial, atS, true, gM.serial);
    gM.feet = to;
}

std::string WalkSummary(WalkStats const& w, char const* what, std::uint32_t serial) {
    std::string held;
    for (int i = 1; i < 7; ++i) {
        if (w.holdS[i] > 0.0) held += std::format("{}{} {:.1f} s", held.empty() ? "" : ", ", cw::Name(static_cast<cw::WalkHold>(i)), w.holdS[i]);
    }
    for (int i = 0; i < 4; ++i) {
        if (w.refusedS[i] > 0.0) held += std::format("{}{} {:.1f} s", held.empty() ? "" : ", ", kRefusedNames[i], w.refusedS[i]);
    }
    if (w.leashS > 0.0) held += std::format("{}the circle's edge {:.1f} s", held.empty() ? "" : ", ", w.leashS);
    if (w.peopleS > 0.0) held += std::format("{}a person in the way {:.1f} s", held.empty() ? "" : ", ", w.peopleS);
    // (`m of it with the wheel up` is a check: the wheel up keeps the stick, so it reads 0.)
    // (The audit's part: the walked path judged apart from the guard; through 0 / off 0 / across 0 is what the guard promises.)
    WalkStats::Audit const& a = w.audit;
    return std::format("walk: {} {}: held {:.1f} s (the wheel up {:.1f} s); the stick pushed {:.1f} s, walked {:.1f} s ({:.2f} m, {:.2f} m of it with "
                       "the wheel up); held: {}{} (guard {}; triggers {}); audited {:.2f} m in {} stretches: through a wall or door {}{}, off a "
                       "ledge {}, across the script's trigger {}{}",
        what, serial, w.heldS, w.wheelUpS, w.stickS, w.walkedS, w.walkedUnits / 100.0, w.wheelUpWalkedUnits / 100.0,
        held.empty() ? std::string("never") : held, w.trigger.empty() ? std::string() : " (the trigger " + w.trigger + ")",
        !gWalkGuardOn ? "off" : gWalkFloorOn && gWalkWallsOn && gWalkDoorsOn ? "on"
            : std::format("on, but {}{}{}off", gWalkFloorOn ? "" : "the floor ", gWalkWallsOn ? "" : "the walls ", gWalkDoorsOn ? "" : "the doors "),
        [&] {
            int const mode = w.triggers < 0 ? WalkTriggerMode() : w.triggers;
            return mode == 0 ? "none" : mode == 2 ? "the script's" : "all";
        }(),
        a.auditedUnits / 100.0, a.stretches, a.wall, a.wallBy.empty() ? std::string() : " (" + a.wallBy + ")", a.ledge, a.trigger,
        a.triggerBy.empty() ? std::string() : " (" + a.triggerBy + ")");
}

// The records' `player.walk` (research/97): the guard, the circle, this scene's measures so far.
std::string WalkJson(bool moment) {
    WalkStats const& w = moment ? gM.walk : gC.walk;
    std::string holds;
    for (int i = 1; i < 7; ++i) {
        if (w.holdS[i] > 0.0) holds += std::format("{}\"{}\": {:.2f}", holds.empty() ? "" : ", ", cw::Name(static_cast<cw::WalkHold>(i)), w.holdS[i]);
    }
    for (int i = 0; i < 4; ++i) {
        if (w.refusedS[i] > 0.0) holds += std::format("{}\"{}\": {:.2f}", holds.empty() ? "" : ", ", kRefusedNames[i], w.refusedS[i]);
    }
    if (w.leashS > 0.0) holds += std::format("{}\"the circle's edge\": {:.2f}", holds.empty() ? "" : ", ", w.leashS);
    if (w.peopleS > 0.0) holds += std::format("{}\"a person in the way\": {:.2f}", holds.empty() ? "" : ", ", w.peopleS);
    cw::Vec3 const centre = moment ? cw::Vec3{} : (gC.circleFollow.have ? gC.circleFollow.centre : cw::Vec3{gC.start.x, gC.start.y, gC.start.z});
    // (`guardChecks`: the guard's checks a test switch left on; `audit`: the walk audit's verdicts, lane RULES1.)
    return std::format("{{\"guard\": {}, \"guardChecks\": {{\"floor\": {}, \"walls\": {}, \"doors\": {}, \"triggers\": {}}}, "
                       "\"heldS\": {:.2f}, \"wheelUpS\": {:.2f}, \"stickS\": {:.2f}, \"walkedS\": {:.2f}, "
                       "\"walkedM\": {:.2f}, \"wheelUpWalkedM\": {:.2f}, \"held\": {{{}}}, \"circle\": {}, \"followedM\": {:.2f}, \"audit\": {}}}",
        gWalkGuardOn ? "true" : "false", gWalkFloorOn ? "true" : "false", gWalkWallsOn ? "true" : "false", gWalkDoorsOn ? "true" : "false",
        WalkTriggerMode(), w.heldS, w.wheelUpS, w.stickS,
        w.walkedS, w.walkedUnits / 100.0, w.wheelUpWalkedUnits / 100.0, holds,
        moment ? std::string("null") : P3(ik::Vec3{centre.x, centre.y, centre.z}), moment ? 0.0 : gC.circleFollow.followedUnits / 100.0,
        WalkAuditJson(w));
}

// `mevr convo walk|walktriggers|walkguard|walkpin|bodyaway|walking` (research/97).
std::optional<std::string> WalkConsole(std::string const& a) {
    if (a.rfind("walktriggers", 0) == 0) {
        std::string v = a.substr(12);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "all") gWalkTriggersOverride = 1;
        else if (v == "script") gWalkTriggersOverride = 2;
        else if (v == "off") gWalkTriggersOverride = 0;
        else if (v == "auto") gWalkTriggersOverride.reset();
        gWalkTriggersFor = 0;  // gathered again at the next step
        RefreshSettings();
        int const mode = WalkTriggerMode();
        return std::format("conversation world: the walk's triggers: {} ({})", mode == 0 ? "none" : mode == 2 ? "only those the level's script listens to"
            : "every trigger and volume (ME1's)", gWalkTriggersOverride ? "mevr convo walktriggers" : "[Cinematics] worldMoveTriggers");
    }
    if (a.rfind("walkguard", 0) == 0) {
        std::string v = a.substr(9);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gWalkGuardOn = v == "on";
        // `walkguard doors on|off` (research/96 section 4): the walls' line counts a closed door (an actor) or level geometry only.
        if (v == "doors on" || v == "doors off") gWalkDoorsOn = v == "doors on";
        // `walkguard floor|walls on|off` (lane RULES1): one of the guard's checks off, the broken runs of the walk audit's rules.
        if (v == "floor on" || v == "floor off") gWalkFloorOn = v == "floor on";
        if (v == "walls on" || v == "walls off") gWalkWallsOn = v == "walls on";
        return std::format("conversation world: the walk's guard {} (floor {}, walls {}, triggers {}, the squad and the owner clear, the seat "
                           "in moments: ME1's; off is the sequels' walk before research/97)", gWalkGuardOn ? "on" : "off",
            gWalkFloorOn ? "judged" : "not judged (walkguard floor off)",
            !gWalkWallsOn ? "not judged (walkguard walls off)" : gWalkDoorsOn ? "and closed doors" : "of level geometry only (walkguard doors off)",
            gSettings.moveTriggers ? "kept" : "free (worldMoveTriggers = 0)");
    }
    if (a.rfind("bodyaway", 0) == 0) {
        std::string v = a.substr(8);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") {
            gBodyAwayTestOff = v == "off";
            log::Info("conversation world: the body follower in held scenes {} (mevr convo bodyaway {})",
                gBodyAwayTestOff ? "off (a broken run: his body stays the pawn's wherever the view stands)" : "on (the rule)", v);
        }
        return std::format("conversation world: the body follower in held scenes {}", gBodyAwayTestOff
            ? "off (the broken run: his body stays the pawn's wherever the view stands)" : "on (the rule: his body under the view)");
    }
    if (a.rfind("walkpin", 0) == 0) {
        std::string v = a.substr(7);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "hold" || v == "follow") {
            gWalkPinHeld = v == "hold";
            log::Info("conversation world: the walk's pin {} (mevr convo walkpin {})", gWalkPinHeld
                ? "held: the stick walks the view alone, Shepard's pawn stays (a broken run: eyes-off-body must catch it)" : "follows the walk (the rule)", v);
        }
        return std::format("conversation world: the walk's pin {} ({:.2f} m apart this conversation)", gWalkPinHeld
            ? "held (the broken run: the view walks off his body)" : "follows the walk (the rule)", std::hypot(gWalkApart.x, gWalkApart.y) / 100.0);
    }
    if (a == "walking") {
        return std::format("conversation world: {}; {}; the circle {:.1f} m, {:.2f} m/s with the wheel down, {:.2f} m clear of people",
            gC.on ? WalkSummary(gC.walk, "conversation", gC.serial) : std::string("no conversation"),
            gM.on ? WalkSummary(gM.walk, "moment", gM.serial) : std::string("no moment"), gSettings.leashUnits / 100.0,
            gSettings.speedUnitsPerS / 100.0, gSettings.clearUnits / 100.0);
    }
    if (a.rfind("walk", 0) == 0) {
        std::istringstream in(a.substr(4));
        std::string first;
        in >> first;
        if (first == "off") {
            gWalkOverride = {};
            return std::string("conversation world: the test stick let go");
        }
        if (first == "toward" || first == "to") {
            // A world-aimed push (lane RULES1's broken runs: the walk sent at a wall, a door, a ledge or a trigger by the set).
            double wa = 0.0, wb = 0.0;
            float seconds = 3.0f;
            in >> wa;
            if (first == "to") in >> wb;
            in >> seconds;
            seconds = std::clamp(seconds, 0.1f, 60.0f);
            gWalkOverride = {};
            if (first == "to") gWalkOverride.worldTo = std::pair<double, double>{wa, wb};
            else gWalkOverride.worldYawDeg = wa;
            gWalkOverride.untilMs = GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f);
            std::string const where = first == "to" ? std::format("to ({:.0f}, {:.0f})", wa, wb) : std::format("toward yaw {:.0f}", wa);
            log::Info("conversation world: the test stick {} for {:.1f} s (mevr convo walk {})", where, seconds, first);
            return std::format("conversation world: the stick walks {} for {:.1f} s", where, seconds);
        }
        float x = 0.0f, y = 0.0f, seconds = 3.0f;
        std::istringstream(first) >> x;
        in >> y;
        in >> seconds;
        seconds = std::clamp(seconds, 0.1f, 60.0f);
        gWalkOverride = {std::clamp(x, -1.0f, 1.0f), std::clamp(y, -1.0f, 1.0f), GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f)};
        log::Info("conversation world: the test stick ({:.2f}, {:.2f}) for {:.1f} s (mevr convo walk)", gWalkOverride.x, gWalkOverride.y, seconds);
        return std::format("conversation world: the stick ({:.2f}, {:.2f}) for {:.1f} s", gWalkOverride.x, gWalkOverride.y, seconds);
    }
    return std::nullopt;
}
