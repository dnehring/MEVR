// SPDX-License-Identifier: MIT
// game/SequelConversationWorld's walk in a scene held in the world: the sequels' adapter (included by SequelConversationWorld.cpp
// after SequelCircle.inc; research/97, lane AUD3, 2026-11-28; one guard for the three games since lane WALK2, 2026-11-30).
//
// The rule is ME1's (research/59 "Walking during conversations", research/69 items 5 and 38; game/ConversationWorld's MovePlayer):
// the left stick walks Shepard's pawn (in a conversation: the pin) or the view alone (in a moment) along the head's facing at
// worldMoveSpeedMS inside worldMoveLeashM of the circle's centre (cw::StepPlayer), never within worldMoveClearM of the scene's people,
// the squad or the owner (cw::KeepClearAtEyes: from the drawn eyes), and as the walk's guard allows: the floor, the walls and closed
// doors, a level trigger's edge in a step that moves his pawn (worldMoveTriggers), and since lane WALK2 a drop just ahead of the step
// and of the drawn eyes. The guard and the walk's own audit are one module for the three games (game/ConversationWalk, the rules in
// core/vr/WalkGuard); this file says what the sequels know: the pin and the view's feet, the drawn eyes, the circle, the people,
// the seat, the game's black, a ride and a scene action. `mevr convo walkguard off` is the sequels' walk before research/97 (the
// broken run: no guard, no squad nor owner kept clear, no seat in moments).
// When the stick walks is cw::DecideWalk's, the one rule the owner approved on 2026-11-28 (research/97 section 5.6): the wheel up
// keeps the stick, latched after a pick (and through a cut) until let go, and no walk while seated, during the game's black (and
// 1.5 s after), on a moving lift or ride, or while a scene action has his hands; the circle follows a walk-and-talk
// (cw::FollowSceneWalk).
// What the player met is measured (cw::WalkStats: the seconds he pushed the stick and it walked, or was held and why), logged at each
// scene's end, carried in the records from above (`player.walk`) and printed by `mevr convo walking`.

namespace cwalk = conversation_walk;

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
    // `mevr convo walk mark [s]`: straight at the scene's current place for Shepard (the walk-in's floor marker, gC.scenePlace),
    // aimed again each tick as the scene moves it: a player following the markers, so a run measures what a player walks.
    bool toMark = false;
};
WalkOverride gWalkOverride;  // `mevr convo walk <x> <y> [seconds] | off`: ME1's test aid, the stick without controllers
bool WalkOverrideOn() {
    return gWalkOverride.untilMs > GetTickCount64();
}

constexpr double kWalkPushed = 0.3;  // a push the player means (ME1's stickUsed)

// The legs walk while the stick walks him (ME1's MovePlayer, ported 2026-12-10 after the owner's report: "his legs are static and
// my movement is just jittery"): each walked step writes the pawn's velocity (the walk's legs: the animation tree reads it, and so
// does the body follower's LegsFollow), zero again once he stops; on ME2 and ME3 Shepard leaves the conversation's gesture mode for
// the walk (BioPawn.m_bInGestures: the tree's top action node plays the gestures instead of the posture branch, where locomotion
// lives; the squad's walks do the same, game/AiWalk), back 0.5 s after he stopped or when the scene ends; and the legs stand by leg
// IK from the walk's own smoothed speed, eased over a quarter of a second (ME1's TrackViewSpeed and cw::StepLegsStand), not from
// the stick's tilt (the stick pushed against the boundary walked nowhere and dropped the standing legs at once).
ue3::FieldRef gWalkLegsVelocity{"Engine.Actor", "Velocity", ue3::kEveryGame};
ue3::FieldRef gWalkLegsGestures{"SFXGame.BioPawn", "m_bInGestures", ue3::kEveryGame};
struct WalkLegs {
    ue3::Object* pawn = nullptr;   // the pawn whose velocity and gesture mode the walk wrote
    bool moving = false;           // its velocity written this walk
    bool gesturesLeft = false;     // it left the gesture mode for the walk
    std::uint64_t stoppedMs = 0;   // when the walk last stopped
    double speedUps = 0.0;         // the walk's speed over the floor, smoothed over a tenth of a second
    double stand = 1.0;            // how far the legs stand by leg IK (BodyAway's legsStand)
    unsigned walks = 0, gestureExits = 0;
    bool logged = false;
};
WalkLegs gWalkLegs;

