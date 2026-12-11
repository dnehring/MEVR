// SPDX-License-Identifier: MIT
// Continuity on ME1 (lane ME1CONT, 2026-11-30; included by game/ConversationWorld.cpp inside its anonymous namespace, before
// KeepInPlace). The owner: "ME1 still has some strange behaviors due to how it handles the transitions"; "always prefer the prior
// movements to make the movements more fluid ... remove jumps if it means they end up in a similar location"; "Ideally I want a
// robust fix". The sequels' layer (lane POSE1, research/le2-conversations-in-world.md section 21; game/SequelContinuity.inc) on ME1,
// through the same shared core (core/vr/SceneContinuity, core/ik/Inertial, engine/ScenePose); this file is ME1's adapter:
//   - The property (the live audit's `pose-jump`): after keep-in-place in the camera's update (the last game-thread point before
//     the frame is drawn), each person of the conversation (Shepard left out: his body is the player's) is sampled (the pawn's yaw
//     and place, its pelvis and head in the mesh's component space) and judged against the last tick (cw::JudgeMotion: faster than a
//     body could, a real walk excused); seen, out of the player's sight, or under the game's black or the mod's dip, counted apart.
//     `convo: pose jump: ...` per jump in the sequels' wording (the first 40 a scene), the audit's line once, the summary's `audit`,
//     the records' `motion` (tools/scene_audit.py's pose-jump rule).
//   - The pose: the people's body meshes published to engine/ScenePose (the inertial blend and the root lock in the UpdateSkelPose
//     hook) once the opening is done: a line's start pose or a gesture's pop drawn as a smooth move from the pose before.
//   - The facing (worldTurn = roles): ME1's keep-in-place facing through cw::StepSceneFacing: a facing the stage sets at once is
//     kept (within worldTurnKeepDeg), dropped (the camera's cheats), held (it would turn someone engaged with the player away from
//     him), carried out of the player's sight, or turned to at ME1's rate; ME1's re-face for the player and its way home on top; the
//     stage's facing at Shepard's body away from the player taken as one at the player's eyes (ME1's facingsToEyes).
//   - The places: a placement the game makes that ME1 accepts at once (cw::Insists' repeated ones up to 1 m, the small ones under its
//     30-unit jump) glided at a walking pace in view (cw::StepPlaceGlide; worldPlaceGlide), taken at once out of sight; a stage mark
//     someone would walk to (worldWalk) taken at once while out of the player's sight (worldRestageMoves), walked to as before
//     otherwise.
// Every key is the sequels' and read the same ([Cinematics], [Cinematics.LE1] over it); one is ME1's own (worldPlaceGlide). Console:
// `mevr convo poseblend|rootlock|facing|cheats|restage|glide on|off|auto`, `poseblend inertial|dead`, `continuity on|off|auto` (all
// of them at once: the A/B), `motion`.

struct ContinuitySettings {
    bool poseBlend = true;
    ik::inertial::Settings blend;
    ik::inertial::RootLockLimits rootLock;  // worldPoseRootLock (1), worldPoseRootLockM (0.3)
    double keepDeg = 10.0;                  // worldTurnKeepDeg
    cw::CheatLimits cheat;                  // worldCameraCheats (drop), worldCheatGainDeg (10), worldCheatPlaceM (0.6)
    bool restage = true;                    // worldRestageMoves
    double restageWaitS = 3.0;              // worldRestageWaitS
    double viewConeDeg = 70.0;              // worldRestageViewDeg
    bool glide = true;                      // worldPlaceGlide (ME1's)
    cw::MotionLimits motion;                // worldPoseJumpDeg (15), worldPoseJumpCm (8)
    // A line's walk-in under the root lock (research/110; the sequels' key): `walk` (the default) judges each one (cw::JudgeLineWalkIn):
    // on ME1 stood until it arrives (a mark it has is walked to after it by ME1's own walk) or played as made out of the player's
    // sight, never on the spot; `hold`, `lock` as on the sequels. worldPoseWalkIn, worldWalkInAuthored (1).
    std::string walkInMode = "walk";
    cw::LineWalkInLimits walkIn;
};
ContinuitySettings gCont;
std::optional<bool> gPoseBlendOverride;  // `mevr convo poseblend on|off|auto`
std::optional<ik::inertial::Method> gPoseBlendKindOverride;
std::optional<bool> gRootLockOverride;   // `mevr convo rootlock on|off|auto`
std::optional<bool> gFacingOverride;     // `mevr convo facing on|off|auto`: the core's facing (on) or ME1's own before (off)
std::optional<bool> gCheatsOverride;     // `mevr convo cheats drop|keep|auto`
std::optional<bool> gRestageOverride;    // `mevr convo restage on|off|auto`
std::optional<bool> gGlideOverride;      // `mevr convo glide on|off|auto`
std::optional<std::string> gWalkInOverride;  // `mevr convo walkin walk|hold|lock|auto`

// Read with the rest of [Cinematics] (RefreshSettings).
void ReadContinuity(ini::File const& file) {
    auto number = [&](char const* key, double fallback, double lo, double hi) {
        auto const v = ini::GetNumber(file, "Cinematics", key);
        return v ? std::clamp(*v, lo, hi) : fallback;
    };
    auto text = [&](char const* key) {
        auto const v = ini::Get(file, "Cinematics", key);
        return v ? ini::Lower(ini::Trim(*v)) : std::string();
    };
    ContinuitySettings c;
    c.poseBlend = number("worldPoseBlend", 1.0, 0.0, 1.0) != 0.0;
    c.blend.blendS = number("worldPoseBlendS", 0.4, 0.05, 2.0);
    c.blend.speedUnitsPerS = number("worldPoseSpeedMS", 4.0, 0.5, 20.0) * 100.0;
    c.blend.glideUnitsPerS = number("worldPoseGlideMS", 1.4, 0.5, 20.0) * 100.0;  // a walking pace (2026-12-10)
    c.blend.method = text("worldPoseBlendKind") == "dead" ? ik::inertial::Method::Dead : ik::inertial::Method::Inertial;
    c.rootLock.on = number("worldPoseRootLock", 1.0, 0.0, 1.0) != 0.0;
    c.rootLock.jumpUnits = number("worldPoseRootLockM", 0.3, 0.05, 5.0) * 100.0;
    c.keepDeg = number("worldTurnKeepDeg", 10.0, 0.0, 90.0);
    std::string const cheats = text("worldCameraCheats");
    c.cheat.on = cheats != "keep" && cheats != "0";
    c.cheat.gainDeg = number("worldCheatGainDeg", 10.0, 0.0, 90.0);
    c.cheat.placeUnits = number("worldCheatPlaceM", 0.6, 0.0, 5.0) * 100.0;
    c.restage = number("worldRestageMoves", 1.0, 0.0, 1.0) != 0.0;
    c.restageWaitS = number("worldRestageWaitS", 3.0, 0.0, 60.0);
    c.viewConeDeg = number("worldRestageViewDeg", 70.0, 20.0, 179.0);
    c.glide = number("worldPlaceGlide", 1.0, 0.0, 1.0) != 0.0;
    c.motion.minTurnDeg = number("worldPoseJumpDeg", 15.0, 1.0, 180.0);
    c.motion.minBoneUnits = number("worldPoseJumpCm", 8.0, 1.0, 100.0);
    std::string const walkIn = text("worldPoseWalkIn");
    c.walkInMode = walkIn == "hold" || walkIn == "lock" ? walkIn : "walk";
    c.walkIn.markUnits = number("worldRestageKeepM", 0.5, 0.0, 10.0) * 100.0;
    c.walkIn.minRatio = number("worldWalkInRatioMin", 0.6, 0.0, 5.0);
    c.walkIn.maxRatio = number("worldWalkInRatioMax", 1.6, 0.0, 10.0);
    c.walkIn.authored = number("worldWalkInAuthored", 1.0, 0.0, 1.0) != 0.0;
    c.walkIn.carry = false;  // (ME1: its own walk takes a mark after the walk-in; research/110)
    gCont = c;
}

