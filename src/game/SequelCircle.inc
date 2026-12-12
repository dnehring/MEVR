// SPDX-License-Identifier: MIT
// The conversational circle and the squad's formation on the sequels (included by game/SequelConversationWorld.cpp inside its
// anonymous namespace, after the records' helpers). ME1's worldCircle and worldSquadGather (research/69 item 28, "The
// conversational circle" and "The squad's formation, held"; the owner's design of 2026-11-11 and their answers of 2026-11-12) on
// ME1's core rules: cw::MakeCircle / JoinCircle / PlayerSoon / UpcomingPeople / StaggerSeconds, cw::SquadFormation / AssignSpots.
//   - Nobody moves at a scene's start. The circle forms round the player toward the conversation's owner once the player speaks
//     or is spoken to now or within the lines read ahead (people talking among themselves move nobody); the owner stays where
//     it stands (worldCircleOwnerStays), anyone within worldCircleInRangeM (3.5 m) of the player joins where it stands, and
//     whoever speaks or is spoken to now or within worldCircleLookahead (4) lines on any branch walks into the nearest free place
//     of the circle with the game's own AI (game/AiWalk: ME2's SFXAI_Core.MoveToGoal, ME3's BioAiController.MoveToSlot), the
//     walkers setting off worldCircleStaggerS (0.6 s) apart, facing the circle's middle on arrival.
//   - Non-walkers never walk: not on the ground (Physics not PHYS_Walking), seated (the head under 0.62 m above the place), no
//     AI (ME3's hub characters are SFXStuntActors: the authored composition stays), hidden, or a matinee's track moves them.
//   - The squad (worldSquadGather): after the opening each squadmate the conversation's start moved off where it stood with the
//     player is put back (ME1's PutBackSquad), then each walks to its own side of a relaxed formation beside and a little behind
//     the player (1.7 m out, 0.5 m back), facing the owner; under a Cut opening's dip they are put there at once. ME1 then holds
//     them with the squad's HOLD formation written quietly into BioBaseSquad.Members; the sequels have no such field (ME2's
//     FMemberData has no eFormation, its hold is an AI order the henchman answers aloud): after its walk a squadmate's AI is the
//     conversation's again (its enable counters back as they were), so it stands where it arrived [verify per scene].
//   - Out of the way where a walk ends (lane CIRC1, 2026-11-28, research/96 section 6): the game's AI ends some walks short of
//     their places (ME2's MoveToGoal 0.8-1.1 m short after bumping round Shepard's pawn), and the walker stood wherever it stopped:
//     in Miranda's first meeting Jacob 0.38 m from the eyes between the player and her, Wilson on the line to her in the doorway.
//     Where each walk ends is judged by the core's cw::InTheWay (in the player's face, or between his drawn eyes and a speaker);
//     in the way, it walks on with the AI: to its place again (once, when a line to it is clear), else to the nearest place out of
//     the way that the floor and walls allow (cw::AsideCandidates), at most three times. [Cinematics] worldCircleClear (1),
//     `mevr convo circle clear on|off|auto` (off: the walk ends where the AI stopped, as before).
//   - An authored formation kept is kept (lane FIX2, 2026-11-29, research/96 section 7): once the rule finds a group the scene
//     arranged on purpose (cw::AuthoredFormation, worldAuthored = keep), nobody of ours moves anyone in that conversation, the
//     circle nor the squad, as ME1's CircleOn says. The sequels had judged it once and formed the circle on the next tick (Tali's
//     reintroduction: a rank of quarians "kept", then BioPawn_1, Miranda and Jacob walked). [Cinematics] worldAuthoredHold (1),
//     `mevr convo circle authored on|off|auto` (off: the old next-tick circle, for the A/B).
// Logs `conversation world: circle:` and `conversation world: squad:`; the records' `walk` (with its `kind`) and `circle`.
// Test switches (the broken runs): `mevr convo circle ownerwalks on` walks the owner into the circle too, `mevr convo squad
// behind on` puts the formation's places behind the player; tools/scene_audit.py's `owner-walked` and `squad-behind` catch them.
// `mevr convo circle inway on` aims each walk's first leg between the player and the owner (a walk the AI ends on the line): the
// guard walks it on; with `circle clear off` too, `speaker-hidden` or `in-a-line` catches it.

struct CircleSettingsNow {
    bool circle = true;            // [Cinematics] worldCircle
    cw::CircleSettings s;
    int lookahead = 4;             // worldCircleLookahead
    bool authoredKeep = true;      // worldAuthored = keep (log: named only; ME1's: research/69 item 48)
    bool squad = true;             // worldSquadGather
    double sideUnits = 170.0;      // worldSquadGatherSideM
    double backUnits = 50.0;       // worldSquadGatherBackM
    bool clearOfWay = true;        // worldCircleClear: a walk that ends in the way walks on (lane CIRC1)
    bool authoredHold = true;      // worldAuthoredHold: an authored formation kept moves nobody, circle nor squad (lane FIX2)
    bool squadFallback = false;    // worldSquadFallback: a squadmate whose ring walk stalls at once walks beside the player (an option)
    bool squadStepUp = false;      // worldSquadStepUp: an authored formation kept, a squadmate far behind steps up beside the player
    double stepUpDeg = 120.0;      // worldSquadStepUpDeg: how far off the bearing to the owner counts as behind (cw::SquadStepsUp)
    // worldSquadOwnerClear (off; runs turn it on, 2026-12-06): a squadmate the conversation is with, left by the game inside the
    // player's clearance, steps back out of it on its own bearing (cw::OwnerOutOfClearance) before the circle forms round it
    bool squadOwnerClear = false;
    double ownerClearToUnits = 150.0;  // worldSquadOwnerClearM: how far from the eyes it steps to
    // worldSquadTalkWalk (off; the owner's ask of 2026-12-06): a squadmate of the party the conversation needs walks to its place
    // while its lines play (the owner: to worldSquadTalkWalkToM from the eyes); beyond walking range and out of sight it is put out
    // of sight near the player first (worldSquadCatchUpM), then walks in (cw::DecideSquadReach)
    bool squadTalkWalk = false;
    cw::SquadReachSettings reach;
    std::uint64_t ms = 0;
};
CircleSettingsNow gCircleSettings;
std::optional<bool> gCircleOverride;  // `mevr convo circle on|off|auto`
std::optional<bool> gSquadOverride;   // `mevr convo squad on|off|auto`
std::optional<bool> gClearOfWayOverride;  // `mevr convo circle clear on|off|auto`
std::optional<bool> gAuthoredHoldOverride;  // `mevr convo circle authored on|off|auto`
std::optional<bool> gSquadFallbackOverride;  // `mevr convo squad fallback on|off|auto`
std::optional<bool> gSquadStepUpOverride;    // `mevr convo squad stepup on|off|auto`
std::optional<bool> gSquadOwnerClearOverride;  // `mevr convo squad ownerclear on|off|auto`
std::optional<bool> gSquadTalkWalkOverride;    // `mevr convo squad talkwalk on|off|auto`
std::optional<double> gTalkWalkRangeOverride;  // `mevr convo squad talkwalk range <m>|auto`: walking range for the catch-up (runs)
bool gCircleOwnerWalksTest = false;   // the broken run: the owner walks too
bool gCircleInWayTest = false;        // the broken run (lane CIRC1): each walk's first leg ends between the player and the owner
bool gCircleInWayFace = false;        // ... `circle inway face` (lane RULES1): 0.35 m in front of the eyes on that line (too-close)
bool gSquadBehindTest = false;        // the broken run: the formation behind the player

void ReadCircleSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gCircleSettings.ms != 0 && now - gCircleSettings.ms < 2000) return;
    gCircleSettings.ms = now;
    std::wstring const path = engine::SettingsFile().wstring();
    auto const number = [&](wchar_t const* key, double fallback, double low, double high) {
        wchar_t text[32] = {};
        vr::settings_file::String(L"Cinematics", key, L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
        std::string narrow;
        for (wchar_t const* c = text; *c != 0; ++c) narrow.push_back(static_cast<char>(*c & 0x7F));
        return std::clamp(ini::Number(narrow).value_or(fallback), low, high);
    };
    CircleSettingsNow& c = gCircleSettings;
    c.circle = number(L"worldCircle", 1.0, 0.0, 1.0) != 0.0;
    c.s.gapUnits = number(L"worldCircleGapM", 1.1, 0.5, 3.0) * 100.0;
    c.s.ownerNearUnits = number(L"worldCircleNearM", 2.5, 0.0, 20.0) * 100.0;
    c.s.maxWalkUnits = number(L"worldCircleMaxWalkM", 12.0, 0.0, 50.0) * 100.0;
    c.s.staggerSeconds = number(L"worldCircleStaggerS", 0.6, 0.0, 10.0);
    c.s.inRangeUnits = number(L"worldCircleInRangeM", 3.5, 0.0, 20.0) * 100.0;
    c.s.ownerAlwaysStays = number(L"worldCircleOwnerStays", 1.0, 0.0, 1.0) != 0.0;
    c.s.formation = number(L"worldCircleFormation", 1.0, 0.0, 1.0) != 0.0;  // ME1's (research/69 item 46)
    c.s.lineDeg = number(L"worldCircleLineDeg", 20.0, 1.0, 60.0);
    c.s.clusters = number(L"worldCircleClusters", 1.0, 0.0, 1.0) != 0.0;  // ME1's clusters round the speakers (research/69 item 48)
    {
        wchar_t text[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldAuthored", L"keep", text, static_cast<DWORD>(std::size(text)), path.c_str());
        c.authoredKeep = std::wstring_view(text) != L"log";  // keep by default since the owner's answers of 2026-11-22
    }
    c.s.regather = false;  // ME1's default (worldCircleRegather 0 since the owner's second design): not built on the sequels
    c.lookahead = static_cast<int>(number(L"worldCircleLookahead", 4.0, 0.0, 12.0));
    c.squad = number(L"worldSquadGather", 1.0, 0.0, 1.0) != 0.0;
    c.sideUnits = number(L"worldSquadGatherSideM", 1.7, 0.5, 5.0) * 100.0;
    c.backUnits = number(L"worldSquadGatherBackM", 0.5, -2.0, 5.0) * 100.0;
    c.clearOfWay = number(L"worldCircleClear", 1.0, 0.0, 1.0) != 0.0;
    c.authoredHold = number(L"worldAuthoredHold", 1.0, 0.0, 1.0) != 0.0;
    c.squadFallback = number(L"worldSquadFallback", 0.0, 0.0, 1.0) != 0.0;
    c.squadStepUp = number(L"worldSquadStepUp", 0.0, 0.0, 1.0) != 0.0;
    c.stepUpDeg = number(L"worldSquadStepUpDeg", 120.0, 60.0, 180.0);
    c.squadOwnerClear = number(L"worldSquadOwnerClear", 0.0, 0.0, 1.0) != 0.0;
    c.ownerClearToUnits = number(L"worldSquadOwnerClearM", 1.5, 0.7, 3.0) * 100.0;
    c.squadTalkWalk = number(L"worldSquadTalkWalk", 0.0, 0.0, 1.0) != 0.0;
    c.reach.farUnits = number(L"worldSquadTalkWalkFarM", 3.0, 1.5, 20.0) * 100.0;
    c.reach.nearUnits = number(L"worldSquadTalkWalkToM", 1.8, 1.0, 4.0) * 100.0;
    c.reach.catchUpUnits = number(L"worldSquadCatchUpM", 2.5, 1.5, 6.0) * 100.0;
    c.reach.walkMaxUnits = gTalkWalkRangeOverride.value_or(c.s.maxWalkUnits);
}

bool CircleWanted() {
    return gCircleOverride.value_or(gCircleSettings.circle);
}
bool SquadWanted() {
    return gSquadOverride.value_or(gCircleSettings.squad);
}
bool ClearOfWayWanted() {
    return gClearOfWayOverride.value_or(gCircleSettings.clearOfWay);
}
bool AuthoredHoldWanted() {
    return gAuthoredHoldOverride.value_or(gCircleSettings.authoredHold);
}
bool SquadFallbackWanted() {
    return gSquadFallbackOverride.value_or(gCircleSettings.squadFallback);
}
bool SquadStepUpWanted() {
    return gSquadStepUpOverride.value_or(gCircleSettings.squadStepUp);
}
bool SquadOwnerClearWanted() {
    return gSquadOwnerClearOverride.value_or(gCircleSettings.squadOwnerClear);
}
bool SquadTalkWalkWanted() {
    return gSquadTalkWalkOverride.value_or(gCircleSettings.squadTalkWalk);
}

// ---- What the game gives (each game's names) ------------------------------------------------------------------------------------
// The dialogue's graph (cw::DialogGraph) from the conversation's data: ME1's names on both sequels (ME2's BioConversation is ME1's
// object; ME3's data object, BioConversationController.m_pConvData, keeps the same lists).
ue3::FieldRef gGraphEntries{"SFXGame.BioConversation", "m_EntryList", ue3::kEveryGame};
ue3::FieldRef gGraphEntrySpeaker{gGraphEntries, "nSpeakerIndex"};
ue3::FieldRef gGraphEntryListener{gGraphEntries, "nListenerIndex"};
ue3::FieldRef gGraphEntryReplies{gGraphEntries, "ReplyListNew"};
ue3::FieldRef gGraphEntryReplyIndex{gGraphEntryReplies, "nIndex"};
ue3::FieldRef gGraphReplies{"SFXGame.BioConversation", "m_ReplyList", ue3::kEveryGame};
ue3::FieldRef gGraphReplyEntries{gGraphReplies, "EntryList"};
#if defined(MEVR_GAME_LE3)
// A speaker index names a tag of the data's m_aSpeakerList; the controller's speaker data and found actors pair tags with actors.
ue3::FieldRef gDataSpeakerTags{"SFXGame.BioConversation", "m_aSpeakerList", ue3::kEveryGame};
ue3::FieldRef gSpeakerDataTag{gSpeakers, "nmSpeakerTag"};
ue3::FieldRef gSpeakerDataActor{gSpeakers, "pSpeakerActor"};
ue3::FieldRef gFoundTag{gFoundActors, "nmSpeakerTag"};
#endif
ue3::FieldRef gWalkPhysics{"Engine.Actor", "Physics", ue3::kEveryGame};
ue3::FunctionRef gBioSetDesiredRotation{"SFXGame.BioPawn.BioSetDesiredRotation", ue3::kEveryGame};

cw::DialogGraph ReadDialogGraph(ue3::Object* data) {
    cw::DialogGraph graph;
    if (auto const entries = gGraphEntries.ElementsOf(data, 4096)) {
        for (std::int32_t i = 0; i < entries->count; ++i) {
            void const* const node = entries->At(i);
            cw::DialogGraph::Entry e;
            e.speaker = gGraphEntrySpeaker.Read<std::int32_t>(node).value_or(-1);
            e.listener = gGraphEntryListener.Read<std::int32_t>(node).value_or(-1);
            if (auto const replies = gGraphEntryReplies.ElementsOf(node, 64)) {
                for (std::int32_t r = 0; r < replies->count; ++r) {
                    if (auto const index = gGraphEntryReplyIndex.Read<std::int32_t>(replies->At(r))) e.replies.push_back(*index);
                }
            }
            graph.entries.push_back(std::move(e));
        }
    }
    if (auto const replies = gGraphReplies.ElementsOf(data, 4096)) {
        for (std::int32_t i = 0; i < replies->count; ++i) {
            std::vector<int> next;
            if (auto const list = gGraphReplyEntries.ElementsOf(replies->At(i), 64);
                list && list->stride == static_cast<std::int32_t>(sizeof(std::int32_t))) {
                for (std::int32_t k = 0; k < list->count; ++k) next.push_back(*static_cast<std::int32_t const*>(list->At(k)));
            }
            graph.replyEntries.push_back(std::move(next));
        }
    }
    return graph;
}

// The actor of a line's speaker index (-2 the player, -1 the owner), or null.
ue3::Object* PersonOfIndex(ue3::Object* conversation, ue3::Object* pawn, int index) {
    if (index == -2) return pawn;
    if (index == -1) return gOwner.Read<ue3::Object*>(conversation).value_or(nullptr);
    if (index < 0) return nullptr;
#if defined(MEVR_GAME_LE3)
    auto const tags = gDataSpeakerTags.ElementsOf(ConversationData(conversation), 64);
    if (!tags || index >= tags->count || tags->stride != static_cast<std::int32_t>(sizeof(ue3::Name))) return nullptr;
    std::uint64_t const tag = static_cast<ue3::Name const*>(tags->At(index))->Key();
    for (auto const& [list, tagField, actorField] : {std::tuple{&gSpeakers, &gSpeakerDataTag, &gSpeakerDataActor},
             std::tuple{&gFoundActors, &gFoundTag, &gFoundActor}}) {
        if (auto const found = list->ElementsOf(conversation, 64)) {
            for (std::int32_t i = 0; i < found->count; ++i) {
                auto const name = tagField->Read<ue3::Name>(found->At(i));
                if (name && name->Key() == tag) {
                    if (ue3::Object* const actor = actorField->Read<ue3::Object*>(found->At(i)).value_or(nullptr)) return actor;
                }
            }
        }
    }
    return nullptr;
#else
    auto const list = gSpeakerList.ElementsOf(conversation, 64);
    if (!list || index >= list->count) return nullptr;
    return gSpeakerActor.Read<ue3::Object*>(list->At(index)).value_or(nullptr);
#endif
}

// ---- The scene's state ------------------------------------------------------------------------------------------------------------
struct CircleWalker {
    ue3::Object* actor = nullptr;
    std::string name;
    char const* kind = "circle";   // "circle" or "squad" (the records' walk.kind)
    ue3::Vector to{};
    ue3::Vector from{};            // where it stood when the walk was asked (the records' walk.from)
    ue3::Vector place{};           // its place in the circle or the formation (`to` of its first walk)
    double faceYawDeg = 0.0;
    std::uint64_t startAtMs = 0;   // the stagger: it sets off then
    std::optional<ai_walk::Walk> walk;
    char const* phase = "waiting"; // waiting, walking, arrived, stalled, refused
    bool done = false;
    int onward = 0;                // walks on after coming to rest in the way (lane CIRC1; the records' walk.onward)
    char const* inWay = "";        // why the last walk on was asked (cw::Name(InWay)), "" none
    bool fallback = false;         // a squadmate whose ring walk the AI refused at once walks to its side beside the player (FIX2)
    std::optional<ue3::Vector> via;  // a point beside the player's eyes the walk goes by first (cw::DetourAroundEyes), none
    bool viaTried = false;         // this leg's detour was judged (once a leg: the eyes as the walk set off)
    bool viaReached = false;
};
struct CircleScene {
    std::uint32_t serial = 0;      // the conversation it belongs to (gC.serial)
    bool graphRead = false;
    cw::DialogGraph graph;
    cw::ConversationCircle circle;
    std::vector<ue3::Object*> ids;  // the circle's member ids
    std::vector<int> out;           // ids that stay out (too far, can't walk)
    std::vector<CircleWalker> walkers;
    bool squadDone = false;
    bool putBackDone = false;
    bool silentJoined = false;      // the clusters' silent of the conversation (not the squad) given their places (once)
    bool authoredJudged = false;    // ME1's authored formations' rule (cw::AuthoredFormation), judged once
    bool authoredKept = false;
    std::string authoredKind, authoredWho;
    std::vector<ue3::Object*> facingYou;  // a group facing you: its people keep their places (ME1's)
    // Squadmates of the scene the conversation's start put at their marks: the director's placement, kept (PutBackSquad): neither
    // put back nor walked into the circle or the squad's formation.
    std::vector<ue3::Object*> directorPlaced;
    unsigned joined = 0, walked = 0, early = 0, still = 0, tooFar = 0, arrived = 0, stalled = 0, refused = 0;
    unsigned fell = 0;              // walks ended because the walker fell (its head down at its place: shot dead mid-scene)
    unsigned squadWalked = 0, squadPlaced = 0, squadPutBack = 0, squadStayed = 0;
    unsigned squadKept = 0;         // squadmates of the scene the start put at their marks, kept there (the director's placement)
    unsigned inWay = 0, onToPlace = 0, aside = 0, leftInWay = 0;  // walks that ended in the way and what came of them (lane CIRC1)
    unsigned besideFallbacks = 0;   // squadmates walked beside the player after their ring walk stalled at once (lane FIX2)
    unsigned squadSteppedUp = 0;    // squadmates behind the player that stepped up beside him, an authored formation kept
    unsigned detours = 0;           // walks that went by a point beside the player's eyes (cw::DetourAroundEyes)
    unsigned ownerCleared = 0;      // a squadmate owner inside the player's clearance stepped out of it (worldSquadOwnerClear)
    unsigned talkWalked = 0;        // a far squadmate owner walked in while talking (worldSquadTalkWalk)
    unsigned caughtUp = 0;          // squadmates beyond walking range put out of sight near the player, then walked in
    unsigned reachStayed = 0;       // ... beyond walking range but in sight: stayed (nobody vanishes in view)
};
CircleScene gCircle;

// Where each squadmate stood on foot, the last on-foot tick (ME1's Foot::squad): the conversation's start may move them.
struct FootSquadmate {
    ue3::Object* pawn = nullptr;
    ue3::Vector at{};
    ue3::Rotator rotation{};
    std::string name;
};
std::vector<FootSquadmate> gFootSquad;
std::uint64_t gFootSquadMs = 0;

std::string const* FootSquadName(ue3::Object const* actor) {
    for (FootSquadmate const& m : gFootSquad) {
        if (m.pawn == actor && ue3::runtime::IsAlive(m.pawn)) return &m.name;
    }
    return nullptr;
}

int CircleId(ue3::Object* actor) {
    auto const it = std::find(gCircle.ids.begin(), gCircle.ids.end(), actor);
    if (it != gCircle.ids.end()) return static_cast<int>(it - gCircle.ids.begin());
    gCircle.ids.push_back(actor);
    return static_cast<int>(gCircle.ids.size()) - 1;
}

CircleWalker* WalkerOf(ue3::Object const* actor) {
    for (CircleWalker& w : gCircle.walkers) {
        if (w.actor == actor && !w.done) return &w;
    }
    return nullptr;
}

// A person one of our walks moves now (the after-the-fact keep in place leaves its steps alone).
bool CircleWalking(void const* actor) {
    for (CircleWalker const& w : gCircle.walkers) {
        if (w.actor == actor && !w.done) return true;
    }
    return false;
}

// Someone we moved by SetLocation: the keep-in-place takes its new place as where it stands.
std::map<void const*, std::uint64_t> gMovedByUsMs;  // (stage once: a facing set by our own put is never the stage's to drop)
void NoteMovedByUs(ue3::Object* actor, ue3::Vector const& at) {
    gMovedByUsMs[actor] = GetTickCount64();
    for (Kept& k : gC.kept) {
        if (k.actor == actor) {
            k.at = at;
            cw::Calm(k.insist);
        }
    }
}
bool MovedByUsLately(void const* actor, std::uint64_t withinMs) {
    auto const it = gMovedByUsMs.find(actor);
    return it != gMovedByUsMs.end() && GetTickCount64() - it->second <= withinMs;
}

double FlatUnits(ue3::Vector const& a, ue3::Vector const& b) {
    return std::hypot(static_cast<double>(a.x) - b.x, static_cast<double>(a.y) - b.y);
}

// The floor under a place on the pawn's level (a trace down from its centre past its feet), or false.
bool FloorUnder(ue3::Object* tracer, ue3::Object* pawn, ue3::Vector const& at) {
    ue3::Object* const cylinder = pawn != nullptr ? gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    float const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder).value_or(90.0f) : 90.0f;
    return !LineOfSight(tracer, at, ue3::Vector{at.x, at.y, at.z - half - 60.0f});  // something is hit: a floor
}

// Use the already sampled head for attention. Re-reading the skeleton here would cost another
// head lookup for every participant, and could disagree with the sample the audit just took.
cw::Mobility AttentionMobility(ue3::Object* actor, std::optional<double> above) {
    auto const physics = gWalkPhysics.Read<std::uint8_t>(actor);
    return cw::MobilityOf(above, !player::IsBioPawn(actor) || (physics && *physics != 1) || TrackMovedLately(actor, 300));
}

// Whether the game's AI can walk this person: a pawn (ME3's stunt actors have no AI), on the ground and standing.
bool CanCircleWalk(ue3::Object* actor, std::string& why) {
    if (!player::IsBioPawn(actor)) {
        why = "no AI to walk it (a stunt actor: the authored composition stays)";
        return false;
    }
    if (auto const physics = gWalkPhysics.Read<std::uint8_t>(actor); physics && *physics != 1) {
        why = std::format("not on the ground (its physics {})", static_cast<int>(*physics));
        return false;
    }
    auto const at = player::Location(actor);
    auto const head = HeadPoseOf(actor);
    if (at && head && head->at.z - at->z < 62.0) {
        why = std::format("seated (its head {:.2f} m above its place)", (head->at.z - at->z) / 100.0);
        return false;
    }
    if (TrackMovedLately(actor, 300)) {  // (a cutscene just before the conversation moved everyone a moment ago: not now)
        why = "a matinee's track moves it (an authored walk)";
        return false;
    }
    return true;
}

// Turned to `yawDeg` the way the game turns a pawn (its desired rotation, at its own rate).
void FaceToward(ue3::Object* actor, double yawDeg) {
    ue3::Function* const fn = gBioSetDesiredRotation.Get();
    auto const rot = player::Rotation(actor);
    if (fn == nullptr || !rot || !player::IsBioPawn(actor)) return;
    ue3::Rotator r = *rot;
    r.yaw = static_cast<std::int32_t>(yawDeg * 65536.0 / 360.0);
    ue3::Params p(ue3::runtime::Get(), fn);
    if (p.Valid() && p.Set("rDesiredRotation", r) && p.SetBool("bForce", false)) ue3::runtime::Call(actor, fn, p);
}

bool PutPersonAt(ue3::Object* actor, ue3::Vector const& at, double yawDeg) {
    ue3::Function* const setLocation = gSetLocation.Get();
    ue3::Function* const setRotation = gSetRotation.Get();
    if (setLocation == nullptr) return false;
    ue3::Params move(ue3::runtime::Get(), setLocation);
    if (!move.Valid() || !move.Set("NewLocation", at) || !ue3::runtime::Call(actor, setLocation, move) ||
        !move.ReturnBool().value_or(false)) {
        return false;
    }
    write_journal::Wrote("ConversationWorld.circlePut", actor, 0);
    NoteMovedByUs(actor, at);
    if (setRotation != nullptr) {
        if (auto rot = player::Rotation(actor)) {
            rot->yaw = static_cast<std::int32_t>(yawDeg * 65536.0 / 360.0);
            ue3::Params turn(ue3::runtime::Get(), setRotation);
            if (turn.Valid() && turn.Set("NewRotation", *rot)) ue3::runtime::Call(actor, setRotation, turn);
        }
    }
    FaceToward(actor, yawDeg);
    return true;
}

// A walk queued (it sets off at `startAtMs`); a walk of the same person under way ends first (a squadmate who speaks leaves its
// place in the formation for the circle).
void QueueWalk(ue3::Object* actor, std::string const& name, char const* kind, ue3::Vector const& to, double faceYawDeg,
    std::uint64_t startAtMs) {
    if (CircleWalker* const old = WalkerOf(actor)) {
        if (old->walk) ai_walk::End(*old->walk, "it walks somewhere else");
        old->done = true;
    }
    CircleWalker w;
    w.actor = actor;
    w.name = name;
    w.kind = kind;
    w.to = to;
    w.place = to;
    w.from = player::Location(actor).value_or(to);
    w.faceYawDeg = faceYawDeg;
    w.startAtMs = startAtMs;
    gCircle.walkers.push_back(std::move(w));
}

