// SPDX-License-Identifier: MIT
// Continuity on the sequels (lane POSE1, 2026-11-29; included by game/SequelConversationWorld.cpp inside its anonymous namespace,
// after the circle and the walk). The owner, of Jacob on Lazarus: "characters would almost have discrete animation frames and they
// wouldn't transition"; "Ideally I want a robust fix". ME2's director re-stages people at every camera cut (every 3-4 s) and each
// line starts its own pose; the flat game hides it behind the cut, the player's place sees every pop. Three parts, on the shared
// core (core/vr/SceneContinuity, core/ik/Inertial), this file the sequels' adapter:
//   - The property (the live audit's `pose-jump`): after the camera's update, the last thing before the frame is drawn, each person
//     of a held conversation is sampled (the pawn's yaw and place, its pelvis and head in the mesh's component space) and judged
//     against the last tick (cw::JudgeMotion: faster than a body could, a real walk excused): `conversation world: pose jump: ...`
//     per jump (the first 40 a scene), the audit's line once, the summary's `audit` counts, the records' `motion`.
//   - The pose: the people's body meshes published to engine/ScenePose (the inertial blend in the UpdateSkelPose hook): a cut's
//     re-stage pose, a new line's start pose or a gesture's pop is drawn as a smooth move from the pose before. [Cinematics]
//     worldPoseBlend (1), worldPoseBlendS (0.4), worldPoseSpeedMS (4); `mevr convo poseblend on|off|auto` (the A/B).
//   - The facing: a facing the scene sets at once is kept (within worldTurnKeepDeg), held (it would turn someone engaged with the
//     player away from him) or turned to at ME1's rate, and ME1's re-face for the player on top (cw::StepSceneFacing). ME1's keys and
//     defaults: worldTurn (roles; off: the game's facings, set at once), worldTurnDegPerS 60, worldTurnComfortDeg 80,
//     worldTurnSettleDeg 40, worldTurnDwellS 1, worldTurnWithinM 4, worldTurnHomeS 3; new: worldTurnKeepDeg (10). Written after the
//     camera's update as the pawn's rotation and its desired rotation; `mevr convo facing on|off|auto`.
// The trail for the menu's bug report: each person's place, yaw, pelvis and head at 10 Hz and every jump and turn, the last 30 s,
// written to %LOCALAPPDATA%\MEVR\reports\scene-trail.json as our menu opens (NoteMainMenu; src/install/Report.cpp copies it) and as
// a scene ends. Since lane CENSUS1 (research/103) it also holds the scene held last's absorbed events (each root lock's, blend's and
// facing decision's raw offset, its line and shot) and its lines; on a development machine ([Report] mode = local, or the developer
// request files) each ended scene's trail is also kept in the ring %LOCALAPPDATA%\MEVR\scene-trails\ (the last 50,
// core/vr/SceneTrailRing) for tools/pose-census.py's `calibrate`.

struct ContinuitySettings {
    bool poseBlend = true;
    ik::inertial::Settings blend;
    ik::inertial::RootLockLimits rootLock;  // worldPoseRootLock (1), worldPoseRootLockM (0.3)
    bool facing = true;
    cw::TurnRule turnRule = cw::TurnRule::Roles;
    cw::FacingLimits facingLimits;
    double turnWithinUnits = 400.0;
    cw::MotionLimits motion;
    bool trail = true;
    // A real re-stage's move of someone the circle and the squad leave alone, carried out out of the player's sight (the owner's yes
    // of 2026-11-29): worldRestageMoves (1), a move within worldRestageKeepM (0.5) dropped, the view's cone worldRestageViewDeg (70).
    bool restageMoves = true;
    double restageKeepUnits = 50.0;
    double viewConeDeg = 70.0;
    // Stage once (lane STAGE1, 2026-11-30; core/vr/StageOnce): one place per person for the whole conversation; a re-stage to a
    // similar location in the conversation's space dropped, a real one walked or carried out of sight. worldStageOnce (1),
    // worldStageOnceSimilarM (2), worldStageOnceMarginM (1.5), worldStageOnceSpaceMinM (2).
    cw::StageOnceLimits stageOnce;
    // A line's walk-in under the root lock (research/110): `walk` (the default since 2026-12-03, the owner: realistic walks, never on
    // the spot) judges each one (cw::JudgeLineWalkIn: carried to the scene's mark, stood until it arrives, or played as the game made it out
    // of the player's sight); `lock` plays it on the spot (POSE1's); `hold` holds it at most 2 s (STAGE1's A/B). worldPoseWalkIn;
    // worldWalkInRatioMin (0.6), worldWalkInRatioMax (1.6), worldWalkInAuthored (1).
    bool walkInHold = false;
    cw::LineWalkInLimits walkIn;
    std::uint64_t ms = 0;
};
ContinuitySettings gContinuity;
std::optional<bool> gPoseBlendOverride;  // `mevr convo poseblend on|off|auto`
std::optional<ik::inertial::Method> gPoseBlendKindOverride;  // `mevr convo poseblend inertial|dead`
std::optional<bool> gFacingOverride;     // `mevr convo facing on|off|auto`
std::optional<bool> gCheatsOverride;     // `mevr convo cheats drop|keep|auto`
std::optional<bool> gRestageOverride;    // `mevr convo restage on|off|auto` (the out-of-sight deferral, facings and places)
std::optional<bool> gRootLockOverride;   // `mevr convo rootlock on|off|auto`
std::optional<bool> gStageOnceOverride;  // `mevr convo stageonce on|off|auto`
std::optional<std::string> gWalkInOverride; // `mevr convo walkin walk|hold|lock|auto`
bool gWalkInCanary = false;  // `mevr convo walkin canary on|off`: each carry aimed 2 m off its mark (the broken run: the arrival check must catch it)