void WalkLegsStep(ue3::Object* pawn, double movedX, double movedY, double dt, bool seated) {
    double const speed = dt > 0.0 ? std::hypot(movedX, movedY) / dt : 0.0;
    gWalkLegs.speedUps += (speed - gWalkLegs.speedUps) * std::min(1.0, dt * 10.0);
    double const wanted = cw::LegsStandWanted({.viewAway = true, .seated = seated, .viewSpeedUps = gWalkLegs.speedUps});
    gWalkLegs.stand = cw::StepLegsStand(gWalkLegs.stand, wanted, dt);
    bool const alive = pawn != nullptr && ue3::runtime::IsAlive(pawn);
    std::uint64_t const now = GetTickCount64();
    if (alive && speed > 1.0) {
        if (ue3::Vector* const v = gWalkLegsVelocity.In<ue3::Vector>(pawn)) {
            *v = ue3::Vector{static_cast<float>(movedX / dt), static_cast<float>(movedY / dt), 0.0f};
            write_journal::Wrote("SequelWalk.legsVelocity", v, sizeof(*v));
            if (!gWalkLegs.moving) ++gWalkLegs.walks;
            gWalkLegs.moving = true;
            gWalkLegs.pawn = pawn;
        }
        if (gWalkLegsGestures.ReadBool(pawn).value_or(false) && gWalkLegsGestures.WriteBool(pawn, false)) {
            gWalkLegs.gesturesLeft = true;
            ++gWalkLegs.gestureExits;
        }
        if (!gWalkLegs.logged) {
            gWalkLegs.logged = true;
            log::Info("conversation world: walk: the legs walk (the pawn's velocity {:.0f} u/s{})", speed,
                gWalkLegs.gesturesLeft ? "; Shepard left the conversation's gesture mode for the walk" : "");
        }
        gWalkLegs.stoppedMs = 0;
        return;
    }
    if (gWalkLegs.moving) {
        if (alive) {
            if (ue3::Vector* const v = gWalkLegsVelocity.In<ue3::Vector>(pawn)) {
                *v = ue3::Vector{};
                write_journal::Wrote("SequelWalk.legsVelocity", v, sizeof(*v));
            }
        }
        gWalkLegs.moving = false;
        gWalkLegs.stoppedMs = now;
    }
    if (gWalkLegs.gesturesLeft && gWalkLegs.stoppedMs != 0 && now - gWalkLegs.stoppedMs >= 500) {
        if (alive) gWalkLegsGestures.WriteBool(pawn, true);
        gWalkLegs.gesturesLeft = false;
    }
}

// The scene ended: the velocity zero and the gesture mode back; the legs stand again from the next scene.
void WalkLegsEnd() {
    ue3::Object* const pawn = gWalkLegs.pawn;
    bool const alive = pawn != nullptr && ue3::runtime::IsAlive(pawn);
    if (alive && gWalkLegs.moving) {
        if (ue3::Vector* const v = gWalkLegsVelocity.In<ue3::Vector>(pawn)) {
            *v = ue3::Vector{};
            write_journal::Wrote("SequelWalk.legsVelocity", v, sizeof(*v));
        }
    }
    if (alive && gWalkLegs.gesturesLeft) gWalkLegsGestures.WriteBool(pawn, true);
    if (gWalkLegs.walks > 0) {
        log::Info("conversation world: walk: the legs walked {} times; Shepard left the gesture mode {} times", gWalkLegs.walks,
            gWalkLegs.gestureExits);
    }
    gWalkLegs = {};
}

// The game's trigger setting (worldMoveTriggers) and the mode the walk runs under (`mevr convo walktriggers` over it).
int WalkTriggerSetting() {
    return gSettings.moveTriggers ? gSettings.moveTriggerMode : 0;
}
int WalkTriggerMode() {
    return cwalk::TriggerMode(WalkTriggerSetting());
}

// The drawn eyes from a place of the walk (flat) (the guard's drop ahead, the clearance, the audit): this tick's, else the held view
// plus the head's last offset (cw::EyesFromPlace: ME3's host view is missing on alternate ticks; research/120).
std::optional<cw::Vec3> WalkEyes(ue3::Vector const& place, ue3::Vector const& held, std::uint32_t scene) {
    static cw::DrawnEyesMemo memo;
    static std::uint32_t memoFor = 0;
    if (memoFor != scene) {
        memoFor = scene;
        memo = {};
    }
    std::optional<cw::Vec3> const drawn = gDrawnEyes ? std::optional<cw::Vec3>(cw::Vec3{gDrawnEyes->x, gDrawnEyes->y, gDrawnEyes->z})
                                                     : std::nullopt;
    return cw::EyesFromPlace(drawn, cw::Vec3{held.x, held.y, held.z}, {place.x, place.y, place.z}, memo);
}