bool PoseBlendOn() {
    return gPoseBlendOverride.value_or(gCont.poseBlend);
}
// The core's facing: worldTurn = roles (ME1's default), unless `mevr convo facing off` (ME1's own facing, the A/B).
bool ContinuityFacingOn() {
    return gSettings.turnRule == cw::TurnRule::Roles && gFacingOverride.value_or(true);
}
bool RestageOn() {
    return gRestageOverride.value_or(gCont.restage);
}
bool GlideOn() {
    return gGlideOverride.value_or(gCont.glide);
}
std::string const& WalkInMode() {
    return gWalkInOverride ? *gWalkInOverride : gCont.walkInMode;
}
// The walk-ins' rule: worldPoseWalkIn = walk with the pose blend and its root lock on.
bool WalkInOn() {
    return WalkInMode() == "walk" && PoseBlendOn() && gRootLockOverride.value_or(gCont.rootLock.on);
}
cw::FacingLimits FacingLimitsNow() {
    cw::FacingLimits l;
    l.turnDegPerS = gSettings.turnDegPerS;
    l.keepDeg = gCont.keepDeg;
    l.hold = true;
    l.attention = {gSettings.turnComfortDeg, gSettings.turnSettleDeg, gSettings.turnDwellS};
    l.homeS = gSettings.turnHomeS;
    l.cheat = gCont.cheat;
    l.cheat.on = gCheatsOverride.value_or(gCont.cheat.on);
    l.outOfSightWaitS = RestageOn() ? gCont.restageWaitS : 0.0;
    return l;
}

// Out of the player's sight: the head and the middle of the body both outside the drawn view's cone of worldRestageViewDeg about
// where the head faces (cw::InViewCone), or behind him; nullopt without a view.
std::optional<bool> OutOfSight(ue3::Object* actor, ik::Vec3 const& place) {
    auto const frame = view_anchor::Current();
    if (!frame || !vr::host_view::Latest().valid) {
        return std::nullopt;
    }
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    auto const seen = [&](ik::Vec3 const& p) {
        XrVector3f const t = engine::ToTracking(*frame, engine::UnrealVector{p.x, p.y, p.z});
        ik::Vec3 const v = ik::Rotate(toHead, {t.x - head.position.x, t.y - head.position.y, t.z - head.position.z});
        return cw::InViewCone({v.x, v.y, v.z}, gCont.viewConeDeg);
    };
    auto const h = actor != nullptr ? HeadOf(actor) : std::nullopt;
    ik::Vec3 const top = h ? h->at : place + ik::Vec3{0.0, 0.0, 70.0};
    return !seen(top) && !seen(place);
}

// ---- The scene's motion (the property, the facing's decisions, the places) --------------------------------------------------------
struct PersonMotion {
    std::string name;
    std::string tag;   // its Tag, and whether it owns the conversation: the census's actor (research/103: a tag, or `owner`)
    bool owner = false;
    bool have = false;
    cw::MotionSample last;
    unsigned jumps = 0, yaw = 0, place = 0, bones = 0, unseenJumps = 0, blackJumps = 0;
    double maxYawDeg = 0.0, maxBoneUnits = 0.0, maxPlaceUnits = 0.0;
    unsigned kept = 0, held = 0, eased = 0, reface = 0, home = 0, cheats = 0, deferred = 0, unseen = 0, timedOut = 0, toEyes = 0;
    double sceneTurnMaxDeg = 0.0;
    bool haveWord = false;
    double lastWord = 0.0;  // the scene's last facing set at once (its next word is news)
    unsigned logged = 0;
    unsigned glides = 0, glidesUnseen = 0, placesUnseen = 0;
    // The walk-in under way (research/110): engine/ScenePose's walk number and its verdict.
    struct WalkInRun {
        std::uint64_t serial = 0;
        bool decided = false, still = false, done = false, released = false;
        cw::LineWalkInVerdict verdict;
    } walkIn;
    unsigned walkIns = 0, stood = 0, authored = 0;
};
struct SceneMotion {
    std::uint32_t number = 0;
    LARGE_INTEGER last{};
    double qpcPerS = 0.0;
    std::map<ue3::Object const*, PersonMotion> people;
    unsigned jumps = 0, yaw = 0, place = 0, bones = 0, unseenJumps = 0, blackJumps = 0;
    double maxYawDeg = 0.0, maxBoneUnits = 0.0;
    std::string firstWho, firstWhat;
    double firstAtS = -1.0;
    unsigned logged = 0, absorbedLogged = 0;
    int entry = -2;
    std::uint64_t entryMs = 0;
    unsigned lines = 0;
    unsigned jumpsAtLineStart = 0, jumpsAtShot = 0;
    unsigned shots = 0;
    std::uint64_t shotMs = 0;
    bool haveShot = false;
    ue3::Vector shotAt{};
    ue3::Rotator shotRotation{};
    std::uint32_t cutSeen = 0;
    std::uint64_t cutMs = 0;
    unsigned kept = 0, held = 0, eased = 0, reface = 0, home = 0, cheats = 0, deferred = 0, unseen = 0, timedOut = 0, toEyes = 0;
    unsigned glides = 0, glidesUnseen = 0, placesUnseen = 0;
    double waitedS = 0.0;
    bool published = false;
    unsigned locks = 0, blends = 0, refused = 0;  // what the pose stage absorbed (engine/ScenePose)
    double maxLockCm = 0.0;
    cw::LineWalkInTally walkIns;  // research/110
    unsigned walkInLogged = 0;
};
SceneMotion gMotion;
bool gScenePosePublished = false;
std::map<ue3::Object const*, std::pair<int, int>> gMotionBones;  // a skeletal mesh asset: its pelvis and head bones (-1: none)

SceneMotion& MotionNow() {
    if (gMotion.number != gC.number) {
        gMotion = {};
        gMotion.number = gC.number;
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        gMotion.qpcPerS = static_cast<double>(f.QuadPart);
        gMotion.cutSeen = gC.cut;
        (void)engine::scene_pose::TakeAbsorbed();  // (an earlier scene's)
    }
    return gMotion;
}

std::string ActorTag(ue3::Object* actor) {
    auto const tag = actor != nullptr ? gActorTagName.Read<ue3::Name>(actor) : std::nullopt;
    return tag ? ue3::runtime::Get().ToString(*tag) : std::string();
}

PersonMotion& MotionOf(ue3::Object* actor) {
    PersonMotion& pm = MotionNow().people[actor];
    if (pm.name.empty()) {
        pm.name = ShortName(actor);
        pm.tag = ActorTag(actor);
        pm.owner = gC.object != nullptr && actor == gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
    }
    return pm;
}
// "; tag hench_x" or "; tag x (the owner)": the census's actor of a log line.
std::string TagText(PersonMotion const& pm) {
    return std::format("; tag {}{}", pm.tag.empty() ? std::string("-") : pm.tag, pm.owner ? " (the owner)" : "");
}

