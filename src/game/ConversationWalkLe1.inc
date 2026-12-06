// SPDX-License-Identifier: MIT
// The walking rule on ME1: ME1's adapter (lane ME1CONT, 2026-11-30; included by game/ConversationWorld.cpp before MovePlayer; one
// guard for the three games since lane WALK2, the same day). The owner approved the sequels' rule for conversations (research/97
// section 5.6, game/SequelWalk.inc) on ME2 and ME3 on 2026-11-28, and for ME1 on 2026-11-30 ("We can try the new walking rule"). The
// sequels' rule was ME1's walk (MovePlayer) with these added, which ME1 now has too, through the same shared core (cw::DecideWalk,
// cw::StickLatch, cw::WalkFacts, cw::FollowSceneWalk, cw::StepPlayer, cw::KeepClearAtEyes) and the shared guard and audit
// (game/ConversationWalk over core/vr/WalkGuard):
//   - the walk held, besides the wheel up, the stick latched after a pick or a cut, and a seat (ME1's): during the game's black screen
//     or fade (and 1.5 s after), while what Shepard stands on moves (a lift, a ride), and while a scene action has his hands
//     (cw::DecideWalk); before, ME1 walked in those;
//   - the circle (worldMoveLeashM, 4 m) follows a walk-and-talk: its centre moves with where the scene wants Shepard (his withheld
//     move track, else the stage's withheld asks) while that place moves continuously (cw::FollowSceneWalk); before, it stayed where
//     the conversation began;
//   - only a trigger the level's script listens to (an armed Engine.SeqEvent_Touch whose Originator it is) stops a step that would
//     begin or end its touch (worldMoveTriggers 2, the default; 1: every trigger and trigger volume, ME1's before; 0 none);
//   - the walls' line takes actors too (a closed door), from the step's start to 35 units past it, people passed; before, level
//     geometry only (`mevr convo walkguard doors off` is that line);
//   - the floor's trace takes actors too (a lift's floor is an InterpActor); no floor found under where he stands either keeps the
//     step's height (the walls judge it); a floor here and none there is an edge; a rise or drop past 60 units refused (ME1's);
//   - a drop just ahead of the step and of the drawn eyes (which ME1 draws 0.43 m behind the pawn) refused (lane WALK2: Wrex at
//     Fist's, the eyes over a 1.9 m drop);
//   - people kept clear of the drawn eyes, not the pawn (worldMoveClearM 0.7);
//   - the walk measured (cw::WalkStats: the seconds pushed and walked or held and why) and audited apart from the guard (each 0.25 m
//     walked traced end to end: walk-through-wall, walk-off-ledge, walk-across-trigger, walk-eyes-over-drop in the live audit, the
//     summary, the records' `player.walk.audit`).
// Unchanged: 1.4 m/s with the wheel down (worldMoveSpeedMS), within 4 m (worldMoveLeashM), the player never moved by the game (the
// guided walk-in stays off, worldWalkInS -1; the steer after a black screen and the view's walk-in by the view are ME1's own), and
// no walk-in ring (the sequels' worldStartPlace = scene is not ME1's). `mevr convo walkrule new|old|auto` is the A/B (old: ME1's walk
// before, through the same guard with its rules of then); `walkguard [floor|walls|doors|ahead] on|off`, `walktriggers
// all|script|off|auto`, `walk toward <yaw> [s]`, `walk to <x> <y> [s]`, `walking` as on the sequels.

namespace cwalk = conversation_walk;

std::string P3(ik::Vec3 const& v);  // (with the stances, below)

int gWalkTriggerSetting = 2;            // worldMoveTriggers: 0 none, 1 every trigger and volume (ME1's before), 2 the script's (the rule)
std::optional<bool> gWalkRuleOverride;  // `mevr convo walkrule new|old|auto`

void ReadWalkRule(ini::File const& file) {
    auto const v = ini::GetNumber(file, "Cinematics", "worldMoveTriggers");
    gWalkTriggerSetting = v ? std::clamp(static_cast<int>(*v + 0.5), 0, 2) : 2;
}
bool WalkRuleOn() {
    return gWalkRuleOverride.value_or(true);
}
// The game's trigger setting under the rule (worldMoveTriggers 0..2), or ME1's walk before it (every trigger, or none).
int WalkTriggerSetting() {
    return WalkRuleOn() ? gWalkTriggerSetting : gSettings.moveTriggers ? 1 : 0;
}
int WalkTriggerMode() {
    return cwalk::TriggerMode(WalkTriggerSetting());
}

// The walk's measures, per conversation (`mevr convo walking`, the summary's `audit.walk`, the records' `player.walk`), and the
// circle's walk-and-talk (cw::FollowSceneWalk): its state, and where it began (its centre is the boundary's place plus what it
// followed, so a ride's move of the boundary carries it).
struct WalkStats : cw::WalkStats {
    std::uint32_t number = 0;
    cw::CircleFollow follow;
    bool haveStart = false;
    ik::Vec3 start;
};
WalkStats gWalk;

WalkStats& WalkNow() {
    if (gWalk.number != gC.number) {
        gWalk = {};
        gWalk.number = gC.number;
    }
    return gWalk;
}