#if defined(MEVR_GAME_LE2)
// ME2's walk goes to an actor (SFXAI_Core.MoveToGoal): a goal of ours at each walker's place (a BioLookAtTarget, the eyes stand-in's
// class, spawned once and moved), so the walk ends on the place and not at the level's navigation point nearest it.
std::vector<ue3::Kept> gWalkGoals;
ue3::Object* WalkGoal(std::size_t index, ue3::Vector const& at) {
    while (gWalkGoals.size() <= index) gWalkGoals.emplace_back();
    ue3::Object* goal = gWalkGoals[index].Live();
    if (goal == nullptr) {
        ue3::Class* const cls = gEyesClass.Get();
        ue3::Function* const spawn = gActorSpawn.Get();
        ue3::Object* const controller = player::Controller();
        if (cls == nullptr || spawn == nullptr || controller == nullptr) return nullptr;
        ue3::Reflection& r = ue3::runtime::Get();
        ue3::Object* defaults = nullptr;
        for (std::int32_t i = 0, n = r.ObjectCount(); i < n && defaults == nullptr; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o != nullptr && r.ClassOf(o) == cls && (r.FlagsOf(o) & 0x200) != 0) defaults = o;  // RF_ClassDefaultObject
        }
        bool const wasStatic = defaults != nullptr && gActorStatic.ReadBool(defaults).value_or(false);
        bool const wasNoDelete = defaults != nullptr && gActorNoDelete.ReadBool(defaults).value_or(false);
        if (wasStatic) gActorStatic.WriteBool(defaults, false);  // journalled by FieldRef; put back right after the spawn
        if (wasNoDelete) gActorNoDelete.WriteBool(defaults, false);
        ue3::Params p(r, spawn);
        p.Set("SpawnClass", cls);
        p.Set("SpawnOwner", controller);
        p.Set("SpawnLocation", at);
        p.SetBool("bNoCollisionFail", true);
        ue3::runtime::Call(controller, spawn, p);
        if (wasStatic) gActorStatic.WriteBool(defaults, true);
        if (wasNoDelete) gActorNoDelete.WriteBool(defaults, true);
        goal = p.Return<ue3::Object*>().value_or(nullptr);
        if (goal == nullptr || !ue3::IsA(goal, gEyesClass)) return nullptr;
        gWalkGoals[index] = ue3::Kept(goal);
        log::Info("conversation world: circle: a walk goal made ({})", ue3::runtime::FullName(goal));
    }
    return PutEyesAt(goal, ik::Vec3{at.x, at.y, at.z}) ? goal : nullptr;
}
#endif

// ---- Out of the way where a walk ends (lane CIRC1, research/96 section 6) ---------------------------------------------------------
std::vector<ue3::Object*> SquadPawns();  // (the squad's section, below)

constexpr double kAtPlaceUnits = 50.0;  // a walk that ended this near its place stands at it (ME2's arrivals end about 0.3 m off)
constexpr int kMaxOnward = 3;           // walks on after coming to rest in the way: its place once, then aside

// The people the player must see (the conversation's owner, who speaks and is spoken to now, the plan's speakers: `speakers`, with
// their names) and everyone else standing there (those, the conversation's people, the squad, Shepard's pawn: `others`), each but
// the walker, the player and Shepard (his pawn only as a place taken).
void WayPeople(ue3::Object* walker, ue3::Object* pawn, std::vector<cw::Vec3>& speakers, std::vector<std::string>& names,
    std::vector<cw::Vec3>& others) {
    ue3::Object* const conversation = gC.controller;
    if (conversation == nullptr || !ue3::runtime::IsAlive(conversation)) return;
    ue3::Object* const playerPawn = ConversationPlayer(conversation) != nullptr ? ConversationPlayer(conversation) : pawn;
    std::vector<ue3::Object*> who{gOwner.Read<ue3::Object*>(conversation).value_or(nullptr),
        gSpeakerNow.Read<ue3::Object*>(conversation).value_or(nullptr), gListenerNow.Read<ue3::Object*>(conversation).value_or(nullptr)};
    for (cw::ConversationCircle::Planned const& q : gCircle.circle.plan) {
        if (static_cast<cw::FormationRole>(q.role) != cw::FormationRole::Silent && q.id >= 0 &&
            q.id < static_cast<int>(gCircle.ids.size())) {
            who.push_back(gCircle.ids[static_cast<std::size_t>(q.id)]);
        }
    }
    std::vector<ue3::Object*> seen;
    auto const counts = [&](ue3::Object* a) {
        return a != nullptr && a != walker && a != pawn && a != playerPawn && ue3::runtime::IsAlive(a) &&
               !gActorHiddenRead.ReadBool(a).value_or(false) && std::find(seen.begin(), seen.end(), a) == seen.end();
    };
    for (ue3::Object* const a : who) {
        if (!counts(a)) continue;
        seen.push_back(a);
        if (auto const at = player::Location(a)) {
            speakers.push_back({at->x, at->y, at->z});
            names.push_back(DisplayName(a, pawn));
            others.push_back({at->x, at->y, at->z});
        }
    }
    std::vector<ue3::Object*> rest = Speakers(conversation, playerPawn);
    for (ue3::Object* const m : SquadPawns()) rest.push_back(m);
    for (ue3::Object* const a : rest) {
        if (!counts(a)) continue;
        seen.push_back(a);
        if (auto const at = player::Location(a)) others.push_back({at->x, at->y, at->z});
    }
    if (pawn != nullptr) {
        if (auto const at = player::Location(pawn)) others.push_back({at->x, at->y, at->z});  // his pawn's cylinder stands there
    }
}

// A walk from `from` to `to` meets no wall nor door on the line between (and a body's radius past it); people are passed, they
// step aside (BlockerBetween, the walk guard's line).
bool WayClear(ue3::Object* walker, ue3::Vector const& from, ue3::Vector const& to) {
    double const dx = static_cast<double>(to.x) - from.x, dy = static_cast<double>(to.y) - from.y;
    double const len = std::hypot(dx, dy);
    ue3::Vector const past = len > 0.01
        ? ue3::Vector{static_cast<float>(to.x + dx / len * 35.0), static_cast<float>(to.y + dy / len * 35.0), to.z} : to;
    return BlockerBetween(walker, from, past).name.empty();
}

// Where the walk of `w` ended (`at`), judged: in the player's face or between his drawn eyes and a speaker, it walks on (its place
// again once, when that is not in his face and a line to it is clear, else the nearest place out of the way the floor and walls
// allow). True: the walk is queued again. At its place only the face counts (its lines of sight are the plan's, cw::FormationScore).
bool WalkOnOutOfTheWay(CircleWalker& w, ue3::Object* pawn, ue3::Vector const& at, std::uint64_t now) {
    if (!gDrawnEyes) return false;
    cw::Vec3 const eyes{gDrawnEyes->x, gDrawnEyes->y, at.z};
    std::vector<cw::Vec3> speakers, others;
    std::vector<std::string> names;
    WayPeople(w.actor, pawn, speakers, names, others);
    cw::WaySettings ws;
    ws.eyesClearUnits = gSettings.clearUnits;  // worldMoveClearM
    cw::Vec3 const here{at.x, at.y, at.z};
    cw::Vec3 const place{w.place.x, w.place.y, at.z};
    double const fromPlace = FlatUnits(at, w.place);
    bool const atPlace = fromPlace <= kAtPlaceUnits;
    cw::WayJudgement const j = cw::InTheWay(eyes, here, speakers, ws);
    if (j.why == cw::InWay::No || (atPlace && j.why == cw::InWay::Between)) {
        if (w.onward > 0) {
            log::Info("conversation world: {}: {} is out of the way now ({:.2f} m from your eyes, {:.2f} m from its place)", w.kind,
                w.name, FlatUnits(at, ue3::Vector{static_cast<float>(eyes.x), static_cast<float>(eyes.y), at.z}) / 100.0,
                fromPlace / 100.0);
        }
        return false;
    }
    ++gCircle.inWay;
    std::string const what = j.why == cw::InWay::NearEyes
        ? std::format("{:.2f} m from your eyes", j.units / 100.0)
        : std::format("between you and {} ({:.2f} m from the line to it)", j.speaker >= 0 && j.speaker < static_cast<int>(names.size())
                ? names[static_cast<std::size_t>(j.speaker)] : std::string("a speaker"), j.units / 100.0);
    if (!ClearOfWayWanted()) {
        // The A/B's off side (as before this lane): judged and counted, the walker left where the AI stopped.
        ++gCircle.leftInWay;
        log::Info("conversation world: {}: {} came to rest {:.2f} m from its place, {}: it stays there (worldCircleClear off)", w.kind,
            w.name, fromPlace / 100.0, what);
        return false;
    }
    if (w.onward >= kMaxOnward) {
        ++gCircle.leftInWay;
        log::Info("conversation world: {}: {} came to rest {} after walking on {} times: it stays there", w.kind, w.name, what, w.onward);
        return false;
    }
    ue3::Vector target{};
    bool toPlace = false;
    ue3::Vector const placeHere{w.place.x, w.place.y, at.z};
    if (w.onward == 0 && !atPlace && cw::InTheWay(eyes, place, {}, ws, ws.marginUnits).why == cw::InWay::No &&
        FloorUnder(pawn, w.actor, placeHere) && WayClear(w.actor, at, placeHere)) {
        target = placeHere;
        toPlace = true;
    } else {
        int traced = 0;
        bool found = false;
        for (cw::Vec3 const& c : cw::AsideCandidates(eyes, here, place, speakers, others, ws)) {
            if (++traced > 16) break;  // (two traces each, on the game thread)
            ue3::Vector const p{static_cast<float>(c.x), static_cast<float>(c.y), at.z};
            if (FloorUnder(pawn, w.actor, p) && WayClear(w.actor, at, p)) {
                target = p;
                found = true;
                break;
            }
        }
        if (!found) {
            ++gCircle.leftInWay;
            log::Info("conversation world: {}: {} came to rest {}: nowhere near is out of the way that the floor and walls allow, it "
                      "stays there", w.kind, w.name, what);
            return false;
        }
    }
    if (!toPlace) {
        // Facing the group from there: the circle's middle, else the first speaker.
        cw::Vec3 const look = gCircle.circle.made ? gCircle.circle.centre : !speakers.empty() ? speakers.front() : eyes;
        w.faceYawDeg = std::atan2(look.y - target.y, look.x - target.x) * (180.0 / 3.14159265358979323846);
    }
    double const walkUnits = FlatUnits(at, target);
    w.to = target;
    w.from = at;
    w.walk.reset();
    w.done = false;
    w.phase = "waiting";
    w.startAtMs = now + 400;  // a beat, then on
    w.via.reset();            // the new leg's way judged again as it sets off
    w.viaTried = false;
    w.viaReached = false;
    ++w.onward;
    w.inWay = cw::Name(j.why);
    ++(toPlace ? gCircle.onToPlace : gCircle.aside);
    // The records' circle: its member where it now goes.
    if (auto const id = std::find(gCircle.ids.begin(), gCircle.ids.end(), w.actor); id != gCircle.ids.end()) {
        for (cw::ConversationCircle::Member& m : gCircle.circle.members) {
            if (m.id == static_cast<int>(id - gCircle.ids.begin())) m.at = {target.x, target.y, target.z};
        }
    }
    log::Info("conversation world: {}: {} came to rest {:.2f} m from its place, {}: it {} ({:.2f} m{})", w.kind, w.name,
        fromPlace / 100.0, what, toPlace ? "walks on to its place" : "steps out of the way", walkUnits / 100.0,
        toPlace ? std::string() : std::format(", {:.2f} m from its place", FlatUnits(target, w.place) / 100.0));
    return true;
}

// A squadmate whose walk to its place in the ring the AI ended at once (no way there: the place behind a closed door, Veetor's at
// Freedom's Progress 13 m off through it; the hangar past the doorway Miranda's line slides open) stays where the conversation found
// it, often right behind the player. With worldSquadFallback (an option for the owner, off by default; lane FIX2, research/96
// section 7) it walks once to its own side of ME1's relaxed formation beside the player instead (cw::SquadFormation, the
// pre-ring rule: 1.7 m out, 0.5 m back, facing the owner), when the floor is there and no wall nor door stands on the way.
// True: the walk is queued again in place.
bool SquadBesideFallback(CircleWalker& w, ue3::Object* pawn, ue3::Vector const& at, double walkedUnits, std::uint64_t now) {
    if (!SquadFallbackWanted() || w.fallback || walkedUnits >= 100.0 || !gDrawnEyes || gC.controller == nullptr) return false;
    std::vector<ue3::Object*> const squad = SquadPawns();
    if (std::find(squad.begin(), squad.end(), w.actor) == squad.end() && !IsSquad(w.actor)) return false;
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    std::vector<ue3::Object*> members;
    std::vector<cw::Vec3> from;
    for (ue3::Object* const m : squad) {
        if (m == nullptr || m == pawn || m == owner || !ue3::runtime::IsAlive(m) || gActorHiddenRead.ReadBool(m).value_or(false)) continue;
        auto const p = player::Location(m);
        if (!p) continue;
        members.push_back(m);
        from.push_back({p->x, p->y, p->z});
    }
    auto const me = std::find(members.begin(), members.end(), w.actor);
    if (me == members.end()) return false;
    cw::Vec3 const player{gDrawnEyes->x, gDrawnEyes->y, at.z};
    auto const ownerAt = owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
    engine::Basis const ahead = engine::ToBasis(engine::UnrealRotation{0, gC.facing.yaw, 0});
    cw::Vec3 const look = ownerAt ? cw::Vec3{ownerAt->x, ownerAt->y, ownerAt->z}
                                  : cw::Vec3{player.x + ahead.forward.x * 300.0, player.y + ahead.forward.y * 300.0, player.z};
    std::vector<cw::FormationSpot> const spots = cw::SquadFormation(player, look, static_cast<int>(members.size()),
        gCircleSettings.sideUnits, gCircleSettings.backUnits, gC.serial);
    std::vector<int> const assigned = cw::AssignSpots(from, spots);
    std::size_t const i = static_cast<std::size_t>(me - members.begin());
    if (i >= assigned.size() || assigned[i] < 0) return false;
    cw::FormationSpot const& spot = spots[static_cast<std::size_t>(assigned[i])];
    ue3::Vector const to{static_cast<float>(spot.at.x), static_cast<float>(spot.at.y), at.z};
    w.fallback = true;  // once, whatever comes of it
    double const away = FlatUnits(at, to);
    if (away < 100.0) return false;  // already about there
    if (!FloorUnder(pawn, w.actor, to) || !WayClear(w.actor, at, to)) {
        log::Info("conversation world: {}: {}'s place beside you has no floor or no clear way: it stays where it stands", w.kind, w.name);
        return false;
    }
    w.kind = "squad";
    w.to = to;
    w.place = to;
    w.from = at;
    w.faceYawDeg = spot.faceYawDeg;
    w.walk.reset();
    w.done = false;
    w.phase = "waiting";
    w.startAtMs = now + 400;
    ++gCircle.besideFallbacks;
    if (auto const id = std::find(gCircle.ids.begin(), gCircle.ids.end(), w.actor); id != gCircle.ids.end()) {
        for (cw::ConversationCircle::Member& m : gCircle.circle.members) {
            if (m.id == static_cast<int>(id - gCircle.ids.begin())) m.at = {to.x, to.y, to.z};
        }
    }
    log::Info("conversation world: squad: {}'s walk into the ring was refused by the AI at once: it walks {:.1f} m to its side beside you "
              "instead (worldSquadFallback; facing {:.0f} deg)", w.name, away / 100.0, spot.faceYawDeg);
    return true;
}