cw::Vec3 W(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}

// One step's facts for the shared guard: a conversation's (the pin: his pawn moves, the triggers count) or a moment's (the view alone).
cwalk::Step WalkStepFacts(ue3::Object* pawn, ue3::Vector const& anchor, ue3::Vector const& place, bool conversation, std::uint32_t serial) {
    cwalk::Step s;
    s.tracer = pawn;
    s.anchor = W(anchor);
    s.reachUnits = gSettings.leashUnits + 300.0;
    s.scene = conversation ? serial : 0x10000u + serial;
    s.triggerMode = WalkTriggerMode();
    s.movesPawn = conversation;
    s.eyeOffset = WalkEyes(place, conversation ? gC.held : gM.held, s.scene);
    s.log = std::format("conversation world: scene {}:", s.scene);
    return s;
}

// The live audit's line for the walk's rules (a conversation's trips once, a moment's logged).
cwalk::Trip WalkTrip(bool moment, std::uint32_t serial, double atS) {
    return [moment, serial, atS](char const* rule, std::string const& detail) { AuditWalkTrip(moment, serial, rule, detail, atS); };
}

// The stick now: `mevr convo walk` while it lasts, else the left controller's. `headYawDeg` and `from` (where the walk stands) turn a
// world-aimed test push into the stick that walks that way (cw::StickToward).
std::pair<double, double> WalkStick(vr::controllers::State const& pads, double headYawDeg, ue3::Vector const& from) {
    if (WalkOverrideOn()) {
        std::optional<double> world = gWalkOverride.worldYawDeg;
        if (gWalkOverride.toMark) {
            // A conversation's scene place, else a held moment's walk end (its floor marker).
            std::optional<ue3::Vector> const mark = gC.on && gC.scenePlace ? gC.scenePlace
                                                    : gM.on && !gM.provisional ? gM.walkEnd : std::nullopt;
            if (!mark) return {0.0, 0.0};  // no marker (none yet, or he is there): stand
            double const dx = mark->x - from.x, dy = mark->y - from.y;
            if (std::hypot(dx, dy) < 30.0) return {0.0, 0.0};  // on the marker
            world = std::atan2(dy, dx) * (180.0 / 3.14159265358979323846);
        } else if (gWalkOverride.worldTo) {
            double const dx = gWalkOverride.worldTo->first - from.x, dy = gWalkOverride.worldTo->second - from.y;
            if (std::hypot(dx, dy) < 10.0) return {0.0, 0.0};  // there
            world = std::atan2(dy, dx) * (180.0 / 3.14159265358979323846);
        }
        if (world) return cw::StickToward(*world, headYawDeg);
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

std::string WalkWho(char const* what, std::uint32_t serial) {
    return std::format("conversation world: {} {}:", what, serial);
}

// A conversation held in the world: the stick walks the pin (Shepard's pawn, put there each camera update).
void WalkConversationStep(ue3::Object* controller, ue3::Object* pawn, vr::controllers::State const& pads, double yawDeg, double dt) {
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
    cwalk::Step const facts = WalkStepFacts(pawn, centre, walker, true, gC.serial);
    cwalk::AuditStop(w, facts, atS, WalkTrip(false, gC.serial, atS));  // (the rest of a stretch where the walk stopped)
    cw::WalkFacts decide = SharedWalkFacts(w, magnitude, gC.walkCutSeen);
    decide.wheelUp = wheelUp;
    decide.seated = SeatStick(gC.seat, gC.seatPlace);
    cw::WalkDecision const d = cw::DecideWalk(gC.latch, decide);
    if (!d.walks) {
        ++gC.wheelHeld;
        if (pushed) cwalk::NoteHeld(w, d.hold, dt, WalkWho("conversation", gC.serial));
        return;
    }
    cw::Vec3 const from{walker.x, walker.y, walker.z};
    // The boundary reaches the conversation's people (cw::LeashReaching, ME1's rule of 2026-12-02: someone the placement left out
    // of reach can still be walked up to).
    ue3::Object* const player = gPlayer.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    std::vector<cw::Vec3> speakers;
    for (ue3::Object* const actor : Speakers(gC.controller, player)) {
        if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor)) continue;
        if (auto const at = player::Location(actor)) speakers.push_back({at->x, at->y, at->z});
    }
    double const leashUnits = cw::LeashReaching(gSettings.leashUnits, anchor, speakers, 120.0, 1200.0);
    cw::PlayerStep const step = cw::StepPlayer(from, anchor, leashUnits, sx, sy, yawDeg, gSettings.speedUnitsPerS, dt);
    if (!step.moved) {
        // (on the edge, StepPlayer's slide can leave him a hair outside it: a step outward is then refused without atLeash)
        if (pushed && (step.atLeash || std::hypot(from.x - anchor.x, from.y - anchor.y) >= leashUnits - 1.0)) w.leashS += dt;
        return;
    }
    // Not through people: the conversation's, and since research/97 the squad and the owner too (ME1's).
    std::vector<cw::Vec3> people;
    auto add = [&](ue3::Object* actor) {
        if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor)) return;
        if (auto const at = player::Location(actor)) people.push_back({at->x, at->y, at->z});
    };
    for (ue3::Object* const actor : Speakers(gC.controller, player)) add(actor);
    bool const guardOn = cwalk::Test().guard;
    if (guardOn) {
        for (ue3::Object* const m : SquadPawns()) add(m);
        add(gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr));
    }
    // The clearance is the drawn eyes' (with the guard): ME3 draws the eyes about 0.3 m ahead of his pawn (research/le2-conversations-
    // in-world.md 9.3), so 0.7 m from the pin put the eyes 0.41 m from Avina's face (research/97 section 3, `too-close`).
    cw::ClearStep const clear = cw::KeepClearAtEyes({from.x, from.y, from.z}, {step.place.x, step.place.y, from.z},
        guardOn ? facts.eyeOffset : std::nullopt, people, gSettings.clearUnits);
    if (!clear.moved) {
        if (pushed) w.peopleS += dt;
        return;
    }
    // (the pin's own precision before the guard judges it, as before)
    cw::Vec3 to{static_cast<float>(clear.place.x), static_cast<float>(clear.place.y), gC.pin.z};
    // (the step moves his pawn: the triggers count, by the trigger mode: the key or `mevr convo walktriggers`)
    if (cw::GuardVerdict const verdict = cwalk::GuardStep(facts, from, to); verdict.refused) {
        if (pushed) cwalk::NoteRefused(w, verdict, dt, WalkWho("conversation", gC.serial));
        return;
    }
    ue3::Vector const next{static_cast<float>(to.x), static_cast<float>(to.y), static_cast<float>(to.z)};
    double const moved = std::hypot(static_cast<double>(next.x) - walker.x, static_cast<double>(next.y) - walker.y);
    gC.walkedUnits += moved;
    w.walkedUnits += moved;
    if (wheelUp) w.wheelUpWalkedUnits += moved;
    if (pushed) w.walkedS += dt;
    if (moved > 0.5) gC.walkMovedMs = GetTickCount64();
    cwalk::AuditStep(w, facts, from, W(next), atS, WalkTrip(false, gC.serial, atS));
    if (gWalkPinHeld) {
        // The broken run: the view walks (WalkViewApart, added to the held place), his pawn stays where it is.
        gWalkApart.x += next.x - walker.x;
        gWalkApart.y += next.y - walker.y;
        return;
    }
    gC.pin = next;
}