void ReadContinuitySettings() {
    std::uint64_t const now = GetTickCount64();
    if (gContinuity.ms != 0 && now - gContinuity.ms < 2000) return;
    gContinuity.ms = now;
    std::wstring const path = engine::SettingsFile().wstring();
    auto const number = [&](wchar_t const* key, double fallback, double low, double high) {
        wchar_t text[32] = {};
        vr::settings_file::String(L"Cinematics", key, L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
        std::string narrow;
        for (wchar_t const* c = text; *c != 0; ++c) narrow.push_back(static_cast<char>(*c & 0x7F));
        return std::clamp(ini::Number(narrow).value_or(fallback), low, high);
    };
    ContinuitySettings& c = gContinuity;
    c.poseBlend = number(L"worldPoseBlend", 1.0, 0.0, 1.0) != 0.0;
    c.blend.blendS = number(L"worldPoseBlendS", 0.4, 0.05, 2.0);
    c.blend.speedUnitsPerS = number(L"worldPoseSpeedMS", 4.0, 0.5, 20.0) * 100.0;
    c.blend.glideUnitsPerS = number(L"worldPoseGlideMS", 1.4, 0.5, 20.0) * 100.0;  // a walking pace (2026-12-10)
    c.rootLock.on = number(L"worldPoseRootLock", 1.0, 0.0, 1.0) != 0.0;
    c.rootLock.jumpUnits = number(L"worldPoseRootLockM", 0.3, 0.05, 5.0) * 100.0;
    {
        wchar_t text[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldTurn", L"roles", text, static_cast<DWORD>(std::size(text)), path.c_str());
        std::string narrow;
        for (wchar_t const* p = text; *p != 0; ++p) narrow.push_back(static_cast<char>(*p & 0x7F));
        c.turnRule = cw::ParseTurnRule(narrow, cw::TurnRule::Roles);
        c.facing = c.turnRule != cw::TurnRule::Off;  // look and always: the roles' rule here
    }
    c.facingLimits.turnDegPerS = number(L"worldTurnDegPerS", 60.0, 10.0, 1000.0);
    c.facingLimits.keepDeg = number(L"worldTurnKeepDeg", 10.0, 0.0, 90.0);
    c.facingLimits.attention.comfortDeg = number(L"worldTurnComfortDeg", cw::kRoleComfortDeg, 5.0, 180.0);
    c.facingLimits.attention.settleDeg = number(L"worldTurnSettleDeg", cw::kRoleSettleDeg, 0.0, 90.0);
    c.facingLimits.attention.dwellS = number(L"worldTurnDwellS", 1.0, 0.0, 30.0);
    c.facingLimits.homeS = number(L"worldTurnHomeS", 3.0, -1.0, 600.0);
    c.turnWithinUnits = number(L"worldTurnWithinM", cw::kRoleRangeM, 0.0, 100.0) * 100.0;
    c.motion.minTurnDeg = number(L"worldPoseJumpDeg", 15.0, 1.0, 180.0);
    c.motion.minBoneUnits = number(L"worldPoseJumpCm", 8.0, 1.0, 100.0);
    c.trail = number(L"worldSceneTrail", 1.0, 0.0, 1.0) != 0.0;
    {
        wchar_t text[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldPoseBlendKind", L"inertial", text, static_cast<DWORD>(std::size(text)), path.c_str());
        c.blend.method = gPoseBlendKindOverride.value_or(std::wstring_view(text) == L"dead" ? ik::inertial::Method::Dead : ik::inertial::Method::Inertial);
        vr::settings_file::String(L"Cinematics", L"worldCameraCheats", L"drop", text, static_cast<DWORD>(std::size(text)), path.c_str());
        c.facingLimits.cheat.on = gCheatsOverride.value_or(std::wstring_view(text) != L"keep" && std::wstring_view(text) != L"0");
    }
    c.facingLimits.cheat.gainDeg = number(L"worldCheatGainDeg", 10.0, 0.0, 90.0);
    c.facingLimits.cheat.placeUnits = number(L"worldCheatPlaceM", 0.6, 0.0, 5.0) * 100.0;
    c.restageMoves = gRestageOverride.value_or(number(L"worldRestageMoves", 1.0, 0.0, 1.0) != 0.0);
    c.facingLimits.outOfSightWaitS = c.restageMoves ? number(L"worldRestageWaitS", 3.0, 0.0, 60.0) : 0.0;
    c.restageKeepUnits = number(L"worldRestageKeepM", 0.5, 0.0, 10.0) * 100.0;
    c.viewConeDeg = number(L"worldRestageViewDeg", 70.0, 20.0, 179.0);
    c.stageOnce.on = gStageOnceOverride.value_or(number(L"worldStageOnce", 1.0, 0.0, 1.0) != 0.0);
    c.stageOnce.keepUnits = c.restageKeepUnits;
    c.stageOnce.similarUnits = number(L"worldStageOnceSimilarM", 2.0, 0.0, 20.0) * 100.0;
    c.stageOnce.marginUnits = number(L"worldStageOnceMarginM", 1.5, 0.0, 20.0) * 100.0;
    c.stageOnce.minRadiusUnits = number(L"worldStageOnceSpaceMinM", 2.0, 0.0, 20.0) * 100.0;
    c.stageOnce.targetDeg = number(L"worldStageOnceTargetDeg", 30.0, 0.0, 90.0);
    {
        wchar_t text[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldPoseWalkIn", L"walk", text, static_cast<DWORD>(std::size(text)), path.c_str());
        std::string mode;
        for (wchar_t const* p = text; *p != 0; ++p) mode.push_back(static_cast<char>(*p & 0x7F));
        mode = gWalkInOverride.value_or(ini::Lower(ini::Trim(mode)));
        c.walkInHold = mode == "hold";
        c.walkIn.on = mode != "hold" && mode != "lock";
        c.walkIn.markUnits = c.restageKeepUnits;
        c.walkIn.minRatio = number(L"worldWalkInRatioMin", 0.6, 0.0, 5.0);
        c.walkIn.maxRatio = number(L"worldWalkInRatioMax", 1.6, 0.0, 10.0);
        c.walkIn.authored = number(L"worldWalkInAuthored", 1.0, 0.0, 1.0) != 0.0;
    }
}

// worldPoseWalkIn as it stands (the logs').
char const* WalkInModeName() {
    return gContinuity.walkIn.on ? "walk" : gContinuity.walkInHold ? "hold" : "lock";
}

bool StageOnceOn() {
    return gContinuity.stageOnce.on;
}

// Out of the player's sight: both the head and the middle of the body outside the drawn view's cone of viewConeDeg about where
// the head faces (the eye's half view and a margin), or behind him; nullopt without a view.
std::optional<bool> OutOfSight(ue3::Object* actor, ue3::Vector const& place) {
    auto const frame = view_anchor::Current();
    if (!frame || !vr::host_view::Latest().valid) return std::nullopt;
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    double const cone = std::cos(gContinuity.viewConeDeg * (3.14159265358979323846 / 180.0));
    auto const seen = [&](ik::Vec3 const& p) {
        XrVector3f const t = engine::ToTracking(*frame, engine::UnrealVector{p.x, p.y, p.z});
        ik::Vec3 const v = ik::Rotate(toHead, {t.x - head.position.x, t.y - head.position.y, t.z - head.position.z});
        double const l = ik::Length(v);
        return l > 1e-6 && -v.z / l >= cone;  // within the cone about -Z (OpenXR's forward)
    };
    std::optional<HeadPose> const headPose = HeadPoseOf(actor);
    ik::Vec3 const top = headPose ? headPose->at : ik::Vec3{place.x, place.y, place.z + 70.0};
    ik::Vec3 const middle{place.x, place.y, place.z};
    bool const topInCone = seen(top), middleInCone = seen(middle);
    if (!topInCone && !middleInCone) return true;
    // In the cone but behind a wall is out of sight too (the owner's report of 2026-12-10, Veetor's scene at Freedom's Progress: the
    // stage moved Tali 30 m from the warehouse past a wall; judged "in sight" by the cone alone, she was walked 30 m through the
    // level by the AI and never arrived). The level's geometry only (FastTrace): people never hide anyone.
    ue3::Object* const tracer = player::Pawn(player::Controller());
    ue3::Vector const eyes{static_cast<float>(frame->headWorld.x), static_cast<float>(frame->headWorld.y),
        static_cast<float>(frame->headWorld.z)};
    auto const clear = [&](ik::Vec3 const& p) {
        return LineOfSight(tracer, eyes, ue3::Vector{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)});
    };
    return !(topInCone && clear(top)) && !(middleInCone && clear(middle));
}

// Whether any of these world points is in the player's sight (the same cone as OutOfSight); nullopt without a view.
std::optional<bool> AnySeen(std::initializer_list<ik::Vec3> points) {
    auto const frame = view_anchor::Current();
    if (!frame || !vr::host_view::Latest().valid) return std::nullopt;
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    double const cone = std::cos(gContinuity.viewConeDeg * (3.14159265358979323846 / 180.0));
    for (ik::Vec3 const& p : points) {
        XrVector3f const t = engine::ToTracking(*frame, engine::UnrealVector{p.x, p.y, p.z});
        ik::Vec3 const v = ik::Rotate(toHead, {t.x - head.position.x, t.y - head.position.y, t.z - head.position.z});
        double const l = ik::Length(v);
        if (l > 1e-6 && -v.z / l >= cone) return true;
    }
    return false;
}

bool PoseBlendOn() {
    return gPoseBlendOverride.value_or(gContinuity.poseBlend);
}
bool FacingOn() {
    return gFacingOverride.value_or(gContinuity.facing);
}

// ---- The trail (the last 30 s, every person of the held scenes) -----------------------------------------------------------------
constexpr double kTrailSeconds = 30.0;
struct TrailRow {
    std::uint64_t ms = 0;
    std::uint32_t scene = 0;
    void const* actor = nullptr;
    float x = 0, y = 0, z = 0, yaw = 0;
    bool bones = false;
    float px = 0, py = 0, pz = 0, hx = 0, hy = 0, hz = 0;
    std::int32_t entry = -1;
    std::uint32_t shot = 0;
    std::uint32_t cut = 0;
};
struct TrailEvent {
    std::uint64_t ms = 0;
    std::uint32_t scene = 0;
    std::string who;
    std::string what;    // "pose-jump", "facing kept", "facing held", "facing eased", "re-face", "home", "pose blend"
    std::string detail;
    std::int32_t entry = -1;
    std::uint32_t shot = 0;
};
struct TrailScene {
    std::uint32_t serial = 0;
    std::uint64_t startMs = 0;
    std::string name;
};
// What the layer absorbed in the scene held now, the whole scene's (lane CENSUS1, research/103: the raw offsets tools/pose-census.py's
// `calibrate` compares with the census's predictions): each root lock's and blend's start (engine/ScenePose's Absorbed: the pelvis's
// raw jump), each pop too wide to blend, each facing the scene set at once (the raw turn the facing rule took in), with who, the
// line, the shot and the time into each.
struct TrailAbsorbed {
    std::uint64_t ms = 0;
    std::uint32_t scene = 0;
    std::string who, tag, kind, bone;
    std::int32_t entry = -1;
    double intoLine = 0.0;
    std::uint32_t shot = 0;
    double intoShot = -1.0;
    double cm = -1.0, boneCm = -1.0, boneDeg = -1.0, gapCm = -1.0, blendS = -1.0, deg = -1.0;
};
constexpr std::size_t kAbsorbedMax = 4000;
struct TrailLine {
    std::uint32_t scene = 0;
    std::int32_t entry = -1;
    std::uint64_t ms = 0;
};
struct Trail {
    std::deque<TrailRow> rows;
    std::deque<TrailEvent> events;
    std::vector<TrailScene> scenes;
    std::map<void const*, std::pair<std::string, std::string>> names;  // actor: display name, object name
    std::map<void const*, std::string> tags;                           // actor: its Tag (the census's actor: research/103)
    std::vector<TrailAbsorbed> absorbed;                               // the scene held now (cleared at the next)
    std::vector<TrailLine> lines;                                      // ... its lines in the order shown
    bool menuWasOpen = false;
    unsigned written = 0;
    unsigned ringWritten = 0;
};
Trail gTrail;
ue3::FieldRef gContinuityTag{"Engine.Actor", "Tag", ue3::kEveryGame};

std::string ActorTag(ue3::Object* actor) {
    auto const tag = actor != nullptr ? gContinuityTag.Read<ue3::Name>(actor) : std::nullopt;
    return tag ? ue3::runtime::Get().ToString(*tag) : std::string();
}

void TrailTrim(std::uint64_t now) {
    std::uint64_t const keep = static_cast<std::uint64_t>(kTrailSeconds * 1000.0);
    while (!gTrail.rows.empty() && now - gTrail.rows.front().ms > keep) gTrail.rows.pop_front();
    while (!gTrail.events.empty() && now - gTrail.events.front().ms > keep) gTrail.events.pop_front();
    while (gTrail.rows.size() > 20000) gTrail.rows.pop_front();
    while (gTrail.events.size() > 2000) gTrail.events.pop_front();
}

// ---- The scene's motion (the property, the facing's decisions) -------------------------------------------------------------------
struct PersonMotion {
    std::string name;
    bool have = false;
    cw::MotionSample last;
    cw::FacingState facing;
    std::uint64_t trailMs = 0;
    unsigned jumps = 0, yaw = 0, place = 0, bones = 0;
    double maxYawDeg = 0.0, maxBoneUnits = 0.0, maxPlaceUnits = 0.0;
    unsigned kept = 0, held = 0, eased = 0, reface = 0, home = 0;
    double sceneTurnMaxDeg = 0.0;
    unsigned logged = 0;  // facing decisions logged for this person
    bool haveSceneYaw = false;
    double lastSceneYaw = 0.0;  // the scene's last facing set at once (its next word is news)
    unsigned cheats = 0, deferred = 0, unseen = 0, timedOut = 0;
    unsigned unseenJumps = 0;  // jumps drawn out of the player's sight (not the property's)
    // A real re-stage's place, waiting for the person to be out of the player's sight (worldRestageMoves).
    std::uint64_t wantSeenMs = 0;
    std::optional<ue3::Vector> pendingPlace;
    std::uint64_t pendingPlaceMs = 0;
    unsigned placeDropped = 0, placeDeferred = 0, placeUnseen = 0, placeWalked = 0;
    // Stage once (lane STAGE1): the stage's last ask for the person (its node: where the scene's facings are for), its home (where the
    // scene first had it, moved only by a real move), a real move waiting (its facing there), and this person's tally.
    std::optional<ue3::Vector> stageAt;
    std::optional<ue3::Vector> homeAt;
    bool pendingReal = false;
    bool pendingWalled = false;  // the real move's way passes a wall or a closed door (another space): never walked
    std::optional<double> pendingYaw;
    bool wayLogged = false;
    std::optional<double> lastDroppedYaw;  // the stage's last facing dropped (it repeats a word for a few ticks)
    unsigned shuffles = 0, real = 0, facingsDropped = 0, facingsRetargeted = 0, facingsLogged = 0, restagesLogged = 0;
    std::optional<double> markYaw;  // the facing the stage gave with its last ask (the facing for its node)
    // The scene's own facing for the person (its first drawn facing, then each facing the stage sets: for its node `stageAt`), never
    // ours: whom the scene composed it to address (AddressesAnotherNow).
    std::optional<double> sceneYaw;
    bool addresseeLogged = false;
    // The walk-in under way (research/110): engine/ScenePose's walk number, its verdict, a carry's way, turn and progress.
    struct WalkInRun {
        std::uint64_t serial = 0;
        std::uint64_t startMs = 0;
        bool decided = false;
        bool still = false;      // judged a pose off the pawn that doesn't walk (drawn where the person stands, as before)
        bool done = false;
        bool finishing = false;  // a carry whose walk ended just short: the last centimetres eased onto the mark
        cw::LineWalkInVerdict verdict;
        ue3::Vector from{}, to{};
        ue3::Vector mark{};          // the scene's mark (where it is measured against: `to` is where a pawn stands on it)
        double leftAtWalkEnd = 0.0;  // how far from `to` the pawn was when the walk ended (the finishing glide's way)
        double startYaw = 0.0;
        std::optional<double> endYaw;
        double progress = 0.0;
        double p0 = 0.0;  // the walk's progress when it was judged (held till then): the rest of the walk carries the whole way
    } walkIn;
    unsigned walkIns = 0, carried = 0, stood = 0, authored = 0;
};
struct SceneMotion {
    std::uint32_t serial = 0;
    LARGE_INTEGER last{};
    double qpcPerS = 0.0;
    std::map<void const*, PersonMotion> people;
    unsigned jumps = 0, yaw = 0, place = 0, bones = 0;
    double maxYawDeg = 0.0, maxBoneUnits = 0.0;
    std::string firstWho, firstWhat;
    double firstAtS = -1.0;
    unsigned logged = 0;
    std::int32_t entry = -2;
    std::uint64_t entryMs = 0;
    unsigned lines = 0;
    unsigned jumpsAtLineStart = 0;  // within 0.25 s of a new line
    unsigned jumpsAtShot = 0;       // within 0.25 s of a new director's shot
    std::uint32_t shotSeen = 0;
    std::uint64_t shotMs = 0;
    unsigned kept = 0, held = 0, eased = 0, reface = 0, home = 0;
    unsigned cheats = 0, deferred = 0, unseen = 0, timedOut = 0;
    unsigned placeDropped = 0, placeDeferred = 0, placeUnseen = 0, placeWalked = 0;
    unsigned unseenJumps = 0;       // jumps drawn out of the player's sight (not the property's)
    unsigned unseenLogged = 0;      // ... logged with their line (the first 40)
    double waitedTotalS = 0.0;      // the deferred facings' and places' waits, summed (unseen or timed out)
    bool published = false;         // the bodies published to engine/ScenePose this scene
    // Stage once (lane STAGE1): the conversation's space (where its people stood as it opened), the walk's centre then (the space
    // moves with a walk-and-talk), the player's walk (the drawn eyes' velocity: a real move's way never crosses it), the tally.
    bool spaceMade = false;
    cw::StageSpace space;
    ue3::Vector spaceAnchor{};
    std::optional<ik::Vec3> lastEyes;
    double eyesVx = 0.0, eyesVy = 0.0;
    cw::StageOnceTally stageOnce;
    cw::LineWalkInTally walkIns;  // research/110
    unsigned walkInLogged = 0;
};
SceneMotion gMotion;
bool gScenePosePublished = false;

// The pelvis and head bones of a body mesh, per skeleton (-1: none).
std::map<ue3::Object const*, std::pair<int, int>> gMotionBones;
std::pair<int, int> MotionBones(ue3::Object* mesh) {
    ue3::Object const* const asset = mesh != nullptr ? player::SkeletalMesh(mesh) : nullptr;
    if (asset == nullptr) return {-1, -1};
    auto it = gMotionBones.find(asset);
    if (it == gMotionBones.end()) {
        int pelvis = -1, head = -1;
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            for (std::size_t i = 0; i < skeleton->names.size(); ++i) {
                std::string const n = ini::Lower(skeleton->names[i]);
                if (pelvis < 0 && n == "pelvis") pelvis = static_cast<int>(i);
                if (head < 0 && n == "head") head = static_cast<int>(i);
            }
        }
        it = gMotionBones.emplace(asset, std::pair<int, int>{pelvis, head}).first;
    }
    return it->second;
}

// The keep-in-place's entry for someone (the place the stage last asked for), or null.
Kept const* KeptOf(ue3::Object const* actor) {
    for (Kept const& k : gC.kept) {
        if (k.actor == actor) return &k;
    }
    return nullptr;
}

// Someone the circle or the squad's formation gave a place or walked (their place is the circle's: the stage's re-stage leaves it).
bool CircleTouched(ue3::Object const* actor) {
    if (gCircle.serial != gC.serial) return false;
    for (ue3::Object const* const id : gCircle.ids) {
        if (id == actor) return true;
    }
    for (CircleWalker const& w : gCircle.walkers) {
        if (w.actor == actor && std::string_view(w.kind) != "restage") return true;
    }
    return false;
}

// Turned to `yawDeg` as drawn now: the pawn's rotation and its desired rotation (ME1's SetRotation and BioSetDesiredRotation with
// bForce=true: else the pawn's physics keeps pulling it back toward the stage's dropped facing over the following ticks).
void TurnBodyTo(ue3::Object* actor, ue3::Rotator const& now, double yawDeg) {
    ue3::Rotator r = now;
    r.yaw = static_cast<std::int32_t>(std::lround(yawDeg * 65536.0 / 360.0));
    if (ue3::Function* const setRotation = gSetRotation.Get()) {
        ue3::Params p(ue3::runtime::Get(), setRotation);
        if (p.Valid() && p.Set("NewRotation", r)) ue3::runtime::Call(actor, setRotation, p);
    }
    if (ue3::Function* const desired = gBioSetDesiredRotation.Get(); desired != nullptr && player::IsBioPawn(actor)) {
        ue3::Params p(ue3::runtime::Get(), desired);
        if (p.Valid() && p.Set("rDesiredRotation", r) && p.SetBool("bForce", true)) ue3::runtime::Call(actor, desired, p);
    }
}

void NoteTrailEvent(std::uint64_t now, std::string const& who, std::string what, std::string detail) {
    gTrail.events.push_back({now, gC.serial, who, std::move(what), std::move(detail), gMotion.entry, gShots});
}

// One absorbed event of the scene held now, in its line's and shot's context (research/103).
void NoteAbsorbed(TrailAbsorbed a) {
    if (gTrail.absorbed.size() >= kAbsorbedMax) return;
    a.scene = gC.serial;
    a.entry = gMotion.entry;
    a.intoLine = a.ms >= gMotion.entryMs ? static_cast<double>(a.ms - gMotion.entryMs) / 1000.0 : 0.0;
    a.shot = gShots;
    a.intoShot = gMotion.shotMs != 0 && a.ms >= gMotion.shotMs ? static_cast<double>(a.ms - gMotion.shotMs) / 1000.0 : -1.0;
    gTrail.absorbed.push_back(std::move(a));
}

// engine/ScenePose's absorbed events since the last tick, each given its person (by body mesh).
void TakeScenePoseAbsorbed() {
    std::vector<engine::scene_pose::Absorbed> const taken = engine::scene_pose::TakeAbsorbed();
    if (taken.empty()) return;
    for (engine::scene_pose::Absorbed const& e : taken) {
        void const* who = nullptr;
        for (auto const& [actor, pm] : gMotion.people) {
            if (actor != nullptr && PersonMesh(static_cast<ue3::Object*>(const_cast<void*>(actor))) == e.mesh) {
                who = actor;
                break;
            }
        }
        if (who == nullptr) continue;
        TrailAbsorbed a;
        a.ms = e.ms;
        a.who = gMotion.people[who].name;
        a.tag = gTrail.tags[who];
        a.kind = e.kind;
        a.bone = e.bone;
        a.cm = e.pelvisUnits;
        a.boneCm = e.boneUnits;
        a.boneDeg = e.boneDeg;
        a.gapCm = e.gapUnits;
        a.blendS = e.blendS;
        NoteAbsorbed(std::move(a));
    }
}

// ---- Stage once (lane STAGE1, 2026-11-30; core/vr/StageOnce) ----------------------------------------------------------------------
cw::Vec3 Cw(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}
// The centre the walk's boundary keeps (the circle follows a walk-and-talk: SequelWalk.inc): the space moves with it, never with the
// player's own walk.
ue3::Vector WalkCentreNow() {
    if (gC.circleFollow.have) {
        return {static_cast<float>(gC.circleFollow.centre.x), static_cast<float>(gC.circleFollow.centre.y),
            static_cast<float>(gC.circleFollow.centre.z)};
    }
    return gC.start;
}
cw::StageSpace SpaceNow() {
    if (!gMotion.space.have) return gMotion.space;
    ue3::Vector const c = WalkCentreNow();
    return cw::Moved(gMotion.space, {c.x - gMotion.spaceAnchor.x, c.y - gMotion.spaceAnchor.y, c.z - gMotion.spaceAnchor.z});
}

// The conversation's space, once: where its people stand as it is placed (the stage's opening placements stand) and Shepard's mark.
void MakeStageSpace(ue3::Object* pawn, ue3::Object* player) {
    gMotion.spaceMade = true;
    std::vector<cw::Vec3> places;
    for (ue3::Object* const actor : Speakers(gC.controller, player)) {
        if (actor == nullptr || actor == pawn || actor == player || !ue3::runtime::IsAlive(actor) || !IsPerson(actor)) continue;
        if (auto const at = player::Location(actor)) places.push_back(Cw(*at));
    }
    if (gC.markAt.x != 0.0f || gC.markAt.y != 0.0f) places.push_back(Cw(gC.markAt));
    gMotion.space = cw::SpaceOf(places);
    gMotion.spaceAnchor = WalkCentreNow();
    if (gMotion.space.have) {
        log::Info("conversation world: stage once: conversation {}: the conversation's space round {} places (its people and Shepard's mark): "
                  "centre ({:.0f}, {:.0f}), radius {:.2f} m, its edge {:.2f} m (worldStageOnceSimilarM {:.1f}, worldStageOnceMarginM {:.1f}){}",
            gC.serial, gMotion.space.people, gMotion.space.centre.x, gMotion.space.centre.y, gMotion.space.radiusUnits / 100.0,
            cw::SpaceEdge(gMotion.space, gContinuity.stageOnce) / 100.0, gContinuity.stageOnce.similarUnits / 100.0,
            gContinuity.stageOnce.marginUnits / 100.0, StageOnceOn() ? "" : " (stage once off: POSE1's re-stages)");
    } else {
        log::Info("conversation world: stage once: conversation {}: fewer than two places: no space, re-stages judged by distance and walls only",
            gC.serial);
    }
}

// One person's stage once this tick: the stage's new ask (withheld at the source, KeepAtSource) judged where the person stands
// (cw::JudgeRestage): the same node, dropped (a similar location in the space: it keeps its place and facing) or a real move (its
// place waits for the person to be out of the player's sight, else a walk with the game's AI on a way that never passes him). True
// while the stage's facings for the person are for a place it doesn't stand at (dropped by the caller).
bool StageOnceStep(ue3::Object* actor, PersonMotion& pm, ue3::Vector const& place, ue3::Rotator const& rot, double atS, std::int32_t entry,
    std::uint64_t nowMs) {
    if (!pm.stageAt) pm.stageAt = place;  // (the opening's placement stands: the stage's node)
    if (!pm.homeAt) pm.homeAt = place;
    Kept const* const k = KeptOf(actor);
    if (k == nullptr) return false;
    cw::StageOnceLimits limits = gContinuity.stageOnce;
    limits.farMoves = !IsSquad(actor);  // the squad's formation is the player's: far alone never moves a squadmate
    if (k->wantMs != 0 && k->wantMs != pm.wantSeenMs) {
        pm.wantSeenMs = k->wantMs;  // (POSE1's re-stage deferral: handled here)
        ue3::Vector const to = k->wantAt;
        if (TrackMovedLately(actor, 500)) {
            pm.stageAt = to;  // a matinee's track walks it: the scene's own walk, never ours to judge
            return false;
        }
        cw::RestageFacts f;
        f.home = Cw(*pm.homeAt);
        f.stageAt = Cw(*pm.stageAt);
        f.to = Cw(to);
        f.space = SpaceNow();
        std::string wall;
        double const stageMove = std::hypot(to.x - pm.stageAt->x, to.y - pm.stageAt->y);
        double const homeUnits = std::hypot(to.x - pm.homeAt->x, to.y - pm.homeAt->y);
        if (stageMove > limits.keepUnits && homeUnits > limits.keepUnits) {
            // A wall or a closed door between where it stands and the new node (chest high): another space.
            Blocker const b = BlockerBetween(actor, ue3::Vector{k->at.x, k->at.y, k->at.z + 50.0f}, ue3::Vector{to.x, to.y, to.z + 50.0f});
            f.blocked = !b.name.empty();
            wall = b.name;
        }
        cw::RestageVerdict const v = cw::JudgeRestage(f, limits);
        gMotion.stageOnce.Count(v);
        pm.stageAt = to;
        pm.markYaw = YawDeg(rot);  // (the withheld placement applies its facing this tick: the facing for that node; a walk-in's end)
        pm.sceneYaw = pm.markYaw;
        if (v.kind == cw::Restage::Same) return cw::FacingForAnotherPlace(Cw(k->at), Cw(*pm.stageAt), limits) || pm.pendingReal;
        std::string const detail = std::format("the stage asks it onto a node {:.2f} m from its last, {:.2f} m from its home{}: {} ({}{})",
            v.stageMoveUnits / 100.0, v.homeUnits / 100.0,
            v.fromCentreUnits >= 0.0 ? std::format(", {:.2f} m from the space's centre", v.fromCentreUnits / 100.0) : std::string(), cw::Name(v.kind),
            cw::Name(v.why), wall.empty() ? std::string() : ": " + wall);
        if (v.kind == cw::Restage::Shuffle) {
            ++pm.shuffles;
            pm.pendingPlace.reset();
            pm.pendingReal = false;
            NoteTrailEvent(nowMs, pm.name, "re-stage dropped", detail);
            if (pm.restagesLogged++ < 12) {
                log::Info("conversation world: stage once: {} at {:.1f} s (entry {}, shot {}): {}: it keeps its place and facing", pm.name, atS,
                    entry, gShots, detail);
            }
        } else {
            ++pm.real;
            bool const pawnMove = player::IsBioPawn(actor);
            if (pawnMove) {
                pm.homeAt = to;  // (where it goes: its home from now)
                pm.pendingPlace = to;
                pm.pendingPlaceMs = nowMs;
                pm.pendingReal = true;
                pm.pendingWalled = f.blocked;
                pm.pendingYaw = YawDeg(rot);  // the stage's facing for the new node (its facing-only path set it this tick)
                pm.wayLogged = false;
            }
            NoteTrailEvent(nowMs, pm.name, "re-stage real", detail);
            if (pm.restagesLogged++ < 12) {
                log::Info("conversation world: stage once: {} at {:.1f} s (entry {}, shot {}): {}: {}", pm.name, atS, entry, gShots, detail,
                    pawnMove ? std::format("put there out of the player's sight, else walked there with the game's AI after {:.1f} s",
                                   gContinuity.facingLimits.outOfSightWaitS)
                             : std::string("no pawn to move (a stunt actor): the authored composition stays"));
            }
        }
    }
    return cw::FacingForAnotherPlace(Cw(k->at), Cw(*pm.stageAt), limits) || pm.pendingReal;
}

// ---- Walk-ins (research/110) -------------------------------------------------------------------------------------------------------
// A line's gesture whose root starts the body metres off its pawn and walks it back: each judged as it starts walking (cw::JudgeLineWalkIn)
// and kept to its end: carried to the scene's mark (the pawn moved in step with the walk's progress while engine/ScenePose's root
// lock pins the body to it), stood (held until the walk arrives; played as made as soon as nobody sees it), or played as made out of
// the player's sight. worldPoseWalkIn = walk.
bool WalkInOn() {
    return gContinuity.walkIn.on && PoseBlendOn() && gContinuity.rootLock.on && gRootLockOverride.value_or(true);
}

// Where the scene sends the person, when that isn't where it stands: a place waiting (a real move's, or POSE1's deferred one), else
// the stage's node for it (not for the squad nor someone the circle placed: their places are the player's formation's).
std::optional<ue3::Vector> WalkInMark(ue3::Object* actor, PersonMotion const& pm, ue3::Vector const& place) {
    if (pm.pendingPlace) return pm.pendingPlace;
    if (!pm.stageAt || IsSquad(actor) || CircleTouched(actor)) return std::nullopt;
    if (FlatUnits(*pm.stageAt, place) <= gContinuity.walkIn.markUnits) return std::nullopt;
    return pm.stageAt;
}

// Whether the scene composed this person to address another of its people, not the player (cw::AddressesAnother; the owner,
// 2026-12-04: Udina before the Council "is supposed to talk to the council instead of me"): the scene's own facing for it (its stage
// node's, else where it stands) points at another of the scene's people and away from the player (his drawn eyes, Shepard's mark),
// whatever the game names the line's listener. Never for the squad nor someone the circle placed (their facings are the player's
// formation's). Its look is then not the player's: no re-face for him, and the audit doesn't owe it to him.
bool AddressesAnotherNow(ue3::Object* actor, ue3::Vector const& place, ue3::Object* pawn, ue3::Object* player) {
    if (gMotion.serial != gC.serial) return false;
    auto const it = gMotion.people.find(actor);
    if (it == gMotion.people.end() || !it->second.sceneYaw || !gDrawnEyes || IsSquad(actor) || CircleTouched(actor)) return false;
    PersonMotion const& pm = it->second;
    std::vector<cw::Vec3> playerAt{cw::Vec3{gDrawnEyes->x, gDrawnEyes->y, gDrawnEyes->z}};
    if (gC.markAt.x != 0.0f || gC.markAt.y != 0.0f) playerAt.push_back(Cw(gC.markAt));
    std::vector<cw::Vec3> others;
    for (ue3::Object* const other : Speakers(gC.controller, player)) {
        if (other == actor || other == pawn || other == player || other == nullptr || !ue3::runtime::IsAlive(other) || !IsPerson(other)) continue;
        auto const om = gMotion.people.find(other);
        if (om != gMotion.people.end() && om->second.stageAt) {
            others.push_back(Cw(*om->second.stageAt));
        } else if (auto const there = player::Location(other)) {
            others.push_back(Cw(*there));
        }
    }
    return cw::AddressesAnother(Cw(pm.stageAt.value_or(place)), *pm.sceneYaw, playerAt, others, gContinuity.stageOnce.targetDeg);
}

// ---- Role-based eye contact (ME1's RoleLook, cw::AttendAs, worldTurn = roles; 2026-12-11, Miranda report 2026-12-11-195024-LE2) ----
// When the game leaves an NPC without a look-at target during a held first-person conversation, the speaker and the one spoken to
// look at each other (aimed at the player's drawn-eyes BioLookAtTarget when the partner is Shepard), and bystanders glance at the
// speaker within worldGlanceDeg. Any game-authored look-at target stands (our targets go at worldLookRank 100, below the game's 99999),
// and anyone the scene composed to address another NPC (AddressesAnotherNow) keeps the scene's focus.
struct RoleLookPerson {
    ue3::Kept actor;                     // kept across ticks (safe release even if gC.controller dies before End)
    cw::RoleState role;
    ue3::Object const* rolePartner = nullptr;
    ue3::Object* lookOurs = nullptr;     // semantic target we gave (pawn for player, or other actor)
    ue3::Object* rawOurs = nullptr;      // exact UE3 object written (eyesTarget or partner)
    std::int32_t rankOurs = 0;           // rank actually stored by the engine when our target was accepted
    ue3::Object* lookWanted = nullptr;
    ue3::Object* lookGame = nullptr;
    ue3::Object* heard = nullptr;
    double lookWantedS = 0.0;
    double lookRetryS = 0.0;
};
struct RoleLookScene {
    std::uint32_t serial = 0;
    std::map<void const*, RoleLookPerson> people;
    unsigned looksGame = 0, looksSet = 0, glances = 0, looksRefused = 0, heardOnly = 0;
};
RoleLookScene gRoleLooks;

void ReleaseRoleLooks(char const* why) {
    unsigned released = 0;
    ue3::Object* const eyesTarget = gEyesState.target.Live();
    for (auto& [key, st] : gRoleLooks.people) {
        (void)key;
        ue3::Object* const actor = st.actor.Live();
        if (actor == nullptr || st.rawOurs == nullptr) continue;
        LookNow const look = LookOf(actor);
        bool const stillOurs = look.known && look.rank == st.rankOurs &&
            (look.target == st.rawOurs || (st.lookOurs != nullptr && eyesTarget != nullptr && look.target == eyesTarget));
        if (stillOurs && SetLookRanked(actor, nullptr, st.rankOurs)) ++released;
    }
    if (gRoleLooks.looksSet + gRoleLooks.looksRefused + released != 0) {
        log::Info("conversation world: role look: conversation {}: {} set ({} glances), {} game-authored kept, {} refused, {} released ({})",
            gRoleLooks.serial, gRoleLooks.looksSet, gRoleLooks.glances, gRoleLooks.looksGame, gRoleLooks.looksRefused, released, why);
    }
    gRoleLooks = {};
}

void RoleLookStep(ue3::Object* /*controller*/, ue3::Object* pawn, std::vector<ue3::Object*> const& people,
    std::optional<ik::Vec3> const& drawnEyes) {
    ReadContinuitySettings();
    if (!gC.on || !gC.placed || gC.skipped || gC.controller == nullptr || !ue3::runtime::IsAlive(gC.controller)) return;
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn)) return;
    if (gContinuity.turnRule != cw::TurnRule::Roles) {
        if (!gRoleLooks.people.empty()) ReleaseRoleLooks("worldTurn is no longer roles");
        return;
    }
    if (gRoleLooks.serial != gC.serial) {
        if (!gRoleLooks.people.empty()) ReleaseRoleLooks("a new conversation began");
        gRoleLooks.serial = gC.serial;
    }
    ue3::Object* const conversationPlayer = ConversationPlayer(gC.controller);
    ue3::Object* const speaker = gSpeakerNow.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    ue3::Object* listener = gListenerNow.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    bool const shepardSpeaks = speaker != nullptr && (speaker == pawn || speaker == conversationPlayer);
    if (listener == conversationPlayer || (listener == nullptr && speaker != nullptr && !shepardSpeaks)) listener = pawn;
    ue3::Object* const speakerNow = shepardSpeaks ? pawn : speaker;
    ue3::Object* const eyesTarget = gEyesState.on ? gEyesState.target.Live() : nullptr;
    auto const id = [](ue3::Object const* o) { return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(o)); };
    double const nowS = static_cast<double>(GetTickCount64() - gC.startMs) / 1000.0;
    double const fromMark = std::hypot(gC.pin.x - gC.markAt.x, gC.pin.y - gC.markAt.y);
    double const markGate = StageOnceOn() ? 1e9 : fromMark;
    constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;

    for (ue3::Object* const actor : people) {
        if (actor == nullptr || actor == pawn || actor == conversationPlayer || !ue3::runtime::IsAlive(actor) || !IsPerson(actor) ||
            gActorHiddenRead.ReadBool(actor).value_or(false)) {
            continue;
        }
        LookNow const look = LookOf(actor);
        if (!CanLook(actor, look)) continue;
        auto const place = player::Location(actor);
        auto const rot = player::Rotation(actor);
        if (!place || !rot) continue;

        RoleLookPerson& st = gRoleLooks.people[actor];
        if (st.actor.Live() != actor) st.actor = ue3::Kept(actor);
        ue3::Object* const rawTarget = look.target;
        bool const isPlayerTarget = rawTarget != nullptr &&
            (rawTarget == pawn || rawTarget == conversationPlayer || (eyesTarget != nullptr && rawTarget == eyesTarget));
        // Keep ownership across EyesStep's pawn <-> eyesTarget alias in both directions.
        if (st.lookOurs == pawn && look.known && look.rank == st.rankOurs &&
            (rawTarget == pawn || (eyesTarget != nullptr && rawTarget == eyesTarget))) {
            st.rawOurs = rawTarget;
        }
        bool const isOurs = st.rawOurs != nullptr && rawTarget == st.rawOurs && look.known && look.rank == st.rankOurs;
        ue3::Object* const semanticGame = isPlayerTarget ? pawn : rawTarget;
        ue3::Object* const authored = rawTarget != nullptr && !isOurs ? semanticGame : nullptr;

        cw::Role const role = cw::RoleOf(id(actor), id(speakerNow), id(listener));
        if (authored != nullptr) {
            if (authored != st.lookGame) {
                st.lookGame = authored;
                ++gRoleLooks.looksGame;
                log::Info("conversation world: role look: at {:.1f} s {} ({}) looks at {} by the game's own look-at (rank {}): left to it",
                    nowS, DisplayName(actor, pawn), cw::Name(role), authored == pawn ? std::string("the player") : ShortName(authored), look.rank);
            }
            st.lookOurs = nullptr;
            st.rawOurs = nullptr;
            st.rankOurs = 0;
            st.lookWanted = nullptr;
            st.role = {};
            continue;
        }
        st.lookGame = nullptr;

        ue3::Object* partner = reinterpret_cast<ue3::Object*>(static_cast<std::uintptr_t>(cw::PartnerOf(id(actor), id(speakerNow), id(listener))));
        if (partner != nullptr && !ue3::runtime::IsAlive(partner)) partner = nullptr;
        if (role != cw::Role::Bystander && partner == pawn && AddressesAnotherNow(actor, *place, pawn, conversationPlayer)) partner = nullptr;

        std::optional<double> off;
        double flatDist = 1e9;
        if (partner != nullptr) {
            std::optional<ik::Vec3> theirs;
            if (partner == pawn) {
                if (drawnEyes) {
                    theirs = *drawnEyes;
                } else if (auto const at = player::Location(pawn)) {
                    theirs = V(*at);
                }
            } else if (auto const at = player::Location(partner)) {
                theirs = V(*at);
            }
            if (theirs) {
                double const dx = theirs->x - place->x, dy = theirs->y - place->y;
                flatDist = std::hypot(dx, dy);
                if (flatDist > 20.0) {
                    off = std::remainder(std::atan2(dy, dx) * kDegPerRad - YawDeg(*rot), 360.0);
                }
            }
        }
        if (partner != st.rolePartner) {
            st.rolePartner = partner;
            st.role = {};
        }
        std::optional<HeadPose> const head = HeadPoseOf(actor);
        double const headAbove = head ? head->at.z - place->z : 1e9;
        cw::RoleLimits limits;
        limits.glanceDeg = gSettings.glanceDeg;
        limits.glanceKeepDeg = gSettings.glanceKeepDeg;
        cw::RoleAttention const attend = partner == pawn
            ? cw::AttendToPlayer(st.role, role, id(actor), off,
                cw::PlanAttention(AttentionMobility(actor, headAbove), role == cw::Role::Bystander,
                    false, off.value_or(180.0), flatDist,
                    cw::InRefaceRange(flatDist, gContinuity.turnWithinUnits) && cw::MayReface(markGate, headAbove), limits.glanceDeg), limits)
            : cw::AttendAs(st.role, role, id(actor), off, false, limits);
        ue3::Object* const wanted = attend.look ? partner : nullptr;
        if (role == cw::Role::Bystander && partner != nullptr && off && !attend.look && st.heard != partner) {
            st.heard = partner;
            ++gRoleLooks.heardOnly;
            log::Info("conversation world: role look: at {:.1f} s {} (bystander) hears {} {:.0f} deg off its facing, outside a glance ({:.0f} deg): no look",
                nowS, DisplayName(actor, pawn), partner == pawn ? std::string("the player") : ShortName(partner), std::abs(*off), gSettings.glanceDeg);
        }
        if (wanted != st.lookWanted) {
            st.lookWanted = wanted;
            st.lookWantedS = nowS;
        }
        ue3::Object* const desiredRaw = wanted == pawn && eyesTarget != nullptr ? eyesTarget : wanted;
        bool const needsWrite = wanted != st.lookOurs || (wanted != nullptr && (!isOurs || st.rawOurs != desiredRaw));
        if (needsWrite && nowS - st.lookWantedS >= attend.delayS && nowS >= st.lookRetryS) {
            if (wanted == nullptr) {
                if (isOurs) SetLookRanked(actor, nullptr, st.rankOurs);
                st.lookOurs = nullptr;
                st.rawOurs = nullptr;
                st.rankOurs = 0;
            } else {
                bool const called = SetLookRanked(actor, desiredRaw, gSettings.lookRank);
                LookNow const after = called ? LookOf(actor) : look;
                if (called && after.known && after.target == desiredRaw) {
                    bool const changed = wanted != st.lookOurs;
                    st.lookOurs = wanted;
                    st.rawOurs = desiredRaw;
                    st.rankOurs = after.rank;
                    if (changed) {
                        ++gRoleLooks.looksSet;
                        if (role == cw::Role::Bystander) ++gRoleLooks.glances;
                        st.heard = nullptr;
                        log::Info("conversation world: role look: at {:.1f} s {} ({}) looks at {}: {:.0f} deg off its body's facing{}",
                            nowS, DisplayName(actor, pawn), cw::Name(role), wanted == pawn ? std::string("the player") : ShortName(wanted),
                            off ? std::abs(*off) : 0.0, role == cw::Role::Bystander ? " (a glance; its body stays)" : "");
                    }
                } else {
                    st.lookOurs = nullptr;
                    st.rawOurs = nullptr;
                    st.rankOurs = 0;
                    st.lookRetryS = nowS + 0.5;
                    if (gRoleLooks.looksRefused++ == 0) {
                        log::Info("conversation world: role look: at {:.1f} s {}'s look at {} was refused by the game (asked rank {}, held rank {}): asked again every half second",
                            nowS, DisplayName(actor, pawn), wanted == pawn ? std::string("the player") : ShortName(wanted), gSettings.lookRank, after.rank);
                    }
                }
            }
        }
    }
}