void StepWalkers(ue3::Object* pawn, std::uint64_t now) {
    for (CircleWalker& w : gCircle.walkers) {
        if (w.done) continue;
        if (!ue3::runtime::IsAlive(w.actor) || gActorHiddenRead.ReadBool(w.actor).value_or(false)) {
            if (w.walk) ai_walk::End(*w.walk, "gone or hidden");
            w.done = true;
            w.phase = "stalled";
            continue;
        }
        // A walker that falls (shot dead mid-scene) ends its walk where it lies: Wilson in Miranda's first meeting (the owner's report
        // of 2026-12-06) was shot 5 s into his circle walk and the AI's walk slid his body 2.1 m along the floor to his place. Its head
        // below the seated height (CanCircleWalk's 62 units) and under 20 units above its place: lying or on the way down, never seated.
        if (auto const at = player::Location(w.actor); at) {
            constexpr double kFallenHeadUnits = 20.0;
            if (auto const head = HeadPoseOf(w.actor); head && head->at.z - at->z < kFallenHeadUnits) {
                if (w.walk) ai_walk::End(*w.walk, "fell");
                w.done = true;
                w.phase = "fell";
                ++gCircle.fell;
                log::Info("conversation world: {}: {} fell {:.2f} m from its place (its head {:.2f} m above its place): the walk ends where "
                          "it lies", w.kind, w.name, FlatUnits(*at, w.to) / 100.0, (head->at.z - at->z) / 100.0);
                continue;
            }
        }
        if (!w.walk) {
            if (now < w.startAtMs) continue;
            if (gCircleInWayTest && w.onward == 0 && gDrawnEyes && gC.controller != nullptr) {
                // The broken run (`mevr convo circle inway on`): the first leg aimed 45% of the way from the player's eyes to the
                // owner, as a walk the AI ends on the line would; the guard must walk it on (with worldCircleClear off the audit's
                // speaker-hidden or in-a-line must catch it).
                ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr);
                if (auto const ownerAt = owner != nullptr && owner != w.actor && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt) {
                    // (`inway face`: 35 units along that line from the eyes, in the player's face: the audit's too-close.)
                    double const apart = std::hypot(ownerAt->x - gDrawnEyes->x, ownerAt->y - gDrawnEyes->y);
                    double const share = gCircleInWayFace ? (apart > 1.0 ? std::min(0.45, 35.0 / apart) : 0.0) : 0.45;
                    w.to = {static_cast<float>(gDrawnEyes->x + share * (ownerAt->x - gDrawnEyes->x)),
                        static_cast<float>(gDrawnEyes->y + share * (ownerAt->y - gDrawnEyes->y)), w.to.z};
                    log::Info("conversation world: {}: the broken run: {}'s walk aimed {}, not at its place", w.kind, w.name,
                        gCircleInWayFace ? "into your face on the line to the owner" : "between you and the owner");
                }
            }
            // The way there keeps the player's clearance too (worldCircleClear): a leg past his eyes goes by a point beside them.
            if (!w.viaTried && gDrawnEyes && ClearOfWayWanted()) {
                w.viaTried = true;
                if (auto const from = player::Location(w.actor)) {
                    cw::WaySettings ws;
                    ws.eyesClearUnits = gSettings.clearUnits;  // worldMoveClearM
                    cw::Vec3 const eyes{gDrawnEyes->x, gDrawnEyes->y, from->z};
                    if (auto const d = cw::DetourAroundEyes(eyes, {from->x, from->y, from->z}, {w.to.x, w.to.y, from->z}, ws)) {
                        ue3::Vector const p{static_cast<float>(d->x), static_cast<float>(d->y), from->z};
                        bool const ok = FloorUnder(pawn, w.actor, p) && WayClear(w.actor, *from, p) && WayClear(w.actor, p, w.to);
                        if (ok) {
                            w.via = p;
                            ++gCircle.detours;
                        }
                        log::Info("conversation world: {}: {}'s walk ({:.1f} m) would pass within {:.2f} m of your eyes: {}", w.kind,
                            w.name, FlatUnits(*from, w.to) / 100.0, (ws.eyesClearUnits + ws.marginUnits) / 100.0,
                            ok ? std::format("it goes by a point beside you first ({:.2f} m from your eyes)",
                                     FlatUnits(p, ue3::Vector{static_cast<float>(eyes.x), static_cast<float>(eyes.y), p.z}) / 100.0)
                               : std::string("no floor or way round there, it walks straight"));
                    }
                }
            }
            ue3::Vector const legTo = w.via && !w.viaReached ? *w.via : w.to;
            std::string why;
#if defined(MEVR_GAME_LE2)
            ue3::Object* const goal = WalkGoal(static_cast<std::size_t>(&w - gCircle.walkers.data()), legTo);  // one per walker
            w.walk = goal != nullptr ? ai_walk::StartToGoal(w.actor, legTo, goal, why) : ai_walk::Start(w.actor, legTo, why);
#else
            w.walk = ai_walk::Start(w.actor, legTo, why);
#endif
            if (!w.walk) {
                w.done = true;
                w.phase = "refused";
                ++gCircle.refused;
                log::Info("conversation world: {}: {}'s walk refused ({}): it takes part where it stands", w.kind, w.name, why);
                continue;
            }
            w.phase = "walking";
            continue;
        }
        ai_walk::Phase const phase = ai_walk::Step(*w.walk);
        if (phase == ai_walk::Phase::Walking) continue;
        if (w.via && !w.viaReached) {
            // The point beside the player reached (or the AI's stop near it): on to its place.
            auto const here = player::Location(w.actor);
            if (phase == ai_walk::Phase::Arrived || (here && FlatUnits(*here, *w.via) <= 120.0)) {
                ai_walk::End(*w.walk, "by the point beside the player");
                w.walk.reset();
                w.viaReached = true;
                w.phase = "waiting";
                w.startAtMs = now;
                continue;
            }
        }
        auto const at = player::Location(w.actor);
        double const left = at ? FlatUnits(*at, w.to) : 0.0;
        // A walk the AI ended near its place after walking most of the way counts as arrived (it turns to the circle): ME2's
        // MoveToGoal gave Prazza's walk-up up 1.4 m short after 3.9 m (lane FPC6, Tali's reintroduction started without its
        // cutscene), and a speaker left facing where it walked looked unfinished.
        constexpr double kNearUnits = 160.0;
        double const walkedUnits = at ? FlatUnits(*at, w.from) : 0.0;
        bool const closeEnough = phase != ai_walk::Phase::Arrived && left <= kNearUnits && walkedUnits >= 100.0 && walkedUnits >= left;
        ai_walk::End(*w.walk, phase == ai_walk::Phase::Arrived ? "arrived" : closeEnough ? "near its place" : "stalled");
        w.done = true;
        if (closeEnough) {
            w.phase = "arrived";
            ++gCircle.arrived;
            FaceToward(w.actor, w.faceYawDeg);
            log::Info("conversation world: {}: {}'s walk ended {:.2f} m from its place after {:.2f} m (the AI's own stop): near "
                      "enough, it turns to {:.0f} deg", w.kind, w.name, left / 100.0, walkedUnits / 100.0, w.faceYawDeg);
        } else if (phase == ai_walk::Phase::Arrived) {
            w.phase = "arrived";
            ++gCircle.arrived;
            FaceToward(w.actor, w.faceYawDeg);
            log::Info("conversation world: {}: {} arrived {:.2f} m from its place and turns to {:.0f} deg", w.kind, w.name, left / 100.0,
                w.faceYawDeg);
        } else {
            w.phase = "stalled";
            ++gCircle.stalled;
            log::Info("conversation world: {}: {}'s walk stalled {:.2f} m from its place: it stays where it stands", w.kind, w.name,
                left / 100.0);
        }
        if (at) NoteMovedByUs(w.actor, *at);
        if (at && WalkOnOutOfTheWay(w, pawn, *at, now)) {
            w.phase = "waiting";  // in the way: it walks on (lane CIRC1)
        } else if (at && std::string_view(w.phase) == "stalled" && SquadBesideFallback(w, pawn, *at, walkedUnits, now)) {
            --gCircle.stalled;  // (counted as a fallback instead)
        }
    }
}

// ---- The squad --------------------------------------------------------------------------------------------------------------------
// On foot (mode 0): where each squadmate stands.
void CircleNoteFoot() {
    std::vector<squad_weapons::MemberView> const members = squad_weapons::Members();
    if (members.empty()) return;  // (the roster not read yet this level: the last one stands)
    gFootSquad.clear();
    for (squad_weapons::MemberView const& m : members) {
        if (m.pawn == nullptr || !ue3::runtime::IsAlive(m.pawn)) continue;
        auto const at = player::Location(m.pawn);
        auto const rot = player::Rotation(m.pawn);
        if (at && rot) gFootSquad.push_back({m.pawn, *at, *rot, m.name});
    }
    gFootSquadMs = GetTickCount64();
}

// ME1's PutBackSquad: a squadmate the conversation's start moved more than a metre is put back where it stood on foot, if it stood
// with the player (within 10 m of Shepard, 2 m of his height, on a floor). Not after a Cut (the player is at the mark).
// The director's placement is kept (the owner, 2026-12-06, Miranda's first meeting: "If game needs to put him at his place at
// the door, then he most certainly should stay there"): a squadmate who is one of the conversation's people (`scene`: it has a part
// in it, as Wilson opening the door Miranda shoots him at) and not the party's (PartyTag: a scene's person the game lends to the
// squad) stays where the start put it, and the circle and the squad's formation leave it there (gCircle.directorPlaced). The party's
// squadmates are put back as before: kept at the stage's marks too, Miranda's first meeting and Tali's introduction regressed in
// every play (Jacob in a line, a speaker hidden, Jacob and Miranda vanishing 6-8 m off; scene-check 2026-12-06). ME1's rule skips a
// squadmate the scene's matinee moves for the same reason (TrackMovedLately here, above).
// The party's squadmates by their tags: research/115's rule over the pose census (a hench_ tag that speaks or has a track in 15
// maps or more; tools/scene-composition.py party_tags, run 2026-12-06 over each game's files). Any other squadmate is one of a
// scene's people the game lends to the squad for a mission (ME2's Wilson on Lazarus, Liara on Illium's Shadow Broker mission).
// The scene ledger reads the same rule from the data (tools/scene-ledger.py: such a tag is a person of its scene).
#if defined(MEVR_GAME_LE3)
constexpr std::string_view kPartyTags[] = {"hench_ashley", "hench_edi", "hench_garrus", "hench_kaidan", "hench_liara",
                                           "hench_marine", "hench_prothean", "hench_tali"};
#else
constexpr std::string_view kPartyTags[] = {"hench_assassin", "hench_convict", "hench_garrus", "hench_geth", "hench_grunt",
                                           "hench_leading", "hench_mystic", "hench_professor", "hench_tali", "hench_thief",
                                           "hench_veteran", "hench_vixen"};
#endif
ue3::FieldRef gSquadTagField{"Engine.Actor", "Tag", ue3::kEveryGame};

std::string LowerTag(ue3::Object* actor) {
    auto const tag = actor != nullptr ? gSquadTagField.Read<ue3::Name>(actor) : std::nullopt;
    if (!tag) return {};
    std::string text = ue3::runtime::Get().ToString(*tag);
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

// A tag the game's party has, or one not read (then the squadmate is the party's: the put back stays as it was).
bool PartyTag(std::string const& tag) {
    return tag.empty() || std::find(std::begin(kPartyTags), std::end(kPartyTags), tag) != std::end(kPartyTags);
}

void PutBackSquad(ue3::Object* pawn, ue3::Object* owner, std::vector<ue3::Object*> const& scene) {
    if (gC.opening == cw::Opening::Cut || gFootSquadMs == 0 || gC.startMs < gFootSquadMs || gC.startMs - gFootSquadMs > 5000) return;
    for (FootSquadmate const& m : gFootSquad) {
        if (m.pawn == pawn || m.pawn == owner || !ue3::runtime::IsAlive(m.pawn) || gActorHiddenRead.ReadBool(m.pawn).value_or(false) ||
            TrackMovedLately(m.pawn, 300)) {
            continue;
        }
        auto const now = player::Location(m.pawn);
        if (!now || Distance(*now, m.at) < 100.0) continue;
        double const fromShepard = FlatUnits(m.at, gFoot.pawn);
        double const below = std::abs(static_cast<double>(m.at.z) - gFoot.pawn.z);
        if (fromShepard > 1000.0 || below > 200.0 || !FloorUnder(pawn, m.pawn, m.at)) {
            log::Info("conversation world: squad: the conversation's start moved {} {:.1f} m; it was not with the player ({:.1f} m from "
                      "Shepard, {:.1f} m above or below): left where the start put it", DisplayName(m.pawn, pawn),
                Distance(*now, m.at) / 100.0, fromShepard / 100.0, below / 100.0);
            continue;
        }
        std::string const tag = LowerTag(m.pawn);
        if (std::find(scene.begin(), scene.end(), m.pawn) != scene.end() && !PartyTag(tag)) {
            gCircle.directorPlaced.push_back(m.pawn);
            gCircle.out.push_back(CircleId(m.pawn));
            ++gCircle.squadKept;
            log::Info("conversation world: squad: the conversation's start put {} (tag {}) at its mark {:.1f} m from where it stood "
                      "with the player: one of the scene's people lent to the squad, not the party's, the director's placement is "
                      "kept (not put back, not walked into the circle)", DisplayName(m.pawn, pawn), tag, Distance(*now, m.at) / 100.0);
            continue;
        }
        bool const put = PutPersonAt(m.pawn, m.at, YawDeg(m.rotation));
        if (put) ++gCircle.squadPutBack;
        log::Info("conversation world: squad: the conversation's start moved {} {:.1f} m: {}", DisplayName(m.pawn, pawn),
            Distance(*now, m.at) / 100.0, put ? "put back where it stood with the player" : "it could not be put back");
    }
}

// The squad as the roster has it, else as it stood with the player on foot (ME2's roster is empty in a conversation).
std::vector<ue3::Object*> SquadPawns() {
    std::vector<ue3::Object*> squad;
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) squad.push_back(m.pawn);
    if (squad.empty()) {
        for (FootSquadmate const& m : gFootSquad) squad.push_back(m.pawn);
    }
    return squad;
}