// The conversation's line and the director's shot now (once a tick: the facing in keep-in-place and the property after it both
// name them; the facing's log came first and named the line before at a line's first tick).
void NoteLineAndShot() {
    SceneMotion& m = MotionNow();
    std::uint64_t const nowMs = GetTickCount64();
    int const entry = gC.object != nullptr ? gCurrentEntry.Read<int>(gC.object).value_or(-1) : -1;
    if (entry != m.entry) {
        m.entry = entry;
        m.entryMs = nowMs;
        ++m.lines;
    }
    // The director's shot: its camera jumped (as Sample's cut test, at the camera's rate).
    if (nowMs - gPov.ms < 250) {  // (a second call in the same tick finds the same camera: no cut)
        bool const cut = !m.haveShot || Dist(V(gPov.lastLocation), V(m.shotAt)) > 30.0 ||
                         AngleDeg(Forward(gPov.lastRotation), Forward(m.shotRotation)) > 12.0;
        if (cut) {
            ++m.shots;
            m.shotMs = nowMs;
            m.haveShot = true;
        }
        m.shotAt = gPov.lastLocation;
        m.shotRotation = gPov.lastRotation;
    }
}

// A stage's mark taken at once out of the player's sight (WalkToMark).
void NotePlaceUnseen(ue3::Object* actor) {
    ++MotionOf(actor).placesUnseen;
    ++gMotion.placesUnseen;
}

// The person's place in the conversation's line and the director's shot, for the logs: "entry 12 (0.40 s into it), shot 3".
std::string LineContext(double atS) {
    SceneMotion const& m = gMotion;
    std::uint64_t const now = GetTickCount64();
    double const intoLine = m.entryMs != 0 ? static_cast<double>(now - m.entryMs) / 1000.0 : 0.0;
    double const intoShot = m.shotMs != 0 ? static_cast<double>(now - m.shotMs) / 1000.0 : -1.0;
    return std::format("at {:.1f} s, entry {} ({:.2f} s into it), shot {}{}", atS, m.entry, intoLine, m.shots,
        intoShot >= 0.0 ? std::format(" ({:.2f} s into it)", intoShot) : std::string());
}

// The live audit's rule, as StepAudit's own (logged once a scene; the scene from above with the stances on).
void AuditTrip(char const* rule, std::string const& detail) {
    std::string const tag = std::string("|") + rule + "|";
    if (gC.audit.tripped.find(tag) != std::string::npos) {
        return;
    }
    gC.audit.tripped += tag;
    log::Info("convo: audit: {}: {} (at {:.1f} s)", rule, detail, Seconds());
    if (gSettings.stances || gStancesOverride.value_or(false)) {
        log::Info("convo: {}", WriteStance(std::string("finding-") + rule));
    }
}

// Turned to `yawDeg` as drawn now: the pawn's rotation and its desired rotation (else its physics turns it back within the tick).
void TurnBodyTo(ue3::Object* actor, ue3::Rotator const& now, double yawDeg) {
    if (gSetRotation.Get() == nullptr) {
        return;
    }
    ue3::Params p(ue3::runtime::Get(), gSetRotation.Get());
    ue3::Rotator r = now;
    r.yaw = ToUnits(yawDeg);
    if (p.Valid() && p.Set("NewRotation", r)) {
        ue3::runtime::Call(actor, gSetRotation.Get(), p);
    }
    SetDesired(actor, now, yawDeg, false);
}

// ME1's facing through the core (KeepInPlace, worldTurn = roles; the walk's own facing and the game's turn are KeepInPlace's).
// `actualYaw`: the pawn's facing now (the scene's last word); `playerBearing`: the bearing to the player's eyes while its body may
// re-face for him (RoleLook's mayTurn, cw::MayReface, not a staged scene); `partnerBearing`: whom it attends to (its look).
void ContinuityFacing(Stay& st, ue3::Object* actor, ue3::Rotator const& rot, double actualYaw, std::optional<double> playerBearing,
    std::optional<double> partnerBearing, double nowS, double dt) {
    PersonMotion& pm = MotionOf(actor);
    NoteLineAndShot();
    if (!st.facing.have) {
        st.facing.have = true;
        st.facing.shownYaw = st.shownYaw;  // what keep-in-place drew last
    }
    if (st.facingGoal) {
        st.facing.goal = *st.facingGoal;  // a walk's arrival: the stage's facing for the mark, as a turn (WalkToMark)
        st.facing.away = false;
        st.facingGoal.reset();
    }
    st.turnUntilS = 0.0;  // (no turn of the game's: the core turns it)
    cw::FacingFacts facts;
    facts.actualYawDeg = actualYaw;
    facts.dtS = std::clamp(dt, 0.0, 0.1);
    facts.nowS = nowS;
    // The stage turned it to Shepard's body while his body stands away from the player: meant for the player (ME1's facingsToEyes).
    double const moved = std::abs(YawDiffDeg(actualYaw, st.facing.shownYaw));
    if (moved > std::max(2.0, 360.0 * facts.dtS)) {
        if (auto const forPlayer = StageFacingForPlayer(st, actualYaw)) {
            facts.actualYawDeg = *forPlayer;
            if (!pm.haveWord || std::abs(YawDiffDeg(*forPlayer, pm.lastWord)) > 1.0) {  // (once a word: the stage may repeat it)
                ++gC.facingsToEyes;
                ++pm.toEyes;
                ++gMotion.toEyes;
                log::Info("convo: at {:.1f} s the stage turns {} to Shepard's body, away from the player: to the player's eyes instead "
                          "({:.0f} deg, not {:.0f})", Seconds(), st.name, *forPlayer, actualYaw);
            }
        }
    }
    facts.playerBearingDeg = playerBearing;
    facts.partnerBearingDeg = partnerBearing;
    // The director's camera of this shot (the game's camera before our hold: gPov's last, read in this camera update).
    if (GetTickCount64() - gPov.ms < 250) {
        ik::Vec3 const lens = V(gPov.lastLocation);
        if (std::hypot(lens.x - st.place.x, lens.y - st.place.y) > 20.0) {
            facts.cameraBearingDeg = std::atan2(lens.y - st.place.y, lens.x - st.place.x) * kRadToDeg;
        }
    }
    if (st.askMs != 0 && GetTickCount64() - st.askMs <= 300) {
        facts.placeAskUnits = st.askUnits;  // the move its withheld placement asked for with this facing
    }
    if (RestageOn()) {
        facts.outOfSight = OutOfSight(actor, st.place);
    }
    cw::FacingLimits const limits = FacingLimitsNow();
    cw::FacingStep const step = cw::StepSceneFacing(st.facing, facts, limits);
    double const word = facts.actualYawDeg;
    bool const sceneWord = step.event == cw::FacingEvent::Kept || step.event == cw::FacingEvent::Held ||
                           step.event == cw::FacingEvent::Eased || step.event == cw::FacingEvent::Cheat ||
                           step.event == cw::FacingEvent::Deferred || (step.event == cw::FacingEvent::Unseen && step.waitedS == 0.0);
    bool const news = !sceneWord || !pm.haveWord || std::abs(YawDiffDeg(word, pm.lastWord)) > 1.0 || step.timedOut;
    if (sceneWord) {
        pm.lastWord = word;
        pm.haveWord = true;
    }
    pm.sceneTurnMaxDeg = std::max(pm.sceneTurnMaxDeg, step.sceneTurnDeg);
    char const* what = nullptr;
    std::string detail;
    if (news) {
        switch (step.event) {
            case cw::FacingEvent::Kept:
                ++pm.kept, ++gMotion.kept;
                what = "facing kept";
                detail = std::format(" (within worldTurnKeepDeg {:.0f})", limits.keepDeg);
                break;
            case cw::FacingEvent::Held:
                ++pm.held, ++gMotion.held, ++gC.facingsHeld;
                what = "facing held";
                detail = ", it would turn them away from the player they attend to";
                break;
            case cw::FacingEvent::Eased:
                ++pm.eased, ++gMotion.eased, ++gC.facingsEased;
                what = step.timedOut ? "facing timed out" : "facing eased";
                if (step.timedOut) {
                    ++pm.timedOut, ++gMotion.timedOut;
                    gMotion.waitedS += step.waitedS;
                }
                detail = step.timedOut ? std::format(" (still in sight after {:.1f} s): turned to at up to {:.0f} deg/s", step.waitedS, limits.turnDegPerS)
                                       : std::format(", turned to at up to {:.0f} deg/s", limits.turnDegPerS);
                break;
            case cw::FacingEvent::Cheat:
                ++pm.cheats, ++gMotion.cheats;
                what = "facing cheat dropped";
                detail = std::format(": {:.0f} deg nearer the director's camera ({:.0f} off it, the one drawn {:.0f}), its place {:.2f} m: kept as it was",
                    step.cheat.oldOffDeg - step.cheat.newOffDeg, step.cheat.newOffDeg, step.cheat.oldOffDeg, facts.placeAskUnits / kUnitsPerMeter);
                break;
            case cw::FacingEvent::Deferred:
                ++pm.deferred, ++gMotion.deferred;
                what = "facing deferred";
                detail = std::format(", in the player's sight: waits up to {:.1f} s for him to look away", limits.outOfSightWaitS);
                break;
            case cw::FacingEvent::Unseen:
                ++pm.unseen, ++gMotion.unseen;
                gMotion.waitedS += step.waitedS;
                what = "facing out of sight";
                detail = std::format(": turned at once out of the player's sight (after {:.1f} s)", step.waitedS);
                break;
            case cw::FacingEvent::Reface:
                ++pm.reface, ++gMotion.reface, ++gC.bodyTurns, ++gC.turnsSlid;
                what = "re-face";
                detail = ": the player stayed past what the look-at covers (ME1's re-face)";
                break;
            case cw::FacingEvent::Home:
                ++pm.home, ++gMotion.home, ++gC.turnsHome;
                what = "home";
                detail = ": its last line with the player is over (ME1's way home)";
                break;
            default:
                break;
        }
    }
    if (what != nullptr && pm.logged < 24) {
        ++pm.logged;
        // (the sequels' wording, `convo:` for `conversation world:`: tools/pose-census.py's FACING)
        log::Info("convo: facing: {} at {:.1f} s (entry {}, shot {}): {}: the scene's facing {:.0f} deg at once, {:.0f} deg from "
                  "the one drawn ({:.0f}){}{}", pm.name, Seconds(), gMotion.entry, gMotion.shots, what, word, step.sceneTurnDeg, step.yawDeg, detail,
            TagText(pm));
    }
    st.shownYaw = step.yawDeg;
    if (std::abs(YawDiffDeg(st.shownYaw, actualYaw)) > 0.05) {
        TurnBodyTo(actor, rot, st.shownYaw);
    }
}