void LogWalkIn(PersonMotion const& pm, double atS, std::int32_t entry, std::uint64_t nowMs, char const* what, std::string const& detail) {
    NoteTrailEvent(nowMs, pm.name, what, detail);
    if (gMotion.walkInLogged++ < 40) {
        log::Info("conversation world: walk-in: {} at {:.1f} s (entry {}, shot {}): {}", pm.name, atS, entry, gShots, detail);
    }
}

// A carry's end: on its mark (eased there when the walk ended a little short), or cut short (another walk began, SetLocation refused,
// the walk ended far short): the rest of the way is the re-stage rule's (put there out of sight, else the game's AI after a wait).
void EndCarry(ue3::Object* actor, PersonMotion& pm, bool arrived, char const* why, double atS, std::int32_t entry, std::uint64_t nowMs) {
    PersonMotion::WalkInRun& w = pm.walkIn;
    auto const now = player::Location(actor);
    double const left = now ? FlatUnits(*now, w.mark) : -1.0;  // (flat, from the scene's mark: the property's measure)
    double const walkedS = static_cast<double>(nowMs - w.startMs) / 1000.0;
    double const way = FlatUnits(w.from, w.to);
    gMotion.walkIns.Ended(arrived, std::max(0.0, left));
    if (arrived && left > 50.0) {
        // The property: a carried walk-in ends on the scene's mark (within half a metre). Never in a good run; the canary's.
        log::Warn("conversation world: walk-in: {} OFF ITS MARK: arrived {:.0f} cm from where the scene sends it{}", pm.name, left,
            gWalkInCanary ? " (mevr convo walkin canary)" : "");
    }
    if (!arrived) {
        pm.pendingPlace = w.to;
        pm.pendingPlaceMs = nowMs;
        pm.pendingReal = true;
        pm.pendingYaw = w.endYaw;
        pm.wayLogged = false;
    }
    pm.facing = {};  // (the facing drawn is the carry's: the next look takes it as it is)
    pm.have = false;
    w.done = true;
    w.finishing = false;
    LogWalkIn(pm, atS, entry, nowMs, arrived ? "walk-in arrived" : "walk-in cut short",
        arrived ? std::format("arrived after {:.1f} s ({:.2f} m, {:.2f} m/s; {:.0f} cm left when the walk ended, eased on): {:.0f} cm from "
                              "the scene's mark", walkedS, way / 100.0, walkedS > 0.0 ? way / 100.0 / walkedS : 0.0, w.leftAtWalkEnd, left)
                : std::format("{} at {:.0f}% of its way, {:.2f} m from its mark: the rest is the re-stage rule's (out of sight, else the game's "
                              "AI after {:.1f} s)", why, w.progress * 100.0, left / 100.0, gContinuity.facingLimits.outOfSightWaitS));
}

