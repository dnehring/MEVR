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
// When the stick walks is cw::DecideWalk's: today's rule (the wheel up keeps the stick, latched after a pick, never out of a seat)
// or, behind [Cinematics] worldWalkWheelUp / `mevr convo walkrule always`, the owner's direction of 2026-11-28 (the wheel up walks at
// worldMoveWheelSpeedMS, held only where imperative; the circle follows a walk-and-talk, cw::FollowSceneWalk).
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
struct WalkOverride {
    float x = 0.0f;
    float y = 0.0f;
    std::uint64_t untilMs = 0;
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

void GatherWalkTriggers(ue3::Vector const& anchor, double reach, std::uint32_t scene) {
    gWalkTriggers.clear();
    gWalkTriggersMs = GetTickCount64();
    gWalkTriggersAt = anchor;
    bool const first = gWalkTriggersFor != scene;
    gWalkTriggersFor = scene;
    if (gWalkPointCheck.Get() == nullptr || gWalkCollision.Get() == nullptr) return;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Vector const box{static_cast<float>(reach), static_cast<float>(reach), 400.0f};
    std::int32_t const n = r.ObjectCount();
    bool const scriptOnly = WalkTriggerMode() == 2;
    std::vector<ue3::Object*> listened;  // the triggers an armed touch event of the level's script names
    unsigned all = 0;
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
        gWalkTriggers.push_back(std::move(t));
    }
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
    auto const floorHere = WalkFloorZ(pawn, from);
    auto const floorThere = WalkFloorZ(pawn, to);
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
    } else if (!gWalkNoFloorLogged) {
        gWalkNoFloorLogged = true;
        log::Info("conversation world: scene {}: the walk's floor trace finds no floor under Shepard's place here: steps keep their height "
                  "(the walls still judge them)", scene);
    }
    // Walls, and a closed door (research/96 section 4): a door is an actor, which FastTrace's level geometry misses, so the step's line
    // is BlockerBetween's (actors too, people passed: cw::KeepClear walks round them) from his centre to 35 units past the step, the
    // eyes being ahead of it. `mevr convo walkguard doors off` is the world-only line (FastTrace: it walked through a closed door).
    if (gWalkDoorsOn) {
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

// The stick now: `mevr convo walk` while it lasts, else the left controller's.
std::pair<double, double> WalkStick(vr::controllers::State const& pads) {
    if (WalkOverrideOn()) return {gWalkOverride.x, gWalkOverride.y};
    return pads.active ? std::pair<double, double>{pads.left.stickX, pads.left.stickY} : std::pair<double, double>{0.0, 0.0};
}

// The facts of cw::DecideWalk that every held scene shares; the scene's measures note the rule they were taken under.
cw::WalkFacts SharedWalkFacts(WalkStats& w, double magnitude, std::uint32_t& cutSeen) {
    w.always = gSettings.walkRule == cw::WalkRule::Always;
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
        log::Info("conversation world: {} {}: the stick is pushed and doesn't walk: {} (walk rule: {})", what, serial, cw::Name(hold),
            cw::Name(gSettings.walkRule));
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
    auto const [sx, sy] = WalkStick(pads);
    double const magnitude = std::hypot(sx, sy);
    bool const pushed = magnitude > kWalkPushed;
    if (pushed) w.stickS += dt;
    cw::WalkFacts facts = SharedWalkFacts(w, magnitude, gC.walkCutSeen);
    facts.wheelUp = wheelUp;
    facts.seated = SeatStick(gC.seat, gC.seatPlace);
    double const wheelScale = gSettings.speedUnitsPerS > 0.0 ? gSettings.wheelUpSpeedUnitsPerS / gSettings.speedUnitsPerS : 0.5;
    cw::WalkDecision const d = cw::DecideWalk(gC.latch, facts, gSettings.walkRule, wheelScale);
    if (!d.walks) {
        ++gC.wheelHeld;
        if (pushed) NoteWalkHeld(w, d.hold, dt, "conversation", gC.serial);
        return;
    }
    // The circle: around where the conversation began; under the owner's direction it follows where the scene walks him.
    std::optional<cw::Vec3> const wants = gC.sceneWantsShepard ? std::optional<cw::Vec3>(cw::Vec3{gC.sceneWants.x, gC.sceneWants.y, gC.sceneWants.z})
                                                               : std::nullopt;
    cw::Vec3 const anchor = cw::FollowSceneWalk(gC.circleFollow, {gC.start.x, gC.start.y, gC.start.z}, wants, gSettings.walkRule);
    cw::Vec3 const from{gC.pin.x, gC.pin.y, gC.pin.z};
    cw::PlayerStep const step = cw::StepPlayer(from, anchor, gSettings.leashUnits, sx, sy, yawDeg, gSettings.speedUnitsPerS * d.speedScale, dt);
    if (!step.moved) {
        if (pushed && step.atLeash) w.leashS += dt;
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
    if (gWalkGuardOn && gDrawnEyes) eye = {gDrawnEyes->x - gC.pin.x, gDrawnEyes->y - gC.pin.y, 0.0};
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
        ue3::Vector const centre{static_cast<float>(anchor.x), static_cast<float>(anchor.y), static_cast<float>(anchor.z)};
        // (the step moves his pawn: the triggers count, by WalkTriggerMode: the key or `mevr convo walktriggers`)
        if (std::optional<int> const refused = GuardStep(pawn, centre, gC.pin, to, true, gC.serial, which)) {
            NoteWalkRefused(w, *refused, which, dt, "conversation", gC.serial);
            return;
        }
    }
    double const moved = std::hypot(static_cast<double>(to.x) - gC.pin.x, static_cast<double>(to.y) - gC.pin.y);
    gC.walkedUnits += moved;
    w.walkedUnits += moved;
    if (wheelUp) w.wheelUpWalkedUnits += moved;
    if (pushed) w.walkedS += dt;
    if (moved > 0.5) gC.walkMovedMs = GetTickCount64();
    gC.pin = to;
}

// A moment held in the world: the stick walks the view alone (the script's Shepard is his), inside the circle round his place.
void WalkMomentTick(ue3::Object* pawn, ue3::Vector const& shepardAt, vr::controllers::State const& pads, double yawDeg, double dt) {
    WalkStats& w = gM.walk;
    w.heldS += dt;
    auto const [sx, sy] = WalkStick(pads);
    double const magnitude = std::hypot(sx, sy);
    bool const pushed = magnitude > kWalkPushed;
    if (pushed) w.stickS += dt;
    cw::WalkFacts facts = SharedWalkFacts(w, magnitude, gM.walkCutSeen);
    // ME1's "the stick walks everywhere but a seat" (its MovePlayer), in moments too since research/97 (the walk guard's).
    facts.seated = gWalkGuardOn && SeatHolding(gM.seat, gM.seatPlace);
    cw::WalkDecision const d = cw::DecideWalk(gM.latch, facts, gSettings.walkRule, 1.0);
    if (!d.walks) {
        if (pushed) NoteWalkHeld(w, d.hold, dt, "moment", gM.serial);
        return;
    }
    cw::Vec3 const from{gM.feet.x, gM.feet.y, gM.feet.z};
    cw::PlayerStep const step = cw::StepPlayer(from, {shepardAt.x, shepardAt.y, shepardAt.z}, gSettings.leashUnits, sx, sy, yawDeg,
        gSettings.speedUnitsPerS * d.speedScale, dt);
    if (!step.moved) {
        if (pushed && step.atLeash) w.leashS += dt;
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
    return std::format("walk: {} {}: held {:.1f} s (the wheel up {:.1f} s); the stick pushed {:.1f} s, walked {:.1f} s ({:.2f} m, {:.2f} m of it with "
                       "the wheel up); held: {}{} (walk rule: {}; guard {}; triggers {})",
        what, serial, w.heldS, w.wheelUpS, w.stickS, w.walkedS, w.walkedUnits / 100.0, w.wheelUpWalkedUnits / 100.0,
        held.empty() ? std::string("never") : held, w.trigger.empty() ? std::string() : " (the trigger " + w.trigger + ")",
        (w.triggers < 0 ? gSettings.walkRule == cw::WalkRule::Always : w.always) ? "always" : "wheel down", gWalkGuardOn ? "on" : "off",
        [&] {
            int const mode = w.triggers < 0 ? WalkTriggerMode() : w.triggers;
            return mode == 0 ? "none" : mode == 2 ? "the script's" : "all";
        }());
}

// The records' `player.walk` (research/97): the rule, the circle, this scene's measures so far.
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
    cw::Vec3 const centre = moment ? cw::Vec3{} : (gC.circleFollow.have && gSettings.walkRule == cw::WalkRule::Always ? gC.circleFollow.centre
                                                                                                                     : cw::Vec3{gC.start.x, gC.start.y, gC.start.z});
    return std::format("{{\"rule\": \"{}\", \"guard\": {}, \"heldS\": {:.2f}, \"wheelUpS\": {:.2f}, \"stickS\": {:.2f}, \"walkedS\": {:.2f}, "
                       "\"walkedM\": {:.2f}, \"wheelUpWalkedM\": {:.2f}, \"held\": {{{}}}, \"circle\": {}, \"followedM\": {:.2f}}}",
        (w.triggers < 0 ? gSettings.walkRule == cw::WalkRule::Always : w.always) ? "always" : "wheel", gWalkGuardOn ? "true" : "false",
        w.heldS, w.wheelUpS, w.stickS,
        w.walkedS, w.walkedUnits / 100.0, w.wheelUpWalkedUnits / 100.0, holds,
        moment ? std::string("null") : P3(ik::Vec3{centre.x, centre.y, centre.z}), moment ? 0.0 : gC.circleFollow.followedUnits / 100.0);
}

// `mevr convo walk|walkrule|walkguard|walking` (research/97).
std::optional<std::string> WalkConsole(std::string const& a) {
    if (a.rfind("walkrule", 0) == 0) {
        std::string v = a.substr(8);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "auto") gWalkRuleOverride.reset();
        else if (!v.empty()) gWalkRuleOverride = cw::ParseWalkRule(v, cw::WalkRule::WheelDown);
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: the walk rule {} ({}); the wheel-up speed {:.2f} m/s of {:.2f}", cw::Name(gSettings.walkRule),
            gWalkRuleOverride ? "mevr convo walkrule" : "[Cinematics] worldWalkWheelUp", gSettings.wheelUpSpeedUnitsPerS / 100.0,
            gSettings.speedUnitsPerS / 100.0);
    }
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
        return std::format("conversation world: the walk's guard {} (floor, walls {}, triggers {}, the squad and the owner clear, the seat "
                           "in moments: ME1's; off is the sequels' walk before research/97)", gWalkGuardOn ? "on" : "off",
            gWalkDoorsOn ? "and closed doors" : "of level geometry only (walkguard doors off)",
            gSettings.moveTriggers ? "kept" : "free (worldMoveTriggers = 0)");
    }
    if (a == "walking") {
        return std::format("conversation world: {}; {}; the circle {:.1f} m, {:.2f} m/s ({:.2f} with the wheel up), {:.2f} m clear of people",
            gC.on ? WalkSummary(gC.walk, "conversation", gC.serial) : std::string("no conversation"),
            gM.on ? WalkSummary(gM.walk, "moment", gM.serial) : std::string("no moment"), gSettings.leashUnits / 100.0,
            gSettings.speedUnitsPerS / 100.0, gSettings.wheelUpSpeedUnitsPerS / 100.0, gSettings.clearUnits / 100.0);
    }
    if (a.rfind("walk", 0) == 0) {
        std::istringstream in(a.substr(4));
        std::string first;
        in >> first;
        if (first == "off") {
            gWalkOverride = {};
            return std::string("conversation world: the test stick let go");
        }
        float x = 0.0f, y = 0.0f, seconds = 3.0f;
        std::istringstream(first) >> x;
        in >> y;
        in >> seconds;
        seconds = std::clamp(seconds, 0.1f, 60.0f);
        gWalkOverride = {std::clamp(x, -1.0f, 1.0f), std::clamp(y, -1.0f, 1.0f), GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f)};
        log::Info("conversation world: the test stick ({:.2f}, {:.2f}) for {:.1f} s (mevr convo walk)", gWalkOverride.x, gWalkOverride.y, seconds);
        return std::format("conversation world: the stick ({:.2f}, {:.2f}) for {:.1f} s (walk rule: {})", gWalkOverride.x, gWalkOverride.y, seconds,
            cw::Name(gSettings.walkRule));
    }
    return std::nullopt;
}