// ---- Squadmates walk while talking, and catch up out of sight (worldSquadTalkWalk, the owner's ask of 2026-12-06) -----------------
// (SequelContinuity.inc's view cone, defined after this file)
std::optional<bool> OutOfSight(ue3::Object* actor, ue3::Vector const& place);
std::optional<bool> AnySeen(std::initializer_list<ik::Vec3> points);

// A squadmate of the party: in the squad and not one the scene lends it (Wilson on Lazarus: its place is the director's).
bool PartySquadmate(ue3::Object* actor) {
    if (actor == nullptr) return false;
    if (std::find(gCircle.directorPlaced.begin(), gCircle.directorPlaced.end(), actor) != gCircle.directorPlaced.end()) return false;
    std::vector<ue3::Object*> const squad = SquadPawns();
    bool const inSquad = IsSquad(actor) || std::find(squad.begin(), squad.end(), actor) != squad.end();
    return inSquad && PartyTag(LowerTag(actor));
}

// Whether the player sees this person now: within the drawn view's cone and a line of sight from the eyes. Without a view: seen
// (the catch-up never puts anyone it cannot prove unseen).
bool SeenNow(ue3::Object* pawn, ue3::Object* actor, ue3::Vector const& at) {
    std::optional<bool> const out = OutOfSight(actor, at);
    if (!out || !gDrawnEyes) return true;
    if (*out) return false;
    ue3::Vector const eyes{static_cast<float>(gDrawnEyes->x), static_cast<float>(gDrawnEyes->y), static_cast<float>(gDrawnEyes->z)};
    return InSight(pawn, eyes, at);
}

// The catch-up's place for `actor`, out of the player's sight near him (cw::CatchUpCandidates' first with floor under it, unseen,
// in the same room as the player and a clear way on to `toward`), or none.
std::optional<ue3::Vector> CatchUpPlace(ue3::Object* pawn, ue3::Object* actor, ue3::Vector const& toward) {
    if (!gDrawnEyes) return std::nullopt;
    auto const feet = player::Location(actor);
    float const z = feet ? feet->z : gC.pin.z;
    cw::Vec3 const eyes{gDrawnEyes->x, gDrawnEyes->y, z};
    double const facingDeg = static_cast<double>(gC.facing.yaw) * (360.0 / 65536.0);
    ue3::Vector const eyesAt{static_cast<float>(gDrawnEyes->x), static_cast<float>(gDrawnEyes->y), static_cast<float>(gDrawnEyes->z)};
    for (cw::Vec3 const& c : cw::CatchUpCandidates(eyes, facingDeg, {toward.x, toward.y, z}, gCircleSettings.reach)) {
        // (the player's own floor height: the candidates take the eyes' place at the walker's feet height, which may be another floor)
        ue3::Vector const p{static_cast<float>(c.x), static_cast<float>(c.y), gC.pin.z};
        if (AnySeen({ik::Vec3{p.x, p.y, p.z}, ik::Vec3{p.x, p.y, p.z + 70.0}}).value_or(true)) continue;
        if (!FloorUnder(pawn, actor, p) || !LineOfSight(pawn, eyesAt, ue3::Vector{p.x, p.y, p.z + 40.0f}) || !WayClear(actor, p, toward)) {
            continue;
        }
        return p;
    }
    return std::nullopt;
}

// Puts `actor` at its catch-up place (facing `toward`) and queues its walk there; true when it was put.
bool CatchUp(ue3::Object* pawn, ue3::Object* actor, std::string const& name, ue3::Vector const& toward, double faceYawDeg,
    std::uint64_t now, ue3::Vector* hiddenOut = nullptr) {
    std::optional<ue3::Vector> const hidden = CatchUpPlace(pawn, actor, toward);
    if (!hidden) {
        log::Info("conversation world: squad: {} is beyond walking range and out of your sight, but no place out of your sight near you "
                  "has floor and a clear way: it stays where it is", name);
        return false;
    }
    double const walkYaw = std::atan2(static_cast<double>(toward.y) - hidden->y, static_cast<double>(toward.x) - hidden->x) *
        (180.0 / 3.14159265358979323846);
    auto const was = player::Location(actor);
    if (!PutPersonAt(actor, *hidden, walkYaw)) return false;
    ++gCircle.caughtUp;
    if (hiddenOut != nullptr) *hiddenOut = *hidden;
    log::Info("conversation world: squad: {} was {:.1f} m away, beyond walking range and out of your sight: put out of your sight "
              "{:.1f} m from you (worldSquadTalkWalk), it walks in from there", name, was ? FlatUnits(*was, *hidden) / 100.0 : 0.0,
        gCircleSettings.reach.catchUpUnits / 100.0);
    QueueWalk(actor, name, "catchup", toward, faceYawDeg, now);
    return true;
}

// ME1's authored formations' rule (cw::AuthoredFormation, research/69 item 48): the conversation's people and the squad, and the
// people within 12 m of the owner, where they stand and face now. worldAuthored = keep: the scene keeps its places.
void JudgeSequelAuthored(ue3::Object* pawn, std::vector<ue3::Object*> const& everyone, ue3::Object* owner, ue3::Object* speaker,
    ue3::Vector const& ownerAt, cw::Vec3 const& eyes) {
    std::vector<cw::AuthoredPerson> people;
    std::vector<ue3::Object*> who;
    std::vector<ue3::Object*> const squad = SquadPawns();
    auto const add = [&](ue3::Object* a, bool ofScene) {
        if (a == nullptr || a == pawn || !ue3::runtime::IsAlive(a) || gActorHiddenRead.ReadBool(a).value_or(false) ||
            std::find(who.begin(), who.end(), a) != who.end()) {
            return;
        }
        auto const at = player::Location(a);
        auto const rot = player::Rotation(a);
        if (!at || !rot) return;
        bool const isSquad = std::find(squad.begin(), squad.end(), a) != squad.end() || IsSquad(a);
        auto const head = HeadPoseOf(a);
        bool const seated = head && head->at.z - at->z < 62.0;
        people.push_back({{at->x, at->y, at->z}, YawDeg(*rot), isSquad, a == owner || a == speaker, ofScene, seated, a == owner});
        who.push_back(a);
    };
    for (ue3::Object* const a : everyone) add(a, true);
    for (ue3::Object* const o : NearPawns(player::Controller(), V(ownerAt), 1200.0, 24)) add(o, false);
    cw::AuthoredFormationResult const r = cw::AuthoredFormation(people, &eyes);
    if (!r.authored) return;
    gCircle.authoredKind = r.kind;
    if (r.focus >= 0) gCircle.authoredKind += " facing " + DisplayName(who[static_cast<std::size_t>(r.focus)], pawn);
    gCircle.authoredWho.clear();
    for (int const m : r.members) {
        gCircle.authoredWho += (gCircle.authoredWho.empty() ? "" : ", ") + DisplayName(who[static_cast<std::size_t>(m)], pawn);
    }
    if (r.facingYou) {
        // Its people keep their places, facing the player; everyone else forms as usual (ME1's).
        if (gCircleSettings.authoredKeep) {
            for (int const m : r.members) {
                gCircle.facingYou.push_back(who[static_cast<std::size_t>(m)]);
                gCircle.out.push_back(CircleId(who[static_cast<std::size_t>(m)]));
            }
        }
        log::Info("conversation world: authored formation: {} ({}){}", gCircle.authoredKind, gCircle.authoredWho,
            gCircleSettings.authoredKeep ? ": they keep their places, facing you; the rest forms as usual" : ": named only (worldAuthored = log)");
        return;
    }
    gCircle.authoredKept = gCircleSettings.authoredKeep;
    log::Info("conversation world: authored formation: {} ({}){}", gCircle.authoredKind, gCircle.authoredWho,
        !gCircle.authoredKept ? ": named only (worldAuthored = log); the clusters form as usual"
        : AuthoredHoldWanted() ? ": the scene's places are kept, nobody is moved into a circle nor the squad's formation (worldAuthored = keep)"
                               : ": kept for this tick only (worldAuthoredHold off, the A/B: the circle forms on the next tick)");
}

// ME1's clusters (cw::PlanFormation, research/69 item 48): who speaks how much in what is still ahead, the silent behind them.
cw::ConversationCircle SequelClusters(ue3::Object* pawn, ue3::Object* conversation, ue3::Object* playerPawn,
    std::vector<ue3::Object*> const& everyone, ue3::Object* anchor, cw::Vec3 const& player, cw::Vec3 const& anchorPlace) {
    cw::CircleSettings const& cs = gCircleSettings.s;
    if (!gCircle.graphRead) {
        gCircle.graphRead = true;
        gCircle.graph = ReadDialogGraph(ConversationData(conversation));
    }
    int const entry = gEntryNow.Read<std::int32_t>(conversation).value_or(-1);
    std::vector<std::pair<ue3::Object*, int>> lines;
    for (auto const& [index, count] : cw::LinesAhead(gCircle.graph, entry, 40)) {
        if (ue3::Object* const a = PersonOfIndex(conversation, playerPawn, index)) lines.push_back({a, count});
    }
    auto const linesOf = [&](ue3::Object* a) {
        int n = 0;
        for (auto const& [who, count] : lines) {
            if (who == a) n += count;
        }
        return n;
    };
    std::vector<ue3::Object*> const squad = SquadPawns();
    std::vector<cw::FormationPerson> people;
    ue3::Object* primary = nullptr;
    int primaryLines = 0;
    for (ue3::Object* const p : everyone) {
        if (p == nullptr || p == anchor || p == pawn || p == playerPawn || !ue3::runtime::IsAlive(p) ||
            gActorHiddenRead.ReadBool(p).value_or(false)) {
            continue;
        }
        auto const at = player::Location(p);
        if (!at || std::hypot(at->x - player.x, at->y - player.y) > cs.maxWalkUnits) continue;
        int const n = linesOf(p);
        bool const isSquad = std::find(squad.begin(), squad.end(), p) != squad.end() || IsSquad(p);
        if (n == 0 && !isSquad && std::hypot(at->x - player.x, at->y - player.y) > cs.silentNearUnits &&
            std::hypot(at->x - anchorPlace.x, at->y - anchorPlace.y) > cs.silentNearUnits) {
            continue;  // a silent one far from the player and the owner: no part of the group
        }
        std::string why;
        bool const facing = std::find(gCircle.facingYou.begin(), gCircle.facingYou.end(), p) != gCircle.facingYou.end() ||
            std::find(gCircle.directorPlaced.begin(), gCircle.directorPlaced.end(), p) != gCircle.directorPlaced.end();
        people.push_back({CircleId(p), {at->x, at->y, at->z}, n == 0 ? cw::FormationRole::Silent : cw::FormationRole::Speaker, n,
            !facing && CanCircleWalk(p, why)});
        if (n > primaryLines) {
            primary = p;
            primaryLines = n;
        }
    }
    for (cw::FormationPerson& q : people) {
        if (primary != nullptr && q.id == CircleId(primary)) q.role = cw::FormationRole::Primary;
    }
    cw::ConversationCircle c = cw::PlanFormation(player, anchorPlace, people, cs);
    std::string plan;
    for (cw::ConversationCircle::Planned const& q : c.plan) {
        ue3::Object* const who = q.id >= 0 && q.id < static_cast<int>(gCircle.ids.size()) ? gCircle.ids[static_cast<std::size_t>(q.id)] : nullptr;
        plan += std::format("{}{} ({}, {} line{}, place {})", plan.empty() ? "" : "; ", DisplayName(who, pawn),
            cw::Name(static_cast<cw::FormationRole>(q.role)), linesOf(who), linesOf(who) == 1 ? "" : "s", q.place);
    }
    log::Info("conversation world: circle: the clusters: {} round you and {} ({} lines ahead), score {:.1f}: {}", c.shape,
        DisplayName(anchor, pawn), linesOf(anchor), c.score, plan.empty() ? std::string("nobody else") : plan);
    return c;
}

// The records' `authored` (ME1's): what the authored formations' rule found, else null.
std::string CircleAuthoredJson() {
    if (gCircle.serial != gC.serial || gCircle.authoredKind.empty()) return "null";
    return std::format("{{\"kind\": \"{}\", \"members\": \"{}\", \"kept\": {}}}", JsonText(gCircle.authoredKind),
        JsonText(gCircle.authoredWho), gCircle.authoredKept ? "true" : "false");
}