// ME1's placements taken at once, drawn at a walking pace in the player's sight (worldPlaceGlide; cw::StepPlaceGlide): `goal` the
// game's newer placement (nullopt: none this tick). Returns true while the glide holds the person (keep-in-place moves on).
bool GlidePlace(Stay& st, ue3::Object* actor, std::optional<ik::Vec3> goal, double dt, char const* why) {
    PersonMotion& pm = MotionOf(actor);
    bool const fresh = goal && (!st.glide.on || Dist(*goal, WalkPoint(st.glide.goal)) > 5.0);
    bool const unseen = OutOfSight(actor, st.place).value_or(false);
    cw::PlaceGlideLimits limits;
    limits.unitsPerS = gSettings.walkSpeedMS * kUnitsPerMeter;
    cw::PlaceGlideStep const s = cw::StepPlaceGlide(st.glide, WalkPoint(st.place),
        goal ? std::optional<cw::Vec3>(WalkPoint(*goal)) : std::nullopt, unseen, std::clamp(dt, 0.0, 0.1), limits);
    ik::Vec3 const to = WalkPoint(s.place);
    if (fresh) {
        double const away = goal ? Dist(*goal, st.place) : 0.0;
        if (s.atOnce) {
            ++pm.glidesUnseen, ++gMotion.glidesUnseen;
        } else {
            ++pm.glides, ++gMotion.glides;
        }
        if (pm.glides + pm.glidesUnseen <= 8) {
            log::Info("convo: at {:.1f} s {} placed {:.2f} m away by the game ({}): {}", Seconds(), st.name, away / kUnitsPerMeter, why,
                s.atOnce ? "taken at once out of the player's sight" : std::format("glided there at {:.1f} m/s in his sight", gSettings.walkSpeedMS));
        }
    }
    if (Dist(to, st.place) > 0.01 || (goal && Dist(*goal, st.place) > 0.01)) {
        PutAt(actor, to);  // (over the game's own this tick: drawn where the glide is)
        if (auto const placed = player::Location(actor)) {
            st.place = V(*placed);
        }
    }
    return st.glide.on;
}

// Whether any of these world points is in the player's sight (OutOfSight's cone); nullopt without a view.
std::optional<bool> AnySeen(std::initializer_list<ik::Vec3> points) {
    auto const frame = view_anchor::Current();
    if (!frame || !vr::host_view::Latest().valid) {
        return std::nullopt;
    }
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    for (ik::Vec3 const& p : points) {
        XrVector3f const t = engine::ToTracking(*frame, engine::UnrealVector{p.x, p.y, p.z});
        ik::Vec3 const v = ik::Rotate(toHead, {t.x - head.position.x, t.y - head.position.y, t.z - head.position.z});
        if (cw::InViewCone({v.x, v.y, v.z}, gCont.viewConeDeg)) return true;
    }
    return false;
}