// One person's walk-in this tick (after StageOnceStep): true while a carry moves it (its walk is ours: the facing rules follow it).
bool WalkInStep(ue3::Object* actor, PersonMotion& pm, ue3::Vector const& place, ue3::Rotator const& rot, double atS, std::int32_t entry,
    std::uint64_t nowMs) {
    if (!WalkInOn() || !player::IsBioPawn(actor)) return false;
    ue3::Object* const mesh = PersonMesh(actor);
    std::optional<engine::scene_pose::WalkView> const view = mesh != nullptr ? engine::scene_pose::Walk(mesh) : std::nullopt;
    if (!view) return false;
    PersonMotion::WalkInRun& w = pm.walkIn;
    if (view->serial != w.serial) {
        if (w.serial != 0 && !w.done && w.decided && w.verdict.way == cw::LineWalkInWay::Carry) {
            EndCarry(actor, pm, false, "another walk began", atS, entry, nowMs);
        }
        w = {};
        w.serial = view->serial;
        w.startMs = nowMs;
    }
    if (w.done) return false;
    // A carry's last centimetres after its walk ended (the walk arrives a little before its pelvis is back on the anchor).
    if (w.finishing) {
        double const left = FlatUnits(place, w.to);
        double const stepUnits = 150.0 * std::clamp(static_cast<double>(nowMs - w.startMs) / 1000.0, 0.0, 0.05);  // (dt-free: at most 7.5 cm)
        if (left <= 3.0 || left <= stepUnits) {
            PutPersonAt(actor, w.to, w.endYaw.value_or(YawDeg(rot)));
            EndCarry(actor, pm, true, "", atS, entry, nowMs);
            return false;
        }
        double const f = std::min(1.0, 7.5 / left);
        ue3::Vector const next{place.x + static_cast<float>((w.to.x - place.x) * f), place.y + static_cast<float>((w.to.y - place.y) * f),
            place.z + static_cast<float>((w.to.z - place.z) * f)};
        if (!PutPersonAt(actor, next, w.endYaw.value_or(YawDeg(rot)))) EndCarry(actor, pm, false, "SetLocation refused", atS, entry, nowMs);
        return true;
    }
    if (!w.decided) {
        if (!view->locked) {
            w.done = true;  // over before it walked: a pop the lock held
            return false;
        }
        if (view->progress < 0.03) {
            // Not walking (yet): the body stands held (ScenePose's default); a pose off the pawn that stays put is drawn where the
            // person stands, as before the walk-ins' rule, and judged again if it starts walking (until then a walking one is held
            // still by ScenePose's guard, never stepping on the spot: research/110 section 12).
            if (!w.still && view->walkS >= 0.3) {
                engine::scene_pose::Choose(mesh, view->serial, engine::scene_pose::WalkIn::Lock);
                w.still = true;
            }
            return false;
        }
        // Judged as it starts walking: where it starts and ends in the world, its mark, the way's walls and the player, the sight.
        ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
        ik::Vec3 const from = ik::TransformPoint(toWorld, view->start);
        ik::Vec3 const to = ik::TransformPoint(toWorld, view->anchor);
        std::optional<ue3::Vector> const mark = WalkInMark(actor, pm, place);
        cw::LineWalkInFacts f;
        f.standsAt = Cw(place);
        if (mark) f.mark = Cw(*mark);
        f.walkFrom = {from.x, from.y, from.z};
        f.walkTo = {to.x, to.y, to.z};
        f.pawn = true;
        std::string wall;
        if (mark) {
            // Could the person get through: a box nearly its width swept at its centre's height over the flat way (a BlockingVolume
            // stops a pawn but not a line; SetLocation's steps don't sweep, so a carry would cross one), research/110.
            ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(actor).value_or(nullptr);
            float const radius = cylinder != nullptr ? gCylinderRadius.Read<float>(cylinder).value_or(34.0f) : 34.0f;
            float const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder).value_or(90.0f) : 90.0f;
            Blocker const b = BlockerBetween(actor, ue3::Vector{place.x, place.y, place.z}, ue3::Vector{mark->x, mark->y, place.z},
                ue3::Vector{radius * 0.9f, radius * 0.9f, half * 0.5f});
            f.blocked = !b.name.empty();
            wall = b.name;
            f.passesPlayer = gDrawnEyes && cw::WalkPassesPlayer(Cw(place), Cw(*mark), {gDrawnEyes->x, gDrawnEyes->y, gDrawnEyes->z},
                {gMotion.eyesVx, gMotion.eyesVy, 0.0}, std::max(gSettings.clearUnits, 50.0));
        }
        f.personSeen = !OutOfSight(actor, place).value_or(false);
        f.startSeen = AnySeen({from, ik::Vec3{from.x, from.y, from.z + 80.0}}).value_or(true);
        cw::LineWalkInVerdict const v = cw::JudgeLineWalkIn(f, gContinuity.walkIn);
        w.verdict = v;
        w.decided = true;
        gMotion.walkIns.Count(v);
        ++pm.walkIns;
        engine::scene_pose::WalkIn const pose = v.way == cw::LineWalkInWay::Carry ? engine::scene_pose::WalkIn::Carry
            : v.way == cw::LineWalkInWay::Authored ? engine::scene_pose::WalkIn::Release : engine::scene_pose::WalkIn::Stand;
        engine::scene_pose::Choose(mesh, view->serial, pose);
        std::string const walk = std::format("a {:.2f} m walk ({:.1f} s, {:.0f}% in)", v.walkUnits / 100.0, view->walkS, view->progress * 100.0);
        if (v.way == cw::LineWalkInWay::Carry) {
            ++pm.carried;
            w.p0 = view->progress;
            w.progress = view->progress;
            w.from = place;
            w.to = *mark;
            w.mark = *mark;
            {
                // A node on the floor (half a pawn's height under where a pawn stands on it, as ME1's stage marks): carried to where the
                // pawn stands on it, never down into the floor along the way.
                ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(actor).value_or(nullptr);
                float const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder).value_or(90.0f) : 90.0f;
                float const below = place.z - w.to.z;
                if (below > half * 0.5f && below < half * 1.6f) w.to.z += half;
            }
            if (gWalkInCanary) {
                w.to.x += 200.0f;  // the broken run: aimed 2 m off (the arrival is measured against w.mark)
            }
            w.startYaw = YawDeg(rot);
            bool const waiting = pm.pendingPlace && FlatUnits(*pm.pendingPlace, *mark) < 1.0;
            w.endYaw = waiting ? pm.pendingYaw : pm.markYaw;
            if (waiting) {
                pm.pendingPlace.reset();  // (the carry takes the place that waited)
                pm.pendingReal = false;
            }
            pm.homeAt = *mark;  // (where it goes: its home from now)
            LogWalkIn(pm, atS, entry, nowMs, "walk-in carried",
                std::format("{}: carried to its mark {:.2f} m away (the way over the walk {:.2f}), turned {:+.0f} deg onto the way{}", walk,
                    v.wayUnits / 100.0, v.ratio, v.turnDeg, w.endYaw ? std::format(", then to the scene's facing there ({:.0f} deg)", *w.endYaw) : ""));
        } else {
            ++(v.way == cw::LineWalkInWay::Authored ? pm.authored : pm.stood);
            std::string why = cw::Name(v.why);
            if (v.why == cw::LineWalkInWhy::Blocked && !wall.empty()) why += " (" + wall + ")";
            if (mark && v.why != cw::LineWalkInWhy::NoMark) why += std::format(", {:.2f} m (the way over the walk {:.2f})", v.wayUnits / 100.0, v.ratio);
            LogWalkIn(pm, atS, entry, nowMs, v.way == cw::LineWalkInWay::Authored ? "walk-in as made" : "walk-in stood",
                v.way == cw::LineWalkInWay::Authored
                    ? std::format("{}: out of the player's sight (it and where the walk starts): played as the game made it ({})", walk, why)
                    : std::format("{}: {}: it stands until the walk arrives{}", walk, why,
                          gContinuity.walkIn.authored ? " (played as made once nobody sees it)" : ""));
        }
    }
    if (w.verdict.way == cw::LineWalkInWay::Carry) {
        if (!view->locked) {
            // The walk has arrived (its pelvis back on where it stood): the last centimetres eased on, or the rest left to the rule.
            if (w.progress >= 0.85) {
                w.finishing = true;
                w.leftAtWalkEnd = FlatUnits(place, w.to);
                return true;
            }
            EndCarry(actor, pm, false, "the walk ended early", atS, entry, nowMs);
            return false;
        }
        w.progress = std::max(w.progress, view->progress);
        double const p = std::clamp((w.progress - w.p0) / std::max(1e-3, 1.0 - w.p0), 0.0, 1.0);
        cw::Vec3 const at = cw::CarryPlace(Cw(w.from), Cw(w.to), p);
        double const yaw = cw::CarryYaw(w.startYaw, w.verdict.turnDeg, w.endYaw, p);
        if (!PutPersonAt(actor, ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)}, yaw)) {
            ++gMotion.walkIns.refused;
            engine::scene_pose::Choose(mesh, view->serial, engine::scene_pose::WalkIn::Stand);
            EndCarry(actor, pm, false, "SetLocation refused", atS, entry, nowMs);
            return false;
        }
        return true;
    }
    // A Stand taken over by the walk as made once nobody sees the person nor where the walk is now.
    if (w.verdict.way == cw::LineWalkInWay::Stand && gContinuity.walkIn.authored && view->locked) {
        ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
        ik::Vec3 const nowAt = ik::TransformPoint(toWorld, view->start + (view->anchor - view->start) * view->progress);
        bool const personSeen = !OutOfSight(actor, place).value_or(false);
        bool const walkSeen = AnySeen({nowAt, ik::Vec3{nowAt.x, nowAt.y, nowAt.z + 80.0}}).value_or(true);
        if (cw::StandBecomesAuthored(personSeen, walkSeen, gContinuity.walkIn)) {
            engine::scene_pose::Choose(mesh, view->serial, engine::scene_pose::WalkIn::Release);
            w.verdict.way = cw::LineWalkInWay::Authored;
            ++gMotion.walkIns.standToAuthored;
            LogWalkIn(pm, atS, entry, nowMs, "walk-in as made", std::format("out of the player's sight {:.1f} s in ({:.0f}% of the walk): played as "
                                                                           "the game made it from here", view->walkS, view->progress * 100.0));
        }
    }
    return false;
}