// The circle round the player's place toward the one the player talks to (the owner), who stays where it is: its first member.
// With ME1's formation (research/69 item 46) the ring goes through the player and the owner, with a place for everyone of the
// conversation and the squad. False: the owner's place not read.
bool FormSequelCircle(ue3::Object* pawn, ue3::Object* conversation, cw::Vec3 const& player, std::uint64_t now) {
    cw::CircleSettings const& cs = gCircleSettings.s;
    ue3::Object* const playerPawn = ConversationPlayer(conversation) != nullptr ? ConversationPlayer(conversation) : pawn;
    ue3::Object* const speaker = gSpeakerNow.Read<ue3::Object*>(conversation).value_or(nullptr);
    ue3::Object* const listener = gListenerNow.Read<ue3::Object*>(conversation).value_or(nullptr);
    std::vector<ue3::Object*> const people = Speakers(conversation, playerPawn);
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(conversation).value_or(nullptr);
    ue3::Object* const anchor = owner != nullptr && owner != playerPawn && owner != pawn && ue3::runtime::IsAlive(owner) ? owner
        : speaker != playerPawn && speaker != pawn ? speaker : listener;
    auto anchorAt = anchor != nullptr && ue3::runtime::IsAlive(anchor) ? player::Location(anchor) : std::nullopt;
    if (!anchorAt) return false;
    // worldSquadOwnerClear (off; runs turn it on): a squadmate the conversation is with that the game left inside the player's
    // clearance (twrmwa_hideout_returnobj's transition: Zaeed 0.3 m and Garrus 0.4 m behind him) steps out of it on its own
    // bearing before the circle forms round it. A squadmate's place is the game's follow or teleport, not the scene's mark, so
    // ME1's rule that the owner stays is kept for everyone else. Its walk's kind is "clear", not the circle's.
    if (SquadOwnerClearWanted() && anchor != pawn && anchor != playerPawn &&
        (IsSquad(anchor) || [&] { auto const s = SquadPawns(); return std::find(s.begin(), s.end(), anchor) != s.end(); }())) {
        cw::Vec3 const eyes = gDrawnEyes ? cw::Vec3{gDrawnEyes->x, gDrawnEyes->y, anchorAt->z} : cw::Vec3{player.x, player.y, anchorAt->z};
        double const facingDeg = static_cast<double>(gC.facing.yaw) * (360.0 / 65536.0);
        if (auto const step = cw::OwnerOutOfClearance(eyes, {anchorAt->x, anchorAt->y, anchorAt->z}, facingDeg, gSettings.clearUnits,
                gCircleSettings.ownerClearToUnits)) {
            ue3::Vector const to{static_cast<float>(step->x), static_cast<float>(step->y), anchorAt->z};
            std::string why;
            bool const floor = FloorUnder(pawn, anchor, to), way = floor && WayClear(anchor, *anchorAt, to);
            bool const walks = way && CanCircleWalk(anchor, why);
            log::Info("conversation world: circle: {} (the squadmate you talk to) stands {:.2f} m from your eyes, inside your {:.2f} m "
                      "(worldSquadOwnerClear): {}", DisplayName(anchor, pawn),
                std::hypot(anchorAt->x - eyes.x, anchorAt->y - eyes.y) / 100.0, gSettings.clearUnits / 100.0,
                walks ? std::format("it steps back to {:.2f} m on its own bearing", gCircleSettings.ownerClearToUnits / 100.0)
                      : !floor ? std::string("no floor there, it stays")
                      : !way   ? std::string("a wall on the way, it stays")
                               : std::format("it can't walk ({}), it stays", why));
            if (walks) {
                double const face = std::atan2(eyes.y - to.y, eyes.x - to.x) * (180.0 / 3.14159265358979323846);
                QueueWalk(anchor, DisplayName(anchor, pawn), "clear", to, face, now);
                ++gCircle.ownerCleared;
                anchorAt = to;  // the circle forms round where it will stand
            }
        }
    }
    // worldSquadTalkWalk (off; the owner's ask of 2026-12-06: Jacob on Lazarus talked from 8.4 m): a squadmate of the party the
    // conversation is with, farther than worldSquadTalkWalkFarM, walks to worldSquadTalkWalkToM from the eyes on its own bearing
    // while its lines play; beyond walking range and out of the player's sight it is put out of sight near him first and walks in
    // beside him. The circle forms round where it will stand. In sight beyond walking range it stays (ME1's rule).
    if (SquadTalkWalkWanted() && anchor != pawn && anchor != playerPawn && WalkerOf(anchor) == nullptr && PartySquadmate(anchor) &&
        gDrawnEyes) {
        cw::SquadReachSettings const& rs = gCircleSettings.reach;
        cw::Vec3 const eyes{gDrawnEyes->x, gDrawnEyes->y, anchorAt->z};
        cw::Vec3 const ownerAt{anchorAt->x, anchorAt->y, anchorAt->z};
        double const away = std::hypot(ownerAt.x - eyes.x, ownerAt.y - eyes.y);
        std::string const name = DisplayName(anchor, pawn);
        std::string why;
        if (away > rs.farUnits && !CanCircleWalk(anchor, why)) {
            log::Info("conversation world: circle: {} (the squadmate you talk to) is {:.1f} m away but can't walk ({}): it talks from there",
                name, away / 100.0, why);
        } else if (away > rs.farUnits) {
            bool const seen = SeenNow(pawn, anchor, *anchorAt);
            cw::SquadReach const reach = cw::DecideSquadReach(away, seen, rs);
            if (reach == cw::SquadReach::Walks) {
                bool const halfway = gC.opening == cw::Opening::WalkIn;  // the marker asks the player to walk there too: they meet
                if (auto const place = cw::TalkWalkPlace(eyes, ownerAt, rs, halfway)) {
                    ue3::Vector const to{static_cast<float>(place->x), static_cast<float>(place->y), anchorAt->z};
                    bool const ok = FloorUnder(pawn, anchor, to) && WayClear(anchor, *anchorAt, to);
                    log::Info("conversation world: circle: {} (the squadmate you talk to) is {:.1f} m away (worldSquadTalkWalk): {}", name,
                        away / 100.0, ok ? std::format("it walks to {:.1f} m from you while it talks{}",
                                               std::hypot(place->x - eyes.x, place->y - eyes.y) / 100.0,
                                               halfway ? " (a walk-in: it meets you halfway)" : "")
                                         : std::string("no floor or a wall on the way, it talks from there"));
                    if (ok) {
                        double const face = std::atan2(eyes.y - to.y, eyes.x - to.x) * (180.0 / 3.14159265358979323846);
                        QueueWalk(anchor, name, "talkwalk", to, face, now);
                        ++gCircle.talkWalked;
                        anchorAt = to;
                    }
                }
            } else if (reach == cw::SquadReach::CatchesUp) {
                double const facingDeg = static_cast<double>(gC.facing.yaw) * (360.0 / 65536.0);
                // Where it will walk to: beside the player on the side of its hidden place (the candidates' first side is the one
                // nearest its own bearing).
                cw::Vec3 const guess = cw::CatchUpJoinPlace(eyes, facingDeg, ownerAt, rs);
                ue3::Vector hidden{};
                ue3::Vector to{static_cast<float>(guess.x), static_cast<float>(guess.y), gC.pin.z};
                if (CatchUp(pawn, anchor, name, to, 0.0, now, &hidden)) {
                    cw::Vec3 const join = cw::CatchUpJoinPlace(eyes, facingDeg, {hidden.x, hidden.y, hidden.z}, rs);
                    to = {static_cast<float>(join.x), static_cast<float>(join.y), hidden.z};
                    if (CircleWalker* const w = WalkerOf(anchor)) {
                        w->to = w->place = to;
                        w->faceYawDeg = std::atan2(eyes.y - to.y, eyes.x - to.x) * (180.0 / 3.14159265358979323846);
                        w->from = hidden;
                    }
                    anchorAt = to;
                }
            } else {
                ++gCircle.reachStayed;
                log::Info("conversation world: circle: {} (the squadmate you talk to) is {:.1f} m away, beyond walking range and in your "
                          "sight: it talks from there (nobody vanishes in view)", name, away / 100.0);
            }
        }
    }
    int count = 1;  // the player's place
    std::vector<cw::Vec3> others;  // where the rest stand: the formation's centre on their side
    std::vector<ue3::Object*> everyone = people;
    if (cs.formation) {
        // The squad too, people of the conversation or not (ME1's SquadOnlyShown): the owner's "everyone".
        for (ue3::Object* const m : SquadPawns()) {
            if (m != nullptr && m != pawn && m != playerPawn && std::find(everyone.begin(), everyone.end(), m) == everyone.end()) {
                everyone.push_back(m);
            }
        }
    }
    for (ue3::Object* const p : everyone) {
        if (p != nullptr && ue3::runtime::IsAlive(p) && !gActorHiddenRead.ReadBool(p).value_or(false)) {
            auto const at = player::Location(p);
            // (ME1's: one farther than a walk stays out of the formation, no place kept for it)
            if (cs.formation && p != anchor && (!at || std::hypot(at->x - player.x, at->y - player.y) > cs.maxWalkUnits)) continue;
            ++count;
            if (p != anchor && p != pawn && at) others.push_back({at->x, at->y, at->z});
        }
    }
    // ME1's formation (research/69 item 46): the ring through the player and the owner, where everyone sees everyone.
    cw::Vec3 const anchorPlace{anchorAt->x, anchorAt->y, anchorAt->z};
    if (!gCircle.authoredJudged) {
        gCircle.authoredJudged = true;
        JudgeSequelAuthored(pawn, everyone, anchor, speaker, *anchorAt, player);
        if (gCircle.authoredKept) return false;  // the scene's own arrangement (ME1's worldAuthored = keep)
    }
    if (cs.formation && cs.clusters) {
        gCircle.circle = SequelClusters(pawn, conversation, playerPawn, everyone, anchor, player, anchorPlace);
    } else {
        gCircle.circle = cs.formation ? cw::MakeFormation(player, anchorPlace, others, std::max(2, count), cs)
                                      : cw::MakeCircle(player, anchorPlace, std::max(2, count), cs);
    }
    cw::JoinCircle(gCircle.circle, CircleId(anchor), {anchorAt->x, anchorAt->y, anchorAt->z}, !gCircleOwnerWalksTest, cs);
    ++gCircle.joined;
    log::Info("conversation world: circle: conversation {}: formed round you toward {} ({:.1f} m away, {}) at {:.1f} s: {} places, "
              "{:.1f} m across{}", gC.serial, DisplayName(anchor, pawn), std::hypot(anchorAt->x - player.x, anchorAt->y - player.y) / 100.0,
        gCircleOwnerWalksTest ? "the broken run: it walks too" : "who stays where it is",
        static_cast<double>(now - gC.startMs) / 1000.0, gCircle.circle.people, 2.0 * gCircle.circle.radius / 100.0,
        gCircle.circle.formation ? std::format(" (a formation through you and the owner: {})",
                                       gCircle.circle.shape.empty() ? cw::FormationName(gCircle.circle.people) : gCircle.circle.shape)
                                 : std::string());
    if (gCircleOwnerWalksTest) {
        // The broken run (owner-walked must catch it): the owner, who stays by the rule, walks 2 m to its side instead.
        double const dx = anchorAt->x - player.x, dy = anchorAt->y - player.y, len = std::max(1.0, std::hypot(dx, dy));
        ue3::Vector const to{static_cast<float>(anchorAt->x - dy / len * 200.0), static_cast<float>(anchorAt->y + dx / len * 200.0),
            anchorAt->z};
        double const face = std::atan2(player.y - to.y, player.x - to.x) * (180.0 / 3.14159265358979323846);
        if (FloorUnder(pawn, anchor, to)) {
            QueueWalk(anchor, DisplayName(anchor, pawn), "circle", to, face, now);
            ++gCircle.walked;
        }
    }
    return true;
}