// One person's walk-in this tick (research/110: the sequels' rule, game/SequelContinuity.inc's WalkInStep, without its carry): judged
// as it starts walking (cw::JudgeLineWalkIn), stood until it arrives or played as the game made it out of the player's sight, never
// on the spot; a stand lets go once ME1's own walk to its mark begins (its legs are the walk's then, the gesture mode off).
void WalkInStep(Stay const* st, ue3::Object* actor, PersonMotion& pm, ik::Vec3 const& place) {
    if (!WalkInOn()) {
        return;
    }
    ue3::Object* const mesh = player::Mesh(actor);
    std::optional<engine::scene_pose::WalkView> const view = mesh != nullptr ? engine::scene_pose::Walk(mesh) : std::nullopt;
    if (!view) {
        return;
    }
    PersonMotion::WalkInRun& w = pm.walkIn;
    if (view->serial != w.serial) {
        w = {};
        w.serial = view->serial;
    }
    if (w.done) {
        return;
    }
    if (!view->locked) {
        w.done = true;
        return;
    }
    auto const note = [&](std::string const& detail) {
        if (gMotion.walkInLogged++ < 40) {
            log::Info("convo: walk-in: {} ({}): {}{}", pm.name, LineContext(Seconds()), detail, TagText(pm));
        }
    };
    namespace sp = engine::scene_pose;
    if (!w.decided) {
        if (view->progress < 0.03) {
            // Not walking (yet): stood (ScenePose's default); a pose off the pawn that stays put is drawn where the person stands (a
            // walking one is held still by ScenePose's guard until judged, research/110 section 12).
            if (!w.still && view->walkS >= 0.3) {
                sp::Choose(mesh, view->serial, sp::WalkIn::Lock);
                w.still = true;
            }
            return;
        }
        ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
        ik::Vec3 const from = ik::TransformPoint(toWorld, view->start);
        ik::Vec3 const to = ik::TransformPoint(toWorld, view->anchor);
        cw::LineWalkInFacts f;
        f.standsAt = WalkPoint(place);
        if (st != nullptr && st->walk.Phase() != cw::WalkPhase::Idle) f.mark = st->walk.Wanted();
        f.walkFrom = {from.x, from.y, from.z};
        f.walkTo = {to.x, to.y, to.z};
        f.personSeen = !OutOfSight(actor, place).value_or(false);
        f.startSeen = AnySeen({from, from + ik::Vec3{0.0, 0.0, 80.0}}).value_or(true);
        cw::LineWalkInVerdict const v = cw::JudgeLineWalkIn(f, gCont.walkIn);
        w.verdict = v;
        w.decided = true;
        gMotion.walkIns.Count(v);
        ++pm.walkIns;
        bool const asMade = v.way == cw::LineWalkInWay::Authored;
        ++(asMade ? pm.authored : pm.stood);
        sp::Choose(mesh, view->serial, asMade ? sp::WalkIn::Release : sp::WalkIn::Stand);
        std::string why = cw::Name(v.why);
        if (f.mark && v.why != cw::LineWalkInWhy::NoMark) {
            why += std::format(", its mark {:.2f} m away (the way over the walk {:.2f})", v.wayUnits / 100.0, v.ratio);
        }
        note(std::format("a {:.2f} m walk ({:.1f} s, {:.0f}% in): {}: {}", v.walkUnits / 100.0, view->walkS, view->progress * 100.0, why,
            asMade ? "out of the player's sight (it and where the walk starts): played as the game made it"
                   : "it stands until the walk arrives"));
        return;
    }
    if (w.verdict.way != cw::LineWalkInWay::Stand || w.released) {
        return;
    }
    if (st != nullptr && st->walk.Phase() == cw::WalkPhase::Walking) {
        sp::Choose(mesh, view->serial, sp::WalkIn::Release);
        w.released = true;
        note("its walk to its mark began: the stand lets go (its legs are the walk's)");
        return;
    }
    if (gCont.walkIn.authored) {
        ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
        ik::Vec3 const nowAt = ik::TransformPoint(toWorld, view->start + (view->anchor - view->start) * view->progress);
        bool const personSeen = !OutOfSight(actor, place).value_or(false);
        bool const walkSeen = AnySeen({nowAt, nowAt + ik::Vec3{0.0, 0.0, 80.0}}).value_or(true);
        if (cw::StandBecomesAuthored(personSeen, walkSeen, gCont.walkIn)) {
            sp::Choose(mesh, view->serial, sp::WalkIn::Release);
            w.verdict.way = cw::LineWalkInWay::Authored;
            w.released = true;
            ++gMotion.walkIns.standToAuthored;
            note(std::format("out of the player's sight {:.1f} s in ({:.0f}% of the walk): played as the game made it from here", view->walkS,
                view->progress * 100.0));
        }
    }
}