// One step's facts for the shared guard: `movesPawn`, a step of his pawn (not a moment's track nor the view walking alone).
cwalk::Step WalkStepFacts(ue3::Object* pawn, ik::Vec3 const& anchor, ik::Vec3 const& place, bool movesPawn) {
    cwalk::Step s;
    s.tracer = pawn;
    s.anchor = WalkPoint(anchor);
    s.reachUnits = gSettings.moveLeashM * kUnitsPerMeter + 300.0;
    s.scene = gC.number;
    s.triggerMode = WalkTriggerMode();
    s.movesPawn = movesPawn;
    // This tick's drawn eyes, else (the host's view missing this tick) the held place plus the head's last offset (cw::EyesFromPlace;
    // research/120: ME3's walk judged such ticks at the pawn and crept into its people). A moment's view is not the held place.
    static cw::DrawnEyesMemo memo;
    static std::uint32_t memoFor = 0;
    if (memoFor != gC.number) {
        memoFor = gC.number;
        memo = {};
    }
    std::optional<cw::Vec3> const drawn = gDrawnEyes ? std::optional<cw::Vec3>(cw::Vec3{gDrawnEyes->x, gDrawnEyes->y, gDrawnEyes->z})
                                                     : std::nullopt;
    std::optional<cw::Vec3> const held = gMomentWalk ? std::nullopt : std::optional<cw::Vec3>(cw::Vec3{gC.hold.x, gC.hold.y, gC.hold.z});
    s.eyeOffset = cw::EyesFromPlace(drawn, held, {place.x, place.y, place.z}, memo);
    s.before = !WalkRuleOn();
    s.log = "convo:";
    return s;
}

void WalkTripLe1(char const* rule, std::string const& detail) {
    AuditTrip(rule, detail);
}

void AuditWalkStep(cwalk::Step const& facts, ik::Vec3 const& from, ik::Vec3 const& to) {
    cwalk::AuditStep(WalkNow(), facts, WalkPoint(from), WalkPoint(to), Seconds(), WalkTripLe1);
}

void WalkAuditStop(cwalk::Step const& facts) {
    cwalk::AuditStop(WalkNow(), facts, Seconds(), WalkTripLe1);
}

// ---- The rule's decision (MovePlayer) --------------------------------------------------------------------------------------------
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

std::string WalkWho() {
    return std::format("convo: at {:.1f} s", Seconds());
}

void NoteWalkHeld(cw::WalkHold hold, double dt) {
    cwalk::NoteHeld(WalkNow(), hold, dt, WalkWho());
}

void NoteWalkRefused(cw::GuardVerdict const& verdict, double dt) {
    cwalk::NoteRefused(WalkNow(), verdict, dt, WalkWho());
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

// The records' `player.walk` and the summary's `audit.walk` (the sequels' WalkJson).
std::string WalkJson() {
    WalkStats const& w = WalkNow();
    ik::Vec3 const centre = w.haveStart && gC.boundaryAt ? *gC.boundaryAt + (WalkPoint(w.follow.centre) - w.start)
                                                         : gC.boundaryAt.value_or(ik::Vec3{});
    return cwalk::WalkJson(w, WalkRuleOn(), WalkTriggerMode(), gC.boundaryAt ? P3(centre) : std::string("null"), w.follow.followedUnits);
}

std::string WalkSummary() {
    WalkStats const& w = WalkNow();
    return cw::WalkSummary(w, std::format("conversation {} ({})", gC.number, WalkRuleOn() ? "the rule" : "ME1's walk before it"),
        cwalk::GuardText(), cw::TriggerModeName(WalkTriggerMode()), w.follow.followedUnits);
}

// `mevr convo walkrule|walkguard|walktriggers|walking` (Command; `walk toward|to` is Command's `walk`).
std::optional<std::string> WalkConsole(std::string const& verb, std::string const& v) {
    if (verb == "walkrule") {
        if (v == "new" || v == "on") gWalkRuleOverride = true;
        else if (v == "old" || v == "off") gWalkRuleOverride = false;
        else if (v == "auto") gWalkRuleOverride.reset();
        cwalk::ForgetTriggers();  // gathered again at the next step (the triggers' mode may differ)
        return std::format("convo: the walking rule {} ({}): the black, a ride and a scene action hold the stick, the circle follows a "
                           "walk-and-talk, the script's triggers only, closed doors, the floor of actors, a drop just ahead, people clear "
                           "of the eyes",
            WalkRuleOn() ? "on" : "off (ME1's walk before it)", gWalkRuleOverride ? "mevr convo walkrule" : "the rule");
    }
    if (auto out = cwalk::Console(verb, v, "convo:", WalkTriggerSetting())) {
        return out;
    }
    if (verb == "walking") {
        return std::format("convo: {}; the circle {:.1f} m, {:.2f} m/s with the wheel down, {:.2f} m clear of people",
            gC.on ? WalkSummary() : std::string("no conversation"), gSettings.moveLeashM, gSettings.moveSpeedMS, gSettings.moveClearM);
    }
    return std::nullopt;
}