// ME1's GatherSquad: once a conversation, after its opening, each squadmate walks to its own side of a relaxed formation beside the
// player, facing the owner; under a Cut's dip it is put there at once. `stepUp` (worldSquadStepUp, an authored formation kept): only
// the squadmates standing behind the player (cw::SquadStepsUp) walk, never into the ring and never under a dip; the rest stay.
void GatherSquad(ue3::Object* pawn, ue3::Object* conversation, cw::Vec3 const& player, std::uint64_t now, bool stepUp = false) {
    // A second after the opening (ME1's: once the opening is done): a cutscene's tracks just before have let go of the squad.
    if (gCircle.squadDone || !SquadWanted() || now < gC.placedMs + 1000) return;
    gCircle.squadDone = true;
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(conversation).value_or(nullptr);
    auto const ownerAt = owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
    engine::Basis const ahead = engine::ToBasis(engine::UnrealRotation{0, gC.facing.yaw, 0});
    cw::Vec3 const look = ownerAt ? cw::Vec3{ownerAt->x, ownerAt->y, ownerAt->z}
                                  : cw::Vec3{player.x + ahead.forward.x * 300.0, player.y + ahead.forward.y * 300.0, player.z};
    std::vector<ue3::Object*> const squad = SquadPawns();
    std::vector<ue3::Object*> members;
    std::vector<bool> steps;  // stepUp: whether each member walks (all of them take a spot, so each keeps its own side)
    for (ue3::Object* const m : squad) {
        if (m == nullptr || m == pawn || m == owner || !ue3::runtime::IsAlive(m) || gActorHiddenRead.ReadBool(m).value_or(false)) {
            continue;
        }
        if (std::find(gCircle.directorPlaced.begin(), gCircle.directorPlaced.end(), m) != gCircle.directorPlaced.end()) {
            log::Info("conversation world: squad: {} stays at the mark the conversation's start put it at (the director's placement)",
                DisplayName(m, pawn));
            continue;
        }
        bool walks = true;
        if (stepUp) {
            auto const at = player::Location(m);
            if (!at) continue;
            cw::Vec3 const here{at->x, at->y, at->z};
            double const off = cw::OffFocusDeg(player, look, here);
            walks = cw::SquadStepsUp(player, look, here, gCircleSettings.stepUpDeg);
            if (walks) ++gCircle.squadSteppedUp;
            log::Info("conversation world: squad: an authored formation is kept; {} stands {:.0f} deg off the owner's bearing{}",
                DisplayName(m, pawn), off, walks ? std::format(", behind you: it steps up to its side beside you (worldSquadStepUp, past "
                                                               "{:.0f} deg)", gCircleSettings.stepUpDeg)
                                                 : std::string(": it stays where the scene has it"));
        }
        members.push_back(m);
        steps.push_back(walks);
    }
    if (members.empty()) log::Info("conversation world: squad: no squadmate with the player: no formation");
    if (members.empty() || (stepUp && std::find(steps.begin(), steps.end(), true) == steps.end())) return;
    std::vector<cw::FormationSpot> spots = cw::SquadFormation(player, look, static_cast<int>(members.size()), gCircleSettings.sideUnits,
        gCircleSettings.backUnits, gC.serial);
    if (gSquadBehindTest) {
        // The broken run: the places straight behind the player (squad-behind must catch it).
        double const dx = player.x - look.x, dy = player.y - look.y, len = std::max(1.0, std::hypot(dx, dy));
        for (std::size_t i = 0; i < spots.size(); ++i) {
            double const back = 150.0 + 60.0 * static_cast<double>(i);
            spots[i].at = {player.x + dx / len * back, player.y + dy / len * back, player.z};
        }
        log::Info("conversation world: squad: the broken run: the formation's places straight behind the player");
    }
    std::vector<cw::Vec3> from;
    for (ue3::Object* const m : members) {
        auto const at = player::Location(m).value_or(ue3::Vector{});
        from.push_back({at.x, at.y, at.z});
    }
    std::vector<int> assigned = cw::AssignSpots(from, spots);
    // ME1's formation (research/69 item 46): the squad's places are the ring's, each the free one nearest its bearing.
    bool const toRing = !stepUp && gCircleSettings.s.formation && !gSquadBehindTest &&
        (gCircle.circle.made || FormSequelCircle(pawn, conversation, player, now)) && gCircle.circle.formation;
    if (!stepUp && gCircle.authoredKept && AuthoredHoldWanted()) {
        // The judgement in FormSequelCircle found a group the scene arranged: the squad stays as the scene has it (ME1's CircleOn),
        // but for those behind the player with the step-up (worldSquadStepUp).
        if (SquadStepUpWanted()) {
            gCircle.squadDone = false;
            GatherSquad(pawn, conversation, player, now, true);
            return;
        }
        log::Info("conversation world: squad: an authored formation is kept: the squad stays where the scene has it");
        return;
    }
    if (toRing) {
        std::vector<cw::FormationSpot> ring;
        assigned.clear();
        std::vector<int> const free = cw::FreePlaces(gCircle.circle);  // ME1's: the least walking in all (cw::AssignSpots)
        std::vector<cw::FormationSpot> freeSpots;
        for (int const place : free) {
            freeSpots.push_back({cw::PlacePoint(gCircle.circle, place, gCircle.circle.centre.z), 0.0, 0.0});
        }
        std::vector<int> const byWalk = freeSpots.empty() ? std::vector<int>{} : cw::AssignSpots(from, freeSpots);
        for (std::size_t i = 0; i < members.size(); ++i) {
            int const planned = cw::PlannedPlace(gCircle.circle, CircleId(members[i]));  // the clusters' plan (research/69 item 48)
            int const place = planned >= 0 ? planned : i < byWalk.size() && byWalk[i] >= 0 ? free[static_cast<std::size_t>(byWalk[i])] : -1;
            cw::ConversationCircle trial = gCircle.circle;
            cw::CircleSpot const preview = cw::JoinCirclePlace(trial, CircleId(members[i]), from[i], place, gCircleSettings.s);
            if (preview.already || preview.tooFar) {
                assigned.push_back(-1);
                continue;
            }
            cw::CircleSpot const spot = cw::JoinCirclePlace(gCircle.circle, CircleId(members[i]), from[i], place, gCircleSettings.s);
            ++gCircle.joined;
            ring.push_back({spot.at, spot.faceYawDeg, i < spots.size() ? spots[i].delaySeconds : 0.5 + 0.9 * static_cast<double>(i)});
            assigned.push_back(static_cast<int>(ring.size()) - 1);
        }
        spots = ring;
    }
    bool const underDip = !stepUp && gC.opening == cw::Opening::Cut;  // a step-up walks in view, never under a dip
    for (std::size_t i = 0; i < members.size() && i < assigned.size(); ++i) {
        if (stepUp && !steps[i]) continue;  // it keeps the place the scene gave it (its spot only kept the sides apart)
        ue3::Object* const m = members[i];
        std::string const name = DisplayName(m, pawn);
        if (assigned[i] < 0) {
            log::Info("conversation world: squad: {} has no place in the formation (too far, or already in it): it stays where it is", name);
            continue;
        }
        cw::FormationSpot const& spot = spots[static_cast<std::size_t>(assigned[i])];
        auto const at = player::Location(m);
        if (!at) continue;
        double const away = std::hypot(spot.at.x - at->x, spot.at.y - at->y);
        std::string why;
        if (away < 100.0) {
            log::Info("conversation world: squad: {} is already beside you ({:.1f} m from its place in the formation)", name, away / 100.0);
            continue;
        }
        if (away > std::min(1500.0, gCircleSettings.reach.walkMaxUnits) && !stepUp && SquadTalkWalkWanted() && PartySquadmate(m)) {
            // worldSquadTalkWalk: out of the player's sight, it is put out of his sight near him and walks to its place from there; under
            // the opening's dip straight to its place (below). In his sight it stays (nobody vanishes in view).
            ue3::Vector const to{static_cast<float>(spot.at.x), static_cast<float>(spot.at.y), gC.pin.z};
            if (!SeenNow(pawn, m, *at) && CanCircleWalk(m, why)) {
                if (underDip && FloorUnder(pawn, m, to) && PutPersonAt(m, to, spot.faceYawDeg)) {
                    ++gCircle.squadPlaced;
                    ++gCircle.caughtUp;
                    log::Info("conversation world: squad: {} was {:.1f} m away: put at its place beside you under the opening's dip "
                              "(worldSquadTalkWalk)", name, away / 100.0);
                    continue;
                }
                if (!underDip && CatchUp(pawn, m, name, to, spot.faceYawDeg, now)) {
                    ++gCircle.squadWalked;
                    continue;
                }
            } else if (SeenNow(pawn, m, *at)) {
                ++gCircle.reachStayed;
            }
        }
        if (away > 1500.0) {
            ++gCircle.squadStayed;
            log::Info("conversation world: squad: {} is {:.1f} m from its place beside you: too far, it stays where it is", name, away / 100.0);
            continue;
        }
        if (!CanCircleWalk(m, why)) {
            ++gCircle.squadStayed;
            log::Info("conversation world: squad: {} stays where it is ({})", name, why);
            continue;
        }
        ue3::Vector const to{static_cast<float>(spot.at.x), static_cast<float>(spot.at.y), at->z};
        if (!FloorUnder(pawn, m, to)) {
            ++gCircle.squadStayed;
            log::Info("conversation world: squad: no floor at {}'s place beside you: it stays where it is", name);
            continue;
        }
        if (underDip && PutPersonAt(m, to, spot.faceYawDeg)) {
            ++gCircle.squadPlaced;
            log::Info("conversation world: squad: {} is put at its place beside you under the opening's dip ({:.1f} m; facing {:.0f} deg)",
                name, away / 100.0, spot.faceYawDeg);
            continue;
        }
        QueueWalk(m, name, "squad", to, spot.faceYawDeg, now + static_cast<std::uint64_t>(spot.delaySeconds * 1000.0));
        ++gCircle.squadWalked;
        log::Info("conversation world: squad: {} walks {:.1f} m to its place beside you after {:.1f} s (facing {:.0f} deg)", name,
            away / 100.0, spot.delaySeconds, spot.faceYawDeg);
    }
}

// ---- The circle -------------------------------------------------------------------------------------------------------------------
// Each tick of a conversation held in the world, after its opening.
void StepCircle(ue3::Object* controller, ue3::Object* pawn, std::uint64_t now) {
    (void)controller;
    ReadCircleSettings();
    if (!gC.on || !gC.placed || gC.skipped || !gSettings.stay) return;
    if (gCircle.serial != gC.serial) {
        for (CircleWalker& w : gCircle.walkers) {
            if (w.walk && !w.done) ai_walk::End(*w.walk, "another conversation", true);
        }
        gCircle = {};
        gCircle.serial = gC.serial;
    }
    ue3::Object* const conversation = gC.controller;
    if (conversation == nullptr || !ue3::runtime::IsAlive(conversation) || pawn == nullptr) return;
    ue3::Vector const eyes = gDrawnEyes ? ue3::Vector{static_cast<float>(gDrawnEyes->x), static_cast<float>(gDrawnEyes->y), gC.pin.z}
                                        : ue3::Vector{gC.held.x, gC.held.y, gC.pin.z};
    cw::Vec3 const player{eyes.x, eyes.y, eyes.z};  // the player: the drawn eyes (ME1's PlayerEyes), at the feet's height
    if (!gCircle.putBackDone && SquadWanted()) {
        gCircle.putBackDone = true;  // at the opening, before the formation: nothing of the start's places stays drawn
        ue3::Object* const playerPawn = ConversationPlayer(conversation) != nullptr ? ConversationPlayer(conversation) : pawn;
        PutBackSquad(pawn, gOwner.Read<ue3::Object*>(conversation).value_or(nullptr), Speakers(conversation, playerPawn));
    }
    if (gCircle.authoredKept && AuthoredHoldWanted()) {
        // An authored formation kept (lane FIX2): nobody of ours moves anyone from now on, the circle nor the squad (ME1's CircleOn
        // is false once gC.authoredKept). The squad counts as composed, so the records' opening does not wait for it; with the
        // step-up (worldSquadStepUp, an option) a squadmate behind the player walks to its side beside him, the scene's people stay.
        if (SquadStepUpWanted() && SquadWanted()) {
            GatherSquad(pawn, conversation, player, now, true);
        } else {
            gCircle.squadDone = true;
        }
        StepWalkers(pawn, now);
        return;
    }
    GatherSquad(pawn, conversation, player, now);
    StepWalkers(pawn, now);
    if (!CircleWanted()) return;
    cw::CircleSettings const& cs = gCircleSettings.s;
    if (!gCircle.graphRead) {
        gCircle.graphRead = true;
        gCircle.graph = ReadDialogGraph(ConversationData(conversation));
        log::Info("conversation world: circle: the dialogue read for the look ahead: {} lines of others', {} of the player's ({} lines "
                  "ahead)", gCircle.graph.entries.size(), gCircle.graph.replyEntries.size(), gCircleSettings.lookahead);
    }
    ue3::Object* const playerPawn = ConversationPlayer(conversation) != nullptr ? ConversationPlayer(conversation) : pawn;
    ue3::Object* const speaker = gSpeakerNow.Read<ue3::Object*>(conversation).value_or(nullptr);
    ue3::Object* const listener = gListenerNow.Read<ue3::Object*>(conversation).value_or(nullptr);
    int const entry = gEntryNow.Read<std::int32_t>(conversation).value_or(-1);
    bool const involved = speaker == playerPawn || speaker == pawn || listener == playerPawn || listener == pawn ||
        cw::PlayerSoon(gCircle.graph, entry, gCircleSettings.lookahead);
    std::vector<ue3::Object*> const people = Speakers(conversation, playerPawn);
    if (!gCircle.circle.made && (!involved || !FormSequelCircle(pawn, conversation, player, now))) return;  // talking among themselves
    // Who joins now: who speaks or is spoken to, and who will within the lines read ahead (they set off early).
    struct Wanted {
        ue3::Object* actor;
        std::string why;
        bool early;
    };
    std::vector<Wanted> wanted;
    if (!gCircle.silentJoined) {
        // The clusters' silent of the conversation (not the squad, which GatherSquad places): to the second ring if they stand in
        // someone's way or in a line, else where they are (ME1's).
        gCircle.silentJoined = true;
        std::vector<ue3::Object*> const squad = SquadPawns();
        for (cw::ConversationCircle::Planned const& q : gCircle.circle.plan) {
            ue3::Object* const a = q.id >= 0 && q.id < static_cast<int>(gCircle.ids.size()) ? gCircle.ids[static_cast<std::size_t>(q.id)] : nullptr;
            if (a != nullptr && static_cast<cw::FormationRole>(q.role) == cw::FormationRole::Silent &&
                std::find(squad.begin(), squad.end(), a) == squad.end() && !IsSquad(a)) {
                wanted.push_back({a, "stands with the group, silent", false});
            }
        }
    }
    wanted.push_back({speaker, "speaks", false});
    wanted.push_back({listener, "is spoken to", false});
    for (cw::Upcoming const& u : cw::UpcomingPeople(gCircle.graph, entry, gCircleSettings.lookahead)) {
        wanted.push_back({PersonOfIndex(conversation, playerPawn, u.index),
            std::format("takes part {} line{} from now", u.linesAway, u.linesAway == 1 ? "" : "s"), true});
    }
    int order = 0;
    for (Wanted const& w : wanted) {
        ue3::Object* const a = w.actor;
        if (a == nullptr || a == playerPawn || a == pawn || !ue3::runtime::IsAlive(a) || gActorHiddenRead.ReadBool(a).value_or(false)) continue;
        auto const at = player::Location(a);
        if (!at) continue;
        int const id = CircleId(a);
        if (std::find(gCircle.out.begin(), gCircle.out.end(), id) != gCircle.out.end()) continue;
        std::string const name = DisplayName(a, pawn);
        cw::ConversationCircle trial = gCircle.circle;
        cw::CircleSpot const preview = cw::JoinCircle(trial, id, {at->x, at->y, at->z}, false, cs);
        if (preview.already) continue;
        std::string notWalker;
        if (preview.walk && !CanCircleWalk(a, notWalker)) {
            gCircle.out.push_back(id);
            ++gCircle.still;
            log::Info("conversation world: circle: {} {}, but {}: it takes part where it is", name, w.why, notWalker);
            continue;
        }
        if (preview.tooFar && SquadTalkWalkWanted() && PartySquadmate(a)) {
            // worldSquadTalkWalk: a squadmate of the party beyond walking range, out of the player's sight, is put out of his sight
            // near him and walks into its place from there (the owner's ask of 2026-12-06); in his sight it stays (below).
            std::string notWalker2;
            if (!SeenNow(pawn, a, *at) && CanCircleWalk(a, notWalker2)) {
                ue3::Vector hidden{};
                ue3::Vector const toward{static_cast<float>(preview.at.x), static_cast<float>(preview.at.y), gC.pin.z};
                if (CatchUp(pawn, a, name, toward, preview.faceYawDeg, now, &hidden)) {
                    cw::CircleSpot const fromHidden = cw::JoinCircle(gCircle.circle, id, {hidden.x, hidden.y, hidden.z}, false, cs);
                    ++gCircle.joined;
                    if (CircleWalker* const walker = WalkerOf(a)) {
                        if (fromHidden.walk) {
                            walker->to = walker->place =
                                ue3::Vector{static_cast<float>(fromHidden.at.x), static_cast<float>(fromHidden.at.y), hidden.z};
                            walker->faceYawDeg = fromHidden.faceYawDeg;
                            walker->from = hidden;
                        } else {
                            walker->done = true;  // its hidden place is already at the circle (it joins there)
                        }
                    }
                    if (w.early) ++gCircle.early;
                    ++gCircle.walked;
                    log::Info("conversation world: circle: {} {}: caught up out of your sight, it walks {:.1f} m into the circle", name,
                        w.why, fromHidden.walkUnits / 100.0);
                    continue;
                }
            } else if (SeenNow(pawn, a, *at)) {
                ++gCircle.reachStayed;
            }
        }
        cw::CircleSpot const spot = cw::JoinCircle(gCircle.circle, id, {at->x, at->y, at->z}, false, cs);
        if (spot.tooFar) {
            gCircle.out.push_back(id);
            ++gCircle.tooFar;
            log::Info("conversation world: circle: {} {} {:.1f} m from its place in the circle: too far to walk in, it stays where it is",
                name, w.why, spot.walkUnits / 100.0);
            continue;
        }
        ++gCircle.joined;
        if (!spot.walk) {
            log::Info("conversation world: circle: {} {} and joins where it stands ({:.1f} m from you)", name, w.why,
                std::hypot(at->x - player.x, at->y - player.y) / 100.0);
            continue;
        }
        ue3::Vector const to{static_cast<float>(spot.at.x), static_cast<float>(spot.at.y), at->z};
        if (!FloorUnder(pawn, a, to)) {
            log::Info("conversation world: circle: {} {}, but there is no floor at its place in the circle: it stays where it is", name, w.why);
            continue;
        }
        if (w.early) ++gCircle.early;
        double const delay = cw::StaggerSeconds(order++, cs);
        QueueWalk(a, name, "circle", to, spot.faceYawDeg, now + static_cast<std::uint64_t>(delay * 1000.0));
        ++gCircle.walked;
        log::Info("conversation world: circle: {} {} and walks {:.1f} m into the circle{} (its place at {:.0f} deg, facing {:.0f} deg)", name,
            w.why, spot.walkUnits / 100.0, delay > 0.0 ? std::format(" after {:.1f} s", delay) : std::string(), spot.angleDeg,
            spot.faceYawDeg);
    }
}