// After keep-in-place in the camera's update (OnUpdateCamera): the property, the pose stage's absorbed events.
void ContinuityAfterCamera() {
    if (!gC.on || !gC.world || !gInWorldForStay || !gC.openingDone || gC.object == nullptr || !ue3::runtime::IsAlive(gC.object)) {
        return;
    }
    SceneMotion& m = MotionNow();
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    double const dt = m.last.QuadPart != 0 ? static_cast<double>(qpc.QuadPart - m.last.QuadPart) / m.qpcPerS : 0.0;
    m.last = qpc;
    std::uint64_t const nowMs = GetTickCount64();
    double const at = Seconds();
    NoteLineAndShot();
    if (gC.cut != m.cutSeen) {
        m.cutSeen = gC.cut;
        m.cutMs = nowMs;
    }
    // Under the game's black or the mod's dip (0.6 s after a cut): nothing seen.
    bool const black = UnderGameBlack() || (m.cutMs != 0 && nowMs - m.cutMs < 600);
    for (Tracked const& t : gC.actors) {
        ue3::Object* const actor = t.actor;
        if (actor == nullptr || IsShepardPawn(actor) || actor == gC.playerPawn || !ue3::runtime::IsAlive(actor) || !player::IsBioPawn(actor) ||
            gActorHidden.ReadBool(actor).value_or(false)) {
            continue;
        }
        auto const rot = player::Rotation(actor);
        auto const place = player::Location(actor);
        if (!rot || !place) {
            continue;
        }
        PersonMotion& pm = MotionOf(actor);
        auto const st = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& s) { return s.actor == actor; });
        WalkInStep(st != gStay.end() ? &*st : nullptr, actor, pm, V(*place));  // a line's walk-in (research/110)
        bool const walking = (st != gStay.end() && (st->walk.Phase() == cw::WalkPhase::Walking || st->tracked)) ||
                             authored_moment::TrackMoves(actor);
        cw::MotionSample sample;
        sample.yawDeg = YawDeg(*rot);
        sample.place = {place->x, place->y, place->z};
        ue3::Object* const mesh = player::Mesh(actor);
        if (mesh != nullptr) {
            ue3::Object const* const asset = player::SkeletalMesh(mesh);
            auto bones = gMotionBones.find(asset);
            if (bones == gMotionBones.end() && asset != nullptr) {
                int pelvis = -1, head = -1;
                if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
                    for (std::size_t i = 0; i < skeleton->names.size(); ++i) {
                        std::string const n = ini::Lower(skeleton->names[i]);
                        if (pelvis < 0 && n == "pelvis") pelvis = static_cast<int>(i);
                        if (head < 0 && n == "head") head = static_cast<int>(i);
                    }
                }
                bones = gMotionBones.emplace(asset, std::pair<int, int>{pelvis, head}).first;
            }
            if (bones != gMotionBones.end()) {
                auto const bases = engine::skeleton::SpaceBases(mesh);
                auto const [pelvis, head] = bones->second;
                if (pelvis >= 0 && static_cast<std::size_t>(pelvis) < bases.size()) {
                    sample.hasPelvis = true;
                    sample.pelvis = {bases[static_cast<std::size_t>(pelvis)].tx, bases[static_cast<std::size_t>(pelvis)].ty,
                        bases[static_cast<std::size_t>(pelvis)].tz};
                }
                if (head >= 0 && static_cast<std::size_t>(head) < bases.size()) {
                    sample.hasHead = true;
                    sample.head = {bases[static_cast<std::size_t>(head)].tx, bases[static_cast<std::size_t>(head)].ty,
                        bases[static_cast<std::size_t>(head)].tz};
                }
            }
        }
        if (pm.have) {
            cw::MotionJump const jump = cw::JudgeMotion(pm.last, sample, dt, walking, gCont.motion);
            if (jump.Any()) {
                bool const unseen = !black && OutOfSight(actor, V(*place)).value_or(false);
                std::string const what = cw::Describe(jump);
                double const intoLine = m.entryMs != 0 ? static_cast<double>(nowMs - m.entryMs) / 1000.0 : 0.0;
                double const intoShot = m.shotMs != 0 ? static_cast<double>(nowMs - m.shotMs) / 1000.0 : -1.0;
                if (black) {
                    ++pm.blackJumps, ++m.blackJumps;
                } else if (unseen) {
                    ++pm.unseenJumps, ++m.unseenJumps;
                } else {
                    ++pm.jumps, ++m.jumps;
                    if (jump.parts & cw::kMotionYaw) {
                        ++pm.yaw, ++m.yaw;
                        pm.maxYawDeg = std::max(pm.maxYawDeg, jump.yawDeg);
                        m.maxYawDeg = std::max(m.maxYawDeg, jump.yawDeg);
                    }
                    if (jump.parts & cw::kMotionPlace) {
                        ++pm.place, ++m.place;
                        pm.maxPlaceUnits = std::max(pm.maxPlaceUnits, jump.placeUnits);
                    }
                    if (jump.parts & (cw::kMotionPelvis | cw::kMotionHead)) {
                        ++pm.bones, ++m.bones;
                        double const bone = std::max(jump.pelvisUnits, jump.headUnits);
                        pm.maxBoneUnits = std::max(pm.maxBoneUnits, bone);
                        m.maxBoneUnits = std::max(m.maxBoneUnits, bone);
                    }
                    if (intoLine <= 0.25) ++m.jumpsAtLineStart;
                    if (intoShot >= 0.0 && intoShot <= 0.25) ++m.jumpsAtShot;
                    if (m.firstAtS < 0.0) {
                        m.firstAtS = at;
                        m.firstWho = pm.name;
                        m.firstWhat = what;
                    }
                    AuditTrip("pose-jump", std::format("{} {} in one tick of {:.0f} ms (entry {}, {:.2f} s into it, shot {})", pm.name, what,
                        dt * 1000.0, m.entry, intoLine, m.shots));
                }
                if (m.logged < 40) {
                    ++m.logged;
                    // (the sequels' wording, with what ME1 adds: whether the player could see it, the census's actor: its Tag)
                    log::Info("convo: pose jump: {} {} in one tick of {:.0f} ms ({}){}{}", pm.name, what, dt * 1000.0, LineContext(at),
                        black ? "; under the black (not seen)" : unseen ? "; out of the player's sight" : "", TagText(pm));
                }
            }
        }
        pm.last = sample;
        pm.have = true;
    }
    // What the pose stage absorbed since the last tick (engine/ScenePose: each root lock's and blend's start, each pop too wide).
    for (engine::scene_pose::Absorbed const& e : engine::scene_pose::TakeAbsorbed()) {
        ue3::Object* who = nullptr;
        for (Tracked const& t : gC.actors) {
            if (t.actor != nullptr && ue3::runtime::IsAlive(t.actor) && player::Mesh(t.actor) == e.mesh) {
                who = t.actor;
                break;
            }
        }
        std::string_view const kind = e.kind;
        if (kind == "root lock") {
            ++m.locks;
            m.maxLockCm = std::max(m.maxLockCm, e.pelvisUnits);
        } else if (kind == "pose blend") {
            ++m.blends;
        } else {
            ++m.refused;
        }
        if (who != nullptr && m.absorbedLogged < 60) {
            ++m.absorbedLogged;
            PersonMotion const& pm = MotionOf(who);
            log::Info("convo: absorbed: {} {}: pelvis {:.0f} cm, {} {:.0f} cm / {:.0f} deg, gap {:.0f} cm, blend {:.2f} s ({}){}", pm.name,
                e.kind, e.pelvisUnits, e.bone.empty() ? std::string("-") : e.bone, e.boneUnits, e.boneDeg, e.gapUnits, e.blendS,
                LineContext(Seconds()), TagText(pm));
        }
    }
}

// Each camera update of a conversation held in the world (KeepInPlace's end): the bodies published to engine/ScenePose.
void ContinuityPublish() {
    bool const want = PoseBlendOn() && gC.on && gC.world && gC.openingDone && gInWorldForStay;
    if (!want) {
        if (gScenePosePublished) {
            engine::scene_pose::Clear();
            gScenePosePublished = false;
            log::Info("convo: pose blend: off ({}): every body's pose the game's again", gPoseBlendOverride ? "mevr convo poseblend" : "[Cinematics] worldPoseBlend");
        }
        return;
    }
    engine::scene_pose::Request request;
    request.settings = gCont.blend;
    if (gPoseBlendKindOverride) request.settings.method = *gPoseBlendKindOverride;
    request.rootLock = gCont.rootLock;
    if (gRootLockOverride) request.rootLock.on = *gRootLockOverride;
    request.walkInHold = WalkInMode() == "hold";
    request.walkInChoose = WalkInOn();  // research/110: each walk-in's way is WalkInStep's
    request.stepOnSpot = WalkInMode() == "lock";  // the guard off only for the lock A/B (research/110 section 12)
    for (Tracked const& t : gC.actors) {
        ue3::Object* const actor = t.actor;
        if (actor == nullptr || IsShepardPawn(actor) || actor == gC.playerPawn || !ue3::runtime::IsAlive(actor) || !player::IsBioPawn(actor) ||
            gActorHidden.ReadBool(actor).value_or(false)) {
            continue;
        }
        if (ue3::Object* const mesh = player::Mesh(actor); mesh != nullptr && ue3::runtime::IsAlive(mesh)) {
            request.meshes.push_back(mesh);
        }
        if (request.meshes.size() >= static_cast<std::size_t>(engine::scene_pose::kMaxPeople)) break;
    }
    SceneMotion& m = MotionNow();
    if (!m.published) {
        m.published = true;
        log::Info("convo: pose blend: conversation {}: {} bodies through the {} blend (worldPoseBlendS {:.2f}, a pop past {:.1f} m/s or {:.0f} "
                  "deg/s), the root lock {}{}", gC.number, request.meshes.size(), ik::inertial::Name(request.settings.method),
            request.settings.blendS, request.settings.speedUnitsPerS / 100.0, request.settings.turnDegPerS, request.rootLock.on ? "on" : "off",
            engine::bone_pose::Installed() ? "" : "; the UpdateSkelPose hook is not in: nothing is blended");
    }
    engine::scene_pose::Publish(std::move(request));
    gScenePosePublished = true;
}