// After the camera's update (OnUpdateCamera, the last thing before the frame is drawn): the facing, then the property and the trail.
void ContinuityAfterCamera(ue3::Object* controller) {
    if (!gC.on || !gC.placed || gC.skipped || gC.controller == nullptr || !ue3::runtime::IsAlive(gC.controller)) return;
    ReadContinuitySettings();
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    if (gMotion.serial != gC.serial) {
        gMotion = {};
        gMotion.serial = gC.serial;
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        gMotion.qpcPerS = static_cast<double>(f.QuadPart);
        gMotion.shotSeen = gShots;
        ue3::Object* const data = ConversationData(gC.controller);
        gTrail.scenes.push_back({gC.serial, gC.startMs, data != nullptr ? ue3::runtime::FullName(data) : std::string()});
        if (gTrail.scenes.size() > 16) gTrail.scenes.erase(gTrail.scenes.begin());
        gTrail.absorbed.clear();
        gTrail.lines.clear();
        (void)engine::scene_pose::TakeAbsorbed();  // (an earlier scene's, never this one's)
    }
    double const dt = gMotion.last.QuadPart != 0 ? static_cast<double>(qpc.QuadPart - gMotion.last.QuadPart) / gMotion.qpcPerS : 0.0;
    gMotion.last = qpc;
    std::uint64_t const nowMs = GetTickCount64();
    double const at = static_cast<double>(nowMs - gC.startMs) / 1000.0;
    std::int32_t const entry = gEntryNow.Read<std::int32_t>(gC.controller).value_or(-1);
    if (entry != gMotion.entry) {
        gMotion.entry = entry;
        gMotion.entryMs = nowMs;
        ++gMotion.lines;
        if (gTrail.lines.size() < 2000) gTrail.lines.push_back({gC.serial, entry, nowMs});
    }
    if (gShots != gMotion.shotSeen) {
        gMotion.shotSeen = gShots;
        gMotion.shotMs = nowMs;
    }
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Object* const player = ConversationPlayer(gC.controller);
    auto const id = [](ue3::Object const* o) { return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(o)); };
    ue3::Object* const speaker = gSpeakerNow.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    ue3::Object* listener = gListenerNow.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    bool const shepardSpeaks = speaker != nullptr && (speaker == pawn || speaker == player);
    // ME1's: a line of someone else's with no listener is spoken to the player.
    if (listener == player || (listener == nullptr && speaker != nullptr && !shepardSpeaks)) listener = pawn;
    ue3::Object* const speakerNow = shepardSpeaks ? pawn : speaker;
    ue3::Object* const eyesTarget = gEyesState.target.Live();
    double const fromMark = std::hypot(gC.pin.x - gC.markAt.x, gC.pin.y - gC.markAt.y);
    bool const facingOn = FacingOn();
    // The director's camera of this shot (the game's camera after its update: the held view is swapped in at render time only).
    std::optional<ue3::Vector> directorAt;
    if (ue3::Object* const camera = controller != nullptr ? player::Camera(controller) : nullptr) {
        if (auto const pov = player::CameraPov(camera); pov && pov->location != nullptr && !CameraHeld()) directorAt = *pov->location;
    }
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    // Stage once: the conversation's space once, and the player's walk (the drawn eyes' velocity, smoothed) for a real move's way.
    if (!gMotion.spaceMade) MakeStageSpace(pawn, player);
    if (gDrawnEyes) {
        if (gMotion.lastEyes && dt > 0.0 && dt < 0.2) {
            double const a = std::min(1.0, dt / 0.25);
            gMotion.eyesVx += ((gDrawnEyes->x - gMotion.lastEyes->x) / dt - gMotion.eyesVx) * a;
            gMotion.eyesVy += ((gDrawnEyes->y - gMotion.lastEyes->y) / dt - gMotion.eyesVy) * a;
        }
        gMotion.lastEyes = *gDrawnEyes;
    }
    for (ue3::Object* const actor : Speakers(gC.controller, player)) {
        if (actor == nullptr || actor == pawn || actor == player || !ue3::runtime::IsAlive(actor) || !IsPerson(actor) ||
            gActorHiddenRead.ReadBool(actor).value_or(false)) {
            continue;
        }
        PersonMotion& pm = gMotion.people[actor];
        if (pm.name.empty()) {
            pm.name = DisplayName(actor, pawn);
            gTrail.names[actor] = {pm.name, ShortName(actor)};
            gTrail.tags[actor] = ActorTag(actor);
        }
        auto rot = player::Rotation(actor);
        auto const place = player::Location(actor);
        if (!rot || !place) continue;
        // Stage once: the stage's new ask judged where the person stands; whether its facings are another place's.
        bool const forAnotherPlace = StageOnceOn() && StageOnceStep(actor, pm, *place, *rot, at, entry, nowMs);
        // A line's walk-in (research/110): carried to the scene's mark, stood, or played as made out of sight. A carry is a walk: the
        // facing follows it, and a place waiting waits for its end.
        bool const carrying = WalkInStep(actor, pm, *place, *rot, at, entry, nowMs);
        bool const walking = CircleWalking(actor) || TrackMovedLately(actor, 500) || carrying;
        // The facing (BioPawns: ME3's stunt actors keep their authored composition).
        if (!(facingOn && player::IsBioPawn(actor))) pm.sceneYaw = YawDeg(*rot);  // (the drawn facing is the scene's own)
        if (facingOn && player::IsBioPawn(actor)) {
            cw::FacingFacts facts;
            facts.actualYawDeg = YawDeg(*rot);
            facts.dtS = std::clamp(dt, 0.0, 0.1);
            if (!pm.sceneYaw && !walking) pm.sceneYaw = facts.actualYawDeg;  // (the scene's composition as first drawn)
            // Stage once: a facing the stage sets while its node for the person is not where the person stands (a dropped re-stage, the
            // circle's or the squad's place, a real move still waiting) is that other place's facing: a jump is retargeted if it points
            // at someone from the node, else dropped; a small per-tick physics/track drift toward a dropped facing is held at shownYaw so
            // it cannot ratchet the body away from the player tick by tick (2026-12-11, Miranda report 2026-12-11-195024-LE2).
            bool retargeted = false;
            if (forAnotherPlace && pm.facing.have && !walking && !MovedByUsLately(actor, 500)) {
                double const jump = std::abs(std::remainder(facts.actualYawDeg - pm.facing.shownYaw, 360.0));
                if (jump > std::max(2.0, 360.0 * facts.dtS)) {
                    // Whom the stage's facing points at from its node (one of the scene's people, or the player: his drawn eyes or
                    // Shepard's mark): faced from where the person stands instead, through the facing rules below (turned to at a
                    // natural pace or out of sight); pointing at nobody, it is dropped (the facing drawn kept).
                    std::optional<double> toward;
                    std::string target;
                    if (pm.stageAt) {
                        // The candidates where the stage has them (its node for each person, Shepard's mark and the drawn eyes for the
                        // player), and where each is faced from here (where they stand; the drawn eyes).
                        std::vector<cw::Vec3> nodes, faceAt;
                        std::vector<std::string> names;
                        if (gDrawnEyes) {
                            cw::Vec3 const eyes{gDrawnEyes->x, gDrawnEyes->y, gDrawnEyes->z};
                            nodes.push_back(eyes);
                            faceAt.push_back(eyes);
                            names.push_back("the player");
                            if (gC.markAt.x != 0.0f || gC.markAt.y != 0.0f) {
                                nodes.push_back(Cw(gC.markAt));
                                faceAt.push_back(eyes);
                                names.push_back("the player (Shepard's mark)");
                            }
                        }
                        auto const playerNodes = nodes.size();
                        for (ue3::Object* const other : Speakers(gC.controller, player)) {
                            if (other == actor || other == pawn || other == player || other == nullptr || !ue3::runtime::IsAlive(other)) continue;
                            if (auto const there = player::Location(other)) {
                                auto const om = gMotion.people.find(other);
                                bool const known = om != gMotion.people.end();
                                nodes.push_back(Cw(known && om->second.stageAt ? *om->second.stageAt : *there));
                                faceAt.push_back(Cw(*there));
                                names.push_back(known ? om->second.name : ShortName(other));
                            }
                        }
                        int const i = cw::PointedAt(Cw(*pm.stageAt), facts.actualYawDeg, nodes, gContinuity.stageOnce.targetDeg);
                        if (i >= 0 && std::hypot(faceAt[static_cast<std::size_t>(i)].x - place->x, faceAt[static_cast<std::size_t>(i)].y - place->y) > 30.0) {
                            cw::Vec3 const& f = faceAt[static_cast<std::size_t>(i)];
                            toward = std::atan2(f.y - place->y, f.x - place->x) * (180.0 / 3.14159265358979323846);
                            target = names[static_cast<std::size_t>(i)];
                            // A stage node aimed at Shepard must not turn a held pose toward the headset.
                            // Keep the original node in the search so another actor cannot win by substitution.
                            if (static_cast<std::size_t>(i) < playerNodes && !CircleCanWalk(actor)) toward.reset();
                        }
                    }
                    // (The stage repeats its word each tick for a while: one decision per word, within a degree.)
                    bool const news = !pm.lastDroppedYaw || std::abs(std::remainder(facts.actualYawDeg - *pm.lastDroppedYaw, 360.0)) > 1.0;
                    pm.lastDroppedYaw = facts.actualYawDeg;
                    pm.sceneYaw = facts.actualYawDeg;  // (the stage's word for its node: whom it addresses from there)
                    if (news) {
                        ++(toward ? pm.facingsRetargeted : pm.facingsDropped);
                        ++(toward ? gMotion.stageOnce.facingsRetargeted : gMotion.stageOnce.facingsDropped);
                        std::string const detail = std::format("the scene's facing {:.0f} deg, {:.0f} deg from the one drawn, is for its stage "
                                                               "node {:.2f} m from where it stands: {}",
                            facts.actualYawDeg, jump, pm.stageAt ? std::hypot(pm.stageAt->x - place->x, pm.stageAt->y - place->y) / 100.0 : 0.0,
                            toward ? std::format("it points at {}: faced from here, {:.0f} deg", target, *toward)
                                   : std::format("{}: dropped, it keeps {:.0f}", target.empty() ? "it points at nobody" :
                                         "the scene holds its pose", pm.facing.shownYaw));
                        NoteTrailEvent(nowMs, pm.name, toward ? "facing of another place retargeted" : "facing of another place dropped", detail);
                        if (pm.facingsLogged++ < 8) {
                            log::Info("conversation world: stage once: {} at {:.1f} s (entry {}, shot {}): {}", pm.name, at, entry, gShots, detail);
                        }
                    }
                    TurnBodyTo(actor, *rot, pm.facing.shownYaw);
                    if (auto const after = player::Rotation(actor)) rot = after;
                    facts.actualYawDeg = toward ? *toward : pm.facing.shownYaw;
                    retargeted = toward.has_value();
                } else {
                    facts.ignoreGradual = true;
                }
            }
            facts.nowS = at;
            facts.own = walking;
            // Whom it attends to (the game's own look-at target, else its part's partner: ME1's RoleLook), and whether its body may
            // re-face for the player (one of the pair, near, not seated, the player not where the stage composed Shepard).
            cw::Role const role = cw::RoleOf(id(actor), id(speakerNow), id(listener));
            LookNow const look = LookOf(actor);
            bool const lookAtPlayer = look.target != nullptr && (look.target == pawn || look.target == player || look.target == eyesTarget);
            bool const partnerPlayer = look.target == nullptr && cw::PartnerOf(id(actor), id(speakerNow), id(listener)) == id(pawn);
            constexpr double kDegPerRad = 180.0 / 3.14159265358979323846;
            // (Not one the scene faces to another of its people: Udina's lines to the Council stay the Council's, AddressesAnotherNow.)
            bool const toAnother = role != cw::Role::Bystander && (lookAtPlayer || partnerPlayer) && AddressesAnotherNow(actor, *place, pawn, player);
            if (toAnother && !pm.addresseeLogged) {
                pm.addresseeLogged = true;
                log::Info("conversation world: facing: {} at {:.1f} s: the scene faces it to another of its people, away from the player: its "
                          "body keeps the scene's facing for him (the line is the other's)", pm.name, at);
            }
            if (role != cw::Role::Bystander && (lookAtPlayer || partnerPlayer) && gDrawnEyes && !toAnother) {
                double const dx = gDrawnEyes->x - place->x, dy = gDrawnEyes->y - place->y;
                std::optional<HeadPose> const head = HeadPoseOf(actor);
                double const headAbove = head ? head->at.z - place->z : 1e9;
                // (ME1's rule holds the re-face while the player stands on Shepard's mark, where the stage's facings face him; with
                // stage once those facings are another place's and dropped or faced from here, so the re-face runs wherever he stands.)
                double const markGate = StageOnceOn() ? 1e9 : fromMark;
                double const distance = std::hypot(dx, dy);
                if (cw::InRefaceRange(distance, gContinuity.turnWithinUnits) &&
                    cw::PlanAttention(AttentionMobility(actor, headAbove), false, false, 0.0, distance, cw::MayReface(markGate, headAbove)).canTurn) {
                    facts.playerBearingDeg = std::atan2(dy, dx) * kDegPerRad;
                }
            }
            // The camera's cheats: the lens's bearing, whom it attends to (its look target, else its part's partner; the player at
            // his drawn eyes), and the move its withheld placement asked for with this facing (within 0.3 s).
            if (directorAt && std::hypot(directorAt->x - place->x, directorAt->y - place->y) > 20.0) {
                facts.cameraBearingDeg = std::atan2(directorAt->y - place->y, directorAt->x - place->x) * kDegPerRad;
            }
            ue3::Object* const partner = look.target != nullptr ? look.target
                : reinterpret_cast<ue3::Object*>(static_cast<std::uintptr_t>(cw::PartnerOf(id(actor), id(speakerNow), id(listener))));
            std::optional<ik::Vec3> partnerAt;
            if (partner == pawn || partner == player || (partner != nullptr && partner == eyesTarget)) {
                if (gDrawnEyes) partnerAt = *gDrawnEyes;
            } else if (partner != nullptr && ue3::runtime::IsAlive(partner)) {
                if (auto const theirs = player::Location(partner)) partnerAt = V(*theirs);
            }
            if (partnerAt && std::hypot(partnerAt->x - place->x, partnerAt->y - place->y) > 20.0) {
                facts.partnerBearingDeg = std::atan2(partnerAt->y - place->y, partnerAt->x - place->x) * kDegPerRad;
            }
            if (Kept const* const k = KeptOf(actor); k != nullptr && k->wantMs != 0 && nowMs - k->wantMs <= 300) {
                facts.placeAskUnits = std::hypot(k->wantAt.x - k->at.x, k->wantAt.y - k->at.y);
            }
            if (gContinuity.restageMoves) facts.outOfSight = OutOfSight(actor, *place);
            cw::FacingStep const step = cw::StepSceneFacing(pm.facing, facts, gContinuity.facingLimits);
            if (step.event == cw::FacingEvent::Cheat || step.event == cw::FacingEvent::Deferred || step.event == cw::FacingEvent::Unseen ||
                step.timedOut) {
                // (Each is one decision: the core re-decides only on a new word of the scene's.)
                char const* const kind = step.event == cw::FacingEvent::Cheat ? "facing cheat dropped"
                    : step.event == cw::FacingEvent::Deferred ? "facing deferred"
                    : step.event == cw::FacingEvent::Unseen ? "facing out of sight" : "facing timed out";
                unsigned& n = step.event == cw::FacingEvent::Cheat ? pm.cheats : step.event == cw::FacingEvent::Deferred ? pm.deferred
                    : step.event == cw::FacingEvent::Unseen ? pm.unseen : pm.timedOut;
                ++n;
                ++(step.event == cw::FacingEvent::Cheat ? gMotion.cheats : step.event == cw::FacingEvent::Deferred ? gMotion.deferred
                    : step.event == cw::FacingEvent::Unseen ? gMotion.unseen : gMotion.timedOut);
                if (step.event == cw::FacingEvent::Unseen || step.timedOut) gMotion.waitedTotalS += step.waitedS;
                std::string const detail = step.event == cw::FacingEvent::Cheat
                    ? std::format("the scene's facing {:.0f} deg points {:.0f} deg off the director's camera, the one drawn {:.0f} ({:.0f} deg "
                                  "nearer the lens), its place {:.2f} m, {:.0f} deg {} its partner: kept as it was ({:.0f})",
                          facts.actualYawDeg, step.cheat.newOffDeg, step.cheat.oldOffDeg, step.cheat.oldOffDeg - step.cheat.newOffDeg,
                          facts.placeAskUnits / 100.0, std::abs(step.cheat.partnerGainDeg), step.cheat.partnerGainDeg >= 0.0 ? "nearer" : "farther from",
                          step.yawDeg)
                    : step.event == cw::FacingEvent::Deferred
                    ? std::format("the scene's facing {:.0f} deg, {:.0f} deg from the one drawn, in the player's sight: waits up to {:.1f} s "
                                  "for him to look away", facts.actualYawDeg, step.sceneTurnDeg, gContinuity.facingLimits.outOfSightWaitS)
                    : step.event == cw::FacingEvent::Unseen
                    ? std::format("turned to {:.0f} deg at once out of the player's sight (after {:.1f} s)", step.yawDeg, step.waitedS)
                    : std::format("still in sight after {:.1f} s: turned to it in view at up to {:.0f} deg/s", step.waitedS,
                          gContinuity.facingLimits.turnDegPerS);
                // (How near each real re-stage came to a cheat: the director's camera off the old and the new facing, the place.)
                std::string const lens = step.event != cw::FacingEvent::Cheat && facts.cameraBearingDeg && step.sceneTurnDeg > 0.0
                    ? std::format("; the director's camera {:.0f} deg off the old facing, {:.0f} off the new, the place {:.2f} m, {:+.0f} deg toward "
                                  "the partner", step.cheat.oldOffDeg, step.cheat.newOffDeg, facts.placeAskUnits / 100.0, step.cheat.partnerGainDeg)
                    : std::string();
                NoteTrailEvent(nowMs, pm.name, kind, detail + lens);
                // (A facing set out of sight at once is absorbed too, with its raw turn: CENSUS2's calibration; one taken after a wait
                // was absorbed as its deferral.)
                if (step.event == cw::FacingEvent::Cheat || step.event == cw::FacingEvent::Deferred ||
                    (step.event == cw::FacingEvent::Unseen && step.sceneTurnDeg > 0.0)) {
                    TrailAbsorbed a;
                    a.ms = nowMs;
                    a.who = pm.name;
                    a.tag = gTrail.tags[actor];
                    a.kind = kind;
                    a.deg = step.sceneTurnDeg;
                    NoteAbsorbed(std::move(a));
                }
                if (pm.logged < 24) {
                    ++pm.logged;
                    log::Info("conversation world: facing: {} at {:.1f} s (entry {}, shot {}): {}: {}{}", pm.name, at, entry, gShots, kind, detail,
                        lens);
                }
            }
            // A decision is news once per word of the scene's (a stage that repeats its facing each tick repeats the decision).
            bool const sceneWord = step.event == cw::FacingEvent::Kept || step.event == cw::FacingEvent::Held || step.event == cw::FacingEvent::Eased;
            bool const news = !sceneWord || !pm.haveSceneYaw || std::abs(std::remainder(facts.actualYawDeg - pm.lastSceneYaw, 360.0)) > 1.0;
            if (sceneWord) {
                pm.lastSceneYaw = facts.actualYawDeg;
                pm.haveSceneYaw = true;
                pm.sceneYaw = facts.actualYawDeg;
            }
            char const* what = nullptr;
            if (news) {
                switch (step.event) {
                    case cw::FacingEvent::Kept: ++pm.kept; ++gMotion.kept; what = "facing kept"; break;
                    case cw::FacingEvent::Held: ++pm.held; ++gMotion.held; what = "facing held"; break;
                    case cw::FacingEvent::Eased: ++pm.eased; ++gMotion.eased; what = "facing eased"; break;
                    case cw::FacingEvent::Reface: ++pm.reface; ++gMotion.reface; what = "re-face"; break;
                    case cw::FacingEvent::Home: ++pm.home; ++gMotion.home; what = "home"; break;
                    default: break;
                }
            }
            pm.sceneTurnMaxDeg = std::max(pm.sceneTurnMaxDeg, step.sceneTurnDeg);
            if (what != nullptr) {
                std::string const detail = sceneWord
                    ? std::format("the scene's facing {:.0f} deg at once, {:.0f} deg from the one drawn ({:.0f})", facts.actualYawDeg,
                          step.sceneTurnDeg, step.yawDeg)
                    : std::format("from {:.0f} deg toward {:.0f}", step.yawDeg, step.goalYawDeg.value_or(pm.facing.goal.value_or(step.yawDeg)));
                NoteTrailEvent(nowMs, pm.name, what, detail);
                if (sceneWord) {
                    TrailAbsorbed a;
                    a.ms = nowMs;
                    a.who = pm.name;
                    a.tag = gTrail.tags[actor];
                    a.kind = what;
                    a.deg = step.sceneTurnDeg;
                    NoteAbsorbed(std::move(a));
                }
                if (pm.logged < 16) {
                    ++pm.logged;
                    log::Info("conversation world: facing: {} at {:.1f} s (entry {}, shot {}): {}: {}{}", pm.name, at, entry, gShots, what, detail,
                        step.event == cw::FacingEvent::Eased ? std::format(", turned to at up to {:.0f} deg/s", gContinuity.facingLimits.turnDegPerS)
                        : step.event == cw::FacingEvent::Held ? std::string(", it would turn them away from the player they attend to")
                        : step.event == cw::FacingEvent::Kept ? std::format(" (within worldTurnKeepDeg {:.0f})", gContinuity.facingLimits.keepDeg)
                        : step.event == cw::FacingEvent::Reface ? std::string(": the player stayed past what the look-at covers (ME1's re-face)")
                                                                : std::string(": its last line with the player is over (ME1's way home)"));
                }
            }
            // (A retargeted facing is a word of ours, not the pawn's rotation: the body drawn is the step's whatever it decided.)
            if (step.write || (retargeted && std::abs(std::remainder(step.yawDeg - YawDeg(*rot), 360.0)) > 0.05)) {
                TurnBodyTo(actor, *rot, step.yawDeg);
                if (auto const after = player::Rotation(actor)) rot = after;
            }
        } else {
            pm.facing = {};
        }
        // A real re-stage's place (worldRestageMoves; the owner's yes of 2026-11-29): someone the circle, the squad's formation and the
        // owner's stay leave alone, asked onto a mark farther than worldRestageKeepM (nearer: dropped, they keep what they were doing),
        // goes there at once out of the player's sight, or walks there with the game's AI after worldRestageWaitS in view. Never a
        // teleport in view. With stage once on (StageOnceStep above) only its real moves come here, for anyone it sends (the owner and the
        // circle's people too; the squad only out of the space or past a wall), and a walk never takes a way that passes the player.
        if ((gContinuity.restageMoves || pm.pendingReal) && player::IsBioPawn(actor)) {
            if (Kept const* const k = KeptOf(actor);
                !StageOnceOn() && k != nullptr && k->wantMs != 0 && k->wantMs != pm.wantSeenMs) {
                pm.wantSeenMs = k->wantMs;
                double const away = std::hypot(k->wantAt.x - k->at.x, k->wantAt.y - k->at.y);
                bool const same = pm.pendingPlace && std::hypot(k->wantAt.x - pm.pendingPlace->x, k->wantAt.y - pm.pendingPlace->y) < 10.0;
                bool const ours = actor == owner || IsSquad(actor) || CircleTouched(actor);
                if (!ours && !same) {
                    if (away <= gContinuity.restageKeepUnits) {
                        pm.pendingPlace.reset();
                        if (away > 2.0) {
                            ++pm.placeDropped;
                            ++gMotion.placeDropped;
                        }
                    } else {
                        pm.pendingPlace = k->wantAt;
                        pm.pendingPlaceMs = nowMs;
                        ++pm.placeDeferred;
                        ++gMotion.placeDeferred;
                        std::string const detail = std::format("the stage asks it onto a mark {:.2f} m away: it keeps its place until out of the "
                                                               "player's sight (at most {:.1f} s, then it walks there)", away / 100.0,
                            gContinuity.facingLimits.outOfSightWaitS);
                        NoteTrailEvent(nowMs, pm.name, "place deferred", detail);
                        log::Info("conversation world: re-stage: {} at {:.1f} s (entry {}, shot {}): {}", pm.name, at, entry, gShots, detail);
                    }
                }
            }
            if (pm.pendingPlace && !walking) {
                double const waited = static_cast<double>(nowMs - pm.pendingPlaceMs) / 1000.0;
                // (A stage-once real move faces where the stage meant it to on the new node; POSE1's the facing drawn.)
                double const faceYaw = pm.pendingReal && pm.pendingYaw ? *pm.pendingYaw : YawDeg(*rot);
                if (OutOfSight(actor, *place).value_or(false)) {
                    bool const put = PutPersonAt(actor, *pm.pendingPlace, faceYaw);
#if defined(MEVR_MOD_DLL)
                    // Preserve placement evidence even when the rolling trail no longer covers the opening.
                    // The pin and camera are different reference points. Neither measures the floor.
                    auto const observed = player::Location(actor);
                    log::Info("conversation world: placement: scene {} at {:.2f} s {} accepted={} pawn ({:.1f},{:.1f},{:.1f}) "
                              "requested ({:.1f},{:.1f},{:.1f}) observed {} player pin Z {:.1f} camera Z {:.1f}",
                        gC.serial, at, pm.name, put, place->x, place->y, place->z, pm.pendingPlace->x, pm.pendingPlace->y,
                        pm.pendingPlace->z, observed ? std::format("({:.1f},{:.1f},{:.1f})", observed->x, observed->y, observed->z)
                                                    : std::string("unknown"), gC.pin.z, gC.held.z);
#endif
                    if (put) {
                        ++pm.placeUnseen;
                        ++gMotion.placeUnseen;
                        gMotion.waitedTotalS += waited;
                        pm.have = false;  // (its next sample starts over: a move nobody saw)
                        if (pm.pendingReal) {
                            ++gMotion.stageOnce.realUnseen;
                            pm.facing = {};  // (the facing drawn is the new node's: the next look takes it as it is)
                        }
                    }
                    std::string const detail = put ? std::format("put on its mark out of the player's sight after {:.1f} s", waited)
                                                   : std::string("could not be put on its mark (SetLocation refused): it stays");
                    NoteTrailEvent(nowMs, pm.name, "place out of sight", detail);
                    log::Info("conversation world: {}: {} at {:.1f} s: {}", pm.pendingReal ? "stage once" : "re-stage", pm.name, at, detail);
                    pm.pendingPlace.reset();
                    pm.pendingReal = false;
                    if (put) continue;
                } else if (waited >= gContinuity.facingLimits.outOfSightWaitS) {
                    double const away = std::hypot(pm.pendingPlace->x - place->x, pm.pendingPlace->y - place->y);
                    // A real move never walks a way that passes the player (his drawn eyes, or where his own walk takes him in a second):
                    // it waits for him to look away instead (then it is put there).
                    bool const pastPlayer = pm.pendingReal && gDrawnEyes &&
                        cw::WalkPassesPlayer(Cw(*place), Cw(*pm.pendingPlace), {gDrawnEyes->x, gDrawnEyes->y, gDrawnEyes->z},
                            {gMotion.eyesVx, gMotion.eyesVy, 0.0}, std::max(gSettings.clearUnits, 50.0));
                    // Nor one past a wall or a closed door (another space: the AI's walk there through the level never arrived, Tali in
                    // Veetor's scene, the owner's report of 2026-12-10): it waits for him to look away too.
                    bool const walled = pm.pendingReal && pm.pendingWalled;
                    if (pastPlayer || walled) {
                        if (!pm.wayLogged) {
                            pm.wayLogged = true;
                            ++gMotion.stageOnce.realWaitedForWay;
                            std::string const detail = std::format("still in sight after {:.1f} s, and its {:.2f} m way {}: it "
                                                                   "waits for him to look away", waited, away / 100.0,
                                walled ? "passes a wall or a closed door" : "passes the player");
                            NoteTrailEvent(nowMs, pm.name, "place waits", detail);
                            log::Info("conversation world: stage once: {} at {:.1f} s: {}", pm.name, at, detail);
                        }
                    } else {
                        ++pm.placeWalked;
                        ++gMotion.placeWalked;
                        if (pm.pendingReal) ++gMotion.stageOnce.realWalked;
                        gMotion.waitedTotalS += waited;
                        QueueWalk(actor, pm.name, "restage", *pm.pendingPlace, faceYaw, nowMs);
                        std::string const detail = std::format("still in sight after {:.1f} s: walks {:.2f} m to its mark with the game's AI", waited,
                            away / 100.0);
                        NoteTrailEvent(nowMs, pm.name, "place walked", detail);
                        log::Info("conversation world: {}: {} at {:.1f} s: {}", pm.pendingReal ? "stage once" : "re-stage", pm.name, at, detail);
                        pm.pendingPlace.reset();
                        pm.pendingReal = false;
                    }
                }
            }
        }
        // The property: what is drawn now against the last tick.
        cw::MotionSample sample;
        sample.yawDeg = YawDeg(*rot);
        sample.place = {place->x, place->y, place->z};
        ue3::Object* const mesh = PersonMesh(actor);
        if (auto const [pelvis, head] = MotionBones(mesh); mesh != nullptr && (pelvis >= 0 || head >= 0)) {
            auto const bases = engine::skeleton::SpaceBases(mesh);
            if (pelvis >= 0 && static_cast<std::size_t>(pelvis) < bases.size()) {
                sample.hasPelvis = true;
                sample.pelvis = {bases[static_cast<std::size_t>(pelvis)].tx, bases[static_cast<std::size_t>(pelvis)].ty, bases[static_cast<std::size_t>(pelvis)].tz};
            }
            if (head >= 0 && static_cast<std::size_t>(head) < bases.size()) {
                sample.hasHead = true;
                sample.head = {bases[static_cast<std::size_t>(head)].tx, bases[static_cast<std::size_t>(head)].ty, bases[static_cast<std::size_t>(head)].tz};
            }
        }
        if (pm.have) {
            cw::MotionJump const jump = cw::JudgeMotion(pm.last, sample, dt, walking, gContinuity.motion);
            // A jump out of the player's sight (behind him, outside the view's cone) is no pop he sees: counted apart, never the
            // audit's (the out-of-sight re-stages make them on purpose).
            bool const unseen = jump.Any() && OutOfSight(actor, *place).value_or(false);
            if (unseen) {
                ++pm.unseenJumps;
                ++gMotion.unseenJumps;
                double const intoLine = static_cast<double>(nowMs - gMotion.entryMs) / 1000.0;
                std::string const what = std::format("{} (at {:.1f} s, entry {} ({:.2f} s into it), shot {})", cw::Describe(jump), at, entry, intoLine,
                    gShots);
                NoteTrailEvent(nowMs, pm.name, "jump out of sight", what);
                // (Named in the log with its line, the first 40 a scene: the trail keeps only the last 30 s. CENSUS2's ask.)
                if (gMotion.unseenLogged++ < 40) {
                    log::Info("conversation world: pose jump out of the player's sight: {} {} in one tick of {:.0f} ms", pm.name, what, dt * 1000.0);
                }
            }
            if (jump.Any() && !unseen) {
                ++pm.jumps;
                ++gMotion.jumps;
                if (jump.parts & cw::kMotionYaw) { ++pm.yaw; ++gMotion.yaw; }
                if (jump.parts & cw::kMotionPlace) { ++pm.place; ++gMotion.place; }
                if (jump.parts & (cw::kMotionPelvis | cw::kMotionHead)) { ++pm.bones; ++gMotion.bones; }
                double const bone = std::max(jump.pelvisUnits, jump.headUnits);
                if (jump.parts & cw::kMotionYaw) {
                    pm.maxYawDeg = std::max(pm.maxYawDeg, jump.yawDeg);
                    gMotion.maxYawDeg = std::max(gMotion.maxYawDeg, jump.yawDeg);
                }
                if (jump.parts & (cw::kMotionPelvis | cw::kMotionHead)) {
                    pm.maxBoneUnits = std::max(pm.maxBoneUnits, bone);
                    gMotion.maxBoneUnits = std::max(gMotion.maxBoneUnits, bone);
                }
                if (jump.parts & cw::kMotionPlace) pm.maxPlaceUnits = std::max(pm.maxPlaceUnits, jump.placeUnits);
                double const intoLine = static_cast<double>(nowMs - gMotion.entryMs) / 1000.0;
                double const intoShot = gMotion.shotMs != 0 ? static_cast<double>(nowMs - gMotion.shotMs) / 1000.0 : -1.0;
                if (intoLine <= 0.25) ++gMotion.jumpsAtLineStart;
                if (intoShot >= 0.0 && intoShot <= 0.25) ++gMotion.jumpsAtShot;
                std::string const what = cw::Describe(jump);
                std::string const context = std::format("at {:.1f} s, entry {} ({:.2f} s into it), shot {}{}", at, entry, intoLine, gShots,
                    intoShot >= 0.0 ? std::format(" ({:.2f} s into it)", intoShot) : std::string());
                if (gMotion.firstAtS < 0.0) {
                    gMotion.firstAtS = at;
                    gMotion.firstWho = pm.name;
                    gMotion.firstWhat = what;
                }
                AuditWalkTrip(false, gC.serial, "pose-jump", std::format("{} {} in one tick of {:.0f} ms (entry {}, {:.2f} s into it, shot {})",
                    pm.name, what, dt * 1000.0, entry, intoLine, gShots), at);
                if (gMotion.logged < 40) {
                    ++gMotion.logged;
                    log::Info("conversation world: pose jump: {} {} in one tick of {:.0f} ms ({})", pm.name, what, dt * 1000.0, context);
                }
                NoteTrailEvent(nowMs, pm.name, "pose-jump", what + " (" + context + ")");
            }
        }
        pm.last = sample;
        pm.have = true;
        // The trail: 10 Hz.
        if (gContinuity.trail && nowMs - pm.trailMs >= 100) {
            pm.trailMs = nowMs;
            TrailRow row;
            row.ms = nowMs;
            row.scene = gC.serial;
            row.actor = actor;
            row.x = place->x;
            row.y = place->y;
            row.z = place->z;
            row.yaw = static_cast<float>(sample.yawDeg);
            row.bones = sample.hasPelvis || sample.hasHead;
            row.px = static_cast<float>(sample.pelvis.x);
            row.py = static_cast<float>(sample.pelvis.y);
            row.pz = static_cast<float>(sample.pelvis.z);
            row.hx = static_cast<float>(sample.head.x);
            row.hy = static_cast<float>(sample.head.y);
            row.hz = static_cast<float>(sample.head.z);
            row.entry = entry;
            row.shot = gShots;
            row.cut = gCutSerial;
            gTrail.rows.push_back(row);
        }
    }
    TakeScenePoseAbsorbed();
    TrailTrim(nowMs);
}