void WalkConversationTick(ue3::Object* controller, ue3::Object* pawn, vr::controllers::State const& pads, double yawDeg, double dt) {
    ue3::Vector const before = gC.pin;
    WalkConversationStep(controller, pawn, pads, yawDeg, dt);
    WalkLegsStep(pawn, static_cast<double>(gC.pin.x) - before.x, static_cast<double>(gC.pin.y) - before.y, dt,
        gC.on && SeatStick(gC.seat, gC.seatPlace));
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
    cwalk::Step const facts = WalkStepFacts(pawn, shepardAt, gM.feet, false, gM.serial);
    cwalk::AuditStop(w, facts, atS, WalkTrip(true, gM.serial, atS));  // (the view walks alone: no trigger is touched)
    cw::WalkFacts decide = SharedWalkFacts(w, magnitude, gM.walkCutSeen);
    bool const guardOn = cwalk::Test().guard;
    // ME1's "the stick walks everywhere but a seat" (its MovePlayer), in moments too since research/97 (the walk guard's).
    decide.seated = guardOn && SeatHolding(gM.seat, gM.seatPlace);
    cw::WalkDecision const d = cw::DecideWalk(gM.latch, decide);
    if (!d.walks) {
        if (pushed) cwalk::NoteHeld(w, d.hold, dt, WalkWho("moment", gM.serial));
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
    if (guardOn) {
        // ME1's moment walk keeps clear of the people shown near the player and their heads (research/69 item 38: a walker's head
        // leads his place by up to 1.2 m mid-stride; the heads since lane WALK2, as ME1's).
        std::vector<cw::Vec3> people;
        for (ue3::Object* const o : NearPawns(player::Controller(), V(gM.feet), 400.0, 8)) {
            if (o == pawn) continue;
            if (auto const at = player::Location(o)) people.push_back({at->x, at->y, at->z});
            if (auto const head = HeadOf(o)) people.push_back({head->x, head->y, head->z});
        }
        cw::ClearStep const clear = cw::KeepClear(from, {next.x, next.y, from.z}, people, gSettings.clearUnits);
        if (!clear.moved) {
            if (pushed) w.peopleS += dt;
            return;
        }
        next = clear.place;
    }
    cw::Vec3 to{static_cast<float>(next.x), static_cast<float>(next.y), gM.feet.z};
    if (cw::GuardVerdict const verdict = cwalk::GuardStep(facts, from, to); verdict.refused) {
        if (pushed) cwalk::NoteRefused(w, verdict, dt, WalkWho("moment", gM.serial));
        return;
    }
    ue3::Vector const feet{static_cast<float>(to.x), static_cast<float>(to.y), static_cast<float>(to.z)};
    double const moved = std::hypot(static_cast<double>(feet.x) - gM.feet.x, static_cast<double>(feet.y) - gM.feet.y);
    gM.walkedUnits += moved;
    w.walkedUnits += moved;
    if (pushed) w.walkedS += dt;
    cwalk::AuditStep(w, facts, from, W(feet), atS, WalkTrip(true, gM.serial, atS));
    gM.feet = feet;
}

std::string WalkSummary(WalkStats const& w, char const* what, std::uint32_t serial) {
    bool const conversation = std::string_view(what) == "conversation";
    return cw::WalkSummary(w, std::format("{} {}", what, serial), cwalk::GuardText(),
        cw::TriggerModeName(w.triggers < 0 ? WalkTriggerMode() : w.triggers),
        conversation ? std::optional<double>(gC.circleFollow.followedUnits) : std::nullopt);
}

// The records' `player.walk` (research/97): the guard, the circle, this scene's measures so far.
std::string WalkJson(bool moment) {
    WalkStats const& w = moment ? gM.walk : gC.walk;
    cw::Vec3 const centre = moment ? cw::Vec3{} : (gC.circleFollow.have ? gC.circleFollow.centre : cw::Vec3{gC.start.x, gC.start.y, gC.start.z});
    return cwalk::WalkJson(w, std::nullopt, WalkTriggerMode(), moment ? std::string("null") : P3(ik::Vec3{centre.x, centre.y, centre.z}),
        moment ? 0.0 : gC.circleFollow.followedUnits);
}

// `mevr convo walk|walktriggers|walkguard|walkpin|bodyaway|walking` (research/97).
std::optional<std::string> WalkConsole(std::string const& a) {
    for (char const* const verb : {"walktriggers", "walkguard"}) {
        if (a.rfind(verb, 0) != 0) continue;
        std::string v = a.substr(std::string_view(verb).size());
        v.erase(0, v.find_first_not_of(' '));
        auto out = cwalk::Console(verb, v, "conversation world:", WalkTriggerSetting());
        RefreshSettings();
        return out;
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
        if (first == "mark") {
            float seconds = 30.0f;
            in >> seconds;
            seconds = std::clamp(seconds, 0.1f, 600.0f);
            gWalkOverride = {};
            gWalkOverride.toMark = true;
            gWalkOverride.untilMs = GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0f);
            log::Info("conversation world: the test stick follows the scene's place for Shepard for {:.1f} s (mevr convo walk mark)", seconds);
            return std::format("conversation world: the stick follows the scene's place for Shepard (the floor marker) for {:.1f} s", seconds);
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