// The conversation ended: every walk ends where it is (the scene's own teardown follows), the counts logged.
void CircleEnd(char const* why) {
    if (gCircle.serial == 0) return;
    for (CircleWalker& w : gCircle.walkers) {
        if (w.walk && !w.done) ai_walk::End(*w.walk, why, true);
        w.done = true;
    }
    if (gCircle.circle.made || gCircle.squadWalked + gCircle.squadPlaced + gCircle.squadPutBack > 0) {
        log::Info("conversation world: circle: conversation {} ({}): {} joined, {} walked ({} early), {} arrived, {} stalled, {} fell, "
                  "{} refused, {} took part where they were, {} too far; squad: {} put back, {} kept at the director's mark, {} walked, "
                  "{} placed under the dip, {} stayed; came to rest in the way {} (walked on to the place {}, stepped aside {}, left there {}); went round your eyes {}; "
                  "worldCircleClear {}; the squadmate you talk to stepped out of your clearance {} (worldSquadOwnerClear {}); "
                  "far squadmates walked in while talking {}, caught up out of sight {}, stayed in sight {} (worldSquadTalkWalk {})",
            gCircle.serial, why, gCircle.joined, gCircle.walked, gCircle.early, gCircle.arrived, gCircle.stalled, gCircle.fell,
            gCircle.refused, gCircle.still, gCircle.tooFar, gCircle.squadPutBack, gCircle.squadKept, gCircle.squadWalked, gCircle.squadPlaced,
            gCircle.squadStayed,
            gCircle.inWay, gCircle.onToPlace, gCircle.aside, gCircle.leftInWay, gCircle.detours, ClearOfWayWanted() ? "on" : "off",
            gCircle.ownerCleared, SquadOwnerClearWanted() ? "on" : "off", gCircle.talkWalked, gCircle.caughtUp, gCircle.reachStayed,
            SquadTalkWalkWanted() ? "on" : "off");
    } else if (gCircle.authoredKept) {
        log::Info("conversation world: circle: conversation {} ({}): an authored formation kept ({}: {}), nobody moved (worldAuthoredHold {})",
            gCircle.serial, why, gCircle.authoredKind, gCircle.authoredWho, AuthoredHoldWanted() ? "on" : "off");
    }
    if (gCircle.authoredKept && gCircle.squadSteppedUp > 0) {
        log::Info("conversation world: circle: conversation {}: the squad behind you stepped up: {} (worldSquadStepUp)", gCircle.serial,
            gCircle.squadSteppedUp);
    }
    gCircle = {};
}

// The records' `walk` of a person (ME1's: {"phase", "to"}, with the walk's kind), else "null".
std::string CircleWalkJson(ue3::Object const* actor) {
    for (auto it = gCircle.walkers.rbegin(); it != gCircle.walkers.rend(); ++it) {
        if (it->actor == actor) {
            return std::format("{{\"phase\": \"{}\", \"to\": [{:.0f}, {:.0f}, {:.0f}], \"from\": [{:.0f}, {:.0f}, {:.0f}], \"kind\": \"{}\", "
                               "\"place\": [{:.0f}, {:.0f}, {:.0f}], \"onward\": {}, \"inWay\": \"{}\"}}",
                it->phase, it->to.x, it->to.y, it->to.z, it->from.x, it->from.y, it->from.z, it->kind, it->place.x, it->place.y,
                it->place.z, it->onward, it->inWay);
        }
    }
    return "null";
}

// The squad's formation is still being composed (not asked yet, or a squadmate on its way), or someone who came to rest in the way
// walks on (lane CIRC1): the records' opening waits for it.
bool CircleComposing() {
    if (gCircle.serial != gC.serial) return false;
    bool const walkingOn = std::any_of(gCircle.walkers.begin(), gCircle.walkers.end(),
        [](CircleWalker const& w) { return !w.done && w.onward > 0; });
    if (!SquadWanted()) return walkingOn;
    if (!gCircle.squadDone) return true;
    return walkingOn || std::any_of(gCircle.walkers.begin(), gCircle.walkers.end(),
        [](CircleWalker const& w) { return !w.done && std::string_view(w.kind) == "squad"; });
}

// The records' `walks`: whether the game's AI could walk this person.
bool CircleCanWalk(ue3::Object* actor) {
    std::string why;
    return actor != nullptr && CanCircleWalk(actor, why);
}

// The records' `circle` (ME1's: centre, radius, places, members at their places), else "null".
std::string CircleJson(ue3::Object* pawn) {
    if (!gCircle.circle.made) return "null";
    std::string members;
    for (cw::ConversationCircle::Member const& m : gCircle.circle.members) {
        double const a = m.angleDeg * (3.14159265358979323846 / 180.0);
        ik::Vec3 const at = gCircle.circle.formation ? ik::Vec3{m.at.x, m.at.y, m.at.z}
            : ik::Vec3{gCircle.circle.centre.x + std::cos(a) * gCircle.circle.radius,
                  gCircle.circle.centre.y + std::sin(a) * gCircle.circle.radius, gCircle.circle.centre.z};
        ue3::Object* const actor = m.id >= 0 && m.id < static_cast<int>(gCircle.ids.size()) ? gCircle.ids[static_cast<std::size_t>(m.id)] : nullptr;
        members += std::format("{}{{\"name\": \"{}\", \"at\": {}}}", members.empty() ? "" : ", ", JsonText(DisplayName(actor, pawn)), P3(at));
    }
    std::string plan;
    for (cw::ConversationCircle::Planned const& q : gCircle.circle.plan) {
        ue3::Object* const actor = q.id >= 0 && q.id < static_cast<int>(gCircle.ids.size()) ? gCircle.ids[static_cast<std::size_t>(q.id)] : nullptr;
        plan += std::format("{}{{\"name\": \"{}\", \"role\": \"{}\", \"place\": {}}}", plan.empty() ? "" : ", ",
            JsonText(DisplayName(actor, pawn)), cw::Name(static_cast<cw::FormationRole>(q.role)), q.place);
    }
    std::string places;
    for (int i = 0; i < static_cast<int>(gCircle.circle.places.size()); ++i) {
        cw::Vec3 const p = cw::PlacePoint(gCircle.circle, i, gCircle.circle.centre.z);
        places += std::format("{}{}", places.empty() ? "" : ", ", P3({p.x, p.y, p.z}));
    }
    return std::format("{{\"centre\": {}, \"radius\": {:.0f}, \"people\": {}, \"formation\": {}, \"shape\": \"{}\", \"innerPlaces\": {}, "
                       "\"places\": [{}], \"plan\": [{}], \"members\": [{}]}}",
        P3({gCircle.circle.centre.x, gCircle.circle.centre.y, gCircle.circle.centre.z}), gCircle.circle.radius, gCircle.circle.people,
        gCircle.circle.formation ? "true" : "false", JsonText(gCircle.circle.shape), gCircle.circle.innerPlaces, places, plan, members);
}

std::string CircleConsole(std::string const& what, std::string v) {
    v.erase(0, v.find_first_not_of(' '));
    ReadCircleSettings();
    if (what == "circle") {
        if (v == "on" || v == "off") gCircleOverride = v == "on";
        if (v == "auto") gCircleOverride.reset();
        if (v.rfind("ownerwalks", 0) == 0) gCircleOwnerWalksTest = v.find("on") != std::string::npos;
        if (v.rfind("inway", 0) == 0) {
            gCircleInWayFace = v.find("face") != std::string::npos;  // `circle inway face` (lane RULES1: the too-close broken run)
            gCircleInWayTest = gCircleInWayFace || v.find("on") != std::string::npos;
        }
        if (v.rfind("clear", 0) == 0) {
            // lane CIRC1's A/B: a walk that ends in the way walks on (on) or stands where the AI stopped (off, as before)
            std::string rest = v.substr(5);
            rest.erase(0, rest.find_first_not_of(' '));
            if (rest == "on" || rest == "off") gClearOfWayOverride = rest == "on";
            if (rest == "auto") gClearOfWayOverride.reset();
        }
        if (v.rfind("authored", 0) == 0) {
            // lane FIX2's A/B: an authored formation kept moves nobody (on) or only for the tick it was found (off, as before)
            std::string rest = v.substr(8);
            rest.erase(0, rest.find_first_not_of(' '));
            if (rest == "on" || rest == "off") gAuthoredHoldOverride = rest == "on";
            if (rest == "auto") gAuthoredHoldOverride.reset();
        }
        return std::format("conversation world: circle {} ({}){}; a walk that ends in the way walks on: {} ({}); an authored formation "
                           "kept moves nobody: {} ({}); this scene: {} joined, {} walked, {} arrived, came to rest in the way {} (walked on "
                           "to the place {}, stepped aside {}, left there {}){}",
            CircleWanted() ? "on" : "off", gCircleOverride ? "mevr convo circle" : "[Cinematics] worldCircle",
            std::string(gCircleOwnerWalksTest ? "; the broken run: the owner walks" : "") +
                (gCircleInWayTest ? "; the broken run: walks aimed between you and the owner" : ""),
            ClearOfWayWanted() ? "on" : "off",
            gClearOfWayOverride ? "mevr convo circle clear" : "[Cinematics] worldCircleClear", AuthoredHoldWanted() ? "on" : "off",
            gAuthoredHoldOverride ? "mevr convo circle authored" : "[Cinematics] worldAuthoredHold", gCircle.joined, gCircle.walked,
            gCircle.arrived, gCircle.inWay, gCircle.onToPlace, gCircle.aside, gCircle.leftInWay,
            gCircle.authoredKept ? std::format("; an authored formation kept: {} ({})", gCircle.authoredKind, gCircle.authoredWho)
                                 : std::string());
    }
    if (v == "on" || v == "off") gSquadOverride = v == "on";
    if (v == "auto") gSquadOverride.reset();
    if (v.rfind("behind", 0) == 0) gSquadBehindTest = v.find("on") != std::string::npos;
    if (v.rfind("fallback", 0) == 0) {
        // lane FIX2's option: a squadmate whose ring walk the AI refuses at once walks to its side beside the player (on) or stays
        std::string rest = v.substr(8);
        rest.erase(0, rest.find_first_not_of(' '));
        if (rest == "on" || rest == "off") gSquadFallbackOverride = rest == "on";
        if (rest == "auto") gSquadFallbackOverride.reset();
    }
    if (v.rfind("stepup", 0) == 0) {
        // The owner's step-up (2026-12-03): an authored formation kept, a squadmate behind the player walks to its side beside him
        std::string rest = v.substr(6);
        rest.erase(0, rest.find_first_not_of(' '));
        if (rest == "on" || rest == "off") gSquadStepUpOverride = rest == "on";
        if (rest == "auto") gSquadStepUpOverride.reset();
    }
    if (v.rfind("ownerclear", 0) == 0) {
        // 2026-12-06: the squadmate the conversation is with, inside the player's clearance, steps out of it (worldSquadOwnerClear)
        std::string rest = v.substr(10);
        rest.erase(0, rest.find_first_not_of(' '));
        if (rest == "on" || rest == "off") gSquadOwnerClearOverride = rest == "on";
        if (rest == "auto") gSquadOwnerClearOverride.reset();
        return std::format("conversation world: the squadmate you talk to, inside your clearance, steps out of it: {} ({}, to {:.1f} m)",
            SquadOwnerClearWanted() ? "on" : "off", gSquadOwnerClearOverride ? "mevr convo squad ownerclear" : "[Cinematics] worldSquadOwnerClear",
            gCircleSettings.ownerClearToUnits / 100.0);
    }
    if (v.rfind("talkwalk", 0) == 0) {
        // 2026-12-06: far squadmates walk in while talking, and catch up out of sight beyond walking range (worldSquadTalkWalk)
        std::string rest = v.substr(8);
        rest.erase(0, rest.find_first_not_of(' '));
        if (rest == "on" || rest == "off") gSquadTalkWalkOverride = rest == "on";
        if (rest == "auto") gSquadTalkWalkOverride.reset();
        if (rest.rfind("range", 0) == 0) {
            // A run's lever: the walking range beyond which the catch-up reaches (the circle's worldCircleMaxWalkM otherwise)
            std::string m = rest.substr(5);
            m.erase(0, m.find_first_not_of(' '));
            if (m == "auto") {
                gTalkWalkRangeOverride.reset();
            } else if (auto const metres = ini::Number(m)) {
                gTalkWalkRangeOverride = std::clamp(*metres, 1.0, 50.0) * 100.0;
            }
            gCircleSettings.ms = 0;  // read again now
            ReadCircleSettings();
        }
        cw::SquadReachSettings const& rs = gCircleSettings.reach;
        return std::format("conversation world: squadmates walk in while talking (past {:.1f} m, to {:.1f} m from you) and catch up out "
                           "of your sight beyond {:.1f} m (put {:.1f} m from you): {} ({}); this scene: {} walked in, {} caught up, {} "
                           "stayed in sight", rs.farUnits / 100.0, rs.nearUnits / 100.0, rs.walkMaxUnits / 100.0, rs.catchUpUnits / 100.0,
            SquadTalkWalkWanted() ? "on" : "off", gSquadTalkWalkOverride ? "mevr convo squad talkwalk" : "[Cinematics] worldSquadTalkWalk",
            gCircle.talkWalked, gCircle.caughtUp, gCircle.reachStayed);
    }
    return std::format("conversation world: squad formation {} ({}){}; a ring walk refused at once walks beside you: {} ({}); an authored "
                       "formation kept, the squad behind you steps up: {} ({}, past {:.0f} deg); this scene: {} put back, {} walked, {} "
                       "placed, {} stayed, {} beside you after a refused ring walk, {} stepped up",
        SquadWanted() ? "on" : "off", gSquadOverride ? "mevr convo squad" : "[Cinematics] worldSquadGather",
        gSquadBehindTest ? "; the broken run: the places behind the player" : "", SquadFallbackWanted() ? "on" : "off",
        gSquadFallbackOverride ? "mevr convo squad fallback" : "[Cinematics] worldSquadFallback", SquadStepUpWanted() ? "on" : "off",
        gSquadStepUpOverride ? "mevr convo squad stepup" : "[Cinematics] worldSquadStepUp", gCircleSettings.stepUpDeg,
        gCircle.squadPutBack, gCircle.squadWalked, gCircle.squadPlaced, gCircle.squadStayed, gCircle.besideFallbacks,
        gCircle.squadSteppedUp);
}