std::string PoseBlendText() {
    engine::scene_pose::Stats const s = engine::scene_pose::GetStats();
    std::string out;
    for (engine::scene_pose::PersonStats const& p : s.people) {
        std::string who = "?";
        for (Tracked const& t : gC.actors) {
            if (t.actor != nullptr && ue3::runtime::IsAlive(t.actor) && player::Mesh(t.actor) == p.mesh) who = t.name;
        }
        out += std::format("{}{}: {} pops ({}), blended in {} of {} poses (the longest blend {:.2f} s), offsets at most {:.0f} cm / {:.0f} deg; "
                           "{} too wide to blend (at most {:.0f} cm); root locks {} (at most {:.0f} cm back, {} poses); {:.0f} us a pose (at "
                           "most {:.0f}), {} bones ({} the face's){}",
            out.empty() ? "" : "; ", who, p.pops,
            p.pops > 0 ? std::format("the last {} {:.0f} cm / {:.0f} deg at {:.1f} s", p.lastPopName, p.lastPopUnits, p.lastPopDeg, p.lastPopAtS)
                       : std::string("none"),
            p.written, p.calls, p.maxBlendS, p.maxOffsetUnits, p.maxOffsetDeg, p.refused, p.maxRefusedUnits, p.locks, p.maxLockUnits,
            p.lockedPoses, p.calls > 0 ? p.microsTotal / static_cast<double>(p.calls) : 0.0, p.microsMax, p.bones, p.face,
            p.lastReject != nullptr ? std::string(", ") + p.lastReject : std::string());
    }
    if (s.broken) out += "; the stage stopped (an access violation)";
    return out.empty() ? std::string("no body blended") : out;
}

// The walk-ins' line for a scene (research/110; the sequels' WalkInText): how each was judged, and the pose's seconds per way
// (engine/ScenePose): `on the spot` is the bug the owner saw (0 under worldPoseWalkIn = walk: the guard holds those, research/110
// section 12).
std::string WalkInText() {
    cw::LineWalkInTally const& t = gMotion.walkIns;
    engine::scene_pose::WalkInTotals const w = engine::scene_pose::WalkInSums();
    std::string people;
    for (auto const& [actor, pm] : gMotion.people) {
        if (pm.walkIns == 0) continue;
        people += std::format("{}{}: {} (stood {}, as made {})", people.empty() ? "" : "; ", pm.name, pm.walkIns, pm.stood, pm.authored);
    }
    return std::format("worldPoseWalkIn {} (worldWalkInAuthored {}); {} walk-ins: stood {} (with a mark ME1's walk takes after: {}, of them "
                       "much nearer {} or farther {}; no mark {}), as made out of sight {} (of them from a stand {}); the pose: on the spot "
                       "{:.2f} s (the feet {:.0f} cm), stood {:.2f} s, let go {}, held by the guard {} times ({:.2f} s){}{}",
        WalkInMode(), gCont.walkIn.authored ? "on" : "off", t.walks, t.stood, t.noCarry, t.wayShort, t.wayLong, t.noMark, t.authored,
        t.standToAuthored, w.onSpotS, w.onSpotFootUnits, w.standS, w.releases, w.guards, w.guardS, people.empty() ? "" : "; ", people);
}

// The scene's end (End, before the conversation's state is cleared).
void ContinuityEnd() {
    if (gMotion.number == gC.number && gC.number != 0 && gC.world) {
        SceneMotion const& m = gMotion;
        std::string people;
        for (auto const& [actor, pm] : m.people) {
            people += std::format("{}{}: {} jumps (yaw {}, place {}, pose {}; at most {:.0f} deg, {:.0f} cm), {} out of sight, {} under the black; "
                                  "facings kept {} cheats {} held {} eased {} deferred {} (out of sight {}, timed out {}) to the eyes {} (the "
                                  "scene's largest at once {:.0f} deg), re-faces {}, home {}; placements glided {} (out of sight {}), marks taken out "
                                  "of sight {}",
                people.empty() ? "" : "; ", pm.name, pm.jumps, pm.yaw, pm.place, pm.bones, pm.maxYawDeg, pm.maxBoneUnits, pm.unseenJumps,
                pm.blackJumps, pm.kept, pm.cheats, pm.held, pm.eased, pm.deferred, pm.unseen, pm.timedOut, pm.toEyes, pm.sceneTurnMaxDeg,
                pm.reface, pm.home, pm.glides, pm.glidesUnseen, pm.placesUnseen);
        }
        // (the sequels' wording up to the pose blend's on|off: tools/pose-census.py's CONTINUITY reads it)
        log::Info("convo: continuity: conversation {}: {} pose jumps drawn in the player's sight ({} of the facing, {} of the place, {} of the pose; "
                  "{} within 0.25 s of a new line, {} of a new shot; {} lines, {} shots), {} more out of his sight, {} under the black; the facing "
                  "{} (worldTurn), the camera's cheats {} ({} dropped), re-stages out of sight {} (facings {} deferred, {} out of sight, {} timed "
                  "out; marks taken out of sight {}; {:.1f} s waited), the placement glide {} ({} glided, {} out of sight), the pose blend {} ({}, "
                  "the root lock {}; {} root locks at most {:.0f} cm, {} blends, {} too wide); {}",
            gC.number, m.jumps, m.yaw, m.place, m.bones, m.jumpsAtLineStart, m.jumpsAtShot, m.lines, m.shots, m.unseenJumps, m.blackJumps,
            ContinuityFacingOn() ? "on" : "off", gCheatsOverride.value_or(gCont.cheat.on) ? "dropped" : "kept", m.cheats, RestageOn() ? "on" : "off",
            m.deferred, m.unseen, m.timedOut, m.placesUnseen, m.waitedS, GlideOn() ? "on" : "off", m.glides, m.glidesUnseen,
            PoseBlendOn() ? "on" : "off", ik::inertial::Name(gPoseBlendKindOverride.value_or(gCont.blend.method)),
            gRootLockOverride.value_or(gCont.rootLock.on) ? "on" : "off", m.locks, m.maxLockCm, m.blends, m.refused,
            people.empty() ? std::string("nobody sampled") : people);
        if (gScenePosePublished || m.published) {
            log::Info("convo: pose blend: conversation {}: {}", gC.number, PoseBlendText());
            log::Info("convo: walk-ins: conversation {}: {}", gC.number, WalkInText());
        }
    }
    if (gScenePosePublished) {
        engine::scene_pose::Clear();
        gScenePosePublished = false;
    }
}

// The walk-ins' audit fields (the sequels' names; research/110).
std::string WalkInAuditFields(bool mine) {
    cw::LineWalkInTally const t = mine ? gMotion.walkIns : cw::LineWalkInTally{};
    engine::scene_pose::WalkInTotals const w = mine ? engine::scene_pose::WalkInSums() : engine::scene_pose::WalkInTotals{};
    return std::format(", \"walkInMode\": \"{}\", \"walkIns\": {}, \"walkInsCarried\": {}, \"walkInsStood\": {}, \"walkInsAsMade\": {}, "
                       "\"walkInsNoMark\": {}, \"walkInsWayShort\": {}, \"walkInsWayLong\": {}, \"walkInsNoCarry\": {}, "
                       "\"walkInOnSpotS\": {:.2f}, \"walkInOnSpotFootCm\": {:.0f}, \"walkInStandS\": {:.2f}, \"walkInGuardCount\": {}, "
                       "\"walkInGuardS\": {:.2f}",
        WalkInMode(), t.walks, t.carried, t.stood, t.authored, t.noMark, t.wayShort, t.wayLong, t.noCarry, w.onSpotS, w.onSpotFootUnits,
        w.standS, w.guards, w.guardS);
}