// Each tick of a held conversation (game thread): the bodies published to engine/ScenePose while the blend is on.
void ContinuityTick(std::vector<ue3::Object*> const& people, ue3::Object* pawn) {
    ReadContinuitySettings();
    if (!PoseBlendOn() || gC.skipped || !gC.placed) {
        if (gScenePosePublished) {
            engine::scene_pose::Clear();
            gScenePosePublished = false;
            log::Info("conversation world: pose blend: off ({}): every body's pose the game's again",
                gPoseBlendOverride ? "mevr convo poseblend" : "[Cinematics] worldPoseBlend");
        }
        return;
    }
    engine::scene_pose::Request request;
    request.settings = gContinuity.blend;
    request.rootLock = gContinuity.rootLock;
    if (gRootLockOverride) request.rootLock.on = *gRootLockOverride;
    request.walkInHold = gContinuity.walkInHold;
    request.walkInChoose = WalkInOn();  // research/110: each walk-in's way is WalkInStep's
    request.stepOnSpot = std::string_view(WalkInModeName()) == "lock";  // the guard off only for the lock A/B (research/110 section 12)
    for (ue3::Object* const actor : people) {
        if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor) || !IsPerson(actor) ||
            gActorHiddenRead.ReadBool(actor).value_or(false)) {
            continue;
        }
        if (ue3::Object* const mesh = PersonMesh(actor); mesh != nullptr && ue3::runtime::IsAlive(mesh)) request.meshes.push_back(mesh);
        if (request.meshes.size() >= static_cast<std::size_t>(engine::scene_pose::kMaxPeople)) break;
    }
    if (!gMotion.published && gMotion.serial == gC.serial) {
        gMotion.published = true;
        log::Info("conversation world: pose blend: conversation {}: {} bodies through the {} blend (worldPoseBlendS {:.2f}, a pop "
                  "past {:.1f} m/s or {:.0f} deg/s){}", gC.serial, request.meshes.size(), ik::inertial::Name(gContinuity.blend.method),
            gContinuity.blend.blendS,
            gContinuity.blend.speedUnitsPerS / 100.0, gContinuity.blend.turnDegPerS,
            engine::bone_pose::Installed() ? "" : "; the UpdateSkelPose hook is not in: nothing is blended");
    }
    engine::scene_pose::Publish(std::move(request));
    gScenePosePublished = true;
}

// The pose blend's line for a scene (the end, `mevr convo motion`).
std::string PoseBlendText() {
    engine::scene_pose::Stats const s = engine::scene_pose::GetStats();
    std::string out;
    for (engine::scene_pose::PersonStats const& p : s.people) {
        std::string who = ShortName(nullptr);
        for (auto const& [actor, names] : gTrail.names) {
            if (actor != nullptr && PersonMesh(static_cast<ue3::Object*>(const_cast<void*>(actor))) == p.mesh) who = names.first;
        }
        out += std::format("{}{}: {} pops ({}), blended in {} of {} poses (the longest blend {:.2f} s), offsets at most {:.0f} cm / {:.0f} "
                           "deg ({}); {} too wide to blend (at most {:.0f} cm); root locks {} (at most {:.0f} cm back, turned in place {:.0f} deg, {} poses, {:.2f} s, the "
                           "feet moving {:.0f} cm meanwhile; walk-ins held {} poses, {} ends, the widest blended in {:.0f} cm; on the spot "
                           "{:.2f} s, held by the guard {} times, {:.2f} s); {:.0f} us a pose (at most {:.0f}), {} bones ({} the face's){}",
            out.empty() ? "" : "; ", who, p.pops,
            p.pops > 0 ? std::format("the last {} {:.0f} cm / {:.0f} deg at {:.1f} s", p.lastPopName, p.lastPopUnits, p.lastPopDeg, p.lastPopAtS)
                       : std::string("none"),
            p.written, p.calls, p.maxBlendS, p.maxOffsetUnits, p.maxOffsetDeg, p.maxOffsetBone.empty() ? std::string("-") : p.maxOffsetBone,
            p.refused, p.maxRefusedUnits, p.locks, p.maxLockUnits, p.lockTurnDeg, p.lockedPoses, p.lockedS, p.lockFootUnits, p.heldPoses, p.holdReleases,
            p.maxHoldGapUnits, p.onSpotS, p.guards, p.guardS, p.calls > 0 ? p.microsTotal / static_cast<double>(p.calls) : 0.0, p.microsMax,
            p.bones, p.face,
            p.lastReject != nullptr ? std::string(", ") + p.lastReject : std::string());
    }
    if (s.broken) out += "; the stage stopped (an access violation)";
    return out.empty() ? std::string("no body blended") : out;
}

std::string WriteTrail(char const* why, std::uint32_t ended = 0);  // (below; `ended`: the scene that just ended, kept in the ring)

// The walk-ins' line for a scene (research/110: the end, `mevr convo walkin`): how each was judged, the carries' ends, and the pose's
// seconds per way (engine/ScenePose): `on the spot` is the bug the owner saw (0 under worldPoseWalkIn = walk: the guard holds those,
// research/110 section 12).
std::string WalkInText() {
    cw::LineWalkInTally const& t = gMotion.walkIns;
    engine::scene_pose::WalkInTotals const w = engine::scene_pose::WalkInSums();
    std::string people;
    for (auto const& [actor, pm] : gMotion.people) {
        if (pm.walkIns == 0) continue;
        people += std::format("{}{}: {} (carried {}, stood {}, as made {})", people.empty() ? "" : "; ", pm.name, pm.walkIns, pm.carried, pm.stood,
            pm.authored);
    }
    return std::format("worldPoseWalkIn {} (worldWalkInRatioMin {:.2f}, worldWalkInRatioMax {:.2f}, worldWalkInAuthored {}); {} walk-ins: carried "
                       "to their marks {} ({:.1f} m in all, the way over the walk {:.2f} to {:.2f}; on the mark {}, cut short {}, SetLocation "
                       "refused {}, at most {:.0f} cm left when a walk ended), stood {}, as made out of sight {} (of them from a stand {}); "
                       "not carried: no mark {}, no pawn {}, a wall {}, past the player {}, the mark much nearer {}, much farther {}; the pose: "
                       "on the spot {:.2f} s (the feet {:.0f} cm), stood {:.2f} s, carried {:.2f} s, let go {}, held by the guard {} times "
                       "({:.2f} s){}{}",
        WalkInModeName(), gContinuity.walkIn.minRatio, gContinuity.walkIn.maxRatio, gContinuity.walkIn.authored ? "on" : "off", t.walks, t.carried,
        t.carriedUnits / 100.0, t.carried > 0 ? t.minRatio : 0.0, t.carried > 0 ? t.maxRatio : 0.0, t.arrived, t.cutShort, t.refused,
        t.maxArrivalUnits, t.stood, t.authored, t.standToAuthored, t.noMark, t.notPawn, t.blocked, t.pastPlayer, t.wayShort, t.wayLong,
        w.onSpotS, w.onSpotFootUnits, w.standS, w.carryS, w.releases, w.guards, w.guardS, people.empty() ? "" : "; ", people);
}
std::string WalkInAuditFields(bool mine) {
    cw::LineWalkInTally const t = mine ? gMotion.walkIns : cw::LineWalkInTally{};
    engine::scene_pose::WalkInTotals const w = mine ? engine::scene_pose::WalkInSums() : engine::scene_pose::WalkInTotals{};
    return std::format(", \"walkInMode\": \"{}\", \"walkIns\": {}, \"walkInsCarried\": {}, \"walkInsArrived\": {}, \"walkInsCutShort\": {}, "
                       "\"walkInsRefused\": {}, \"walkInMaxArrivalCm\": {:.0f}, \"walkInsStood\": {}, \"walkInsAsMade\": {}, "
                       "\"walkInsNoMark\": {}, \"walkInsBlocked\": {}, \"walkInsPastPlayer\": {}, \"walkInsWayShort\": {}, \"walkInsWayLong\": {}, "
                       "\"walkInOnSpotS\": {:.2f}, \"walkInOnSpotFootCm\": {:.0f}, \"walkInStandS\": {:.2f}, \"walkInCarryS\": {:.2f}, "
                       "\"walkInGuardCount\": {}, \"walkInGuardS\": {:.2f}",
        WalkInModeName(), t.walks, t.carried, t.arrived, t.cutShort, t.refused, t.maxArrivalUnits, t.stood, t.authored, t.noMark, t.blocked,
        t.pastPlayer, t.wayShort, t.wayLong, w.onSpotS, w.onSpotFootUnits, w.standS, w.carryS, w.guards, w.guardS);
}

// Stage once's line for a scene (the end, `mevr convo stageonce`).
std::string StageOnceText() {
    cw::StageOnceTally const& t = gMotion.stageOnce;
    std::string people;
    for (auto const& [actor, pm] : gMotion.people) {
        if (pm.shuffles + pm.real + pm.facingsDropped + pm.facingsRetargeted == 0) continue;
        people += std::format("{}{}: dropped {}, real {}, facings of another place faced from here {}, dropped {}", people.empty() ? "" : "; ",
            pm.name, pm.shuffles, pm.real, pm.facingsRetargeted, pm.facingsDropped);
    }
    return std::format("{} (worldStageOnce; worldStageOnceSimilarM {:.1f}, worldStageOnceMarginM {:.1f}); the space {}; the stage's asks {}: on the "
                       "same node {}, re-stages dropped {} ({} back home), real {} (far {}, out of the space {}, past a wall {}): put there out "
                       "of sight {}, walked {}, waiting on a way past the player {}; facings of another place faced from here {} (at whom they "
                       "point, worldStageOnceTargetDeg {:.0f}), dropped {}{}{}",
        StageOnceOn() ? "on" : "off", gContinuity.stageOnce.similarUnits / 100.0, gContinuity.stageOnce.marginUnits / 100.0,
        gMotion.space.have ? std::format("{} places, radius {:.2f} m", gMotion.space.people, gMotion.space.radiusUnits / 100.0) : std::string("none"),
        t.asks, t.same, t.shuffles, t.home, t.real, t.distant, t.outOfSpace, t.blocked, t.realUnseen, t.realWalked, t.realWaitedForWay,
        t.facingsRetargeted, gContinuity.stageOnce.targetDeg, t.facingsDropped, people.empty() ? "" : "; ", people);
}
std::string StageOnceJson() {
    cw::StageOnceTally const& t = gMotion.stageOnce;
    bool const mine = gMotion.serial == gC.serial && gC.serial != 0;
    return std::format("{{\"on\": {}, \"similarM\": {:.2f}, \"marginM\": {:.2f}, \"spaceRadiusM\": {:.2f}, \"asks\": {}, \"same\": {}, \"dropped\": {}, "
                       "\"home\": {}, \"real\": {}, \"far\": {}, \"outOfSpace\": {}, \"blocked\": {}, \"realUnseen\": {}, \"realWalked\": {}, "
                       "\"realWaitedForWay\": {}, \"facingsDropped\": {}, \"facingsRetargeted\": {}, \"walkIn\": \"{}\"}}",
        StageOnceOn() ? "true" : "false", gContinuity.stageOnce.similarUnits / 100.0, gContinuity.stageOnce.marginUnits / 100.0,
        mine && gMotion.space.have ? gMotion.space.radiusUnits / 100.0 : -1.0, mine ? t.asks : 0u, mine ? t.same : 0u, mine ? t.shuffles : 0u,
        mine ? t.home : 0u, mine ? t.real : 0u, mine ? t.distant : 0u, mine ? t.outOfSpace : 0u, mine ? t.blocked : 0u, mine ? t.realUnseen : 0u,
        mine ? t.realWalked : 0u, mine ? t.realWaitedForWay : 0u, mine ? t.facingsDropped : 0u, mine ? t.facingsRetargeted : 0u,
        WalkInModeName());
}

// The scene's end (game/SequelConversationWorld's End).
void ContinuityEnd(char const* /*why*/) {
    if (gMotion.serial == gC.serial && gC.serial != 0) {
        std::string people;
        for (auto const& [actor, pm] : gMotion.people) {
            people += std::format("{}{}: {} jumps (yaw {}, place {}, pose {}; at most {:.0f} deg, {:.0f} cm), facings kept {} cheats {} held {} "
                                  "eased {} deferred {} (out of sight {}, timed out {}) (the scene's largest at once {:.0f} deg), re-faces {}, "
                                  "home {}, places dropped {} deferred {} (out of sight {}, walked {})",
                people.empty() ? "" : "; ", pm.name, pm.jumps, pm.yaw, pm.place, pm.bones, pm.maxYawDeg, pm.maxBoneUnits, pm.kept, pm.cheats,
                pm.held, pm.eased, pm.deferred, pm.unseen, pm.timedOut, pm.sceneTurnMaxDeg, pm.reface, pm.home, pm.placeDropped,
                pm.placeDeferred, pm.placeUnseen, pm.placeWalked);
        }
        log::Info("conversation world: continuity: conversation {}: {} pose jumps drawn in the player's sight ({} of the facing, {} of the "
                  "place, {} of the pose; {} within 0.25 s of a new line, {} of a new shot; {} lines, {} shots), {} more out of his sight; "
                  "the facing {} (worldTurn), the camera's cheats {} "
                  "(worldCameraCheats: {} dropped), re-stages out of sight {} (worldRestageMoves: facings {} deferred, {} out of sight, {} timed "
                  "out; places {} deferred, {} out of sight, {} walked; {:.1f} s waited), the pose blend {} ({}; worldPoseBlend); {}",
            gC.serial, gMotion.jumps, gMotion.yaw, gMotion.place, gMotion.bones, gMotion.jumpsAtLineStart, gMotion.jumpsAtShot, gMotion.lines,
            gShots, gMotion.unseenJumps, FacingOn() ? "on" : "off", gContinuity.facingLimits.cheat.on ? "dropped" : "kept", gMotion.cheats,
            gContinuity.restageMoves ? "on" : "off", gMotion.deferred, gMotion.unseen, gMotion.timedOut, gMotion.placeDeferred,
            gMotion.placeUnseen, gMotion.placeWalked, gMotion.waitedTotalS, PoseBlendOn() ? "on" : "off",
            ik::inertial::Name(gContinuity.blend.method), people.empty() ? std::string("nobody sampled") : people);
        if (gScenePosePublished || gMotion.published) {
            log::Info("conversation world: pose blend: conversation {}: {} (walk-ins: worldPoseWalkIn {})", gC.serial, PoseBlendText(),
                WalkInModeName());
            log::Info("conversation world: walk-ins: conversation {}: {}", gC.serial, WalkInText());
        }
        log::Info("conversation world: stage once: conversation {}: {}", gC.serial, StageOnceText());
    }
    if (gScenePosePublished) {
        engine::scene_pose::Clear();
        gScenePosePublished = false;
    }
    // The trail as the scene ends too (a report soon after it has it; our menu opening writes it again, or removes it).
    if (gContinuity.trail && gMotion.serial == gC.serial && gC.serial != 0) {
        log::Info("conversation world: {}", WriteTrail("the conversation ended", gC.serial));
    }
}

// The summary's audit fields (AuditJson) and the records' `motion` (tools/scene_audit.py's pose-jump rule).
std::string ContinuityAuditFields() {
    bool const mine = gMotion.serial == gC.serial && gC.serial != 0;
    return std::format("\"poseJumps\": {}, \"poseJumpYaw\": {}, \"poseJumpPlace\": {}, \"poseJumpPose\": {}, \"poseJumpMaxDeg\": {:.0f}, "
                       "\"poseJumpMaxCm\": {:.0f}, \"poseJumpWho\": \"{}\", \"poseJumpWhat\": \"{}\", \"poseJumpAtS\": {:.1f}, "
                       "\"facingKept\": {}, \"facingHeld\": {}, \"facingEased\": {}, \"facingReface\": {}, \"facingCheats\": {}, "
                       "\"facingDeferred\": {}, \"facingUnseen\": {}, \"facingTimedOut\": {}, \"placeDeferred\": {}, \"placeUnseen\": {}, "
                       "\"placeWalked\": {}, \"poseJumpsUnseen\": {}, \"stageOnceDropped\": {}, \"stageOnceReal\": {}, "
                       "\"stageOnceFacingsDropped\": {}",
        mine ? gMotion.jumps : 0u, mine ? gMotion.yaw : 0u, mine ? gMotion.place : 0u, mine ? gMotion.bones : 0u, mine ? gMotion.maxYawDeg : 0.0,
        mine ? gMotion.maxBoneUnits : 0.0, JsonText(mine ? gMotion.firstWho : std::string()), JsonText(mine ? gMotion.firstWhat : std::string()),
        mine ? gMotion.firstAtS : -1.0, mine ? gMotion.kept : 0u, mine ? gMotion.held : 0u, mine ? gMotion.eased : 0u, mine ? gMotion.reface : 0u,
        mine ? gMotion.cheats : 0u, mine ? gMotion.deferred : 0u, mine ? gMotion.unseen : 0u, mine ? gMotion.timedOut : 0u,
        mine ? gMotion.placeDeferred : 0u, mine ? gMotion.placeUnseen : 0u, mine ? gMotion.placeWalked : 0u,
        mine ? gMotion.unseenJumps : 0u, mine ? gMotion.stageOnce.shuffles : 0u, mine ? gMotion.stageOnce.real : 0u,
        mine ? gMotion.stageOnce.facingsDropped : 0u) + WalkInAuditFields(mine);
}
std::string ContinuityRecordJson() {
    return "{" + ContinuityAuditFields() + std::format(", \"facing\": {}, \"poseBlend\": {}, \"poseBlendKind\": \"{}\", \"cameraCheats\": {}, "
                                                       "\"restageMoves\": {}, \"stageOnce\": {}}}", FacingOn() ? "true" : "false",
        PoseBlendOn() ? "true" : "false", ik::inertial::Name(gContinuity.blend.method), gContinuity.facingLimits.cheat.on ? "true" : "false",
        gContinuity.restageMoves ? "true" : "false", StageOnceJson());
}