// The summary's audit fields (AuditJson) and the records' `motion` (tools/scene_audit.py's pose-jump rule): the sequels' names.
std::string ContinuityAuditFields() {
    bool const mine = gMotion.number == gC.number && gC.number != 0;
    SceneMotion const none;
    SceneMotion const& m = mine ? gMotion : none;
    return std::format("\"poseJumps\": {}, \"poseJumpYaw\": {}, \"poseJumpPlace\": {}, \"poseJumpPose\": {}, \"poseJumpMaxDeg\": {:.0f}, "
                       "\"poseJumpMaxCm\": {:.0f}, \"poseJumpWho\": \"{}\", \"poseJumpWhat\": \"{}\", \"poseJumpAtS\": {:.1f}, "
                       "\"poseJumpsUnseen\": {}, \"poseJumpsBlack\": {}, \"facingKept\": {}, \"facingHeld\": {}, \"facingEased\": {}, "
                       "\"facingReface\": {}, \"facingCheats\": {}, \"facingDeferred\": {}, \"facingUnseen\": {}, \"facingTimedOut\": {}, "
                       "\"facingToEyes\": {}, \"placeGlided\": {}, \"placeGlidedUnseen\": {}, \"placeUnseen\": {}, \"rootLocks\": {}, "
                       "\"poseBlends\": {}",
        m.jumps, m.yaw, m.place, m.bones, m.maxYawDeg, m.maxBoneUnits, JsonText(m.firstWho), JsonText(m.firstWhat), m.firstAtS,
        m.unseenJumps, m.blackJumps, m.kept, m.held, m.eased, m.reface, m.cheats, m.deferred, m.unseen, m.timedOut, m.toEyes, m.glides,
        m.glidesUnseen, m.placesUnseen, m.locks, m.blends) + WalkInAuditFields(mine);
}
std::string ContinuityRecordJson() {
    return "{" + ContinuityAuditFields() + std::format(", \"facing\": {}, \"poseBlend\": {}, \"poseBlendKind\": \"{}\", \"rootLock\": {}, "
                                                       "\"cameraCheats\": {}, \"restageMoves\": {}, \"placeGlide\": {}}}",
        ContinuityFacingOn() ? "true" : "false", PoseBlendOn() ? "true" : "false",
        ik::inertial::Name(gPoseBlendKindOverride.value_or(gCont.blend.method)), gRootLockOverride.value_or(gCont.rootLock.on) ? "true" : "false",
        gCheatsOverride.value_or(gCont.cheat.on) ? "true" : "false", RestageOn() ? "true" : "false", GlideOn() ? "true" : "false");
}

// `mevr convo poseblend|rootlock|facing|cheats|restage|glide|continuity|motion` (Command).
std::optional<std::string> ContinuityConsole(std::string const& verb, std::string const& v) {
    auto toggle = [&](std::optional<bool>& o, char const* on, char const* off) {
        if (v == on || v == "on") o = true;
        else if (v == off || v == "off") o = false;
        else if (v == "auto") o.reset();
    };
    if (verb == "poseblend") {
        toggle(gPoseBlendOverride, "on", "off");
        if (v == "inertial" || v == "dead") {
            gPoseBlendOverride = true;
            gPoseBlendKindOverride = v == "dead" ? ik::inertial::Method::Dead : ik::inertial::Method::Inertial;
        }
        if (v == "auto") gPoseBlendKindOverride.reset();
        return std::format("convo: the pose blend {}, {} ({}); {}", PoseBlendOn() ? "on" : "off",
            ik::inertial::Name(gPoseBlendKindOverride.value_or(gCont.blend.method)), gPoseBlendOverride ? "mevr convo poseblend" : "[Cinematics] worldPoseBlend",
            PoseBlendText());
    }
    if (verb == "rootlock") {
        toggle(gRootLockOverride, "on", "off");
        return std::format("convo: the root lock {} (worldPoseRootLockM {:.2f}); {}", gRootLockOverride.value_or(gCont.rootLock.on) ? "on" : "off",
            gCont.rootLock.jumpUnits / 100.0, PoseBlendText());
    }
    if (verb == "facing") {
        toggle(gFacingOverride, "on", "off");
        for (Stay& st : gStay) {
            st.facing = {};
        }
        return std::format("convo: the facing {} ({}; worldTurn {}): this scene kept {}, held {}, eased {}, re-faced {}",
            ContinuityFacingOn() ? "the core's (cw::StepSceneFacing)" : "ME1's own", gFacingOverride ? "mevr convo facing" : "the rule",
            gSettings.turnRule == cw::TurnRule::Roles ? "roles" : "not roles", gMotion.kept, gMotion.held, gMotion.eased, gMotion.reface);
    }
    if (verb == "cheats") {
        toggle(gCheatsOverride, "drop", "keep");
        return std::format("convo: the camera's cheats {} (worldCheatGainDeg {:.0f}): {} this scene",
            gCheatsOverride.value_or(gCont.cheat.on) ? "dropped" : "kept", gCont.cheat.gainDeg, gMotion.cheats);
    }
    if (verb == "restage") {
        toggle(gRestageOverride, "on", "off");
        return std::format("convo: re-stages out of the player's sight {} (worldRestageWaitS {:.1f}, worldRestageViewDeg {:.0f}): facings {} "
                           "deferred, {} out of sight, {} timed out; marks taken out of sight {}", RestageOn() ? "on" : "off", gCont.restageWaitS,
            gCont.viewConeDeg, gMotion.deferred, gMotion.unseen, gMotion.timedOut, gMotion.placesUnseen);
    }
    if (verb == "glide") {
        toggle(gGlideOverride, "on", "off");
        for (Stay& st : gStay) {
            st.glide = {};
        }
        return std::format("convo: the placement glide {} (worldPlaceGlide, at worldWalkSpeedMS {:.1f} m/s): {} glided, {} taken out of sight",
            GlideOn() ? "on" : "off", gSettings.walkSpeedMS, gMotion.glides, gMotion.glidesUnseen);
    }
    if (verb == "continuity") {
        // Every part at once: the A/B of the lane's runs (off: ME1 as it was).
        for (std::optional<bool>* o : {&gPoseBlendOverride, &gRootLockOverride, &gFacingOverride, &gCheatsOverride, &gRestageOverride, &gGlideOverride}) {
            toggle(*o, "on", "off");
        }
        if (v == "auto") gPoseBlendKindOverride.reset();
        for (Stay& st : gStay) {
            st.facing = {};
            st.glide = {};
        }
        log::Info("convo: continuity {} (mevr convo continuity)", v);
        return std::format("convo: continuity {}: the pose blend {}, the root lock {}, the facing {}, the cheats {}, re-stages out of sight {}, "
                           "the placement glide {}", v, PoseBlendOn() ? "on" : "off", gRootLockOverride.value_or(gCont.rootLock.on) ? "on" : "off",
            ContinuityFacingOn() ? "the core's" : "ME1's own", gCheatsOverride.value_or(gCont.cheat.on) ? "dropped" : "kept", RestageOn() ? "on" : "off",
            GlideOn() ? "on" : "off");
    }
    if (verb == "walkin") {
        if (v == "walk" || v == "hold" || v == "lock") gWalkInOverride = v;
        if (v == "auto") gWalkInOverride.reset();
        return std::format("convo: a line's walk-in under the root lock: {} ({}): {}; {}",
            WalkInMode() == "walk" ? "stood until it arrives, or played as made out of sight (walk)"
            : WalkInMode() == "hold" ? "held still at most 2 s (hold)" : "played on the spot (lock)",
            gWalkInOverride ? "mevr convo walkin" : "[Cinematics] worldPoseWalkIn", WalkInText(), PoseBlendText());
    }
    if (verb == "motion") {
        return std::format("convo: motion this scene: {}", ContinuityRecordJson());
    }
    return std::nullopt;
}