// ---- The trail's file ------------------------------------------------------------------------------------------------------------
std::filesystem::path TrailFile() {
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) return {};
    return std::filesystem::path(buffer) / L"MEVR" / L"reports" / L"scene-trail.json";
}

// The trail as JSON: the last 30 s of rows and events, and the scene held last's absorbed events and lines (`ended`: that scene's
// serial when it has just ended, else 0).
std::string TrailJson(char const* why, std::uint64_t now, std::uint32_t ended, SYSTEMTIME const& t, std::size_t* rowPeople) {
    auto const rel = [&](std::uint64_t ms) { return -static_cast<double>(now - ms) / 1000.0; };
    std::string scenes;
    for (TrailScene const& s : gTrail.scenes) {
        scenes += std::format("{}\n  {{\"scene\": {}, \"conversation\": \"{}\", \"startS\": {:.1f}}}", scenes.empty() ? "" : ",", s.serial,
            JsonText(s.name), rel(s.startMs));
    }
    std::string people;
    std::map<std::pair<std::uint32_t, void const*>, std::string> rows;
    for (TrailRow const& r : gTrail.rows) {
        std::string& out = rows[{r.scene, r.actor}];
        out += std::format("{}[{:.2f}, {:.1f}, {:.1f}, {:.1f}, {:.1f}, ", out.empty() ? "\n    " : ",\n    ", rel(r.ms), r.x, r.y, r.z, r.yaw);
        out += r.bones ? std::format("{:.1f}, {:.1f}, {:.1f}, {:.1f}, {:.1f}, {:.1f}", r.px, r.py, r.pz, r.hx, r.hy, r.hz)
                       : std::string("null, null, null, null, null, null");
        out += std::format(", {}, {}, {}]", r.entry, r.shot, r.cut);
    }
    for (auto const& [key, text] : rows) {
        auto const named = gTrail.names.find(key.second);
        auto const tagged = gTrail.tags.find(key.second);
        people += std::format("{}\n  {{\"scene\": {}, \"name\": \"{}\", \"id\": \"{}\", \"tag\": \"{}\", \"rows\": [{}]}}", people.empty() ? "" : ",",
            key.first, JsonText(named != gTrail.names.end() ? named->second.first : std::string("?")),
            JsonText(named != gTrail.names.end() ? named->second.second : std::string("?")),
            JsonText(tagged != gTrail.tags.end() ? tagged->second : std::string()), text);
    }
    if (rowPeople != nullptr) *rowPeople = rows.size();
    std::string events;
    for (TrailEvent const& e : gTrail.events) {
        events += std::format("{}\n  {{\"t\": {:.2f}, \"scene\": {}, \"who\": \"{}\", \"what\": \"{}\", \"detail\": \"{}\", \"entry\": {}, \"shot\": {}}}",
            events.empty() ? "" : ",", rel(e.ms), e.scene, JsonText(e.who), JsonText(e.what), JsonText(e.detail), e.entry, e.shot);
    }
    // The scene held last: its absorbed events and its lines, whole (not only its last 30 s).
    auto const number = [](double v) { return v < 0.0 ? std::string("null") : std::format("{:.1f}", v); };
    std::string absorbed;
    for (TrailAbsorbed const& a : gTrail.absorbed) {
        absorbed += std::format("{}\n  {{\"t\": {:.2f}, \"scene\": {}, \"who\": \"{}\", \"tag\": \"{}\", \"kind\": \"{}\", \"entry\": {}, "
                                "\"intoLine\": {:.2f}, \"shot\": {}, \"intoShot\": {:.2f}, \"cm\": {}, \"bone\": \"{}\", \"boneCm\": {}, "
                                "\"boneDeg\": {}, \"gapCm\": {}, \"blendS\": {}, \"deg\": {}}}",
            absorbed.empty() ? "" : ",", rel(a.ms), a.scene, JsonText(a.who), JsonText(a.tag), JsonText(a.kind), a.entry, a.intoLine, a.shot,
            a.intoShot, number(a.cm), JsonText(a.bone), number(a.boneCm), number(a.boneDeg), number(a.gapCm),
            a.blendS < 0.0 ? std::string("null") : std::format("{:.2f}", a.blendS), number(a.deg));
    }
    std::string lines;
    for (TrailLine const& l : gTrail.lines) {
        lines += std::format("{}{{\"scene\": {}, \"entry\": {}, \"t\": {:.2f}}}", lines.empty() ? "" : ", ", l.scene, l.entry, rel(l.ms));
    }
    return std::format(
        "{{\"kind\": \"mevr-scene-trail\", \"version\": 2, \"game\": \"" MEVR_GAME_NAME_A "\", \"pid\": {}, \"written\": "
        "\"{:04}-{:02}-{:02} {:02}:{:02}:{:02}\", \"why\": \"{}\", \"seconds\": {:.0f}, \"hz\": 10, \"ended\": {},\n"
        "\"about\": \"The people of the conversations held in the world (first person) in the {:.0f} s before this was written: each row "
        "[t (s before writing), x, y, z (the pawn, world units), yaw (deg), pelvis x, y, z, head x, y, z (the body mesh's component "
        "space: against the pawn), the line's entry, the director's shot count, the dip count]; events: the pose jumps drawn (faster "
        "than a body could in one tick), the facing decisions (kept, held, eased, re-face, home); absorbed: the scene held last, whole: "
        "each root lock, blend and pop too wide to blend (cm: the pelvis's raw jump; a root lock's horizontal, what it held back) and each "
        "facing the scene set at once (deg: the raw turn), with its line and shot; lines: that scene's entries as shown. "
        "game/SequelContinuity.inc, lanes POSE1 and CENSUS1 (tools/pose-census.py calibrate).\",\n"
        "\"columns\": [\"t\", \"x\", \"y\", \"z\", \"yaw\", \"pelvisX\", \"pelvisY\", \"pelvisZ\", \"headX\", \"headY\", \"headZ\", \"entry\", "
        "\"shot\", \"cut\"],\n\"facing\": {}, \"poseBlend\": {},\n\"scenes\": [{}],\n\"people\": [{}],\n\"events\": [{}],\n"
        "\"absorbed\": [{}],\n\"lines\": [{}]}}\n",
        GetCurrentProcessId(), t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, JsonText(why), kTrailSeconds, ended, kTrailSeconds,
        FacingOn() ? "true" : "false", PoseBlendOn() ? "true" : "false", scenes, people, events, absorbed, lines);
}

// A file written whole or not at all (a .part beside it, renamed over).
bool WriteWhole(std::filesystem::path const& file, std::string const& text) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path temp = file;
    temp += L".part";
    FILE* out = _wfopen(temp.c_str(), L"wb");
    if (out == nullptr) return false;
    std::fwrite(text.data(), 1, text.size(), out);
    std::fclose(out);
    std::filesystem::rename(temp, file, ec);
    if (ec) {
        std::filesystem::remove(file, ec);
        std::filesystem::rename(temp, file, ec);
    }
    return !ec;
}

// Writes the last 30 s (or, with none, removes an older file: a report then carries no stale trail). Game thread; a few ms once.
std::string WriteTrail(char const* why, std::uint32_t ended) {
    std::filesystem::path const file = TrailFile();
    if (file.empty()) return "scene trail: no LOCALAPPDATA";
    std::uint64_t const now = GetTickCount64();
    TrailTrim(now);
    std::error_code ec;
    if (gTrail.rows.empty() && gTrail.events.empty() && gTrail.absorbed.empty()) {
        bool const removed = std::filesystem::remove(file, ec);
        return std::format("scene trail: nothing held in the world in the last {:.0f} s{}", kTrailSeconds, removed ? " (an older trail removed)" : "");
    }
    SYSTEMTIME t{};
    GetLocalTime(&t);
    std::size_t people = 0;
    std::string const json = TrailJson(why, now, ended, t, &people);
    if (!WriteWhole(file, json)) return "scene trail: could not write " + ini::Utf8(file);
    ++gTrail.written;
    std::string ring;
    // The ring (development machines only: [Report] mode = local, or the developer request files): the ended scene's own file.
    if (ended != 0) {
        wchar_t mode[32] = {};
        std::wstring const settings = engine::SettingsFile().wstring();
        vr::settings_file::String(L"Report", L"mode", L"", mode, static_cast<DWORD>(std::size(mode)), settings.c_str());
        if (vr::scene_trail_ring::Wanted(mode, dev_channels::Allowed(engine::SettingsFile()))) {
            std::string scene;
            for (TrailScene const& s : gTrail.scenes) {
                if (s.serial == ended) scene = cw::ConversationKey(s.name);
            }
            std::filesystem::path const dir = file.parent_path().parent_path() / L"scene-trails";
            std::filesystem::path const kept =
                dir / vr::scene_trail_ring::FileName(t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, scene);
            if (WriteWhole(kept, json)) {
                ++gTrail.ringWritten;
                std::size_t const removed = vr::scene_trail_ring::Prune(dir);
                ring = std::format("; kept in the ring as {} ({} absorbed events{})", ini::Utf8(kept.filename()), gTrail.absorbed.size(),
                    removed > 0 ? std::format(", {} older removed", removed) : std::string());
            } else {
                ring = "; the ring's copy could not be written";
            }
        }
    }
    return std::format("scene trail: {} ({} rows of {} people, {} events, {:.0f} KB; {}){}", ini::Utf8(file), gTrail.rows.size(), people,
        gTrail.events.size(), static_cast<double>(json.size()) / 1024.0, why, ring);
}

// The console's `mevr convo poseblend|facing|motion|trail`.
std::optional<std::string> ContinuityConsole(std::string const& a) {
    auto const word = [&](std::size_t n) {
        std::string v = a.size() > n ? a.substr(n) : std::string();
        v.erase(0, v.find_first_not_of(' '));
        return v;
    };
    if (a.rfind("poseblend", 0) == 0) {
        std::string const v = word(9);
        if (v == "on" || v == "off") gPoseBlendOverride = v == "on";
        if (v == "inertial" || v == "dead") {
            gPoseBlendOverride = true;
            gPoseBlendKindOverride = v == "dead" ? ik::inertial::Method::Dead : ik::inertial::Method::Inertial;
        }
        if (v == "auto") {
            gPoseBlendOverride.reset();
            gPoseBlendKindOverride.reset();
        }
        gContinuity.ms = 0;
        ReadContinuitySettings();
        return std::format("conversation world: the pose blend {}, {} ({}; worldPoseBlendKind, worldPoseBlendS {:.2f}); {}", PoseBlendOn() ? "on" : "off",
            ik::inertial::Name(gContinuity.blend.method), gPoseBlendOverride ? "mevr convo poseblend" : "[Cinematics] worldPoseBlend",
            gContinuity.blend.blendS, PoseBlendText());
    }
    if (a.rfind("rootlock", 0) == 0) {
        std::string const v = word(8);
        if (v == "on" || v == "off") gRootLockOverride = v == "on";
        if (v == "auto") gRootLockOverride.reset();
        gContinuity.ms = 0;
        ReadContinuitySettings();
        return std::format("conversation world: the root lock {} ({}; worldPoseRootLockM {:.2f}): {}",
            gRootLockOverride.value_or(gContinuity.rootLock.on) ? "on" : "off", gRootLockOverride ? "mevr convo rootlock" : "[Cinematics] worldPoseRootLock",
            gContinuity.rootLock.jumpUnits / 100.0, PoseBlendText());
    }
    if (a.rfind("cheats", 0) == 0) {
        std::string const v = word(6);
        if (v == "drop" || v == "on" || v == "keep" || v == "off") gCheatsOverride = v == "drop" || v == "on";
        if (v == "auto") gCheatsOverride.reset();
        gContinuity.ms = 0;
        ReadContinuitySettings();
        return std::format("conversation world: the camera's cheats {} ({}; worldCheatGainDeg {:.0f}, worldCheatPlaceM {:.2f}): {} this scene",
            gContinuity.facingLimits.cheat.on ? "dropped" : "kept", gCheatsOverride ? "mevr convo cheats" : "[Cinematics] worldCameraCheats",
            gContinuity.facingLimits.cheat.gainDeg, gContinuity.facingLimits.cheat.placeUnits / 100.0, gMotion.cheats);
    }
    if (a.rfind("restage", 0) == 0) {
        std::string const v = word(7);
        if (v == "on" || v == "off") gRestageOverride = v == "on";
        if (v == "auto") gRestageOverride.reset();
        gContinuity.ms = 0;
        ReadContinuitySettings();
        if (!gContinuity.restageMoves) {
            for (auto& [actor, pm] : gMotion.people) pm.pendingPlace.reset();
        }
        return std::format("conversation world: re-stages out of the player's sight {} ({}; worldRestageWaitS {:.1f}, worldRestageViewDeg {:.0f}): "
                           "this scene facings {} deferred, {} out of sight, {} timed out; places {} deferred, {} out of sight, {} walked",
            gContinuity.restageMoves ? "on" : "off", gRestageOverride ? "mevr convo restage" : "[Cinematics] worldRestageMoves",
            gContinuity.facingLimits.outOfSightWaitS, gContinuity.viewConeDeg, gMotion.deferred, gMotion.unseen, gMotion.timedOut,
            gMotion.placeDeferred, gMotion.placeUnseen, gMotion.placeWalked);
    }
    if (a.rfind("facing", 0) == 0) {
        std::string const v = word(6);
        if (v == "on" || v == "off") gFacingOverride = v == "on";
        if (v == "auto") gFacingOverride.reset();
        gContinuity.ms = 0;
        ReadContinuitySettings();
        if (!FacingOn()) {
            for (auto& [actor, pm] : gMotion.people) pm.facing = {};
        }
        return std::format("conversation world: the facing {} ({}): this scene kept {}, held {}, eased {}, re-faced {}", FacingOn() ? "on" : "off",
            gFacingOverride ? "mevr convo facing" : "[Cinematics] worldTurn", gMotion.kept, gMotion.held, gMotion.eased, gMotion.reface);
    }
    if (a.rfind("stageonce", 0) == 0) {
        std::string const v = word(9);
        if (v == "on" || v == "off") gStageOnceOverride = v == "on";
        if (v == "auto") gStageOnceOverride.reset();
        gContinuity.ms = 0;
        ReadContinuitySettings();
        if (!StageOnceOn()) {
            for (auto& [actor, pm] : gMotion.people) {
                if (pm.pendingReal) pm.pendingPlace.reset();
                pm.pendingReal = false;
            }
        }
        return std::format("conversation world: stage once ({}): {}", gStageOnceOverride ? "mevr convo stageonce" : "[Cinematics] worldStageOnce",
            StageOnceText());
    }
    if (a.rfind("walkin", 0) == 0) {
        std::string const v = word(6);
        if (v == "walk" || v == "hold" || v == "lock") gWalkInOverride = v;
        if (v == "canary on" || v == "canary off") gWalkInCanary = v == "canary on";
        if (v == "auto") gWalkInOverride.reset();
        gContinuity.ms = 0;
        ReadContinuitySettings();
        return std::format("conversation world: a line's walk-in under the root lock: {} ({}): {}; {}",
            gContinuity.walkIn.on ? "carried to the scene's mark, stood, or played as made out of sight (walk)"
            : gContinuity.walkInHold ? "held still and blended into its arrival (hold)" : "played on the spot (lock)",
            gWalkInOverride ? "mevr convo walkin" : "[Cinematics] worldPoseWalkIn", WalkInText(), PoseBlendText());
    }
    if (a == "motion") {
        return std::format("conversation world: motion this scene: {}", ContinuityRecordJson());
    }
    if (a.rfind("trail", 0) == 0) {
        return WriteTrail("mevr convo trail");
    }
    return std::nullopt;
}
