// SPDX-License-Identifier: MIT
// ME3's slice of ME1's first-person conversations (game/SequelConversationWorld.hpp).
#include "game/SequelConversationWorld.hpp"

// The sequels (Mod.cpp and ConsoleRequest.cpp call it under MEVR_GAME_LE2 and MEVR_GAME_LE3; ME1 has its own,
// game/ConversationWorld). Each game's reader of the live conversation is below (ME2's BioConversation is ME1's object; ME3's
// is the BioConversationController); everything after it is one code path.
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)

#include "core/DevChannels.hpp"
#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/Inertial.hpp"
#include "core/ik/Rigid.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/ConversationWorld.hpp"
#ifdef MEVR_MOD_DLL
#include "core/vr/CutRecovery.hpp"
#endif
#include "core/vr/HostView.hpp"
#include "core/vr/SceneContinuity.hpp"
#include "core/vr/SceneIntent.hpp"
#include "core/vr/SceneTrailRing.hpp"
#include "core/vr/StageOnce.hpp"
#include "core/vr/WalkIn.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/BonePose.hpp"
#include "engine/GameAdapter.hpp"
#include "engine/ScenePose.hpp"
#include "game/AiWalk.hpp"
#include "game/ArmIk.hpp"
#include "game/BodyScale.hpp"
#include "game/ConversationWalk.hpp"
#include "game/DepthOfFieldHold.hpp"
#include "game/SceneLighting.hpp"
#include "game/HandCalibration.hpp"
#include "game/SquadWeapons.hpp"
#include "game/WorldDrawn.hpp"
#include "core/vr/Comfort.hpp"
#if defined(MEVR_GAME_LE3)
#include "game/Le3Gui.hpp"
#endif
#include "engine/ConversationHooks.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/Player.hpp"
#include "game/ActedOn.hpp"
#include "game/Thespian.hpp"
#include "game/SceneAction.hpp"
#include "game/SceneWaits.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace mevr::game::sequel_conversation_world {
namespace {

namespace cw = vr::conversation_world;

ue3::FieldRef gActorWorldInfo{"Engine.Actor", "WorldInfo", ue3::kEveryGame};
#if defined(MEVR_GAME_LE3)
constexpr char kController[] = "SFXGame.BioConversationController";
ue3::FieldRef gManager{"SFXGame.BioWorldInfo", "m_pConversationManager", ue3::kEveryGame};
ue3::FunctionRef gGetFull{"SFXGame.BioConversationManager.GetFullConversation", ue3::kEveryGame};
ue3::FieldRef gEnded{kController, "m_bConversationEnded", ue3::kEveryGame};
ue3::FieldRef gPlayer{kController, "m_pPlayer", ue3::kEveryGame};
ue3::FieldRef gSpeakers{kController, "m_aSpeakerData", ue3::kEveryGame};
ue3::FieldRef gOwner{kController, "m_pOwner", ue3::kEveryGame};
ue3::ClassRef gControllerClass{kController, ue3::kEveryGame};
// Who speaks to whom now, and the entry (the stance records' roles and lines).
ue3::FieldRef gSpeakerNow{kController, "m_pSpeaker", ue3::kEveryGame};
ue3::FieldRef gListenerNow{kController, "m_pListener", ue3::kEveryGame};
ue3::FieldRef gEntryNow{kController, "m_nCurrentEntry", ue3::kEveryGame};
ue3::FieldRef gFoundActors{kController, "m_aAllFoundActors", ue3::kEveryGame};
ue3::FieldRef gFoundActor{gFoundActors, "pSpeakerActor"};
ue3::FieldRef gExtraParticipants{kController, "m_aExtraParticipants", ue3::kEveryGame};
#else
// ME2: ME1's live conversation (BioWorldInfo.m_oCurrentConversation, a BioConversation) and its people, ME1's own fields
// (game/ConversationWorld's gCurrentConversation, gSpeakerList, gConvPlayer ...; research/le2-conversations-in-world.md).
ue3::FieldRef gCurrent{"SFXGame.BioWorldInfo", "m_oCurrentConversation", ue3::kEveryGame};
ue3::ClassRef gControllerClass{"SFXGame.BioConversation", ue3::kEveryGame};
ue3::FieldRef gPlayer{"SFXGame.BioConversation", "m_pConversationPlayer", ue3::kEveryGame};
ue3::FieldRef gOwner{"SFXGame.BioConversation", "m_pConversationOwner", ue3::kEveryGame};
ue3::FieldRef gSpeakerNow{"SFXGame.BioConversation", "m_pSpeaker", ue3::kEveryGame};
ue3::FieldRef gListenerNow{"SFXGame.BioConversation", "m_pListener", ue3::kEveryGame};
ue3::FieldRef gSpeakerList{"SFXGame.BioConversation", "m_SpeakerList", ue3::kEveryGame};
ue3::FieldRef gSpeakerActor{gSpeakerList, "aSpeaker"};
ue3::FieldRef gEntryNow{"SFXGame.BioConversation", "m_nCurrentEntry", ue3::kEveryGame};
#endif
// The director's near plane (ME1's worldNearPlane, research/69 "The first shot"): a conversation's camera writes
// LocalPlayer.NearClipPlane per shot (a metre or more), which from the player's eyes cuts away the floor underfoot, the
// player's own body and whoever stands near; while the view is held, the plane on foot is written back after each camera
// update (ME2's line matinees set it too: SFXInterpTrackSetPlayerNearClipPlane, 127 of them).
ue3::FieldRef gLocalPlayer{"Engine.PlayerController", "Player", ue3::kEveryGame};
ue3::FieldRef gNearClip{"Engine.LocalPlayer", "NearClipPlane", ue3::kEveryGame};
float gFootNear = 10.0f;      // the plane on foot (read each tick there)
float gNearReplaced = 0.0f;   // the director's plane last replaced (logged when it changes)
unsigned gNearWrites = 0;
unsigned gShots = 0;          // the director's shots seen (each new near plane: a camera cut; SequelContinuity.inc's context)
float gDrawnNear = -1.0f;    // the near plane the last held frame was drawn with (after the write-back; the records')
std::optional<bool> gCameraOverride;  // `mevr convo camera on|off` over [Cinematics] worldCamera
bool gCameraFile = false;
unsigned gCameraHoldWrites = 0;
bool CameraHeld() {
    return gCameraOverride.value_or(gCameraFile);
}
ue3::FunctionRef gUpdateCamera{"Engine.Camera.UpdateCamera", ue3::kEveryGame};
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation", ue3::kEveryGame};
// The conversation camera constrains the picture to its 16:9 band (a letterbox): the stereo capture never matches it and the
// renderer showed the band stretched and mono (the owner, 2026-11-19: "squashed horizontally ... not stereoscopic"). ME1's
// [NOLETTERBOX] cure: cleared after the camera update that sets it, before the frame's Draw consumes it, every update.
ue3::FieldRef gConstrainAspect{"Engine.Camera", "bConstrainAspectRatio", ue3::kEveryGame};
// The opening's "same space" (ME1's InSight, research/69): the mark is in sight of where the player stood if one of three lines
// is clear (to it, to 80 units above it, and that one from 60 units above the eyes); a wall between two rooms stops all three.
ue3::FunctionRef gFastTrace{"Engine.Actor.FastTrace", ue3::kEveryGame};
unsigned gLetterboxClears = 0;

#if defined(MEVR_GAME_LE3)
// FBioSpeakerData (SFXGame.BioConversationController.BioSpeakerData): nmSpeakerTag, pSpeakerActor.
struct SpeakerData {
    std::uint64_t tag = 0;
    ue3::Object* actor = nullptr;
};
static_assert(sizeof(SpeakerData) == 16);
#endif

// The scene's people: pawns, and on ME3 its SFXStuntActors (the hub's conversation characters are stunt actors, not pawns, and
// not on the world's pawn list: Khalisah at the embassies, 2026-11-20; game/Hair's StuntActors). Their skeletal mesh: a pawn's
// Mesh, a stunt actor's BodyMesh.
#if defined(MEVR_GAME_LE3)
ue3::ClassRef gStuntClass{"SFXGame.SFXStuntActor", ue3::kEveryGame};
ue3::FieldRef gStuntBody{"SFXGame.SFXStuntActor", "BodyMesh", ue3::kEveryGame};
#endif
bool IsPerson(ue3::Object const* actor) {
#if defined(MEVR_GAME_LE3)
    if (actor != nullptr && ue3::IsA(actor, gStuntClass)) return true;
#endif
    return player::IsBioPawn(actor);
}
ue3::Object* PersonMesh(ue3::Object* actor) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor)) return nullptr;
#if defined(MEVR_GAME_LE3)
    if (ue3::IsA(actor, gStuntClass)) return gStuntBody.Read<ue3::Object*>(actor).value_or(nullptr);
#endif
    return player::IsBioPawn(actor) ? player::Mesh(actor) : nullptr;
}

std::optional<bool> gRemoteOverride;  // `mevr convo remote screen|follow|auto` over [Cinematics] worldRemoteShots
struct Settings {
    bool world = false;          // [Cinematics] conversations = world (ME1's key and word)
    bool stay = true;            // [Cinematics] worldStay: people kept where they stand
    double settleS = 0.35;       // the opening's placements settle this long before the player's place is taken
    double followUnits = 80.0;   // a lasting jump of Shepard's head past this moves the place (ME1's FollowHeadSettled)
    // Shepard kept on his mark like the others (ME1's rule: the player's place is never moved by the game; the owner,
    // 2026-11-19: "have Shepard not move around during this scene like the Mass Effect 1 rule set"); then nothing to follow.
    bool shepardStays = true;
    // ME1's worldBlackMoves (research/69 item 41; the owner, 2026-11-16, on all three games): the game's fade to black moves the
    // player with Shepard to where the scene wants him, curated walks excepted (worldCuratedWalks, cw::IsCuratedWalk).
    bool blackMoves = true;
    // The view of a held moment goes with Shepard where the player can't walk to him (cw::StepReach, cw::StepBlockedWalk; 2026-12-24).
    bool reachJoins = true;
    // ME1's remote shot (research/69 item 46): a cutscene that parks Shepard at the world's origin films elsewhere: the 3D screen,
    // the player's place kept (worldRemoteShots = screen | follow).
    bool remoteScreen = false;
    double remoteShotM = 30.0;  // ME1's worldRemoteShotM
    std::string curated;
    bool dofOff = true;          // [Cinematics] worldDof = 0 keeps it: the conversation's depth of field blurs the room
    // [Cinematics] worldLighting = 0 (the default): the director's per-shot lighting track withheld while the conversation is held
    // in the world (game/SceneLighting; 1 keeps it: the speaker relit for each camera angle).
    bool lightingOff = true;
    bool nearPlane = true;       // [Cinematics] worldNearPlane (ME1's key): the on-foot near plane kept through the director's shots
    // ME1's walking during a conversation (research/59, worldMove): the left stick moves Shepard and the view inside the
    // boundary around where the conversation began, never into people (worldMoveLeashM 4, worldMoveSpeedMS 1.4,
    // worldMoveClearM 0.7), on the floor, not through walls, never into or out of a level trigger (worldMoveTriggers; ME1's keys,
    // read on the sequels since research/97: SequelWalk.inc).
    bool move = true;
    double leashUnits = 400.0;
    double speedUnitsPerS = 140.0;
    double clearUnits = 70.0;
    bool moveTriggers = true;
    int moveTriggerMode = 2;     // worldMoveTriggers: 1 every trigger (ME1's), 2 (the sequels' default) only those the script listens to
    // When the stick walks is one rule, the owner's of 2026-11-28 (research/97 section 5.6; cw::DecideWalk): the wheel up keeps the
    // stick, and the seat, the black, a ride and a scene action hold it; the circle follows a walk-and-talk (cw::FollowSceneWalk).
    // ME1's worldLookEyes (research/69 "Heads that look past the player"): a look-at target at the player's drawn VR eyes takes
    // Shepard's place so looks aimed at him reach the player's actual eyes (EyesStep below).
    bool lookEyes = true;
    // ME1's role-based look-at (worldTurn = roles, worldGlanceDeg, worldGlanceKeepDeg, worldLookRank; RoleLookStep in SequelContinuity.inc):
    // when the game leaves an NPC without a look-at target, speaker and listener look at each other and bystanders glance within glanceDeg.
    double glanceDeg = 70.0;
    double glanceKeepDeg = 85.0;
    std::int32_t lookRank = 100;
    // ME1's worldStances (research/69 "Stances from above"): the scene from above written by itself (StanceStep below).
    bool stances = false;
    // ME1's worldWalkAlong (research/69 "Walking along"): a moment's matinee waits for a player who falls behind.
    bool walkAlong = true;
    cw::WalkAlongSettings walkAlongSettings;
    // ME1's worldAutoScreen and worldAbsentM (research/69 items 3 and 10) over the run-time presence rules at the opening
    // (cw::PresenceAtOpening; the owner's rule (a), 2026-11-20): 0 off, 1 logged only, 2 (the default) to the 3D screen.
    int autoScreen = 2;
    double absentUnits = 1500.0;
    // worldAbsentSightM (lane FIX2, research/96 section 8): an owner farther than this is out of sight for the absent rule whatever a
    // trace says (the Illusive Man's video call 284 m away across a void); 0 the trace alone (as before).
    double absentSightUnits = 4000.0;
    // Start positions against the drawn scene (research/96 section 3.5, the owner's Miranda scene; their answer of 2026-11-28, option
    // (b): "Let's use your recommendation."): `scene` (the default) decides where the drawn scene has Shepard as an opening (ME1's
    // walk-in): a walk-in's boundary and the floor marker at his mark, and the scene's own walk of him (a line's gesture walk, undone
    // by the pin) judged where it comes to rest: in the same space the player walks there himself, in another (out of sight, behind a
    // door or a wall) he is put there under a dip; `player` keeps the player where he engaged with the boundary there.
    // [Cinematics] worldStartPlace = scene | player.
    bool startPlaceScene = true;
    // The seat is the scene's (the owner, 2026-12-01, Jacob's meeting on Lazarus; core cw::SeatAtScenePlace): when Shepard is in his
    // seat (or the scene's crouch, which the seat rule takes for one) and the scene's place for him is past "where he stands" from the
    // player's place, the seat's dip takes the player there, the view at Shepard's seated eyes facing as he faces. 0: he sits where
    // the player stands (the rule of 2026-11-21 for every seat). [Cinematics] worldSeatAtMark.
    bool seatAtMark = true;
    // The load guard's conversation into the world once the world is settled after a movie (cw::DecideAfterLoad; the owner's report
    // 2026-11-29-204442, ME2's Lazarus shuttle). 0: it stays on the 3D screen to its end (the rule before 2026-12-03); 1: only in
    // the world of the last stretch on foot (the rule to 2026-12-04); 2: in another world too (a save's load, a level change, a new
    // game: ME3's opening on Earth), drawn 3 s first. [Cinematics] worldAfterLoad.
    int afterLoad = 2;
    // A conversation in the presence table (none of its lines acts on the player: cw::NoPlaceForPlayer) is decided by the presence
    // rules at the opening instead of the table (2026-12-04, the owner's goal "total immersion"): one whose people stand near and in
    // sight is overheard where the player stands, first person; a call, a hologram or a scene elsewhere still goes to the 3D screen.
    // [Cinematics] worldNoPlace = screen (the table, the rule before) | presence. `mevr convo noplace screen|presence|auto`.
    bool noPlacePresence = false;
    bool watch = false;  // [Cinematics] worldWatch: a cutscene with no track for Shepard watched in first person (cw::WatchCutscene)
    // [Cinematics] worldVantage: a cut to a mark out of sight, too far or a deck away becomes a walk to a place in sight of the scene's
    // people, the floor marker on it, the lines playing meanwhile (cw::VantageWanted; the night plan of 2026-12-04). Off by default.
    bool vantage = false;
    // [Cinematics] worldVantageWalkM / worldVantageRiseM: the vantage's longest walk and its rise (cw::VantageLimits' 80 m and
    // 1.5 m); runs only, to measure the owner's option C (research/119 section 4: the reach relaxed).
    double vantageWalkUnits = 8000.0;
    double vantageRiseUnits = 150.0;
};
std::optional<bool> gVantageOverride;     // `mevr convo vantage on|off|auto` over [Cinematics] worldVantage
std::optional<bool> gWatchOverride;       // `mevr convo watch on|off|auto` over [Cinematics] worldWatch
std::optional<bool> gNoPlaceOverride;     // `mevr convo noplace screen|presence|auto` over [Cinematics] worldNoPlace
std::optional<bool> gStartPlaceOverride;  // `mevr convo startplace player|scene|auto` over [Cinematics] worldStartPlace
std::optional<bool> gSeatAtMarkOverride;  // `mevr convo seatmark on|off|auto` over [Cinematics] worldSeatAtMark
std::optional<double> gAbsentSightOverride;  // `mevr convo absentsight <m>|auto` over [Cinematics] worldAbsentSightM (units)
std::optional<std::pair<double, double>> gVantageReachOverride;  // `mevr convo vantage reach <walk m> <rise m>|auto` (units)

// Where Shepard stood on foot, the last game tick before a conversation (ME1's opening: he is put back there).
struct Foot {
    bool valid = false;
    ue3::Vector pawn{};
    std::uint64_t ms = 0;
};
Foot gFoot;
// The engine's depth of field is switched through the console (`scale set`), never around a load: a switch as the docking
// officer's conversation handed over to the Citadel's load (2026-11-19, 20:56) left that load spinning with no scene drawn,
// as ME2's scale set during a load hung its rendering (gotchas/me2-scale-set-during-load). Off only after 3 s on foot before
// the conversation; back only after 3 s on foot again, and only while the world is drawn (world_drawn::Now): ME3's rapid transit
// hands a conversation over to a load in game mode 0 (the cab ride's loading screen draws no scene), and the switch back 3 s
// into it left the load spinning (2026-11-20, the docking officer's ride held by hand): game/WorldDrawn. A conversation opened
// around a load and held by hand (`mevr convo world on`) never switches it.
std::uint64_t gOnFootSinceMs = 0;  // 0: not on foot now (the power and weapon wheels count as on foot: no load behind them)
std::uint64_t gLastFootRunMs = 0;  // how long the last stretch on foot lasted (kept when it ends)
bool gFootSettledAtStart = false;
// Only the game's cinematic and conversation modes since the last stretch on foot (no load, no movie between): a conversation
// after a level's cutscene is not one opened around a load (Tali's reintroduction on Freedom's Progress, 2026-11-20: its
// conversation follows a 13 s cutscene and was left on the 3D screen as if a load had opened it).
bool gOnlyScenesSinceFoot = false;
bool gDofBackOwed = false;
// The world of the last tick on foot and its index (a save's load or a level change makes another: cw::DecideAfterLoad's sameWorld),
// and since when the world has been drawn without a break of 1.5 s (game/WorldDrawn: a director's shot without Shepard in it
// draws no part of him; a loading screen draws nothing).
ue3::Object* gFootWorld = nullptr;
int gFootWorldIndex = -1;
std::uint64_t gDrawnSinceMs = 0;
unsigned gAfterLoadHandovers = 0;

// The session's override from the console: -1 the file's, 0 off, 1 on.
int gOverride = -1;
Settings gSettings;
std::uint64_t gSettingsMs = 0;
std::optional<bool> gLightingOverride;  // `mevr convo lighting director|level` over [Cinematics] worldLighting (true: the level's)

struct Kept {
    ue3::Object* actor = nullptr;
    ue3::Vector at{};
    cw::Insistence insist;   // the game repeating a placement it just made is its own (ME1's cw::Insists)
    unsigned undone = 0;
    unsigned yielded = 0;
    unsigned refusals = 0;   // SetLocation said no: after three, left to the game (logged once)
    unsigned atSource = 0;   // stage placements withheld at the source (engine/ConversationHooks)
    bool loggedSource = false;
    // The last place the stage asked for (withheld; game/SequelContinuity.inc's re-stages: the cheat's place, the deferred move).
    ue3::Vector wantAt{};
    std::uint64_t wantMs = 0;
};

// The actors a matinee's move track moved lately (the move track's hook writes, the camera update reads; both on the game
// thread): an authored walk is the person's own, never a placement to undo (ME1's trackWalks).
struct TrackMove {
    void const* actor = nullptr;
    std::uint64_t ms = 0;
};
TrackMove gTrackMoves[24];
bool TrackMovedLately(void const* actor, std::uint64_t withinMs) {
    std::uint64_t const now = GetTickCount64();
    for (TrackMove const& m : gTrackMoves) {
        if (m.actor == actor && now - m.ms <= withinMs) return true;
    }
    return false;
}

// Where and why the stick didn't walk in a held scene (research/97, lane AUD3; SequelWalk.inc): the seconds the player pushed the
// stick (past 0.3) and it walked, and the seconds it was held, by cw::WalkHold and by the walk guard's refusals; the walk's own
// audit (lane RULES1). One measure for the three games since lane WALK2 (core/vr/WalkGuard).
using WalkStats = cw::WalkStats;
std::string WalkSummary(WalkStats const& w, char const* what, std::uint32_t serial);  // (SequelWalk.inc)
void WalkLegsEnd();  // (SequelWalk.inc: the walk's velocity zero and the gesture mode back at the scene's end)
bool WalkLegsActive();  // (SequelWalk.inc: our own walk drives Velocity/Acceleration on Shepard's pawn)
std::string LooksJson(std::uint32_t serial);  // the live audit's looks meant for the player (below)

struct Conversation {
    bool on = false;             // in the conversation mode with the world asked for
    // A conversation the game opened around a load (the player not 3 s on foot before it: the docking officer's at the Citadel's
    // arrival) is left on the 3D screen: holding the view at its mark is what the level streaming then saw rendered, and the
    // Citadel's load never finished (2026-11-19, two runs of two). Held: none of the below is published.
    bool skipped = false;
    bool byHand = false;  // held in the world by `mevr convo world on` (the presence rules then only log)
    // On the 3D screen by the load guard alone (not the presence or acted-on rules): cw::DecideAfterLoad may hand it to the world
    // (`handedOver`: under a dip, the opening a Cut to his place); `afterLoadWhy` the last wait's reason (logged when it changes).
    bool guardOnly = false;
    bool handedOver = false;
    // In the presence table but left to the presence rules (worldNoPlace = presence): held only when one of its people is shown
    // within worldAbsentM and in sight at the opening (cw::OverheardHere).
    bool noPlaceStrict = false;
    // Sent to the screen with its people hidden at the opening (ME3's stunt actors: Balak's soldier, Donnelly, 2026-12-04): their
    // hidden state read again 3 s and 8 s in, to learn whether the line matinees show them later (a false screen). A measure only.
    std::uint64_t hiddenRecheckMs = 0;
    int hiddenRechecks = 0;
    std::string afterLoadWhy;
    bool placed = false;         // the player's place taken
    bool early = false;          // held at the view on foot while the opening settles (published, not placed yet)
    bool headWait = false;       // the opening waits for his mesh to follow the stage's teleport (logged once)
    std::uint32_t serial = 0;
    ue3::Object* controller = nullptr;
    std::uint64_t startMs = 0;
    std::uint64_t placedMs = 0;
    // ME1's opening (cw::DecideOpening, worldOpening auto): Stay or WalkIn: Shepard put back where the player stood and kept
    // there (his head bone never moves the view after); Cut: another space, the place is his mark.
    cw::Opening opening = cw::Opening::Stay;
    ue3::Vector pin{};           // where Shepard's pawn is kept (the stick moves it)
    ue3::Vector start{};         // the boundary's centre
    // The held place from the pin (world, Unreal units): the view on foot's own (a Stay or WalkIn with the view on foot fresh:
    // the eyes stay where the player had them), else his head bone at the mark plus the first-person eyes from it (EyeAtHead);
    // its height then brought to the player's eye over his floor (StepEyeHeight). research/le2-conversations-in-world.md 7.1.
    ue3::Vector eyeOffset{};
    char const* eyesFrom = "";
    double eyeFixUnits = 0.0;    // how far StepEyeHeight moved the eyes (the end line)
    std::uint64_t eyeMs = 0;     // StepEyeHeight's last tick
    bool eyeFixLogged = false;
    std::uint64_t stepMs = 0;
    double walkedUnits = 0.0;
    unsigned pinned = 0;         // camera updates that put him back on the pin
    ue3::Vector held{};          // the view's place (the POV before the renderer's offsets): pin + eyeOffset, every tick
    ue3::Rotator facing{};
    float fov = 90.0f;
    cw::FollowState follow;
    unsigned follows = 0;
    std::vector<Kept> kept;
    unsigned undoneTotal = 0;
    unsigned yieldedTotal = 0;
    unsigned refusedMoves = 0;   // SetLocation said no
    // At the source (engine/ConversationHooks, ME1's worldStaySource and trackHeld): the stage's placements of Shepard and of
    // the people kept, and a move track's moves of Shepard, withheld before the engine makes them; what is left after the fact
    // (`pinned`, `undoneTotal`) should then be ME2's gesture walks' root motion alone [verify].
    unsigned shepardAtSource = 0;
    unsigned peopleAtSource = 0;
    unsigned trackHeld = 0;      // Shepard's track moves withheld
    unsigned trackWalks = 0;     // jumps of someone a track moves, left to the track
    bool sceneWantsShepard = false;
    unsigned sceneAsks = 0;      // Shepard's placements and track moves withheld (the black-move rule's "a new ask")
    unsigned sceneAsksTaken = 0; // ... the asks the black-move rule has looked at
    std::uint64_t sceneAskMs = 0; // the last ask
    cw::WantRest sceneRest;       // how long the wanted place has stayed put (the scene's place rule waits a second of it)
    unsigned blackMoves = 0;     // the player moved with Shepard under the game's fade to black
    bool curated = false;        // a curated walk: the player walks on to him (cw::IsCuratedWalk)
    ue3::Vector sceneWants{};    // where the stage or a track last wanted Shepard (withheld)
    std::string why;             // why not placed (yet)
    // ME1's sticks (the owner's answer, 2026-11-19): the left stick walks only while the wheel is down and steers it when it is
    // up (latched after a pick until let go: cw::StickWalks); the right stick turns ([Comfort] turn, about the drawn eyes).
    cw::StickLatch latch;
    vr::comfort::SnapTurn snap;
    double turnedDeg = 0.0;
    unsigned wheelHeld = 0;      // ticks the wheel kept the left stick
    // The floor marker's black-move source (cw::StepMarker, MarkerNeed::BlackMove; the owner's yes of 2026-11-19, need (c)):
    // where the game's fade to black wanted Shepard and the player was not moved (a curated walk, or a step within "where he
    // stands", which ME1 walks by the stick and the sequels leave to the player), on the floor; until the player stands in it.
    std::optional<ue3::Vector> blackMarker;
    // The marker's Waits source (game/SceneWaits, need (a)): where the stage put Shepard at the opening when the player's place is
    // elsewhere (a Stay or WalkIn keeps him where the player stood), and later where the stage or a track wanted him (withheld).
    std::optional<ue3::Vector> mark;
    // Where the scene starts Shepard against where the player stood (research/96, the owner's Miranda scene): the opening's
    // facts, the first thing a trace from the player's eyes meets on the way to the mark, and the farthest the game's own moves
    // (a line's gesture walk by root motion, a placement no hook withholds) took his pawn from the pin before it was put back:
    // where the drawn scene has Shepard. The records' "start".
    ue3::Vector footAt{};
    ue3::Vector markAt{};
    double markUnits = 0.0;
    double riseUnits = 0.0;
    bool sightToMark = false;
    bool footKnown = false;
    std::string markBlocker;          // the first actor met between the eyes and the mark ("" a clear line)
    double markBlockerUnits = -1.0;
    ue3::Vector gameWalk{};           // the game's own moves of his pawn, summed (each undone by the pin)
    ue3::Vector gameShepard{};        // where they would have taken him at their farthest (the stage's mark plus the walk)
    double gameShepardUnits = 0.0;    // ... that far (flat)
    std::uint64_t gameMoveMs = 0;     // the last update a game's own move of him was undone (his walk at rest a second after)
    // The scene's place (research/96, [Cinematics] worldStartPlace = scene): where the drawn scene has Shepard, decided as an
    // opening (cw::DecideOpening) at the opening's walk-in and whenever the scene's own walk of him comes to rest.
    std::optional<ue3::Vector> scenePlace;  // the last place decided (the boundary's centre for a walk-in, the floor marker)
    ue3::Vector sceneDecidedAt{};           // ... the walk's place it was decided for
    unsigned sceneWalkIns = 0;              // the scene's place a walk-in: the boundary and the marker there
    unsigned parkedOpenings = 0;            // openings that judged the drawn place, his pawn parked at the world's origin
    bool parkedWantLogged = false;          // "the scene's track wants Shepard at the world's origin" once
    unsigned sceneCuts = 0;                 // ... another space: the player put there under a dip
    double sceneCutUnits = 0.0;
    // The scene's place is a vantage (worldVantage, cw::VantageCandidates): a place to watch from chosen instead of a cut to a mark
    // out of sight; the floor marker shows it as such (cw::MarkerNeed::Vantage).
    bool sceneVantage = false;
    unsigned vantages = 0;                  // cuts turned into a walk to a vantage
    unsigned vantagesNone = 0;              // ... wanted, but no place passed (the cut stood)
    // Someone acts on Shepard in one of its lines (the acted-on table): held in the world until that line's node, then the 3D screen
    // (cw::ActedOnLineAt; the owner, 2026-12-02); its key for the table.
    bool actedOnLines = false;
    std::string actedOnName;
    unsigned seatMoves = 0;                 // seats whose dip took the player to the scene's place (worldSeatAtMark)
    double seatMoveUnits = 0.0;
    std::string gameBlocker;          // the first actor met between the eyes and there
    double gameBlockerUnits = -1.0;
    cw::MarkerState marker;
    unsigned markers = 0;
    std::uint64_t markerMs = 0;
    // A seat is a place (research/76 Q2 (a), section 11; core cw::StepSeatPlace); `seat` is the broken run's (ME1's old StepSeat:
    // the view follows his sit-down; `mevr convo seat follow`). The stick doesn't walk while he sits.
    cw::SeatState seat;
    cw::SeatPlaceState seatPlace;
    std::uint64_t seatMs = 0;
    // The walk's measures and the circle that follows a walk-and-talk (research/97; SequelWalk.inc).
    WalkStats walk;
    cw::CircleFollow circleFollow;
    std::uint32_t walkCutSeen = 0;
    std::uint64_t walkMovedMs = 0;  // the stick's last step of the pin (the seat waits while he walks)
};
Conversation gC;
bool gMomentHeld = false;  // a moment holds the view (the camera update's letterbox and near plane; set by TickMoment)
// The player's view on foot, the last on-foot tick (the held view while a new conversation's opening settles: never a frame of
// the director's first shot nor of the 3D screen; ME1's armed opening), and when a conversation shown in the world ended (ME1's
// handover: a GUI screen straight after it keeps the world's presentation, research/69 item 38).
struct FootPov {
    bool valid = false;
    ue3::Vector location{};
    ue3::Rotator rotation{};
    float fov = 90.0f;
};
FootPov gFootPov;
std::uint64_t gEndedShownMs = 0;
depth_of_field::Hold gDof{"conversation world"};
std::uint32_t gSerial = 0;
unsigned gNoPlaceScreens = 0;  // conversations the presence table sent to the 3D screen this session
unsigned gPresenceScreens = 0;  // ... and the run-time presence rules at the opening (cw::PresenceAtOpening)
// The scenes where someone acts on Shepard (the owner's Q4 (a), 2026-11-21; research/76-no-authored-shepard.md section 9; the
// generated table cw::OthersActOnPlayer, cw::MatineeActsOnPlayer): a conversation with such a line, a moment whose matinee is one,
// go to the 3D screen (game/ActedOn). `mevr convo actedon off` holds them in the world for this session (the broken run); never a
// setting.
unsigned gActedOnConversations = 0;  // conversations it sent to the 3D screen this session
unsigned gActedOnSwitches = 0;       // ... of them at the acted-on line (held in the world until then)
unsigned gActedOnMoments = 0;        // ... and moments (declined, or ended for the screen while held)
// The host's dip from black (cw::State::cut, plugin/TransitionFade through MevrSeams::TransitionFadeLayer): counts the player's
// re-placements inside a scene held in the world (a Cut opening, a moment's end that joins Shepard past where he stands).
std::uint32_t gCutSerial = 0;
// Seats (research/76 section 11): a place (the rule) or, for one session, the old follow (`mevr convo seat follow`: the broken run).
bool gSeatFollow = false;
bool SeatStick(cw::SeatState const& follow, cw::SeatPlaceState const& place) {
    return gSeatFollow ? follow.on : cw::SeatHolds(place);
}
bool SeatHolding(cw::SeatState const& follow, cw::SeatPlaceState const& place) {
    return gSeatFollow ? follow.on || follow.following : cw::SeatHolds(place);
}
bool gStarted = false;
std::string gLast = "none yet";
// The player's pawn this tick: the providers below run inside the engine's own code (no script, no lookups).
ue3::Object* gShepardPawn = nullptr;
void const* gShepardTrack = nullptr;          // the move track walking Shepard in a moment, and its instance
void const* gShepardTrackInstance = nullptr;
// What Shepard stands on (RideBase, below): the base read last, where it was, how far it carried the player this scene.
ue3::FieldRef gActorBase{"Engine.Actor", "Base", ue3::kEveryGame};
// The game's fade to black (ME1's UnderGameBlack, its matinee-fade half: research/69 items 38 and 41): the camera's fade, read
// after each camera update of a held conversation. The script's GUI black screen (ME1's BioSeqAct_BlackScreen, ME3's
// BioSFHandler_BlackScreen) is not read on the sequels yet (research/le2-conversations-in-world.md 7.6).
ue3::FieldRef gCameraEnableFading{"Engine.Camera", "bEnableFading", ue3::kEveryGame};
ue3::FieldRef gCameraFadeAmount{"Engine.Camera", "FadeAmount", ue3::kEveryGame};
std::uint64_t gBlackMs = 0;  // the last camera update with the fade half black or more (or the script's black screen going on)
// The script's GUI black screen (ME1's UnderGameBlack, its black-screen half; research/75-scene-actions.md section 6): ME3's
// Purgatory booth walk goes under a BioSeqAct_BlackScreen, not a camera fade, so the black move never acted there (the view
// stayed at the bar, 18.9 m from his body). Its action turning black on (0) or fading to black (2) counts as the game's black
// from that instant, as ME1's game/AuthoredMoment counts it (gBlackOnMs).
ue3::FunctionRef gScriptBlackScreen{"SFXGame.BioSeqAct_BlackScreen.Activated", ue3::kEveryGame};
ue3::FieldRef gScriptBlackAction{"SFXGame.BioSeqAct_BlackScreen", "m_eBlackScreenAction", ue3::kEveryGame};
unsigned gScriptBlacks = 0;
void OnScriptBlackScreen(ue3::Object* context, ue3::Function*, void*, void*) {
    int const action = context != nullptr ? static_cast<int>(gScriptBlackAction.Read<std::uint8_t>(context).value_or(255)) : 255;
    if (action != 0 && action != 2) return;
    gBlackMs = GetTickCount64();
    if (gScriptBlacks++ < 20) {
        log::Info("conversation world: the script's black screen ({}, action {}): the game's black from now (ME1's UnderGameBlack)",
            context != nullptr ? ue3::runtime::FullName(context) : std::string("?"), action);
    }
}
struct Ride {
    ue3::Object* base = nullptr;
    ue3::Vector at{};
    std::uint64_t ms = 0;
    std::uint64_t movedMs = 0;  // the base's last move (the walk holds while it moves: cw::WalkFacts::riding)
    double units = 0.0;
    bool logged = false;
};
Ride gRide;
ue3::Vector gRideMomentDelta{};  // the ride since TickMoment last took it

// engine/ConversationHooks' placement question (ME3's controller's SetPositionRotator; ME2's function is not pinned yet): after
// the opening, the stage never moves Shepard (the player's place is the player's) nor anyone kept where they stand; the game's
// own facing-only path still turns them (ME1's KeepAtSource, worldStaySource). The opening's own placements stand (not placed
// yet). The conversation is null for ME3's per-key track placements: the actor decides.
bool KeepAtSource(void const* conversation, void const* actor, float const* location) {
    if (!gC.on || !gC.placed || gC.skipped || actor == nullptr || location == nullptr) return false;
    if (conversation != nullptr && conversation != gC.controller) return false;
    if (actor == gShepardPawn) {
        ++gC.shepardAtSource;
        gC.sceneWantsShepard = true;
        gC.sceneWants = {location[0], location[1], location[2]};
        ++gC.sceneAsks;
        gC.sceneAskMs = GetTickCount64();
        cw::StepWantRest(gC.sceneRest, cw::Vec3{location[0], location[1], location[2]}, gC.sceneAskMs);
        return true;
    }
    if (!gSettings.stay) return false;
    for (Kept& k : gC.kept) {
        if (k.actor == actor) {
            ++k.atSource;
            ++gC.peopleAtSource;
            k.wantAt = {location[0], location[1], location[2]};
            k.wantMs = GetTickCount64();
            return true;
        }
    }
    return false;
}

// engine/ConversationHooks' move-track question: every actor a track moves is noted (its authored walk is its own), and in a
// conversation held in the world Shepard's track moves are withheld (ME1's trackHeld: his place is the player's); where the
// track wanted him is kept for the log.
bool OnMoveTrack(void const* actor, void const* track, void const* instance, float time) {
    if (actor == nullptr) return false;
    std::uint64_t const now = GetTickCount64();
    TrackMove* slot = &gTrackMoves[0];
    for (TrackMove& m : gTrackMoves) {
        if (m.actor == actor) {
            slot = &m;
            break;
        }
        if (m.ms < slot->ms) slot = &m;
    }
    slot->actor = actor;
    slot->ms = now;
    if (actor == gShepardPawn && gMomentHeld) {
        gShepardTrack = track;  // a moment's walk: where it ends is the floor marker's (TickMoment)
        gShepardTrackInstance = instance;
    }
    if (actor != gShepardPawn || !gC.on || !gC.placed || gC.skipped) return false;
    ++gC.trackHeld;
    float place[3];
    if (engine::conversation_hooks::MoveTrackPlace(track, instance, time, place)) {
        gC.sceneWantsShepard = true;
        gC.sceneWants = {place[0], place[1], place[2]};
        ++gC.sceneAsks;
        gC.sceneAskMs = now;
        cw::StepWantRest(gC.sceneRest, cw::Vec3{place[0], place[1], place[2]}, now);
    }
    return true;
}

std::optional<bool> gReachJoinsOverride;  // `mevr convo reachjoins on|off`: worldReachJoins for this session (the A/B of its check)

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 2000) return;
    gSettingsMs = now;
    std::wstring const path = engine::SettingsFile().wstring();
    wchar_t text[32] = {};
    vr::settings_file::String(L"Cinematics", L"conversations", L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
    std::string narrow;
    for (wchar_t const* p = text; *p != 0; ++p) narrow.push_back(static_cast<char>(*p & 0x7F));
    gSettings.world = cw::ParseMode(narrow.c_str(), cw::Mode::Screen) == cw::Mode::World;
    gSettings.stay = vr::settings_file::Int(L"Cinematics", L"worldStay", 1, path.c_str()) != 0;
    gSettings.shepardStays = vr::settings_file::Int(L"Cinematics", L"worldShepardStays", 1, path.c_str()) != 0;
    gSettings.dofOff = vr::settings_file::Int(L"Cinematics", L"worldDof", 0, path.c_str()) == 0;
    gSettings.lightingOff = gLightingOverride.value_or(vr::settings_file::Int(L"Cinematics", L"worldLighting", 0, path.c_str()) == 0);
    gSettings.nearPlane = vr::settings_file::Int(L"Cinematics", L"worldNearPlane", 1, path.c_str()) != 0;
    gSettings.blackMoves = vr::settings_file::Int(L"Cinematics", L"worldBlackMoves", 1, path.c_str()) != 0;
    gSettings.reachJoins = gReachJoinsOverride.value_or(vr::settings_file::Int(L"Cinematics", L"worldReachJoins", 1, path.c_str()) != 0);
    {
        wchar_t remote[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldRemoteShots", L"screen", remote, static_cast<DWORD>(std::size(remote)), path.c_str());
        gSettings.remoteScreen = gRemoteOverride.value_or(std::wstring_view(remote) != L"follow");
        gSettings.remoteShotM = std::clamp(static_cast<double>(vr::settings_file::Int(L"Cinematics", L"worldRemoteShotM", 30, path.c_str())), 5.0, 1000.0);
    }
    gSettings.lookEyes = vr::settings_file::Int(L"Cinematics", L"worldLookEyes", 1, path.c_str()) != 0;
    gSettings.glanceDeg = std::clamp(static_cast<double>(vr::settings_file::Int(L"Cinematics", L"worldGlanceDeg", 70, path.c_str())), 0.0, 180.0);
    gSettings.glanceKeepDeg = std::clamp(static_cast<double>(vr::settings_file::Int(L"Cinematics", L"worldGlanceKeepDeg", 85, path.c_str())), 0.0, 180.0);
    gSettings.lookRank = std::clamp(static_cast<std::int32_t>(vr::settings_file::Int(L"Cinematics", L"worldLookRank", 100, path.c_str())), 0, 99999);
    gCameraFile = vr::settings_file::Int(L"Cinematics", L"worldCamera", 0, path.c_str()) != 0;
    gSettings.stances = vr::settings_file::Int(L"Cinematics", L"worldStances", 0, path.c_str()) != 0;
    gSettings.walkAlong = vr::settings_file::Int(L"Cinematics", L"worldWalkAlong", 1, path.c_str()) != 0;
    auto const metres = [&](wchar_t const* key, double fallback, double low, double high) {
        wchar_t text[32] = {};
        vr::settings_file::String(L"Cinematics", key, L"", text, static_cast<DWORD>(std::size(text)), path.c_str());
        std::string narrow;
        for (wchar_t const* c = text; *c != 0; ++c) narrow.push_back(static_cast<char>(*c & 0x7F));
        return std::clamp(ini::Number(narrow).value_or(fallback), low, high);
    };
    gSettings.walkAlongSettings.pauseUnits = metres(L"worldWalkAlongPauseM", 3.0, 0.5, 30.0) * 100.0;
    gSettings.walkAlongSettings.resumeUnits = std::min(metres(L"worldWalkAlongResumeM", 1.5, 0.2, 30.0) * 100.0,
        gSettings.walkAlongSettings.pauseUnits);
    gSettings.walkAlongSettings.maxPauseS = metres(L"worldWalkAlongMaxS", 120.0, 0.0, 3600.0);
    gSettings.absentUnits = metres(L"worldAbsentM", 15.0, 0.0, 200.0) * 100.0;
    gSettings.absentSightUnits = gAbsentSightOverride.value_or(metres(L"worldAbsentSightM", 40.0, 0.0, 1000.0) * 100.0);
    {
        wchar_t place[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldStartPlace", L"scene", place, static_cast<DWORD>(std::size(place)), path.c_str());
        gSettings.startPlaceScene = gStartPlaceOverride.value_or(std::wstring_view(place) != L"player");
    }
    gSettings.seatAtMark = gSeatAtMarkOverride.value_or(metres(L"worldSeatAtMark", 1.0, 0.0, 1.0) != 0.0);
    gSettings.afterLoad = static_cast<int>(metres(L"worldAfterLoad", 2.0, 0.0, 2.0) + 0.5);
    gSettings.watch = gWatchOverride.value_or(metres(L"worldWatch", 0.0, 0.0, 1.0) != 0.0);
    gSettings.vantage = gVantageOverride.value_or(metres(L"worldVantage", 0.0, 0.0, 1.0) != 0.0);
    gSettings.vantageWalkUnits = gVantageReachOverride ? gVantageReachOverride->first : metres(L"worldVantageWalkM", 80.0, 1.0, 300.0) * 100.0;
    gSettings.vantageRiseUnits = gVantageReachOverride ? gVantageReachOverride->second : metres(L"worldVantageRiseM", 1.5, 0.0, 20.0) * 100.0;
    {
        wchar_t word[16] = {};
        vr::settings_file::String(L"Cinematics", L"worldNoPlace", L"screen", word, static_cast<DWORD>(std::size(word)), path.c_str());
        gSettings.noPlacePresence = gNoPlaceOverride.value_or(std::wstring_view(word) == L"presence");
    }
    // ME1's walking keys and limits (game/ConversationWorld's LoadSettings: worldMove 0..1, worldMoveLeashM 0..20, worldMoveSpeedMS
    // 0.2..4, worldMoveClearM 0..3, worldMoveTriggers 0..1); hard-coded on the sequels until research/97.
    gSettings.move = metres(L"worldMove", 1.0, 0.0, 1.0) != 0.0;
    gSettings.leashUnits = metres(L"worldMoveLeashM", 4.0, 0.0, 20.0) * 100.0;
    gSettings.speedUnitsPerS = metres(L"worldMoveSpeedMS", 1.4, 0.2, 4.0) * 100.0;
    gSettings.clearUnits = metres(L"worldMoveClearM", 0.7, 0.0, 3.0) * 100.0;
    // worldMoveTriggers: 0 none, 1 every trigger and volume (ME1's, its default), 2 only those the level's script listens to
    // (SequelWalk.inc; the sequels' default: in ME3's hubs 17-21 triggers and volumes stand within the circle and ME1's 1 stopped
    // the walk at a streaming volume after a metre, while the sequels had walked across them all until research/97).
    gSettings.moveTriggerMode = static_cast<int>(metres(L"worldMoveTriggers", 2.0, 0.0, 2.0) + 0.5);
    gSettings.moveTriggers = gSettings.moveTriggerMode != 0;
    wchar_t screen[16] = {};
    vr::settings_file::String(L"Cinematics", L"worldAutoScreen", L"on", screen, static_cast<DWORD>(std::size(screen)), path.c_str());
    std::wstring const screenWord(screen);
    gSettings.autoScreen = screenWord == L"off" || screenWord == L"0" ? 0 : screenWord == L"log" || screenWord == L"1" ? 1 : 2;
    wchar_t curated[256] = {};
    vr::settings_file::String(L"Cinematics", L"worldCuratedWalks", L"", curated, static_cast<DWORD>(std::size(curated)), path.c_str());
    gSettings.curated.clear();
    for (wchar_t const* p = curated; *p != 0; ++p) gSettings.curated.push_back(static_cast<char>(*p & 0x7F));
}

bool WorldWanted() {
    return gOverride >= 0 ? gOverride == 1 : gSettings.world;
}

#if defined(MEVR_GAME_LE3)
// The live conversation (ME3: the world's conversation manager's full conversation, not ended), as game/Thespian reads it.
ue3::Object* LiveConversation(ue3::Object* controller) {
    auto* const world = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    auto* const manager = world != nullptr && ue3::runtime::IsAlive(world) ? gManager.Read<ue3::Object*>(world).value_or(nullptr) : nullptr;
    ue3::Function* const function = gGetFull.Get();
    if (manager == nullptr || !ue3::runtime::IsAlive(manager) || function == nullptr) return nullptr;
    ue3::Params params(ue3::runtime::Get(), function);
    if (!params.Valid() || !ue3::runtime::Call(manager, function, params)) return nullptr;
    auto* const conversation = params.Return<ue3::Object*>().value_or(nullptr);
    return conversation != nullptr && ue3::runtime::IsAlive(conversation) && ue3::IsA(conversation, gControllerClass) &&
            !gEnded.ReadBool(conversation).value_or(true)
        ? conversation
        : nullptr;
}

// The dialogue wheel is up (game/Thespian's reader of the conversation handler, each game's own).
ue3::FieldRef gDisplayingWheel{"SFXGame.BioSFHandler_Conversation", "m_bDisplayingWheel", ue3::kEveryGame};
ue3::Object* WheelHandler(ue3::Object* controller) {
    static ue3::FunctionRef getHandler{"SFXGame.SFXGUIInteraction.GetConversationHandler", ue3::kEveryGame};
    auto* const manager = le3_gui::Manager();
    auto* const function = getHandler.Get();
    if (controller == nullptr || manager == nullptr || function == nullptr) return nullptr;
    ue3::Params params(ue3::runtime::Get(), function);
    if (!params.Valid() || !params.Set("oPlayerController", controller) || !ue3::runtime::Call(manager, function, params)) return nullptr;
    auto* const handler = params.Return<ue3::Object*>().value_or(nullptr);
    return handler != nullptr && ue3::runtime::IsAlive(handler) ? handler : nullptr;
}
bool WheelUp(ue3::Object* controller) {
    ue3::Object* const handler = WheelHandler(controller);
    return handler != nullptr && gDisplayingWheel.ReadBool(handler).value_or(false);
}

// One element's actor, guarded: the array's storage is the engine's.
bool ReadSpeaker(SpeakerData const* data, int i, ue3::Object** out) noexcept {
    __try {
        *out = data[i].actor;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The speakers' actors (the player's left out).
std::vector<ue3::Object*> Speakers(ue3::Object* conversation, ue3::Object* player) {
    std::vector<ue3::Object*> out;
    auto const list = gSpeakers.Read<ue3::TArray<SpeakerData>>(conversation);
    int const count = list && list->data != nullptr && list->count > 0 && list->count <= 32 ? list->count : 0;
    for (int i = 0; i < count; ++i) {
        ue3::Object* actor = nullptr;
        if (!ReadSpeaker(list->data, i, &actor)) break;
        if (actor != nullptr && actor != player && ue3::runtime::IsAlive(actor) &&
            std::find(out.begin(), out.end(), actor) == out.end()) {
            out.push_back(actor);
        }
    }
    // The speaker data lists only who has spoken (the Prothean's moment had its owner, Javik, and a bystander out of it: lane EXIT3,
    // 2026-11-20): the owner and who speaks or listens now (ME2's and ME1's reader), every actor the start found for its nodes, and
    // the extra participants. The one reading of ME3's scene people: game/ConversationExit takes it through ScenePeople.
    auto const add = [&](ue3::Object* actor) {
        if (actor != nullptr && actor != player && ue3::runtime::IsAlive(actor) && std::find(out.begin(), out.end(), actor) == out.end()) {
            out.push_back(actor);
        }
    };
    for (ue3::FieldRef* field : {&gOwner, &gSpeakerNow, &gListenerNow}) {
        add(field->Read<ue3::Object*>(conversation).value_or(nullptr));
    }
    if (auto const found = gFoundActors.ElementsOf(conversation, 32)) {
        for (std::int32_t i = 0; i < found->count; ++i) add(gFoundActor.Read<ue3::Object*>(found->At(i)).value_or(nullptr));
    }
    if (auto const extras = gExtraParticipants.ElementsOf(conversation, 32); extras && extras->stride == static_cast<std::int32_t>(sizeof(void*))) {
        for (std::int32_t i = 0; i < extras->count; ++i) add(*static_cast<ue3::Object* const*>(extras->At(i)));
    }
    return out;
}

// Shepard as the conversation has him (its player).
ue3::Object* ConversationPlayer(ue3::Object* conversation) {
    return gPlayer.Read<ue3::Object*>(conversation).value_or(nullptr);
}

// The conversation's data (its BioConversation: the name the presence table knows).
ue3::FieldRef gConvData{kController, "m_pConvData", ue3::kEveryGame};
ue3::Object* ConversationData(ue3::Object* controller) {
    ue3::Object* const data = gConvData.Read<ue3::Object*>(controller).value_or(nullptr);
    return data != nullptr && ue3::runtime::IsAlive(data) ? data : controller;
}
constexpr int kGameNumber = 3;
#else
// ME2: the world's current conversation (ME1's ConversationNow), in the conversation mode only (the caller asks the mode).
ue3::Object* LiveConversation(ue3::Object* controller) {
    auto* const world = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    auto* const conversation = world != nullptr && ue3::runtime::IsAlive(world) ? gCurrent.Read<ue3::Object*>(world).value_or(nullptr)
                                                                               : nullptr;
    return conversation != nullptr && ue3::runtime::IsAlive(conversation) && ue3::IsA(conversation, gControllerClass)
        ? conversation
        : nullptr;
}

ue3::Object* ConversationPlayer(ue3::Object* conversation) {
    return gPlayer.Read<ue3::Object*>(conversation).value_or(nullptr);
}

// ME2's conversation is its data too.
ue3::Object* ConversationData(ue3::Object* conversation) {
    return conversation;
}
constexpr int kGameNumber = 2;

// The dialogue wheel is up (game/Thespian's ME2 reader: the GUI manager's conversation handler).
ue3::FieldRef gDisplayingWheel{"SFXGame.BioSFHandler_Conversation", "m_bDisplayingWheel", ue3::kEveryGame};
ue3::Object* WheelHandler(ue3::Object* controller) {
    static ue3::FieldRef managerField{"Engine.PlayerController", "m_oCachedScaleFormManager", ue3::kEveryGame};
    static ue3::FunctionRef getHandler{"SFXGame.MassEffectGuiManager.GetConversationHandler", ue3::kEveryGame};
    auto* const manager = controller != nullptr ? managerField.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    auto* const function = getHandler.Get();
    if (manager == nullptr || !ue3::runtime::IsAlive(manager) || function == nullptr) return nullptr;
    ue3::Params params(ue3::runtime::Get(), function);
    if (!ue3::runtime::Call(manager, function, params)) return nullptr;
    auto* const handler = params.Return<ue3::Object*>().value_or(nullptr);
    return handler != nullptr && ue3::runtime::IsAlive(handler) ? handler : nullptr;
}
bool WheelUp(ue3::Object* controller) {
    ue3::Object* const handler = WheelHandler(controller);
    return handler != nullptr && gDisplayingWheel.ReadBool(handler).value_or(false);
}

// The people of the conversation (ME1's m_SpeakerList, its owner, the speaker and listener now), the player's left out.
std::vector<ue3::Object*> Speakers(ue3::Object* conversation, ue3::Object* player) {
    std::vector<ue3::Object*> out;
    auto const add = [&](ue3::Object* actor) {
        if (actor != nullptr && actor != player && ue3::runtime::IsAlive(actor) && std::find(out.begin(), out.end(), actor) == out.end()) {
            out.push_back(actor);
        }
    };
    if (auto const list = gSpeakerList.ElementsOf(conversation, 32)) {
        for (std::int32_t i = 0; i < list->count; ++i) {
            add(gSpeakerActor.Read<ue3::Object*>(list->At(i)).value_or(nullptr));
        }
    }
    add(gOwner.Read<ue3::Object*>(conversation).value_or(nullptr));
    add(gSpeakerNow.Read<ue3::Object*>(conversation).value_or(nullptr));
    add(gListenerNow.Read<ue3::Object*>(conversation).value_or(nullptr));
    return out;
}
#endif

// Shepard's head bone in the world (his pawn's mesh), or nullopt.
std::optional<engine::UnrealVector> HeadOf(ue3::Object* pawn) {
    ue3::Object* const mesh = pawn != nullptr ? player::Mesh(pawn) : nullptr;
    if (mesh == nullptr) return std::nullopt;
    static ue3::Object const* boneMesh = nullptr;
    static int bone = -1;
    ue3::Object const* const asset = player::SkeletalMesh(mesh);
    if (asset != boneMesh) {
        boneMesh = asset;
        bone = -1;
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            for (std::size_t i = 0; i < skeleton->names.size(); ++i) {
                if (skeleton->names[i] == "Head") {
                    bone = static_cast<int>(i);
                    break;
                }
            }
        }
    }
    return bone >= 0 ? engine::skeleton::BoneLocation(mesh, bone, engine::skeleton::Space::World) : std::nullopt;
}

bool LineOfSight(ue3::Object* from, ue3::Vector const& start, ue3::Vector const& end) {
    ue3::Function* const trace = gFastTrace.Get();
    if (from == nullptr || trace == nullptr) return true;
    ue3::Params p(ue3::runtime::Get(), trace);
    if (!p.Valid() || !p.Set("TraceEnd", end) || !p.Set("TraceStart", start)) return true;
    ue3::runtime::Call(from, trace, p);
    return p.ReturnBool().value_or(true);
}

bool InSight(ue3::Object* from, ue3::Vector const& eyes, ue3::Vector const& target) {
    ue3::Vector const above{target.x, target.y, target.z + 80.0f};
    ue3::Vector const high{eyes.x, eyes.y, eyes.z + 60.0f};
    return LineOfSight(from, eyes, target) || LineOfSight(from, eyes, above) || LineOfSight(from, high, above);
}

double Distance(ue3::Vector const& a, ue3::Vector const& b) {
    double const dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// What stands between two places (research/96, start positions against the drawn scene): the first actor a trace from `from` to
// `to` meets that is not a pawn (people are walked round; a door, a wall's static mesh, the level's own geometry are not), by
// name, and how far along. Engine.Actor.Trace with bTraceActors (a door is an actor), from `tracer` (ignored by its own trace).
struct Blocker {
    std::string name;
    double units = -1.0;
};
// (One for the three games since lane WALK2: game/ConversationWalk's, the walk guard's walls' line.)
Blocker BlockerBetween(ue3::Object* tracer, ue3::Vector const& from, ue3::Vector const& to,
    std::optional<ue3::Vector> extent = std::nullopt) {
    conversation_walk::Blocker const b = conversation_walk::BlockerBetween(tracer, from, to, extent);
    return {b.name, b.units};
}

// Each game's look-at chain (whom a person looks at, the game's call to change it).
#include "game/SequelLook.inc"

// Where the player's eyes are drawn this tick (the held frame's head), in a held scene.
std::optional<ik::Vec3> gDrawnEyes;

ik::Vec3 V(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}

// ---- What is drawn and where heads point (ME1's records, research/69 "Obvious bugs, measured" and "Stances from above") -----
ue3::FieldRef gCompLastRender{"Engine.PrimitiveComponent", "LastRenderTime", ue3::kEveryGame};
ue3::FieldRef gWorldSeconds{"Engine.WorldInfo", "TimeSeconds", ue3::kEveryGame};
ue3::FieldRef gWorldPawns{"Engine.WorldInfo", "PawnList", ue3::kEveryGame};
ue3::FieldRef gNextPawn{"Engine.Pawn", "NextPawn", ue3::kEveryGame};
ue3::FieldRef gActorHiddenRead{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FieldRef gMeshHiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
ue3::FunctionRef gPrimitiveSetHidden{"Engine.PrimitiveComponent.SetHidden", ue3::kEveryGame};

// A pawn's head bone: its world place and axes (ME1's HeadOf; cached per skeletal mesh asset).
struct HeadPose {
    ik::Vec3 at;
    ik::Vec3 axis[3];
};
std::map<ue3::Object const*, int> gHeadBones;

std::optional<HeadPose> HeadPoseOf(ue3::Object* actor) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor) || !IsPerson(actor)) return std::nullopt;
    ue3::Object* const mesh = PersonMesh(actor);
    ue3::Object const* const asset = mesh != nullptr ? player::SkeletalMesh(mesh) : nullptr;
    if (asset == nullptr) return std::nullopt;
    auto it = gHeadBones.find(asset);
    if (it == gHeadBones.end()) {
        int index = -1;
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            for (std::size_t i = 0; i < skeleton->names.size() && index < 0; ++i) {
                if (ini::Lower(skeleton->names[i]) == "head") index = static_cast<int>(i);
            }
        }
        it = gHeadBones.emplace(asset, index).first;
    }
    int const bone = it->second;
    auto const bases = engine::skeleton::SpaceBases(mesh);
    if (bone < 0 || static_cast<std::size_t>(bone) >= bases.size()) return std::nullopt;
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
    ik::Transform const t = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(bone)]);
    HeadPose h;
    h.at = ik::TransformPoint(toWorld, t.translation);
    ik::Vec3 const units[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int a = 0; a < 3; ++a) {
        h.axis[a] = ik::Normalize(ik::TransformDirection(toWorld, ik::Rotate(t.rotation, units[a])), units[a]);
    }
    return h;
}

// Shepard's head where the scene animates him (arm IK's animated head, before the body follower slides his drawn body under the
// player: ME1's MarkHeadOf), else his head bone as drawn.
std::optional<ik::Vec3> ShepardSceneHead(ue3::Object* pawn) {
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn)) return std::nullopt;
    if (auto const animated = arm_ik::AnimatedHeadComponent()) {
        if (ue3::Object* const mesh = player::Mesh(pawn)) return ik::TransformPoint(engine::skeleton::LocalToWorld(mesh), *animated);
    }
    if (auto const head = HeadPoseOf(pawn)) return head->at;
    return std::nullopt;
}

// Shepard's place in a held scene, at a pawn's Location height: his pawn's; with his pawn parked at the world's origin (an imported
// cutscene keeps every move track at the origin and carries each actor's place in its animation's root bone: research/85 "Why the
// root positions"), his animated head's place over the floor (the sequels' standing head bone about 0.76 m over his pawn's place).
// Nothing while parked with no animated head, or with one still at the origin.
bool ParkedAtOrigin(ue3::Vector const& at) {
    return std::abs(at.x) + std::abs(at.y) + std::abs(at.z) < 1.0f;
}

std::optional<ue3::Vector> ScenePlaceOfShepard(ue3::Object* pawn, ue3::Vector const& at) {
    if (!ParkedAtOrigin(at)) return at;
    std::optional<ik::Vec3> const head = ShepardSceneHead(pawn);
    if (!head || std::abs(head->x) + std::abs(head->y) < 100.0) return std::nullopt;
    constexpr double kHeadOverPlaceUnits = 76.0;
    return ue3::Vector{static_cast<float>(head->x), static_cast<float>(head->y), static_cast<float>(head->z - kHeadOverPlaceUnits)};
}

// The face's axis of a head bone (ME1's is the bone's X). [verify] on ME2's and ME3's skeletons: the records also give each
// axis's angle to where the game's look-at chain aims (`faceAxesToAimDeg`), the measure that names the face.
constexpr int kFaceAxis = 0;

double AngleDeg(ik::Vec3 const& a, ik::Vec3 const& b) {
    double const na = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z), nb = std::sqrt(b.x * b.x + b.y * b.y + b.z * b.z);
    if (na < 1e-6 || nb < 1e-6) return 0.0;
    double const c = std::clamp((a.x * b.x + a.y * b.y + a.z * b.z) / (na * nb), -1.0, 1.0);
    return std::acos(c) * (180.0 / 3.14159265358979323846);
}

// The world's clock (WorldInfo.TimeSeconds: what LastRenderTime is written in).
std::optional<double> WorldNowS(ue3::Object* controller) {
    ue3::Object* const world = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    auto const t = world != nullptr && ue3::runtime::IsAlive(world) ? gWorldSeconds.Read<float>(world) : std::nullopt;
    return t ? std::optional<double>(*t) : std::nullopt;
}

// Seconds since a view last drew a mesh (PrimitiveComponent.LastRenderTime: the frustum, occlusion and hide flags all leave it
// behind).
std::optional<double> DrawnAgoS(ue3::Object* controller, ue3::Object* mesh) {
    if (mesh == nullptr || !ue3::runtime::IsAlive(mesh)) return std::nullopt;
    auto const now = WorldNowS(controller);
    auto const last = gCompLastRender.Read<float>(mesh);
    if (!now || !last) return std::nullopt;
    return *now - *last;
}

// Whether a world point stands inside the head's view (ME1's InHeadView: 35 degrees each way across), nullopt without a view
// frame. Up and down the sequels' eye images are narrower than ME1's near-square ones: ME2 renders 16:9 (4352x2448: 0.70 x 9/16),
// ME3 3072x2216 (0.70 x 0.72). With ME1's 35 degrees there, Samara kneeling 29 degrees under a level gaze on the Normandy read
// "in sight" and "never drawn": she was below the picture, and drawn the moment the head looked down (2026-11-20).
#if defined(MEVR_GAME_LE3)
constexpr double kInViewUpDown = 0.70 * 2216.0 / 3072.0;
#else
constexpr double kInViewUpDown = 0.70 * 9.0 / 16.0;
#endif
std::optional<bool> InHeadView(ik::Vec3 const& p) {
    auto const frame = view_anchor::Current();
    if (!frame) return std::nullopt;
    XrVector3f const t = engine::ToTracking(*frame, engine::UnrealVector{p.x, p.y, p.z});
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    ik::Vec3 const v = ik::Rotate(toHead, {t.x - head.position.x, t.y - head.position.y, t.z - head.position.z});
    return v.z < -0.05 && std::abs(v.x) <= -0.70 * v.z && std::abs(v.y) <= -kInViewUpDown * v.z;
}

// The world's pawns, stopping at the first dead entry (a level torn down under a scene leaves freed pawns in the list: ME1's
// LivePawns).
std::vector<ue3::Object*> LivePawns(ue3::Object* controller) {
    std::vector<ue3::Object*> out;
    ue3::Object* const world = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    if (world == nullptr || !ue3::runtime::IsAlive(world)) return out;
    int guard = 0;
    for (ue3::Object* p = gWorldPawns.Read<ue3::Object*>(world).value_or(nullptr); p != nullptr && guard < 512;
         p = gNextPawn.Read<ue3::Object*>(p).value_or(nullptr), ++guard) {
        if (!ue3::runtime::IsAlive(p)) break;
        out.push_back(p);
    }
    return out;
}

// ME3's stunt actors in the player's world, found by a scan of the objects at most once a second (game/Hair's way).
std::vector<ue3::Object*> StuntActors(ue3::Object* controller) {
#if defined(MEVR_GAME_LE3)
    static std::vector<ue3::Object*> found;
    static std::uint64_t nextMs = 0;
    static ue3::Object const* scannedWorld = nullptr;
    ue3::Object* const world = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    std::uint64_t const now = GetTickCount64();
    if (world != scannedWorld || now >= nextMs) {
        scannedWorld = world;
        nextMs = now + 1000;
        found.clear();
        ue3::Class* const cls = gStuntClass.Get();
        ue3::Reflection& r = ue3::runtime::Get();
        for (std::int32_t i = 0, n = cls != nullptr && world != nullptr ? r.ObjectCount() : 0; i < n; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o != nullptr && r.IsAlive(o) && r.IsA(o, cls) && gActorWorldInfo.Read<ue3::Object*>(o).value_or(nullptr) == world) {
                found.push_back(o);
            }
        }
    }
    std::vector<ue3::Object*> out;
    for (ue3::Object* const o : found) {
        if (ue3::runtime::IsAlive(o)) out.push_back(o);
    }
    return out;
#else
    (void)controller;
    return {};
#endif
}

// The world's people: its pawns, and ME3's stunt actors.
std::vector<ue3::Object*> LivePeople(ue3::Object* controller) {
    std::vector<ue3::Object*> out = LivePawns(controller);
    for (ue3::Object* const o : StuntActors(controller)) out.push_back(o);
    return out;
}

// The people shown within `units` of a point (a moment's people: everyone near), nearest first, at most `most`. `hidden`: the
// hidden ones too (a moment's records: who it hides and shows again in the player's sight, research/119 section 5.2).
std::vector<ue3::Object*> NearPawns(ue3::Object* controller, ik::Vec3 const& at, double units, std::size_t most, bool hidden = false) {
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    std::vector<std::pair<double, ue3::Object*>> found;
    for (ue3::Object* const o : LivePeople(controller)) {
        if (o == pawn || !IsPerson(o) || (!hidden && gActorHiddenRead.ReadBool(o).value_or(true))) continue;
        auto const p = player::Location(o);
        if (!p) continue;
        double const d = std::hypot(p->x - at.x, p->y - at.y);
        if (d <= units) found.push_back({d, o});
    }
    std::sort(found.begin(), found.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    std::vector<ue3::Object*> out;
    for (auto const& [d, o] : found) {
        if (out.size() >= most) break;
        out.push_back(o);
    }
    return out;
}

// ---- The eyes stand-in (ME1's StepEyes, worldLookEyes; core cw::EyesStandIn): a look-at target of the game's own kind
// (SFXGame.BioLookAtTarget, made once, kept at the player's drawn VR eyes) takes Shepard's place while worldLookEyes is on:
// each look the game aims at Shepard's pawn (or ConversationPlayer) is moved to it at its own rank (ME2: BioPawn.SetLookAtTarget;
// ME3: SFXModule_LookAt.ChangeTarget), and given back when the stand-in turns off or the scene ends.
ue3::ClassRef gEyesClass{"SFXGame.BioLookAtTarget", ue3::kEveryGame};
ue3::FunctionRef gActorSpawn{"Engine.Actor.Spawn", ue3::kEveryGame};
ue3::FieldRef gActorStatic{"Engine.Actor", "bStatic", ue3::kEveryGame};
ue3::FieldRef gActorNoDelete{"Engine.Actor", "bNoDelete", ue3::kEveryGame};
struct EyesState {
    struct Touched {
        ue3::Kept actor;
        ue3::Kept original;      // shepard or conversationPlayer, restored on GiveBackEyes
    };
    ue3::Kept target;            // the BioLookAtTarget (alive across scenes; made again after a level change)
    bool failed = false;         // could not be made (logged once)
    bool on = false;             // this tick: the drawn-eyes target stands in for Shepard
    unsigned swapped = 0;        // looks moved to the eyes (this scene)
    unsigned refused = 0;        // ... the game kept its own
    unsigned given = 0;          // ... given back to him
    double gapUnits = -1.0;      // his head from the drawn eyes, flat, last step
    std::vector<void const*> logged;
    std::vector<Touched> touched;  // actors whose look we moved, kept so GiveBackEyes works even if gC.controller dies
};
EyesState gEyesState;
std::optional<bool> gEyesOverride;  // `mevr convo eyes on|off` (an A/B); unset: [Cinematics] worldLookEyes

ue3::Object* EnsureEyes(ue3::Object* controller, ik::Vec3 const& at, EyesState& state = gEyesState) {
    if (ue3::Object* const live = state.target.Live()) return live;
    if (state.failed) return nullptr;
    ue3::Class* const cls = gEyesClass.Get();
    ue3::Function* const spawn = gActorSpawn.Get();
    if (controller == nullptr || cls == nullptr || spawn == nullptr) {
        state.failed = true;
        log::Warn("conversation world: eyes: no BioLookAtTarget class or Actor.Spawn: heads keep looking at Shepard's body");
        return nullptr;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* defaults = nullptr;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n && defaults == nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.ClassOf(o) == cls && (r.FlagsOf(o) & 0x200) != 0) defaults = o;  // RF_ClassDefaultObject
    }
    bool const wasStatic = defaults != nullptr && gActorStatic.ReadBool(defaults).value_or(false);
    bool const wasNoDelete = defaults != nullptr && gActorNoDelete.ReadBool(defaults).value_or(false);
    if (wasStatic) gActorStatic.WriteBool(defaults, false);      // journalled by FieldRef; put back right after the spawn
    if (wasNoDelete) gActorNoDelete.WriteBool(defaults, false);
    ue3::Params p(r, spawn);
    p.Set("SpawnClass", cls);
    p.Set("SpawnOwner", controller);
    p.Set("SpawnLocation", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)});
    p.SetBool("bNoCollisionFail", true);
    ue3::runtime::Call(controller, spawn, p);
    if (wasStatic) gActorStatic.WriteBool(defaults, true);
    if (wasNoDelete) gActorNoDelete.WriteBool(defaults, true);
    ue3::Object* const made = p.Return<ue3::Object*>().value_or(nullptr);
    if (made == nullptr || !ue3::IsA(made, gEyesClass)) {
        state.failed = true;
        log::Warn("conversation world: eyes: Actor.Spawn made no BioLookAtTarget (defaults{}{}): heads keep looking at Shepard's body",
            wasStatic ? " bStatic" : "", wasNoDelete ? " bNoDelete" : "");
        return nullptr;
    }
    state.target = ue3::Kept(made);
    log::Info("conversation world: eyes: a look-at target made for the player's eyes ({})", ue3::runtime::FullName(made));
    return made;
}

bool PutEyesAt(ue3::Object* eyes, ik::Vec3 const& at) {
    ue3::Function* const setLocation = gSetLocation.Get();
    if (eyes == nullptr || setLocation == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), setLocation);
    return p.Valid() && p.Set("NewLocation", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)}) &&
        ue3::runtime::Call(eyes, setLocation, p);
}

#if defined(MEVR_GAME_LE2)
struct PortraitGaze {
    ue3::Kept actor;
    ue3::Kept original;
    std::int32_t rank = 0;
};
PortraitGaze gPortraitGaze;
EyesState gPortraitTarget;

// A desktop portrait uses the same native look-at target as first-person dialogue.
std::string PortraitGazeConsole(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string action, extra;
    words >> action;
    if (action == "off" && !(words >> extra)) {
        auto* const actor = gPortraitGaze.actor.Live();
        auto* const eyes = gPortraitTarget.target.Live();
        if (actor != nullptr && eyes != nullptr && LookOf(actor).target == eyes)
            SetLookRanked(actor, gPortraitGaze.original.Live(), gPortraitGaze.rank);
        gPortraitGaze = {};
        return "portrait gaze: released";
    }
    if (action == "status" && !(words >> extra)) {
        auto* const actor = gPortraitGaze.actor.Live();
        LookNow const look = LookOf(actor);
        if (!look.known) return "portrait gaze: no active actor";
        std::string const aim = look.aim ? std::format(" aim=({:.2f} {:.2f} {:.2f})",
            look.aim->x, look.aim->y, look.aim->z) : " aim=unavailable";
        return std::format("portrait gaze: {} target={} rank={}{}", ue3::runtime::FullName(actor),
            ue3::runtime::FullName(look.target), look.rank, aim);
    }
    ik::Vec3 at{};
    if (action.empty() || !(words >> at.x >> at.y >> at.z) || (words >> extra) ||
        !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
        return "usage: mevr convo portrait-gaze <exact pawn path> X Y Z | status | off";
    auto& reflection = ue3::runtime::Get();
    ue3::Object* actor = nullptr;
    for (int i = 0, count = reflection.ObjectCount(); i < count; ++i) {
        auto* const candidate = reflection.ObjectAt(i);
        if (candidate == nullptr || !reflection.IsAlive(candidate) || !player::IsBioPawn(candidate)) continue;
        std::string const full = reflection.FullName(candidate);
        auto const separator = full.find(' ');
        if (separator == std::string::npos || full.substr(separator + 1) != action) continue;
        if (actor != nullptr) return "portrait gaze: pawn path is ambiguous";
        actor = candidate;
    }
    if (actor == nullptr) return "portrait gaze: could not match the pawn path";
    LookNow const look = LookOf(actor);
    auto const location = player::Location(actor);
    if (!location || std::hypot(at.x - location->x, at.y - location->y, at.z - location->z) > 500.0)
        return "portrait gaze: target is outside the portrait area";
    if (auto* const previous = gPortraitGaze.actor.Live(); previous != nullptr && previous != actor)
        return "portrait gaze: release the previous actor first";
    auto* const eyes = EnsureEyes(player::Controller(), at, gPortraitTarget);
    if (eyes == nullptr || !PutEyesAt(eyes, at)) return "portrait gaze: could not place the look-at target";
    auto const rank = look.known ? look.rank : 100;
    if (!SetLookRanked(actor, eyes, rank) || LookOf(actor).target != eyes)
        return look.known ? "portrait gaze: the pawn did not acquire the target" :
            "portrait gaze: the pawn did not initialize a native look-at chain";
    if (look.target != eyes) gPortraitGaze = {ue3::Kept(actor), ue3::Kept(look.target), rank};
    return PortraitGazeConsole("status");
}
#endif

// Every look at the eyes back to its original Shepard target, at its own rank.
void GiveBackEyes(std::vector<ue3::Object*> const& people, ue3::Object* shepard, char const* why) {
    ue3::Object* const eyes = gEyesState.target.Live();
    if (eyes == nullptr) {
        gEyesState.touched.clear();
        return;
    }
    unsigned given = 0;
    std::vector<ue3::Object*> done;
    auto const giveBack = [&](ue3::Object* actor, ue3::Object* orig) {
        if (actor == nullptr || !ue3::runtime::IsAlive(actor)) return;
        if (std::find(done.begin(), done.end(), actor) != done.end()) return;
        done.push_back(actor);
        LookNow const look = LookOf(actor);
        if (!look.known || look.target != eyes) return;
        ue3::Object* const back = orig != nullptr && ue3::runtime::IsAlive(orig) ? orig : shepard;
        if (back != nullptr && ue3::runtime::IsAlive(back) && SetLookRanked(actor, back, look.rank)) ++given;
    };
    for (EyesState::Touched const& t : gEyesState.touched) giveBack(t.actor.Live(), t.original.Live());
    for (ue3::Object* const actor : people) giveBack(actor, shepard);
    gEyesState.touched.clear();
    gEyesState.given += given;
    if (given != 0) {
        log::Info("conversation world: eyes: {} look{} at the player's eyes given back to Shepard ({})", given, given == 1 ? "" : "s", why);
    }
}

// One step (each tick of a held conversation or moment, after the drawn eyes are known): `people` are whose looks it may move.
void EyesStep(ue3::Object* controller, std::vector<ue3::Object*> const& people, std::optional<ik::Vec3> const& drawnEyes,
    char const* scene, std::uint32_t serial) {
    ue3::Object* const shepard = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Object* const conversationPlayer = gC.on && gC.controller != nullptr && ue3::runtime::IsAlive(gC.controller)
        ? ConversationPlayer(gC.controller) : nullptr;
    bool const wanted = gEyesOverride.value_or(gSettings.lookEyes);
    std::optional<ik::Vec3> const head = ShepardSceneHead(shepard);
    gEyesState.gapUnits = head && drawnEyes ? std::hypot(head->x - drawnEyes->x, head->y - drawnEyes->y) : -1.0;
    bool const away = wanted && drawnEyes && cw::EyesStandIn(gEyesState.on, gEyesState.gapUnits);
    if (!away) {
        if (gEyesState.on) {
            gEyesState.on = false;
            GiveBackEyes(people, shepard, wanted ? "Shepard's head is with the player's eyes again" : "the stand-in is off");
        }
        return;
    }
    ue3::Object* const eyes = EnsureEyes(controller, *drawnEyes);
    if (eyes == nullptr) {
        gEyesState.on = false;
        return;
    }
    PutEyesAt(eyes, *drawnEyes);  // where the player's eyes are drawn (the head's tracking in it), not the game's camera
    if (!gEyesState.on) {
        gEyesState.on = true;
        if (gEyesState.gapUnits >= 0.0) {
            log::Info("conversation world: {} {}: eyes: Shepard's head stands {:.2f} m from the player's drawn eyes: heads that look at him "
                      "look at the player's eyes", scene, serial, gEyesState.gapUnits / 100.0);
        } else {
            log::Info("conversation world: {} {}: eyes: heads that look at Shepard look at the player's drawn eyes", scene, serial);
        }
    }
    for (ue3::Object* const actor : people) {
        if (actor == nullptr || actor == shepard || actor == conversationPlayer || !ue3::runtime::IsAlive(actor)) continue;
        LookNow const look = LookOf(actor);
        bool const atShepard = look.target != nullptr &&
            (look.target == shepard || (conversationPlayer != nullptr && look.target == conversationPlayer));
        if (!look.known || !atShepard) continue;
        bool const moved = SetLookRanked(actor, eyes, look.rank) && LookOf(actor).target == eyes;
        if (moved) {
            ++gEyesState.swapped;
            bool tracked = false;
            for (EyesState::Touched& t : gEyesState.touched) {
                if (t.actor.Live() == actor) {
                    t.original = ue3::Kept(look.target);
                    tracked = true;
                    break;
                }
            }
            if (!tracked) gEyesState.touched.push_back({ue3::Kept(actor), ue3::Kept(look.target)});
        } else {
            ++gEyesState.refused;
        }
        if (std::find(gEyesState.logged.begin(), gEyesState.logged.end(), actor) == gEyesState.logged.end()) {
            gEyesState.logged.push_back(actor);
            log::Info("conversation world: {} {}: eyes: {}'s look at Shepard (rank {}) {}", scene, serial, ue3::runtime::FullName(actor),
                look.rank, moved ? "moved to the player's eyes" : "could not be moved (the game kept its own)");
        }
    }
}

// The scene's end: every look given back, the counts logged.
void EyesEnd(ue3::Object* controller, std::vector<ue3::Object*> const& people, char const* scene, std::uint32_t serial) {
    if (gEyesState.on) GiveBackEyes(people, controller != nullptr ? player::Pawn(controller) : nullptr, "the scene ended");
    if (gEyesState.swapped + gEyesState.refused != 0) {
        log::Info("conversation world: {} {}: eyes: {} looks moved to the player's eyes, {} kept by the game, {} given back", scene, serial,
            gEyesState.swapped, gEyesState.refused, gEyesState.given);
    }
    gEyesState.on = false;
    gEyesState.swapped = gEyesState.refused = gEyesState.given = 0;
    gEyesState.logged.clear();
    gEyesState.touched.clear();
}

// The first-person eyes from Shepard's head bone (ME1's eyeFromHead; core cw::NoteEyeFromHead): learned on foot from the game's
// own first-person camera (its POV, before the renderer adds the head's lean from the recenter point) against his animated head
// bone, with the head at the recenter point. The slice's 8 forward and 4 up put the eyes inside Shepard's shoulders (Tali's
// conversation, research/le2-conversations-in-world.md 6.6). Each game's fallback is its on-foot measure on the fake headset
// (arm IK's "first person camera vs Shepard's head bone" with the headset at the recenter point): ME2 24 forward, 13 up
// (2026-11-14, lanes B to F); ME3 34 forward, 5 up (lane FPC4, 2026-11-20, the Citadel's embassies: 33.1..34.3 forward,
// -2.9..0.0 right, 4.9..9.5 up). The head is the animated one (ShepardSceneHead): the drawn head bone on foot is the body
// follower's and body scale's (the fake headset's 1.75 m eye against ME3's Shepard scaled it up: 976 samples read the camera
// 27 units under the drawn head, 2026-11-20).
#if defined(MEVR_GAME_LE3)
constexpr cw::Vec3 kEyeFromHeadFallback{34.0, 0.0, 5.0};
#else
constexpr cw::Vec3 kEyeFromHeadFallback{24.0, 0.0, 13.0};
#endif
cw::EyeFromHead gEyeFromHead;
std::uint64_t gEyeFromHeadLogMs = 0;

ue3::Vector EyeAtHead(engine::UnrealVector const& head, ue3::Rotator const& facing) {
    engine::Basis const basis = engine::ToBasis(engine::UnrealRotation{0, facing.yaw, 0});
    cw::Vec3 const e = cw::EyeFromHeadOr(gEyeFromHead, kEyeFromHeadFallback);
    return {static_cast<float>(head.x + basis.forward.x * e.x + basis.right.x * e.y),
        static_cast<float>(head.y + basis.forward.y * e.x + basis.right.y * e.y), static_cast<float>(head.z + e.z)};
}

// On foot (mode 0), the first-person camera the pawn's: one sample of the eyes from his head bone (the lean must be near zero:
// the body follower slides the body with it).
void LearnEyeFromHead(ue3::Object* pawn, ue3::Vector const& povLocation, ue3::Rotator const& povRotation,
    std::optional<engine::UnrealVector> const& head) {
    if (!head || pawn == nullptr || !player::FloorLockSample().cameraOwned) return;
    vr::host_view::State const view = vr::host_view::Latest();
    if (!view.valid) return;
    double const lean = std::sqrt(static_cast<double>(view.offsetForward) * view.offsetForward +
        static_cast<double>(view.offsetRight) * view.offsetRight + static_cast<double>(view.offsetUp) * view.offsetUp);
    engine::Basis const basis = engine::ToBasis(engine::UnrealRotation{0, povRotation.yaw, 0});
    double const dx = povLocation.x - head->x, dy = povLocation.y - head->y, dz = povLocation.z - head->z;
    cw::Vec3 const sample{dx * basis.forward.x + dy * basis.forward.y, dx * basis.right.x + dy * basis.right.y, dz};
    if (!cw::NoteEyeFromHead(gEyeFromHead, sample, lean)) return;
    std::uint64_t const now = GetTickCount64();
    if (gEyeFromHead.samples == 1 || now - gEyeFromHeadLogMs >= 60000) {
        gEyeFromHeadLogMs = now;
        log::Info("conversation world: on foot the first-person eyes are {:.1f} forward, {:.1f} right, {:.1f} up from Shepard's head "
                  "bone ({} samples at the recenter point; a scene held at his mark puts the eyes there)",
            gEyeFromHead.eye.x, gEyeFromHead.eye.y, gEyeFromHead.eye.z, gEyeFromHead.samples);
    }
}

// The old rule (ME1's research/69 item 44; core cw::EyeHeightStep), kept only as the broken run `mevr convo eyeheight old` (the
// before of item 50, as ME1's): while the conversation is held, the drawn eye centre (the host's view.centreZ: the held place plus
// the head's own lean) was eased to Shepard's cylinder floor plus the player's live STAGE eye, 1 m/s for the opening's first
// 1.5 s, 0.3 m/s after.
ue3::FieldRef gPawnCylinder{"Engine.Pawn", "CylinderComponent", ue3::kEveryGame};
ue3::FieldRef gCylinderHeight{"Engine.CylinderComponent", "CollisionHeight", ue3::kEveryGame};
ue3::FieldRef gCylinderRadius{"Engine.CylinderComponent", "CollisionRadius", ue3::kEveryGame};  // the walk-in carry's way (research/110)
bool gEyeHeightOld = false;  // `mevr convo eyeheight old`: the broken run (the old easing, no held lock)
bool gHeldWordSet = false;   // this tick said the held view's word (else Tick's end says None)
vr::floor_lock::HeldStand gHeldStandLogged = vr::floor_lock::HeldStand::None;
void StepEyeHeight(ue3::Object* pawn, std::uint64_t now, double dt) {
    if (pawn == nullptr || !gEyeHeightOld) return;
    vr::host_view::State const view = vr::host_view::Latest();
    if (!view.valid || !view.centreValid) return;
    ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const height = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder) : std::nullopt;
    if (!height || !(*height > 0.0f && *height < 300.0f)) return;
    cw::EyeHeightFacts facts;
    facts.floorZ = static_cast<double>(gC.pin.z) - *height;  // Shepard is kept on the pin (his pawn's place)
    facts.eyeM = view.stageEyeM;
    facts.drawnZ = view.centreZ;
    facts.unitsPerMeter = view.unitsPerMeter > 0.0f ? view.unitsPerMeter : 100.0;
    facts.dtS = dt;
    facts.opening = now - gC.placedMs < 1500;
    double const step = cw::EyeHeightStep(facts);
    if (step == 0.0) return;
    gC.eyeOffset.z += static_cast<float>(step);
    gC.eyeFixUnits += std::abs(step);
    double const err = facts.floorZ + facts.eyeM * facts.unitsPerMeter - facts.drawnZ;
    if (!gC.eyeFixLogged && std::abs(err) > 3.0) {
        gC.eyeFixLogged = true;
        log::Info("conversation world: conversation {}: the drawn eyes are {:.2f} m over the floor under Shepard, the player's {:.2f} m: "
                  "the view goes {} by {:.2f} m", gC.serial, (facts.drawnZ - facts.floorZ) / facts.unitsPerMeter, facts.eyeM,
            err > 0 ? "up" : "down", std::abs(err) / facts.unitsPerMeter);
    }
}

// The held view's height is the player's on foot (ME1's StepHeldHeight, game/ConversationWorld; the owner, 2026-11-30;
// research/69 item 50): each tick that holds the view in the world says to the host what it stands on (core
// vr::floor_lock::StandFor: at Shepard, apart from him, or nothing while the seat sets the eye), and the host's floor lock draws the
// eyes at that floor plus the live STAGE eye every frame; the held place's height (`eyeOffset.z` over `base`, the pin or the
// moment's feet) is set to where that puts it (vr::floor_lock::HeldBaseZ), so a stand-down starts level.
void StepHeldHeight(ue3::Object* pawn, vr::floor_lock::HeldFacts const& facts, ue3::Vector const& base, ue3::Vector& eyeOffset,
    ue3::Rotator const& facing, char const* kind, std::uint32_t serial) {
    namespace fl = vr::floor_lock;
    gHeldWordSet = true;
    auto const half = pawn != nullptr ? player::CollisionHalfHeight(pawn) : std::nullopt;
    fl::HeldStand const stand = half ? fl::StandFor(facts) : fl::HeldStand::None;
    double const floor = static_cast<double>(base.z) - half.value_or(0.0);
    player::SetHeldView(stand, floor, !gEyeHeightOld);
    if (stand != gHeldStandLogged) {
        log::Info("conversation world: {} {}: the held view stands {}{}", kind, serial, fl::Name(stand),
            stand == fl::HeldStand::None ? (facts.shown ? " (seated: the seat sets the eye)" : "")
            : gEyeHeightOld ? ": its height the old rule's (mevr convo eyeheight old)" : ": its height the floor lock's on foot, every frame");
        gHeldStandLogged = stand;
    }
    vr::host_view::State const view = vr::host_view::Latest();
    if (stand == fl::HeldStand::None || gEyeHeightOld || !view.valid) return;
    engine::Basis const basis = engine::ToBasis(engine::UnrealRotation{facing.pitch, facing.yaw, facing.roll});
    double const commonZ = basis.right.z * view.offsetRight + basis.up.z * view.offsetUp + basis.forward.z * view.offsetForward;
    if (auto const z = fl::HeldBaseZ(floor, view.stageEyeM, view.unitsPerMeter, commonZ)) {
        eyeOffset.z = static_cast<float>(*z - base.z);
    }
}

// The tracking frame of the held view (view_anchor's FromHost with the held POV in the game camera's place).
std::optional<engine::TrackingFrame> HeldFrame() {
    vr::host_view::State const view = vr::host_view::Latest();
    if (!view.valid) return std::nullopt;
    return engine::FromCameraView(engine::UnrealVector{gC.held.x, gC.held.y, gC.held.z},
        engine::UnrealRotation{gC.facing.pitch, gC.facing.yaw, gC.facing.roll}, {view.lookPitch, view.lookYaw, 0},
        {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
}

// The subtitle under the speaker and the wheel in front (ME1's placement; the host's plugin/ConversationUi draws them).
#include "game/SequelConversationUi.inc"

// The floor marker for the host (tracking space), when one shows.
struct MarkerOut {
    bool on = false;
    cw::MarkerNeed need = cw::MarkerNeed::None;
    XrVector3f at{};
    float alpha = 0.0f;
};

// The host's state for a view held in the world (a conversation, or a moment's: the same HostServices v33 state).
void PublishHeld(conversation_world::Link const& link, ue3::Object* controller, std::uint32_t serial, std::uint32_t cut,
    ue3::Vector const& held, ue3::Rotator const& facing, float fov, MarkerOut const& marker = {}, bool conversation = false) {
    if (link.publish == nullptr) return;
    cw::State s{};
    if (conversation) FillConversationUi(controller, s);  // the subtitle and the wheel (game/SequelConversationUi.inc)
    if (marker.on) {
        s.marker = 1;
        s.markerNeed = static_cast<std::uint8_t>(marker.need);
        s.markerAt[0] = marker.at.x;
        s.markerAt[1] = marker.at.y;
        s.markerAt[2] = marker.at.z;
        s.markerAlpha = marker.alpha;
        s.markerRadiusM = 0.30f;
    }
    s.active = 1;
    if (!conversation) s.wheelHand = 2;
    s.conversation = serial;
    s.cut = cut;
    ue3::Object* const camera = player::Camera(controller);
    auto const pov = camera != nullptr ? player::CameraPov(camera) : std::nullopt;
    if (pov && pov->location != nullptr && pov->rotation != nullptr && pov->fov != nullptr) {
        s.holdRender = 1;
        s.holdLocation[0] = held.x;
        s.holdLocation[1] = held.y;
        s.holdLocation[2] = held.z;
        s.holdRotation[0] = facing.pitch;
        s.holdRotation[1] = facing.yaw;
        s.holdRotation[2] = facing.roll;
        s.holdFov = fov;
        s.povLocationAddress = reinterpret_cast<std::uint64_t>(pov->location);
        s.povRotationAddress = reinterpret_cast<std::uint64_t>(pov->rotation);
        s.povFovAddress = reinterpret_cast<std::uint64_t>(pov->fov);
    }
    link.publish(&s);
}

void Publish(conversation_world::Link const& link, ue3::Object* controller, MarkerOut const& marker = {}) {
    PublishHeld(link, controller, gC.serial, gCutSerial, gC.held, gC.facing, gC.fov, marker, gC.placed);
}

// On foot with the world mode wanted (and 3 s on foot: never around a load), the host is told a conversation may begin this
// instant (ME1's Arm: active 0, the first pad byte), so the renderer keeps the world for its first frame; the second pad byte is
// the handover after one shown in the world.
// The footage at half rate (research/85, ME1's StepFootage): in the cinematic mode, whatever [Cinematics] conversations says, the
// game's camera past worldRemoteShotM from Shepard's pawn (not while parked at the world's origin) and from the player's last place
// on foot for 0.3 s is a remote shot; the host shows it at half the game's rate on the 3D screen (State::holdPad[2]).
struct Footage {
    bool on = false;
    double farS = 0.0;
    std::uint64_t stepMs = 0;
    std::uint64_t sinceMs = 0;
    std::uint64_t shots = 0;
};
Footage gFootage;
std::optional<bool> gFootageForce;  // `mevr convo footage on|off|auto`

void StepFootage(ue3::Object* controller, std::optional<std::uint8_t> mode) {
    std::uint64_t const now = GetTickCount64();
    double const dt = gFootage.stepMs != 0 ? std::clamp(static_cast<double>(now - gFootage.stepMs) / 1000.0, 0.0, 0.25) : 0.0;
    gFootage.stepMs = now;
    bool const cinematic = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::Cinematic;
    bool distant = false;
    double closest = 0.0;
    if (gFootageForce) {
        distant = *gFootageForce && cinematic;
    } else if (cinematic && controller != nullptr && gFoot.valid) {
        ue3::Object* const camera = player::Camera(controller);
        auto const pov = camera != nullptr ? player::CameraPov(camera) : std::nullopt;
        if (pov && pov->location != nullptr) {
            ue3::Vector const cam = *pov->location;
            double toShepard = 1e9;
            if (auto const at = player::Location(player::Pawn(controller)); at && std::abs(at->x) + std::abs(at->y) + std::abs(at->z) >= 1.0f) {
                toShepard = Distance(cam, *at) / 100.0;
            }
            closest = std::min(toShepard, Distance(cam, gFoot.pawn) / 100.0);
            distant = closest > gSettings.remoteShotM;
        }
    }
    gFootage.farS = distant ? gFootage.farS + dt : 0.0;
    bool const on = gFootage.farS >= 0.3;
    if (on && !gFootage.on) {
        ++gFootage.shots;
        gFootage.sinceMs = now;
        log::Info("conversation world: footage: the game's camera films a place {:.0f} m from Shepard and from the player's place on foot "
                  "(past {:.0f} m for 0.3 s): a remote shot; the host shows it at half the game's rate on the 3D screen", closest,
            gSettings.remoteShotM);
    } else if (!on && gFootage.on) {
        log::Info("conversation world: footage: the remote shot ends after {:.1f} s", (now - gFootage.sinceMs) / 1000.0);
    }
    gFootage.on = on;
}

void PublishArmed(conversation_world::Link const& link, bool armed, bool handover) {
    static bool s_published = false;
    static std::uint32_t s_cut = 0;  // the cut counter last published on foot: a newer one is a dip (game/ConversationExit)
    bool const dip = gCutSerial != s_cut;
    if (link.publish == nullptr || (!armed && !handover && !dip && !s_published && !gFootage.on)) return;
    cw::State s{};
    s.active = 0;
    s.cut = gCutSerial;  // the host's FootCut (its dip on foot, as LE1's)
    s.holdPad[0] = armed ? 1 : 0;
    s.holdPad[1] = handover ? 1 : 0;
    s.holdPad[2] = gFootage.on ? 1 : 0;  // a remote shot: the 3D screen at half the game's rate (research/85)
    link.publish(&s);
    s_cut = gCutSerial;
    s_published = armed || handover || dip || gFootage.on;
}

// The right stick turns a held facing about the drawn eyes ([Comfort] turn: smooth or snap): the place under the eyes moves so
// the drawn eyes stay where they are (ME1's turn about the eyes).
void TurnByStick(ue3::Rotator& facing, ue3::Vector& place, vr::comfort::SnapTurn& snapState, double& turnedDeg, float x, double dt,
    std::uint64_t now, char const* what, std::uint32_t serial) {
    vr::host_view::State const view = vr::host_view::Latest();
    if (!view.valid) return;
    vr::comfort::Settings const comfort = hand_calibration::GetComfort();
    bool const snap = comfort.turn == vr::comfort::TurnStyle::Snap;
    double const degrees = snap ? vr::comfort::StepSnap(snapState, x, static_cast<double>(now) / 1000.0, comfort)
                                : vr::comfort::SmoothTurnDegrees(x, dt, comfort);
    if (degrees == 0.0) return;
    engine::Basis const before = engine::ToBasis(engine::UnrealRotation{0, facing.yaw, 0});
    facing.yaw += static_cast<std::int32_t>(degrees * 65536.0 / 360.0);
    engine::Basis const after = engine::ToBasis(engine::UnrealRotation{0, facing.yaw, 0});
    double const f = view.offsetForward, r = view.offsetRight;
    place.x += static_cast<float>((before.forward.x - after.forward.x) * f + (before.right.x - after.right.x) * r);
    place.y += static_cast<float>((before.forward.y - after.forward.y) * f + (before.right.y - after.right.y) * r);
    if (turnedDeg == 0.0) {
        log::Info("conversation world: {} {}: the right stick turns you ({})", what, serial, snap ? "snap" : "smooth");
    }
    turnedDeg += std::abs(degrees);
}

void PublishOff(conversation_world::Link const& link) {
    if (link.publish == nullptr) return;
    cw::State s{};  // active 0: the host's presentation goes back to the game's own at once
    link.publish(&s);
}

// The view goes on from the held facing on foot (lane EXIT3's finding on ME3, 2026-11-20: at a held conversation's end the view
// turned in one tick from the held yaw to the pawn's own facing, and the people in view were out of it a tick later). The game's
// on-foot camera takes its yaw from the controller and the pawn; both are turned to the held facing's yaw as the hold lets go, so
// the first frame on foot looks where the last held one did (ME1's continuity: the held place is the place on foot).
// `mevr convo endfacing on|off` (tests).
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation", ue3::kEveryGame};
bool gEndFacing = true;
// `mevr convo nearplane on|off` (ME1's broken run on the sequels, lane RULES1): off draws the director's near plane in the held view
// for this session, whatever [Cinematics] worldNearPlane says (the audit's near-plane must catch it); on is the key again.
bool gNearPlaneTestOff = false;
// `mevr convo source on|off` (a test switch, the cab-ride hang's bisection, 2026-11-20): the source hooks' providers withhold nothing.
bool gSourceOn = true;
void FaceOnFoot(ue3::Rotator const& facing, std::uint32_t serial) {
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    ue3::Function* const setRotation = gSetRotation.Get();
    auto const controllerRot = controller != nullptr ? player::Rotation(controller) : std::nullopt;
    auto const pawnRot = pawn != nullptr ? player::Rotation(pawn) : std::nullopt;
    auto const deg = [](std::int32_t yaw) { return std::remainder(yaw * (360.0 / 65536.0), 360.0); };
    log::Info("conversation world: conversation {} ends: the held facing {:.1f} deg, the controller's {}, the pawn's {}{}", serial,
        deg(facing.yaw), controllerRot ? std::format("{:.1f}", deg(controllerRot->yaw)) : std::string("?"),
        pawnRot ? std::format("{:.1f}", deg(pawnRot->yaw)) : std::string("?"),
        gEndFacing ? ": both turned to the held facing (the view goes on from it on foot)" : " (left as the game has them: endfacing off)");
    if (!gEndFacing || setRotation == nullptr) return;
    for (auto const& [actor, rot] : {std::pair{controller, controllerRot}, std::pair{pawn, pawnRot}}) {
        // (the core's rule, ME1's too since lane FPC5: cw::FacingOnFoot)
        if (actor == nullptr || !rot || !ue3::runtime::IsAlive(actor) || !cw::FacingOnFoot(deg(facing.yaw), deg(rot->yaw))) continue;
        ue3::Rotator turned = *rot;
        turned.yaw = facing.yaw;
        ue3::Params p(ue3::runtime::Get(), setRotation);
        if (p.Valid() && p.Set("NewRotation", turned)) ue3::runtime::Call(actor, setRotation, p);
    }
}

// (Below, with the moments' state.)
std::string WriteStance(std::string const& tag, bool moment);
std::uint32_t AuditSerial();  // the live audit's scene (below: AuditStep), its dips and its totals as JSON
unsigned AuditCuts();
std::string AuditJson();
// The walk audit's live line (SequelWalk.inc AuditWalkStep): a conversation's rule trips once in the live audit, a moment's logs.
void AuditWalkTrip(bool moment, std::uint32_t serial, char const* rule, std::string const& detail, double atS);
std::string JsonText(std::string_view s);
void StartAtPutBack(char const* why);         // (below, `mevr convo startat`: a test's start of a conversation's other start)
void CircleEnd(char const* why);              // (game/SequelCircle.inc)
void ContinuityAfterCamera(ue3::Object* controller);  // (game/SequelContinuity.inc)
void ContinuityEnd(char const* why);
void RoleLookStep(ue3::Object* controller, ue3::Object* pawn, std::vector<ue3::Object*> const& people, std::optional<ik::Vec3> const& drawnEyes);
void ReleaseRoleLooks(char const* why);
bool CircleWalking(void const* actor);
bool CircleComposing();
bool StancesOn();
void ShowTestHidden();

// The player's head drives Shepard (below: StepHeadDriveTick): its state, read by the records and BodyAway.
struct HeadDrive {
    cw::HeadDriveState state;
    bool drive = false;        // this tick's answer (BodyAway's headDrives)
    bool torsoOnly = false;
    bool hid = false;          // his pawn hidden by this rule (shown again by it)
    std::uint32_t scene = 0;   // the scene's serial
    char const* kind = "";
    std::uint64_t ms = 0;
    std::uint32_t cutSeen = 0;
    std::uint64_t cutMs = 0;
    double gapM = std::numeric_limits<double>::quiet_NaN();
    double maxGapM = 0.0;      // the drawn head's farthest from the eyes while driven (this scene)
    double drivenS = 0.0;
    double hiddenS = 0.0;
    unsigned hides = 0;
    bool driveLogged = false;
    std::uint64_t traceMs = 0;  // the last `where the hidden body is` line (every 2 s while hidden)
};
HeadDrive gHead;
void ReleaseHeadDrive(char const* why);  // (below: the player's head drives Shepard)

// The world the place on foot is in, noted with it: a scene held in the world hands its place on as the player's (End, EndMoment),
// and the same-world checks (the moment rule, the load guard) take only a place in this world (a load makes another).
void NoteFootWorld() {
    if (ue3::Object* const controller = player::Controller()) {
        gFootWorld = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
        gFootWorldIndex = gFootWorld != nullptr ? ue3::runtime::Get().IndexOf(gFootWorld) : -1;
    }
}

void End(conversation_world::Link const& link, char const* why) {
    if (!gC.on) return;
    ReleaseHeadDrive("the conversation ended");
    scene_lighting::Release("the conversation ended");
    if (gC.placed && !gC.skipped) {
        if (StancesOn()) log::Info("conversation world: {}", WriteStance("end", false));
        ue3::Object* const controller = player::Controller();
        ue3::Object* const conversation = gC.controller != nullptr && ue3::runtime::IsAlive(gC.controller) ? gC.controller : nullptr;
        std::vector<ue3::Object*> const people = conversation != nullptr ? Speakers(conversation, ConversationPlayer(conversation)) : std::vector<ue3::Object*>{};
        ReleaseRoleLooks("the conversation ended");
        EyesEnd(controller, people, "conversation", gC.serial);
    } else {
        ReleaseRoleLooks("the conversation ended");
    }
    ShowTestHidden();
    WalkLegsEnd();
    CircleEnd(why);
    scene_waits::Forget();
    gDrawnEyes.reset();
    gLast = std::format("conversation {}: {} after {:.1f} s; opening {}, walked {:.0f} units, Shepard put back {} times after the "
                        "fact; {}; {} re-placements by lasting jumps; at the source: Shepard's placements {}, people's {}, Shepard's "
                        "track moves {}{}; people kept after the fact: {} undone, {} yielded, {} refused by SetLocation, {} track "
                        "walks left to their tracks; the eyes from {}, their height brought {:.2f} m to the player's",
        gC.serial, why, static_cast<double>(GetTickCount64() - gC.startMs) / 1000.0, cw::Name(gC.opening), gC.walkedUnits, gC.pinned,
        gC.placed ? std::format("held at ({:.0f}, {:.0f}, {:.0f}) yaw {:.1f}", gC.held.x, gC.held.y, gC.held.z,
                        gC.facing.yaw * (360.0 / 65536.0))
                  : "never placed (" + gC.why + ")",
        gC.follows, gC.shepardAtSource, gC.peopleAtSource, gC.trackHeld,
        gC.sceneWantsShepard ? std::format(" (last wanted at ({:.0f}, {:.0f}, {:.0f}), {:.0f} units from the player's place)",
                                   gC.sceneWants.x, gC.sceneWants.y, gC.sceneWants.z, Distance(gC.sceneWants, gC.pin))
                             : std::string(),
        gC.undoneTotal, gC.yieldedTotal, gC.refusedMoves, gC.trackWalks, gC.eyesFrom[0] != 0 ? gC.eyesFrom : "nowhere yet",
        gC.eyeFixUnits / 100.0);
    if (gRide.units > 0.0) {
        gLast += std::format("; the player rode {:.2f} m with what Shepard stood on", gRide.units / 100.0);
    }
    if (gC.blackMoves > 0) gLast += std::format("; moved with Shepard under the game's fade to black {} times", gC.blackMoves);
    if (gC.markers > 0) gLast += std::format("; {} floor marker{}", gC.markers, gC.markers == 1 ? "" : "s");
    if (gC.gameShepardUnits > 0.0) {
        // Where the scene's own walk would have taken Shepard (research/96): the player's place is the pin, the scene's is there.
        gLast += std::format("; the game's own moves of Shepard (undone) add up to {:.2f} m from where the conversation began, at "
                             "most {:.2f} m{}", std::hypot(gC.gameWalk.x, gC.gameWalk.y) / 100.0, gC.gameShepardUnits / 100.0,
            gC.gameBlocker.empty() ? std::string() : std::format(" (behind {} at {:.2f} m from the eyes)", gC.gameBlocker, gC.gameBlockerUnits / 100.0));
    }
    if (gC.sceneWalkIns > 0 || gC.sceneCuts > 0) {
        gLast += std::format("; the scene's place: {} walk-in{}, {} move{} under a dip ({:.2f} m)", gC.sceneWalkIns,
            gC.sceneWalkIns == 1 ? "" : "s", gC.sceneCuts, gC.sceneCuts == 1 ? "" : "s", gC.sceneCutUnits / 100.0);
    }
    if (gC.parkedOpenings > 0) gLast += "; the opening judged where the scene draws him (his pawn parked at the world's origin)";
    if (gC.vantages > 0 || gC.vantagesNone > 0) {
        gLast += std::format("; vantage (worldVantage): {} walk{} to one, {} cut{} with none", gC.vantages, gC.vantages == 1 ? "" : "s",
            gC.vantagesNone, gC.vantagesNone == 1 ? "" : "s");
    }
    if (gC.seatMoves > 0) {
        gLast += std::format("; {} seat{} at the scene's place ({:.2f} m under the seat's dip)", gC.seatMoves, gC.seatMoves == 1 ? "" : "s",
            gC.seatMoveUnits / 100.0);
    }
    gRide.units = 0.0;
    gRide.logged = false;
    log::Info("conversation world: {}", gLast);
    if (gC.placed && !gC.skipped) log::Info("conversation world: {}", WalkSummary(gC.walk, "conversation", gC.serial));
    if (gC.placed && !gC.skipped) {
        // ME1's per-scene summary with the live audit (research/98): tools/conversation-session.py reads it as ME1's `convo: summary`.
        ue3::Object* const data = gC.controller != nullptr && ue3::runtime::IsAlive(gC.controller) ? ConversationData(gC.controller) : nullptr;
        log::Info("conversation world: summary {{\"name\": \"{}\", \"why\": \"{}\", \"seconds\": {:.1f}, \"world\": true, \"opening\": \"{}\", "
                  "\"afterLoad\": {}, \"markM\": {:.2f}, \"cuts\": {}, \"playerWalkedM\": {:.2f}, \"audit\": {}}}",
            JsonText(data != nullptr ? ue3::runtime::FullName(data) : std::string()), JsonText(why),
            static_cast<double>(GetTickCount64() - gC.startMs) / 1000.0, cw::Name(gC.opening), gC.handedOver ? "true" : "false",
            gC.markUnits / 100.0,
            AuditSerial() == gC.serial ? AuditCuts() : 0u, gC.walkedUnits / 100.0, AuditSerial() == gC.serial ? AuditJson() : std::string("null"));
    }
    {
        engine::conversation_hooks::Stats const hooks = engine::conversation_hooks::Totals();
        log::Info("conversation world: conversation {} ends ({}): source hooks so far placement {} calls {} withheld, move track {} calls {} "
                  "withheld; end facing {}, source {}", gC.serial, why, hooks.placements, hooks.kept, hooks.trackMoves, hooks.trackKept,
            gEndFacing ? "on" : "off", gSourceOn ? "on" : "off");
    }
    ContinuityEnd(why);  // the scene's pose jumps and facings, the pose blend's numbers, the blend let go
    StartAtPutBack("the conversation ended");
    if (gC.placed) view_anchor::Hold(std::nullopt);
    if (gC.placed || gC.early) gEndedShownMs = GetTickCount64();
    if (gC.placed && !gC.skipped) FaceOnFoot(gC.facing, gC.serial);
    if (gC.placed) {
        // Its held place is the place on foot for what follows (a moment straight after it, the next conversation's opening).
        gFoot = {true, gC.pin, GetTickCount64()};
        gFootPov = {true, gC.held, gC.facing, gC.fov};
        // ... in this world: the moment rule's same-world check (a load makes another) took only a stretch on foot, so after a load
        // whose scenes chain conversation, cutscene, conversation (ME3's opening, 2026-12-04) every cutscene was "not from the
        // player's own view" and went to the 3D screen, and each conversation after it opened with a cut from the screen.
        NoteFootWorld();
    }
    if (gDof.IsOff()) gDofBackOwed = true;  // put back after 3 s on foot (Tick)
    PublishOff(link);
    gC = {};
}

// What Shepard stands on carries the player (ME1's RideBase, research/69 item 42; the ME3 audit's row 23: "36 full ME3
// conversations move a shuttle, car or lift"): his pawn's Engine.Actor.Base (a lift's or a shuttle's InterpActor; the world's
// own floor never moves), and how far it moved since the last read moves every place the scene keeps in the world: the pin
// (else the pin put him back where the ride began, off the lift), the walk's boundary, where the scene wanted him, the kept
// places of those standing on the same floor, and a moment's view. Read before the pin each camera update and each tick (both
// read only the move since the last read). Not followed: a turning floor.

void RideBase(ue3::Object* pawn) {
    std::uint64_t const now = GetTickCount64();
    ue3::Object* const base = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? gActorBase.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const baseAt = base != nullptr && ue3::runtime::IsAlive(base) ? player::Location(base) : std::nullopt;
    bool const same = base != nullptr && base == gRide.base && baseAt && gRide.ms != 0 && now - gRide.ms < 250;
    ue3::Vector const was = gRide.at;
    gRide.base = baseAt ? base : nullptr;
    gRide.at = baseAt ? *baseAt : ue3::Vector{};
    gRide.ms = now;
    if (!same) return;
    float const dx = gRide.at.x - was.x, dy = gRide.at.y - was.y, dz = gRide.at.z - was.z;
    double const len = std::sqrt(static_cast<double>(dx) * dx + static_cast<double>(dy) * dy + static_cast<double>(dz) * dz);
    if (len < 0.01 || len > 500.0) return;  // still, or a jump of the floor itself (the scene's own rules)
    gRide.units += len;
    gRide.movedMs = now;
    if (!gRide.logged) {
        gRide.logged = true;
        log::Info("conversation world: what Shepard stands on moves ({}, {:.2f} m this tick): the player rides with it",
            ue3::runtime::FullName(base), len / 100.0);
    }
    auto const shift = [&](ue3::Vector& p) {
        p.x += dx;
        p.y += dy;
        p.z += dz;
    };
    if (gC.on && gC.placed) {
        shift(gC.pin);
        shift(gC.start);
        if (gC.sceneWantsShepard) shift(gC.sceneWants);
        // The walk's circle that follows a walk-and-talk (research/97): the ride is no step of the scene's walk.
        gC.circleFollow.centre.x += dx;
        gC.circleFollow.centre.y += dy;
        gC.circleFollow.centre.z += dz;
        gC.circleFollow.last.x += dx;
        gC.circleFollow.last.y += dy;
        gC.circleFollow.last.z += dz;
        for (Kept& k : gC.kept) {
            ue3::Object* const on = k.actor != nullptr && ue3::runtime::IsAlive(k.actor) ? gActorBase.Read<ue3::Object*>(k.actor).value_or(nullptr) : nullptr;
            if (on == base) shift(k.at);
        }
    }
    if (gMomentHeld) shift(gRideMomentDelta);  // a moment's view (TickMoment takes it)
}

// ME1's worldBlackMoves in a held conversation (research/69 items 40 and 41: the elevator the script put Shepard in left without
// the player): a placement or track move of Shepard the source hook withheld (where the scene wants him) more than "where he
// stands" (cw::OpeningLimits stayUnits, 1.5 m) from the pin, under the game's fade to black or within 1.5 s of it, moves the pin
// there (the camera update's pin puts his pawn there) under the host's dip; not in a curated walk. A step within 1.5 m stays the
// pin's (ME1 walks it by the stick, which the sequels lack).
// ME1's StepSeat on the sequels (research/69 item 43; the owner, 2026-11-16, for all three games): his head as the scene animates
// it against his pawn's place; seated, the held view follows his head down (and up again), and the stick does not walk. The
// thresholds are ME1's (standing 0.70 m or more above his place; ME3's Shepard stands with his head 0.75 m above it, the embassy's
// records of 2026-11-20).
ue3::FieldRef gPawnCrouched{"Engine.Pawn", "bIsCrouched", ue3::kEveryGame};
// A seat is a place (research/76 Q2 (a), the owner's answer of 2026-11-21; section 11): while he sits down nothing moves; once his
// head has held still the view goes to his seat in one move under a dip (scaled to the player's size), and his body takes the seat's
// frame (game/BodyBase); getting up the same way back. `what` and `serial` name the scene for the log; the move goes to `offset`.
std::uint32_t SeatPlaceTick(cw::SeatPlaceState& seat, ue3::Object* pawn, ik::Vec3 const& head, double h, double dt, ue3::Vector& offset,
    char const* what, std::uint32_t serial);
// The last seat cut's move of the view (units), and the move below which it needs no dip: the view is at his seat already (an
// opening taken while he sat: the shuttle after its movie, 2026-12-03, where a 0.00 m move dipped 0.45 s after the opening's own
// dip). No dip within one space; a seat that also takes the player to the scene's place (SeatToScenePlace) keeps its dip.
double gSeatViewMoveUnits = 0.0;
constexpr double kSeatNoDipUnits = 2.0;
std::uint32_t SeatDip(std::uint32_t cut, bool placeMoved, char const* what, std::uint32_t serial) {
    if (cut == 0 || placeMoved || gSeatViewMoveUnits >= kSeatNoDipUnits) return cut;
    log::Info("conversation world: {} {}: the seat's view move is {:.2f} m (the view at his seat already): no dip", what, serial,
        gSeatViewMoveUnits / 100.0);
    return 0;
}

// The seat is the scene's (core cw::SeatAtScenePlace; the owner, 2026-12-01, Jacob's meeting on Lazarus: "a fade to black transition
// so that we can be placed exactly where Jacob needs us to be placed"). Called at the seat's cut down, whose dip covers it: when the
// scene's place for Shepard (the stage's latest placement of him, withheld at the source, else the opening's mark) is past "where he
// stands" from the pin, the pin goes there (his pawn follows it at the next camera update), the view at his seated eyes there (his
// seated head relative to his pawn, the first-person eyes from it), facing as his pawn faces (his body takes the seat's frame
// from it). `headRel` is his head minus his pawn's place.
// A stage's placement (a point near its floor, not a pawn's centre) as the actor's centre: its half height over the floor under it.
// (The pin's height can't judge it: on Lazarus the player stood 0.31 m below the mark, and StepScenePlace's test against the pin left
// the place 0.7 m low, the seated eyes 0.33 m over the floor: the first run of 2026-12-01.)
ue3::Vector CentreOverFloor(ue3::Object* actor, ue3::Vector place) {
    auto const half = player::CollisionHalfHeight(actor);
    auto const floor = conversation_walk::FloorZ(actor, cw::Vec3{place.x, place.y, place.z + 40.0}, true, true);
    if (half && floor) place.z = static_cast<float>(*floor + *half);
    return place;
}

// The scene's place for Shepard now (his centre), and where it came from: the stage's latest placement of him (withheld while held),
// else the opening's mark; none when the scene never placed him.
std::optional<ue3::Vector> ShepardScenePlace(ue3::Object* pawn, char const*& from) {
    constexpr double kSameMarkUnits = 50.0;
    if (gC.sceneWantsShepard && !(gC.mark && std::hypot(gC.sceneWants.x - gC.mark->x, gC.sceneWants.y - gC.mark->y) <= kSameMarkUnits)) {
        from = "the stage's latest placement of him";
        return CentreOverFloor(pawn, gC.sceneWants);
    }
    if (gC.mark) {
        // The opening's mark: his pawn's own place where the stage put him (a centre the engine settled), the latest ask the same spot.
        from = "the stage's mark at the opening";
        return gC.mark;
    }
    from = "";
    return std::nullopt;
}

void SeatToScenePlace(ue3::Object* pawn, ik::Vec3 const& headRel) {
    if (!gSettings.seatAtMark || pawn == nullptr) return;
    char const* from = "";
    std::optional<ue3::Vector> const place = ShepardScenePlace(pawn, from);
    cw::SeatPlaceFacts facts;
    facts.known = place.has_value();
    if (place) {
        facts.flatUnits = std::hypot(place->x - gC.pin.x, place->y - gC.pin.y);
        facts.riseUnits = place->z - gC.pin.z;
    }
    if (!cw::SeatAtScenePlace(facts)) {
        if (facts.known && facts.flatUnits > cw::OpeningLimits{}.stayUnits) {
            log::Info("conversation world: conversation {}: the seat stays where the player stands: the scene's place for Shepard ({}) is "
                      "{:.2f} m off but {:+.2f} m up (another deck)", gC.serial, from, facts.flatUnits / 100.0, facts.riseUnits / 100.0);
        }
        return;
    }
    ue3::Vector const at = *place;
    auto const rotation = player::Rotation(pawn);
    ue3::Rotator const facing = rotation ? ue3::Rotator{0, rotation->yaw, 0} : gC.facing;
    ue3::Vector const eyes = EyeAtHead(engine::UnrealVector{at.x + headRel.x, at.y + headRel.y, at.z + headRel.z}, facing);
    gC.eyeOffset = {eyes.x - at.x, eyes.y - at.y, eyes.z - at.z};
    gC.facing = facing;
    ++gC.seatMoves;
    gC.seatMoveUnits += facts.flatUnits;
    gC.pin = at;
    gC.start = at;
    gC.sceneDecidedAt = at;
    gC.circleFollow = {};
    gC.scenePlace.reset();  // he is there: no boundary or marker
    log::Info("conversation world: conversation {}: the seat is the scene's: the dip takes the player {:.2f} m ({:+.2f} m up) to {} "
              "(worldSeatAtMark); the view at his seated eyes ({:.0f}, {:.0f}, {:.0f} from his pawn), facing as he faces ({:.0f} deg)",
        gC.serial, facts.flatUnits / 100.0, facts.riseUnits / 100.0, from, gC.eyeOffset.x, gC.eyeOffset.y, gC.eyeOffset.z,
        facing.yaw * (360.0 / 65536.0));
}

void StepSeatTick(ue3::Object* pawn, std::uint64_t now) {
    double const dt = gC.seatMs != 0 ? std::clamp(static_cast<double>(now - gC.seatMs) / 1000.0, 0.0, 0.1) : 0.0;
    gC.seatMs = now;
    auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    std::optional<ik::Vec3> const head = ShepardSceneHead(pawn);
    if (!at || !head) return;
    // Walking is no sitting down: while the stick walks the pin (and 0.6 s after), his place moves ahead of his posed head, which
    // read as a sit at ME3's Refugee Camp (his head 0.24 m under his place one step into a walk; research/97 section 3).
    if (gC.walkMovedMs != 0 && now - gC.walkMovedMs < 600) return;
    double const h = head->z - at->z;
    if (!gSeatFollow) {
        ik::Vec3 const headRel{head->x - at->x, head->y - at->y, head->z - at->z};
        std::uint32_t const seatsBefore = gC.seatPlace.seats;
        unsigned const movesBefore = gC.seatMoves;
        std::uint32_t const cut = SeatPlaceTick(gC.seatPlace, pawn, headRel, h, dt, gC.eyeOffset, "conversation", gC.serial);
        if (cut != 0 && gC.seatPlace.seats > seatsBefore) SeatToScenePlace(pawn, headRel);  // the seat's dip covers the move
        gCutSerial += SeatDip(cut, gC.seatMoves != movesBefore, "conversation", gC.serial);
        return;
    }
    cw::SeatStep const step = cw::StepSeat(gC.seat, cw::Vec3{head->x, head->y, head->z}, h,
        gPawnCrouched.ReadBool(pawn).value_or(false), dt);
    if (step.sat) {
        log::Info("conversation world: conversation {}: Shepard sits down (his head {:.2f} m above his place{}): the view goes with his "
                  "head", gC.serial, h / 100.0, gC.seat.haveStand ? std::format(", {:.2f} m standing", gC.seat.standUnits / 100.0) : std::string());
    }
    if (step.stood) {
        log::Info("conversation world: conversation {}: Shepard gets up (his head {:.2f} m above his place): the view comes up with him, "
                  "{:.2f} m followed", gC.serial, h / 100.0, gC.seat.followedUnits / 100.0);
    }
    gC.eyeOffset.x += static_cast<float>(step.move.x);
    gC.eyeOffset.y += static_cast<float>(step.move.y);
    gC.eyeOffset.z += static_cast<float>(step.move.z);
}

std::uint32_t SeatPlaceTick(cw::SeatPlaceState& seat, ue3::Object* pawn, ik::Vec3 const& head, double h, double dt, ue3::Vector& offset,
    char const* what, std::uint32_t serial) {
    ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
    double const half = cylinder != nullptr ? static_cast<double>(gCylinderHeight.Read<float>(cylinder).value_or(0.0f)) : 0.0;
    vr::host_view::State const view = vr::host_view::Latest();
    double const upm = view.valid && view.unitsPerMeter > 0.0f ? static_cast<double>(view.unitsPerMeter) : 100.0;
    double const scale = seat.haveStand ? cw::SeatScale(view.valid ? view.stageEyeM : 0.0, upm, seat.standUnits + half) : 1.0;
    cw::SeatPhase const was = seat.phase;
    cw::SeatPlaceStep const step = cw::StepSeatPlace(seat, cw::Vec3{head.x, head.y, head.z}, h,
        gPawnCrouched.ReadBool(pawn).value_or(false), dt, scale);
    if (step.began) {
        bool const down = seat.phase == cw::SeatPhase::SittingDown;
        log::Info("conversation world: {} {}: Shepard {} (his head {:.2f} m above his place{}): the view stays until he is {}", what, serial,
            down ? "sits down" : "gets up", h / 100.0, seat.haveStand ? std::format(", {:.2f} m standing", seat.standUnits / 100.0) : std::string(),
            down ? "in his seat" : "up");
    }
    if (step.undone) {
        log::Info("conversation world: {} {}: Shepard {} before it settled: nothing moved", what, serial,
            was == cw::SeatPhase::SittingDown ? "stood up again" : "sat back");
    }
    if (step.cut == cw::SeatCut::None) return 0;
    bool const down = step.cut == cw::SeatCut::Down;
    offset.x += static_cast<float>(step.move.x);
    offset.y += static_cast<float>(step.move.y);
    offset.z += static_cast<float>(step.move.z);
    double const len = std::sqrt(step.move.x * step.move.x + step.move.y * step.move.y + step.move.z * step.move.z);
    gSeatViewMoveUnits = len;
    log::Info("conversation world: {} {}: Shepard is {} (his head {:.2f} m above his place): the view goes {} in one move under a dip "
              "({:.2f} m, {:.2f} m {}, scale {:.2f}){}", what, serial, down ? "in his seat" : "up", h / 100.0, down ? "down" : "up", len / 100.0,
        std::abs(step.move.z) / 100.0, step.move.z < 0 ? "down" : "up", scale,
        down ? std::format("; his body takes the seat's frame (seat {})", seat.seats) : std::string("; his body stands again"));
    return 1;  // the host dips from black
}

void StepBlackMove(std::uint64_t now) {
    if (gC.sceneAsks == gC.sceneAsksTaken) return;
    gC.sceneAsksTaken = gC.sceneAsks;
    if (!gC.sceneWantsShepard || gBlackMs == 0 || now - gBlackMs > 1500) return;
    if (ParkedAtOrigin(gC.sceneWants)) return;  // ME1's parking rule: parked for an imported cutscene, never a place to go
    double const away = std::hypot(gC.sceneWants.x - gC.pin.x, gC.sceneWants.y - gC.pin.y);
    if (away <= cw::MarkerLimits{}.inUnits) return;  // he is there already
    if (!gSettings.blackMoves || gC.curated || away <= cw::OpeningLimits{}.stayUnits) {
        // Not moved (a curated walk keeps its walk, worldBlackMoves = 0, or a step within where he stands): the floor marker shows
        // where the black wanted him (need (c)), for the player to step to.
        gC.blackMarker = gC.sceneWants;
        log::Info("convo: marker: conversation {}: under the game's fade to black the scene wants Shepard {:.2f} m away and the player "
                  "stays ({}): a marker there", gC.serial, away / 100.0,
            gC.curated ? "a curated walk" : !gSettings.blackMoves ? "worldBlackMoves = 0" : "within where he stands");
        return;
    }
    log::Info("conversation world: conversation {}: under the game's fade to black the scene wants Shepard {:.2f} m away: the player "
              "goes with him under a dip (ME1's worldBlackMoves)", gC.serial, away / 100.0);
    gC.pin = gC.sceneWants;  // the eyes keep their offset over his place; StepEyeHeight brings them to the new floor
    gC.start = gC.pin;
    gC.circleFollow = {};  // the walk's circle begins again round his new place (cw::FollowSceneWalk)
    ++gC.blackMoves;
    ++gCutSerial;
}

// Engine.Camera.UpdateCamera, after the game's (before the frame is drawn): the speakers the stage moved since the last update
// are put back (ME1's keep-in-place, game/ConversationWorld's undo in the same handler).
void OnUpdateCamera(ue3::Object* camera, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    ue3::Object* const controller = player::Controller();
    if (camera == nullptr || controller == nullptr || player::CameraOwner(camera) != controller) return;
    // ME1's [NOLETTERBOX] (halcyon/le1 render_hook.cpp), every cinematic: a letterboxed camera renders into a band of the target,
    // and UE3 then clears depth with a drawn quad instead of ClearDepthStencilView, so the renderer's left-eye capture (keyed to
    // the scene's depth clear) never fires and both eyes show one picture: ME3's prologue cutscenes and conversations flat on the
    // 3D screen (research/109, `[SFRCLEAR] clears=0` in each one). The screen crops to its 16:9 band itself (`[Cinematics] aspect`).
    if (gConstrainAspect.ReadBool(camera).value_or(false) && gConstrainAspect.WriteBool(camera, false)) {
        write_journal::Wrote("ConversationWorld.noLetterbox", camera, 4);
        if (gLetterboxClears++ == 0) {
            log::Info("conversation world: the camera's letterbox (Camera.bConstrainAspectRatio) cleared each update: cinematics "
                      "render the full frame, so the renderer's left eye is captured (ME1's rule; research/109)");
        }
    }
    if (!(gC.on && gC.placed) && !gMomentHeld) return;
    RideBase(player::Pawn(controller));  // a lift or a shuttle under Shepard moves the pin first (else the pin pulls him off it)
    // The game's fade to black (a matinee's or the director's InterpTrackFade drives the camera's fade): half black or more.
    if (gCameraEnableFading.ReadBool(camera).value_or(false) && gCameraFadeAmount.Read<float>(camera).value_or(0.0f) >= 0.5f) {
        gBlackMs = GetTickCount64();
    }
    // ME1's worldNearPlane: the director's near plane never cuts the player's view (the body, the floor, the people near).
    {
        ue3::Object* const local = gLocalPlayer.Read<ue3::Object*>(controller).value_or(nullptr);
        float* const plane = local != nullptr ? gNearClip.In<float>(local) : nullptr;
        if (gSettings.nearPlane && !gNearPlaneTestOff && plane != nullptr && std::isfinite(*plane) && *plane != gFootNear) {
            if (*plane != gNearReplaced) {
                log::Info("conversation world: the director's near plane is {:.1f} units in this shot: the on-foot plane ({:.1f}) "
                          "kept instead ({} writes so far)", *plane, gFootNear, gNearWrites);
                gNearReplaced = *plane;
                ++gShots;
            }
            *plane = gFootNear;
            write_journal::Wrote("ConversationWorld.nearClipPlane", plane, sizeof(float));
            ++gNearWrites;
        }
        if (plane != nullptr && std::isfinite(*plane)) gDrawnNear = *plane;  // what this frame draws with (the records')
    }
    // ME1's worldCamera (research/69 "The council during the walk" and the comm room's QA of 2026-11-06): the game's own camera
    // written at the held place after its update, so the engine's culling and streaming see from the player's eyes, not the
    // director's camera (Samara on the Normandy, in sight 2.9 m from the held eyes and never drawn: lane FPC4, 2026-11-20).
    // `mevr convo camera on|off`, [Cinematics] worldCamera (ME1's key; 0 by default as ME1's).
    if (gC.on && gC.placed && !gC.skipped && CameraHeld()) {
        if (auto const pov = player::CameraPov(camera); pov && pov->location != nullptr && pov->rotation != nullptr && pov->fov != nullptr) {
            *pov->location = gC.held;
            *pov->rotation = gC.facing;
            *pov->fov = gC.fov;
            write_journal::Wrote("ConversationWorld.cameraHold", pov->location, sizeof(ue3::Vector));
            if (gCameraHoldWrites++ == 0) {
                log::Info("conversation world: conversation {}: the game's camera held at the player's place (worldCamera): the engine "
                          "culls and streams from the player's eyes", gC.serial);
            }
        }
    }
    if (!gC.on || !gC.placed) return;  // (a moment: the script's Shepard walks, nobody is kept)
    // Whatever the keep-in-place below does (or returns early for), the facings and the measure of what will be drawn come last
    // (game/SequelContinuity.inc, lane POSE1): after every move of ours, before the frame is drawn.
    struct ContinuityLast {
        ue3::Object* controller;
        ~ContinuityLast() { ContinuityAfterCamera(controller); }
    } const continuityLast{controller};
    if (!gSettings.stay) return;
    if (gC.controller == nullptr || !ue3::runtime::IsAlive(gC.controller)) return;
    ue3::Function* const setLocation = gSetLocation.Get();
    ue3::Object* const player = gPlayer.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    // Shepard on the pin (where the player stood, moved by the stick only): ME1's "the player is never moved by the game". The
    // stage's placements and a track's moves of him are withheld at the source (KeepAtSource, OnMoveTrack); what is left to put
    // back after the fact is what no hook covers: ME2's gesture walks (root motion) and ME2's stage placements while its
    // placement function is not pinned.
    if (ue3::Object* const pawn = player::Pawn(controller); gSettings.shepardStays && pawn != nullptr && setLocation != nullptr) {
        bool const walking = WalkLegsActive();
        double const pinLimit = walking ? 0.05 : 2.0;
        if (auto const at = player::Location(pawn); at && Distance(*at, gC.pin) > pinLimit) {
            // Where the drawn scene has Shepard (research/96): each update's move of the game's own (a gesture walk's root
            // motion, undone here every update, so it never adds up on his pawn) summed; the scene's Shepard is the stage's mark
            // plus that walk (a root motion is relative: the authored walk from where the scene put him).
            // A step of a walk, not a placement (those are the source hook's), nor the opening's own placement at the stage's mark
            // being undone (the first put-backs of a Stay or a walk-in: it is not a walk), nor physWalking integrating our own
            // walk Velocity/Acceleration.
            if (!walking && Distance(*at, gC.pin) < 300.0 && Distance(*at, gC.markAt) > 5.0) {
                gC.gameWalk.x += at->x - gC.pin.x;
                gC.gameWalk.y += at->y - gC.pin.y;
                gC.gameWalk.z += at->z - gC.pin.z;
                gC.gameMoveMs = GetTickCount64();
                if (double const away = std::hypot(gC.gameWalk.x, gC.gameWalk.y); away > gC.gameShepardUnits) {
                    gC.gameShepardUnits = away;
                    gC.gameShepard = {gC.markAt.x + gC.gameWalk.x, gC.markAt.y + gC.gameWalk.y, gC.markAt.z + gC.gameWalk.z};
                }
            }
            ue3::Params move(ue3::runtime::Get(), setLocation);
            move.Set("NewLocation", gC.pin);
            ue3::runtime::Call(pawn, setLocation, move);
            write_journal::Wrote("ConversationWorld.pin", pawn, 0);
            if (!walking && move.Return<bool>().value_or(false) && gC.pinned++ == 0) {
                log::Info("conversation world: conversation {}: Shepard moved {:.0f} units by what no source hook withholds ({}): "
                          "put back where the player is", gC.serial, Distance(*at, gC.pin),
                    TrackMovedLately(pawn, 500) ? "a move track" : "a gesture's root motion or a placement");
            }
        }
    }
    std::vector<ue3::Object*> actors = Speakers(gC.controller, player);
    for (ue3::Object* const actor : actors) {
        auto const now = player::Location(actor);
        if (!now) continue;
        auto it = std::find_if(gC.kept.begin(), gC.kept.end(), [&](Kept const& k) { return k.actor == actor; });
        if (it == gC.kept.end()) {
            gC.kept.push_back({actor, *now});
            continue;
        }
        if (it->atSource > 0 && !it->loggedSource) {
            it->loggedSource = true;
            log::Info("conversation world: conversation {}: the stage's placement of {} withheld at the source (it keeps its place, "
                      "turned as the scene wants)", gC.serial, ue3::runtime::FullName(actor));
        }
        if (it->refusals >= 3) continue;
        double const jump = Distance(*now, it->at);
        if (jump <= 30.0) {
            it->at = *now;  // its own small moves (a step, a turn's sway)
            cw::Calm(it->insist);
            continue;
        }
        if (jump >= 600.0 || setLocation == nullptr) {
            it->at = *now;  // another space: the scene's own
            continue;
        }
        // Our own walk into the circle or the squad's formation (game/SequelCircle.inc): its steps are its own.
        if (CircleWalking(actor)) {
            it->at = *now;
            continue;
        }
        // A matinee's move track walks it: the authored walk is its own (ME1's trackWalks).
        if (TrackMovedLately(actor, 500)) {
            ++gC.trackWalks;
            it->at = *now;
            continue;
        }
        // The game repeating the placement it just made (ME1's cw::Insists: two ticks at the same place, within 1 m): its own.
        if (cw::Insists(it->insist, {now->x, now->y, now->z}, jump)) {
            ++it->yielded;
            ++gC.yieldedTotal;
            log::Info("conversation world: {} put again {:.0f} units from where it stood: the game's own, kept",
                ue3::runtime::FullName(actor), jump);
            it->at = *now;
            cw::Calm(it->insist);
            continue;
        }
        ue3::Params move(ue3::runtime::Get(), setLocation);
        move.Set("NewLocation", it->at);
        ue3::runtime::Call(actor, setLocation, move);
        write_journal::Wrote("ConversationWorld.keep", actor, 0);
        if (!move.Return<bool>().value_or(false)) {
            ++gC.refusedMoves;
            if (++it->refusals == 3) {
                log::Info("conversation world: {} can't be put back (SetLocation refused it three times): left where the game puts it",
                    ue3::runtime::FullName(actor));
            }
            it->at = *now;
            continue;
        }
        ++it->undone;
        ++gC.undoneTotal;
        if (it->undone <= 3) {
            log::Info("conversation world: {} moved {:.0f} units by the stage: put back where it stood", ue3::runtime::FullName(actor),
                jump);
        }
    }
}

// ---- Moments: a level cutscene that walks Shepard (ME1's worldMoments = view; research/69 "A moment in the world",
// research/le2-conversations-in-world.md section 6; the owner, 2026-11-19: "as many as possible to help with immersion") -------
// In the cinematic mode, once a matinee's move track walks Shepard's pawn (cw::StepProvisional: wait for the track while the
// game's camera is still the player's, a quarter of a second once a camera of the scene's own has the view), the script's
// Shepard walks as authored (nothing withheld: the level counts on where it puts him) and the view stays the player's where the
// player stood: head-tracked, both eyes, the left stick to walk (the boundary around Shepard's place, as ME1's moment) and the
// right stick to turn; his pawn hidden while the view stands apart from it, his body the player's (BodyAway). At the end the
// view joins him (a cut, the host's dip, when farther than where he stands: ME1's opening limit). Left on the 3D screen by rule:
// a cutscene no track walks Shepard in, one whose pawn is hidden (no place for the player), one not begun from the player's own
// view (around a load, a movie, a screen).
ue3::FieldRef gViewTargetField{"Engine.Camera", "ViewTarget", ue3::kEveryGame};
ue3::FieldRef gViewTargetActor{gViewTargetField, "Target"};
ue3::FieldRef gHiddenField{"Engine.Actor", "bHidden", ue3::kEveryGame};
ue3::FunctionRef gSetHidden{"Engine.Actor.SetHidden", ue3::kEveryGame};

struct Moment {
    bool on = false;
    bool provisional = true;    // no track of Shepard's yet
    bool declined = false;      // this cinematic stretch is the screen's (until the mode changes)
    std::uint32_t serial = 0;
    std::uint32_t cut = 0;
    std::uint64_t startMs = 0;
    std::uint64_t stepMs = 0;
    ue3::Vector feet{};         // the player's place, as a pawn's location
    ue3::Vector eyeOffset{};    // the eyes above it (the view on foot against the pawn)
    ue3::Rotator facing{};
    float fov = 90.0f;
    ue3::Vector held{};
    bool hid = false;           // his pawn hidden by us while apart (shown again by us)
    cw::AwayBody away;          // ME1's StepAwayBody state: his drawn head against the player's drawn eyes
    double walkedUnits = 0.0;
    double apartMaxUnits = 0.0;
    double turnedDeg = 0.0;
    vr::comfort::SnapTurn snap;
    WalkStats walk;             // where and why the stick didn't walk (research/97; SequelWalk.inc)
    cw::StickLatch latch;       // a stick still out through a cut walks only once let go
    std::uint32_t walkCutSeen = 0;
    // The floor marker (cw::StepMarker): where the script's walk ends (the track's last key), the ring there until the player
    // stands in it.
    void const* endTrack = nullptr;
    std::optional<ue3::Vector> walkEnd;   // on the floor (world)
    cw::MarkerState marker;
    unsigned markers = 0;
    // ME1's black move in a moment (game/ConversationWorld's jump under UnderGameBlack, worldBlackMoves): Shepard's pawn jumping
    // past 30 units in a tick under the game's fade to black takes the view with him, whatever the distance.
    std::optional<ue3::Vector> lastAt;
    unsigned blackFollowed = 0;
    // ME1's StepSeat in a moment (the owner, 2026-11-16: every sit-down in first person, the view sitting with Shepard's head):
    // while the view is with him (his pawn shown, within 0.4 m), a sit takes the view down with his head and up again.
    cw::SeatState seat;
    cw::SeatPlaceState seatPlace;
    std::uint64_t seatMs = 0;
    // For game/SceneAction (Moment()): the view with him this tick, the held view's frame.
    bool withHim = false;
    bool frameValid = false;
    engine::TrackingFrame frame{};
    std::uint64_t blackFollowMs = 0;  // the last follow under the game's black (one dip for a walk under one black)
    bool headOnlyFrameLogged = false;
    bool parkedLogged = false;   // "his pawn parked ..., Shepard drawn where the cutscene's animation puts him" once
    std::optional<ue3::Vector> scenePlace;  // the last place where the scene draws him (ScenePlaceOfShepard), for the end's join
    std::uint64_t actedOnMs = 0;  // the last look for a playing matinee where someone acts on him (each second while held)
    double remoteS = 0.0;         // how long the game's camera has filmed far from the player (ME1's remote shot, research/69 item 46)
    // Where the player can't walk to him (cw::StepReach, cw::StepBlockedWalk).
    cw::ReachState reach;
    cw::BlockedWalkState blocked;
    bool pushesToHim = false;     // the stick pushed toward him this tick, the walk free (WalkMomentTick)
    unsigned reachJoins = 0;
    // A fall or a slide the view went down with (JoinShepard), by the move track it happened in. Until the scene walks him by another
    // track: the view stands where his walk ends, so nothing waits for it, a wide shot of the fall is no remote shot (the owner:
    // "actually should have been first person experience"), and Shepard lying where he landed is no seat.
    bool fell = false;
    void const* fellTrack = nullptr;  // null until the track is known (a fall that opens the moment: the tick after)
};
Moment gM;

// ---- Stances from above (ME1's records, research/69 "Stances from above" and "Auditing scenes by rule"): the same JSON, so
// tools/scene_audit.py's rules and tools/conversation-stance.py (--heads, --findings, the sheets) judge the sequels' scenes as they
// judge ME1's. `mevr convo stance [tag]`, or by itself with `mevr convo stances on` / [Cinematics] worldStances = 1: after the
// opening, after a dip, at each new line, when someone moved a metre or turned 40 degrees, every 2 s, at the end; a moment's
// every 1.5 s. %LOCALAPPDATA%\MEVR\stances\<stamp>-<number>-<scene>-<tag>.json. No wall scan (ME1's `walls`), no circle yet.
std::optional<bool> gStancesOverride;  // `mevr convo stances on|off` over [Cinematics] worldStances
struct Stances {
    double lastS = -10.0;           // the scene's seconds at the last record
    bool opening = false;           // the opening's record written
    std::int32_t entry = -2;
    std::uint32_t cut = 0;
    double cutS = -1.0;             // a dip seen at this time, its record 0.5 s later
    std::map<void const*, std::pair<ik::Vec3, double>> seen;  // places and facings at the last record
    ik::Vec3 eyes;
    unsigned written = 0;
};
Stances gStances;

// `mevr convo hide body|person on|off` (the broken runs, research/69 "Broken runs the audit must catch"): the player's body mesh, or
// the conversation owner's, hidden while a scene plays in the world, so the audit's body-not-drawn / person-not-drawn must catch it.
// Shown again when switched off and at the scene's end; never set otherwise.
bool gHideBodyTest = false;
bool gHidePersonTest = false;
ue3::Kept gHiddenForTest[2];

bool StancesOn() {
    return gStancesOverride.value_or(gSettings.stances);
}

std::string JsonText(std::string_view s) {
    std::string out;
    for (char c : s) {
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

std::string P3(ik::Vec3 const& v) {
    return std::format("[{:.0f}, {:.0f}, {:.0f}]", v.x, v.y, v.z);
}

double YawDeg(ue3::Rotator const& r) {
    return r.yaw * (360.0 / 65536.0);
}

std::string ShortName(ue3::Object const* o) {
    return o != nullptr ? ue3::runtime::Get().NameText(o) : std::string("none");
}

// The squad as it stood with the player on foot (game/SequelCircle.inc): ME2's roster is read from the player's pawn on foot only
// and is empty in a conversation, so a squadmate's name and part come from it there.
std::string const* FootSquadName(ue3::Object const* actor);

std::string DisplayName(ue3::Object* actor, ue3::Object* pawn) {
    if (actor != nullptr && actor == pawn) return "Shepard";
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (m.pawn == actor && !m.name.empty()) return m.name;
    }
    if (std::string const* name = FootSquadName(actor); name != nullptr && !name->empty()) return *name;
    return ShortName(actor);
}

bool IsSquad(ue3::Object* actor) {
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (m.pawn == actor) return true;
    }
    return actor != nullptr && FootSquadName(actor) != nullptr;
}

// The conversational circle and the squad's formation (ME1's worldCircle and worldSquadGather).
#include "game/SequelCircle.inc"
#include "game/SequelWalk.inc"
// Continuity: the facing, the pose blend's publishing, the pose-jump property and the report's trail (lane POSE1).
#include "game/SequelContinuity.inc"

// One record. `moment`: a moment's (the people everyone shown within 20 m); else the held conversation's.
std::string WriteStance(std::string const& tag, bool moment) {
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    if (moment ? !gM.on : !(gC.on && gC.placed && !gC.skipped)) return "stance: no scene held in the world";
    if (controller == nullptr || pawn == nullptr) return "stance: no player";
    ue3::Object* const conversation = moment ? nullptr : gC.controller;
    if (!moment && (conversation == nullptr || !ue3::runtime::IsAlive(conversation))) return "stance: the conversation is gone";
    std::uint64_t const now = GetTickCount64();
    double const seconds = static_cast<double>(now - (moment ? gM.startMs : gC.startMs)) / 1000.0;
    ue3::Vector const heldPlace = moment ? gM.held : gC.held;
    ue3::Rotator const facing = moment ? gM.facing : gC.facing;
    ik::Vec3 const held = V(heldPlace);
    ik::Vec3 const eyes = gDrawnEyes.value_or(held);
    // Shepard's head as drawn (ME1's records: HeadOf), the body the player sees; the stand-in decides by the animated one.
    std::optional<HeadPose> const shepPose = HeadPoseOf(pawn);
    std::optional<ik::Vec3> const shepHead = shepPose ? std::optional<ik::Vec3>(shepPose->at) : ShepardSceneHead(pawn);
    ue3::Object* const speaker = conversation != nullptr ? gSpeakerNow.Read<ue3::Object*>(conversation).value_or(nullptr) : nullptr;
    ue3::Object* const listener = conversation != nullptr ? gListenerNow.Read<ue3::Object*>(conversation).value_or(nullptr) : nullptr;
    ue3::Object* const owner = conversation != nullptr ? gOwner.Read<ue3::Object*>(conversation).value_or(nullptr) : nullptr;
    ue3::Object* const eyesTarget = gEyesState.target.Live();
    std::vector<ue3::Object*> who;
    std::string name;
    if (moment) {
        who = NearPawns(controller, eyes, 2000.0, 24, true);  // the hidden ones too, flagged `hidden` (the judge passes over them)
        // A moment by its matinee (ME1's records; scene_audit's key across runs): the SeqAct_Interp whose move track walks Shepard.
        static ue3::ClassRef seqInterp{"Engine.SeqAct_Interp", ue3::kEveryGame};
        auto* const inst = static_cast<ue3::Object*>(const_cast<void*>(gShepardTrackInstance));
        ue3::Object* const seq = inst != nullptr && seqInterp.Get() != nullptr && ue3::runtime::IsAlive(inst)
            ? ue3::runtime::Get().OuterOfA(inst, seqInterp.Get())
            : nullptr;
        name = seq != nullptr ? ue3::runtime::FullName(seq) : std::format("moment_{}", gM.serial);
    } else {
        who = Speakers(conversation, ConversationPlayer(conversation));
        name = ue3::runtime::FullName(ConversationData(conversation));
    }
    who.push_back(pawn);
    std::string people;
    for (ue3::Object* const actor : who) {
        if (actor == nullptr || !ue3::runtime::IsAlive(actor)) continue;
        // People only: ME3's speaker list also names its stage and cameras (a CameraActor 0.29 m from the eyes was judged
        // too-close in the refugee leader's scene, lane FPC6).
        if (actor != pawn && !IsPerson(actor)) continue;
        auto const at = player::Location(actor);
        auto const rot = player::Rotation(actor);
        if (!at || !rot) continue;
        bool const isShepard = actor == pawn;
        std::optional<HeadPose> const pose = HeadPoseOf(actor);
        std::optional<ik::Vec3> const head = isShepard ? shepHead : pose ? std::optional<ik::Vec3>(pose->at) : std::nullopt;
        std::string const role = actor == speaker ? "speaker" : actor == listener ? "listener" : "bystander";
        LookNow const look = isShepard ? LookNow{} : LookOf(actor);
        // Whom the scene composed it to address when that is another of its people (AddressesAnotherNow; scene_audit's `addresses`).
        bool const toAnother = !isShepard && !moment && AddressesAnotherNow(actor, *at, pawn, ConversationPlayer(conversation));
        std::string heading = "null";
        if (pose && !isShepard) {
            ik::Vec3 const f = pose->axis[kFaceAxis];
            heading = std::format("{{\"yaw\": {:.0f}, \"pitch\": {:.0f}, \"toYouDeg\": {:.0f}, \"toHeldDeg\": {:.0f}",
                std::atan2(f.y, f.x) * (180.0 / 3.14159265358979323846),
                std::atan2(f.z, std::hypot(f.x, f.y)) * (180.0 / 3.14159265358979323846), AngleDeg(f, eyes - pose->at),
                AngleDeg(f, held - pose->at));
            if (shepHead) heading += std::format(", \"toShepardDeg\": {:.0f}", AngleDeg(f, *shepHead - pose->at));
            if (look.aim) {  // which of the head bone's axes points where the chain aims (the face's axis, [verify] per skeleton)
                ik::Vec3 const aim = V(*look.aim) - pose->at;
                heading += std::format(", \"axesToAimDeg\": [{:.0f}, {:.0f}, {:.0f}]", AngleDeg(pose->axis[0], aim),
                    AngleDeg(pose->axis[1], aim), AngleDeg(pose->axis[2], aim));
            }
            heading += "}";
        }
        std::string gameLook = "null";
        if (look.known) {
            std::string const target = look.target == nullptr ? std::string()
                : look.target == eyesTarget && eyesTarget != nullptr ? std::string("you")
                : look.target == pawn ? std::string("Shepard")
                : DisplayName(look.target, pawn);
            gameLook = std::format("{{\"target\": \"{}\", \"rank\": {}, \"aim\": {}}}", JsonText(target), look.rank,
                look.aim ? P3(V(*look.aim)) : std::string("null"));
        }
        auto const drawnAgo = DrawnAgoS(controller, PersonMesh(actor));
        bool const inSight = !isShepard && head && std::sqrt((head->x - eyes.x) * (head->x - eyes.x) + (head->y - eyes.y) * (head->y - eyes.y) +
            (head->z - eyes.z) * (head->z - eyes.z)) <= 1200.0 && InHeadView(*head).value_or(false) &&
            LineOfSight(pawn, ue3::Vector{static_cast<float>(eyes.x), static_cast<float>(eyes.y), static_cast<float>(eyes.z)},
                ue3::Vector{static_cast<float>(head->x), static_cast<float>(head->y), static_cast<float>(head->z)});
        people += std::format("{}\n  {{\"name\": \"{}\", \"id\": \"{}\", \"at\": {}, \"yaw\": {:.0f}, \"head\": {}, \"start\": {}, "
                              "\"role\": \"{}\", \"owner\": {}, \"squad\": {}, \"shepard\": {}, \"hidden\": {}, \"walks\": {}, "
                              "\"walk\": {}, \"held\": null, \"looksAt\": \"\", \"face\": {}, \"gameLook\": {}, \"inSight\": {}, "
                              "\"drawnAgoS\": {}, \"addressesAnother\": {}, \"light\": {}}}",
            people.empty() ? "" : ",", JsonText(DisplayName(actor, pawn)), JsonText(ShortName(actor)), P3(V(*at)), YawDeg(*rot),
            head ? P3(*head) : std::string("null"), P3(V(*at)), role, actor == owner ? "true" : "false", IsSquad(actor) ? "true" : "false",
            isShepard ? "true" : "false", gActorHiddenRead.ReadBool(actor).value_or(false) ? "true" : "false",
            !isShepard && CircleCanWalk(actor) ? "true" : "false", isShepard ? std::string("null") : CircleWalkJson(actor), heading, gameLook,
            inSight ? "true" : "false", drawnAgo ? std::format("{:.2f}", std::min(*drawnAgo, 600.0)) : std::string("null"),
            toAnother ? "true" : "false", scene_lighting::LightJson(actor));
    }
    std::string others;
    int listed = 0;
    for (ue3::Object* const o : LivePeople(controller)) {
        if (listed >= 64) break;
        if (o == pawn || !IsPerson(o) || gActorHiddenRead.ReadBool(o).value_or(true) ||
            std::find(who.begin(), who.end(), o) != who.end()) {
            continue;
        }
        auto const at = player::Location(o);
        auto const rot = player::Rotation(o);
        if (!at || !rot || std::hypot(at->x - held.x, at->y - held.y) > 2000.0) continue;
        others += std::format("{}{{\"name\": \"{}\", \"at\": {}, \"yaw\": {:.0f}, \"light\": {}}}", others.empty() ? "" : ", ",
            JsonText(DisplayName(o, pawn)), P3(V(*at)), YawDeg(*rot), scene_lighting::LightJson(o));
        ++listed;
    }
    gStances.seen.clear();
    for (ue3::Object* const actor : who) {
        if (actor == nullptr || !ue3::runtime::IsAlive(actor)) continue;
        auto const at = player::Location(actor);
        auto const rot = player::Rotation(actor);
        if (at && rot) gStances.seen[actor] = {V(*at), YawDeg(*rot)};
    }
    gStances.eyes = eyes;
    ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const halfHeight = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder) : std::nullopt;
    ue3::Vector const feet = moment ? gM.feet : gC.pin;
    double const floor = feet.z - (halfHeight ? *halfHeight : 90.0f);
    auto const bodyDrawnAgo = DrawnAgoS(controller, player::Mesh(pawn));
    std::int32_t const entry = conversation != nullptr ? gEntryNow.Read<std::int32_t>(conversation).value_or(-1) : -1;
    // Where the scene starts Shepard against where the player stood, and where its own walk takes him (research/96).
    std::string start = "null";
    if (!moment) {
        if (gC.gameShepardUnits > cw::OpeningLimits{}.stayUnits) {
            Blocker const b = BlockerBetween(pawn, ue3::Vector{static_cast<float>(eyes.x), static_cast<float>(eyes.y), static_cast<float>(eyes.z)},
                ue3::Vector{gC.gameShepard.x, gC.gameShepard.y, gC.gameShepard.z + 64.0f});
            gC.gameBlocker = b.name;
            gC.gameBlockerUnits = b.units;
        }
        start = std::format("{{\"from\": {}, \"known\": {}, \"mark\": {}, \"markM\": {:.2f}, \"riseM\": {:.2f}, \"sight\": {}, "
                            "\"markBlocker\": \"{}\", \"markBlockerM\": {:.2f}, \"walkTo\": {}, \"walkM\": {:.2f}, \"walkBlocker\": \"{}\", "
                            "\"walkBlockerM\": {:.2f}, \"rule\": \"{}\", \"scenePlace\": {}, \"sceneWalkIns\": {}, \"sceneCuts\": {}, \"seatMoves\": {}, "
                            "\"vantage\": {}, \"vantages\": {}, \"vantagesNone\": {}}}",
            P3(V(gC.footAt)), gC.footKnown ? "true" : "false", P3(V(gC.markAt)), gC.markUnits / 100.0, gC.riseUnits / 100.0,
            gC.sightToMark ? "true" : "false", JsonText(gC.markBlocker), gC.markBlockerUnits / 100.0,
            gC.gameShepardUnits > 0.0 ? P3(V(gC.gameShepard)) : std::string("null"), gC.gameShepardUnits / 100.0, JsonText(gC.gameBlocker),
            gC.gameBlockerUnits / 100.0, gSettings.startPlaceScene ? "scene" : "player",
            gC.scenePlace ? P3(V(*gC.scenePlace)) : std::string("null"), gC.sceneWalkIns, gC.sceneCuts, gC.seatMoves,
            gC.sceneVantage ? "true" : "false", gC.vantages, gC.vantagesNone);
    }
    std::string const json = std::format(
        "{{\"game\": \"" MEVR_GAME_NAME_A "\", \"conversation\": \"{}\", \"number\": {}, \"tag\": \"{}\", \"seconds\": {:.1f}, "
        "\"staged\": false, \"authored\": {}, \"opening\": \"{}\", \"start\": {}, \"entry\": {}, \"line\": \"\", \"unitsPerMeter\": 100, \"walkAlong\": null, \"cut\": {},\n"
        "\"player\": {{\"at\": {}, \"yaw\": {:.0f}, \"eyes\": {}, \"eyesDrawn\": {}, \"bodyFromEyesM\": {}, \"detached\": {}, "
        "\"bodyHiddenBy\": {}, \"headDrive\": {}, \"armsScene\": {}, \"sceneHands\": {}, \"sceneAction\": {}, \"turnedDeg\": {:.0f}, \"boundary\": {}, \"boundaryM\": {:.2f}, \"floor\": {:.0f}, \"eyesTarget\": {}, \"sceneWants\": {}, "
        "\"steering\": false, \"armIk\": \"{}\", \"hands\": {}, \"bodyDrawnAgoS\": {}, \"nearPlane\": {:.0f}, \"walk\": {}}},\n"
        "\"people\": [{}],\n\"others\": [{}],\n\"circle\": {},\n\"motion\": {},\n\"looks\": {},\n\"ahead\": {{\"now\": [], \"later\": []}}}}\n",
        JsonText(name), moment ? gM.serial : gC.serial, JsonText(tag), seconds, moment ? std::string("null") : CircleAuthoredJson(),
        moment ? "moment" : cw::Name(gC.opening), start, entry, gCutSerial,
        P3(held), YawDeg(facing), P3(eyes), gDrawnEyes ? "true" : "false",
        shepHead ? std::format("{:.2f}", std::hypot(shepHead->x - eyes.x, shepHead->y - eyes.y) / 100.0) : std::string("null"),
        moment && gM.hid ? "true" : "false", gHead.hid ? "\"head-drive\"" : "null", gHead.drive ? "true" : "false",
        gHead.torsoOnly ? "true" : "false", gHead.torsoOnly ? arm_ik::SceneHandsJson() : std::string("null"), moment ? scene_action::Json() : std::string("null"), moment ? gM.turnedDeg : gC.turnedDeg, P3(V(moment ? gM.feet : gC.start)),
        gSettings.leashUnits / 100.0, floor, gEyesState.on ? "true" : "false",
        !moment && gC.sceneWantsShepard ? P3(V(gC.sceneWants)) : std::string("null"), JsonText(arm_ik::Status().substr(0, 40)),
        arm_ik::HandsJson(), bodyDrawnAgo ? std::format("{:.2f}", std::min(*bodyDrawnAgo, 600.0)) : std::string("null"),
        moment ? -1.0f : gDrawnNear, WalkJson(moment), people, others, moment ? std::string("null") : CircleJson(pawn),
        moment ? std::string("null") : ContinuityRecordJson(), moment ? std::string("null") : LooksJson(gC.serial));
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) return "stance: no LOCALAPPDATA";
    std::filesystem::path const folder = std::filesystem::path(buffer) / L"MEVR" / L"stances";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    SYSTEMTIME t{};
    GetLocalTime(&t);
    std::string safeName = name.substr(name.rfind('.') == std::string::npos ? 0 : name.rfind('.') + 1);
    std::string safeTag = tag;
    for (std::string* s : {&safeName, &safeTag}) {
        for (char& c : *s) {
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
        }
    }
    std::filesystem::path const file = folder / std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}-{:03}-{}-{}-{}.json", t.wYear, t.wMonth,
        t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, moment ? gM.serial : gC.serial, safeName, safeTag);
    FILE* out = _wfopen(file.c_str(), L"wb");
    if (out == nullptr) return "stance: could not write " + ini::Utf8(file);
    std::fwrite(json.data(), 1, json.size(), out);
    std::fclose(out);
    gStances.lastS = seconds;
    ++gStances.written;
    return std::format("stance: {} ({})", ini::Utf8(file), tag);
}

// Whether the scene moved since the last record: someone of it a metre from where it stood then or turned 40 degrees, or the
// player's eyes 0.75 m.
bool MovedSinceStance(std::vector<ue3::Object*> const& people) {
    if (gDrawnEyes && std::hypot(gDrawnEyes->x - gStances.eyes.x, gDrawnEyes->y - gStances.eyes.y) > 75.0) return true;
    for (ue3::Object* const actor : people) {
        auto const seen = gStances.seen.find(actor);
        if (actor == nullptr || !ue3::runtime::IsAlive(actor) || seen == gStances.seen.end()) continue;
        auto const at = player::Location(actor);
        auto const rot = player::Rotation(actor);
        if (!at || !rot) continue;
        double const turned = std::abs(std::remainder(YawDeg(*rot) - seen->second.second, 360.0));
        if (std::hypot(at->x - seen->second.first.x, at->y - seen->second.first.y) > 100.0 || turned > 40.0) return true;
    }
    return false;
}

// Each tick of a held conversation (after its place is taken): the records ME1's StanceTick writes.
void StanceStep(std::vector<ue3::Object*> const& people) {
    if (!StancesOn()) return;
    std::uint64_t const now = GetTickCount64();
    double const s = static_cast<double>(now - gC.startMs) / 1000.0;
    char const* tag = nullptr;
    if (!gStances.opening) {
        if (now - gC.placedMs < 1500) return;  // the opening settles (ME1: after its first drawn frames)
        if (CircleComposing() && now - gC.placedMs < 6000) return;  // ... and the squad's formation (game/SequelCircle.inc)
        gStances.opening = true;
        gStances.cut = gCutSerial;
        gStances.entry = gEntryNow.Read<std::int32_t>(gC.controller).value_or(-1);
        tag = "opening";
    } else if (gCutSerial != gStances.cut) {
        gStances.cut = gCutSerial;
        gStances.cutS = s;
        return;
    } else if (gStances.cutS >= 0.0 && s - gStances.cutS >= 0.5) {
        gStances.cutS = -1.0;
        tag = "after-dip";
    } else if (s - gStances.lastS >= 1.0) {
        std::int32_t const entry = gEntryNow.Read<std::int32_t>(gC.controller).value_or(-1);
        if (entry != gStances.entry) {
            gStances.entry = entry;
            tag = "line";
        } else if (MovedSinceStance(people)) {
            tag = "moved";
        } else if (s - gStances.lastS >= 2.0) {
            tag = "tick";
        }
    }
    if (tag != nullptr) log::Info("conversation world: {}", WriteStance(tag, false));
}

// ---- The live audit (ME1's StepAudit, research/69 "Auditing scenes by rule"; on the sequels since research/98) -----------------
// Every held conversation judged in normal play, with no records on: ME1's rules and thresholds (tools/scene_audit.py's), measured
// each tenth of a second once the scene settled (1.5 s after its opening or a dip), a rule logged once as it trips
// (`conversation world: audit: <rule>: ...`) and the totals in the end's summary (`conversation world: summary {...}`, ME1's fields),
// which tools/conversation-session.py reads as ME1's. A log only: nothing here changes what the scene does.
struct SceneAudit {
    std::uint32_t serial = 0;
    std::uint64_t nextMs = 0;
    std::uint64_t settleUntilMs = 0;
    std::uint32_t cutSeen = 0;
    unsigned cuts = 0;
    double gapMaxM = 0.0;        // Shepard's drawn head bone from the drawn eyes, flat, at most
    double gapOverS = 0.0;       // ... 0.3 m or more
    double sampledS = 0.0;
    double lookAtBodyS = 0.0;    // a look target Shepard with his head 0.5 m or more from the eyes
    double speakerBehindS = 0.0; // someone speaking to the player 120 degrees or more from the facing the scene gave him
    double closeMinM = 99.0;     // the nearest person's centre to the eyes
    double sightCheckedS = 0.0;  // someone of the scene in view, in sight and within 12 m of the eyes ...
    double personUndrawnS = 0.0; // ... their mesh not drawn for 0.3 s or more
    std::string personUndrawn;
    double nearOverS = 0.0;      // the held frame drawn with a near plane over 15 units
    double nearMax = 0.0;
    struct Face {                // faces of looks meant for the player (at Shepard or the eyes stand-in): off the eyes
        double sum = 0.0;
        int n = 0;
        int over35 = 0;
        int band = 0;
        double maxDeg = 0.0;
        bool AxisUnknown() const { return n >= 10 && band * 5 >= n * 4; }
    };
    std::map<void const*, Face> faces;
    cw::LookAudit looks;         // the looks meant for the player, judged per look (cw::LookAuditSample, research/110 section 13)
    cw::EyeHeightAudit eye;     // the eyes over the floor traced under them against the player's (ME1's eye-height rule)
    bool eyeUnmeasuredLogged = false;  // (why the rule could not measure: logged once a scene)
    std::string tripped;
};
SceneAudit gAudit;
std::optional<vr::floor::State> gFloorNow;  // the headset's eyes above the real floor, as the last tick had it (the audit's eye height)

void AuditStep(ue3::Object* controller, ue3::Object* pawn, std::vector<ue3::Object*> const& people) {
    std::uint64_t const now = GetTickCount64();
    if (gAudit.serial != gC.serial) {
        gAudit = {};
        gAudit.serial = gC.serial;
        gAudit.cutSeen = gCutSerial;
        gAudit.settleUntilMs = now + 1500;
    }
    if (gCutSerial != gAudit.cutSeen) {
        gAudit.cutSeen = gCutSerial;
        ++gAudit.cuts;
        gAudit.settleUntilMs = now + 1500;
    }
    if (now < gAudit.nextMs || now < gAudit.settleUntilMs || !gDrawnEyes || pawn == nullptr || gC.controller == nullptr) return;
    double const dt = gAudit.nextMs == 0 ? 0.1 : std::clamp(static_cast<double>(now - gAudit.nextMs + 100) / 1000.0, 0.0, 0.5);
    gAudit.nextMs = now + 100;
    double const at = static_cast<double>(now - gC.startMs) / 1000.0;
    auto trip = [&](char const* rule, std::string const& detail) {
        std::string const tag = std::string("|") + rule + "|";
        if (gAudit.tripped.find(tag) != std::string::npos) return;
        gAudit.tripped += tag;
        log::Info("conversation world: audit: {}: {} (at {:.1f} s)", rule, detail, at);
    };
    ik::Vec3 const eyes = *gDrawnEyes;
    gAudit.sampledS += dt;
    std::optional<HeadPose> const shepPose = HeadPoseOf(pawn);
    double const gap = shepPose ? std::hypot(shepPose->at.x - eyes.x, shepPose->at.y - eyes.y) : 0.0;
    if (shepPose && !gHead.hid) {  // (a body the head drive hid is not seen: ME1's)
        gAudit.gapMaxM = std::max(gAudit.gapMaxM, gap / 100.0);
        if (gap >= 30.0) {
            gAudit.gapOverS += dt;
            if (gAudit.gapOverS >= 1.0) {
                trip("eyes-off-body", std::format("Shepard's head bone {:.2f} m from the player's eyes for {:.1f} s", gap / 100.0, gAudit.gapOverS));
            }
        }
    }
    if (gDrawnNear > 0.0f) {
        gAudit.nearMax = std::max(gAudit.nearMax, static_cast<double>(gDrawnNear));
        if (gDrawnNear > 15.0f) {
            gAudit.nearOverS += dt;
            if (gAudit.nearOverS >= 0.5) trip("near-plane", std::format("the frame drawn with a near plane of {:.0f} units", gDrawnNear));
        }
    }
    // The eyes' height (ME1's rule, cw::EyeHeightAuditStep; research/69 item 50): the drawn eyes over the floor traced under them
    // against the player's eyes over the real floor, measured apart from the floor lock (its floor is Shepard's cylinder's). Not
    // while the seat sets the eye (the held word None once placed: the rule's exception).
    if (gHeldStandLogged != vr::floor_lock::HeldStand::None) {
        std::optional<double> const expected = cw::AuditEyeM(
            gFloorNow && gFloorNow->valid ? std::optional<double>(gFloorNow->eyeHeight) : std::nullopt,
            body_scale::ShepardStandingEyeM(), arm_ik::BodyScaleNow());
        vr::host_view::State const view = vr::host_view::Latest();
        double const upm = view.unitsPerMeter > 0.0f ? view.unitsPerMeter : 100.0;
        auto const floor = conversation_walk::FloorZ(pawn, cw::Vec3{eyes.x, eyes.y, eyes.z - 100.0}, true, true);
        if (floor) {
            if (auto const v = cw::EyeHeightAuditStep(gAudit.eye, eyes.z, *floor, expected, upm, dt); v && v->trip) {
                trip("eye-height", std::format("the eyes drawn {:.2f} m above the floor under them, the player's {:.2f} m: {:+.2f} m ({})",
                    (eyes.z - *floor) / upm, *expected, v->offM, v->offM > 0 ? "floating" : "sunk"));
            }
        }
        if ((!floor || !expected) && !gAudit.eyeUnmeasuredLogged) {
            gAudit.eyeUnmeasuredLogged = true;
            log::Info("conversation world: conversation {}: audit: the eyes' height not measured at {:.1f} s: {} (the eyes at ({:.0f}, {:.0f}, "
                      "{:.0f}), Shepard's pin at ({:.0f}, {:.0f}, {:.0f}))", gC.serial, at,
                !floor ? "no floor traced within 4 m under the eyes" : "no eye height of the player's to compare", eyes.x, eyes.y, eyes.z,
                gC.pin.x, gC.pin.y, gC.pin.z);
        }
    }
    ue3::Object* const speaker = gSpeakerNow.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    ue3::Object* const listener = gListenerNow.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    ue3::Object* const conversationPlayer = ConversationPlayer(gC.controller);
    ue3::Object* const eyesTarget = gEyesState.target.Live();
    double const holdYaw = YawDeg(gC.facing) - gC.turnedDeg;
    std::vector<cw::LookSample> looks;
    for (ue3::Object* const actor : people) {
        if (actor == nullptr || actor == pawn || actor == conversationPlayer || !ue3::runtime::IsAlive(actor) || !IsPerson(actor) ||
            gActorHiddenRead.ReadBool(actor).value_or(false)) {
            continue;
        }
        auto const place = player::Location(actor);
        if (!place) continue;
        std::string const name = DisplayName(actor, pawn);
        double const d = std::hypot(place->x - eyes.x, place->y - eyes.y) / 100.0;
        gAudit.closeMinM = std::min(gAudit.closeMinM, d);
        if (d < 0.5) trip("too-close", std::format("{} {:.2f} m from the player's eyes", name, d));
        std::optional<HeadPose> const pose = HeadPoseOf(actor);
        if (pose && std::hypot(std::hypot(pose->at.x - eyes.x, pose->at.y - eyes.y), pose->at.z - eyes.z) <= 1200.0 &&
            InHeadView(pose->at).value_or(false) &&
            LineOfSight(pawn, ue3::Vector{static_cast<float>(eyes.x), static_cast<float>(eyes.y), static_cast<float>(eyes.z)},
                ue3::Vector{static_cast<float>(pose->at.x), static_cast<float>(pose->at.y), static_cast<float>(pose->at.z)})) {
            if (auto const ago = DrawnAgoS(controller, PersonMesh(actor))) {
                gAudit.sightCheckedS += dt;
                if (*ago >= 0.3) {
                    gAudit.personUndrawnS += dt;
                    if (gAudit.personUndrawn.empty()) gAudit.personUndrawn = name;
                    if (gAudit.personUndrawnS >= 1.0) trip("person-not-drawn", std::format("{} in view and in sight, not drawn for {:.1f} s", name, *ago));
                }
            }
        }
        if (actor == speaker && (listener == pawn || listener == conversationPlayer || listener == nullptr) &&
            !AddressesAnotherNow(actor, *place, pawn, conversationPlayer)) {
            double const off = std::abs(std::remainder(std::atan2(place->y - eyes.y, place->x - eyes.x) * (180.0 / 3.14159265358979323846) - holdYaw, 360.0));
            if (cw::SpeakerBehind({eyes.x, eyes.y, eyes.z}, holdYaw, {place->x, place->y, place->z})) {  // (research/117: not within 1.5 m)
                gAudit.speakerBehindS += dt;
                if (gAudit.speakerBehindS >= 1.0) trip("speaker-behind", std::format("{} speaks to the player {:.0f} deg from where his body faces", name, off));
            }
        }
        LookNow const look = LookOf(actor);
        bool const atShepard = look.target != nullptr && (look.target == pawn || look.target == conversationPlayer);
        bool const atPlayer = atShepard || (look.target != nullptr && look.target == eyesTarget);
        // Owed to the player (cw::LookOwedToPlayer, the owner's 2026-12-04 caution): the speaker's or the one spoken to, a bystander's
        // or one held in the director's pose (the circle can't walk it: the owner, 2026-12-11) only within a glance of its body's
        // facing, never one the scene faces to another of its people (AddressesAnotherNow).
        bool meant = false;
        if (atPlayer) {
            auto const rot = player::Rotation(actor);
            double const offBody = rot ? std::abs(std::remainder(std::atan2(eyes.y - place->y, eyes.x - place->x) * (180.0 / 3.14159265358979323846) -
                YawDeg(*rot), 360.0)) : 0.0;
            bool const pair = actor == speaker || actor == listener;
            auto const mobility = AttentionMobility(actor, pose ? std::optional<double>(pose->at.z - place->z) : std::nullopt);
            meant = cw::PlanAttention(mobility, !pair, pair && AddressesAnotherNow(actor, *place, pawn, conversationPlayer),
                offBody, std::hypot(eyes.x - place->x, eyes.y - place->y), false, gSettings.glanceDeg).owed;
        }
        looks.push_back({reinterpret_cast<std::uintptr_t>(actor), name, meant,
            pose ? std::optional<double>(AngleDeg(pose->axis[kFaceAxis], eyes - pose->at)) : std::nullopt});
        if (!atPlayer) continue;
        if (atShepard && gap >= 50.0) {
            gAudit.lookAtBodyS += dt;
            if (gAudit.lookAtBodyS >= 0.3) trip("look-at-body", std::format("{}'s look target is Shepard with his head {:.2f} m from the player's eyes", name, gap / 100.0));
        }
        if (pose && meant) {
            double const off = *looks.back().offDeg;
            SceneAudit::Face& f = gAudit.faces[actor];
            f.sum += off;
            ++f.n;
            f.maxDeg = std::max(f.maxDeg, off);
            f.over35 += off > 35.0 ? 1 : 0;
            f.band += off >= 80.0 && off <= 100.0 ? 1 : 0;
        }
    }
    cw::LookAuditSample(gAudit.looks, at, looks);
}

// The looks so far of the scene `serial` (the stance records' and the summary's `looks`), else null.
std::string LooksJson(std::uint32_t serial) {
    return gAudit.serial == serial && serial != 0 ? cw::LookAuditJson(gAudit.looks) : std::string("null");
}

void AuditWalkTrip(bool moment, std::uint32_t serial, char const* rule, std::string const& detail, double atS) {
    if (moment) {
        log::Info("conversation world: moment {}: audit: {}: {} (at {:.1f} s)", serial, rule, detail, atS);
        return;
    }
    if (gAudit.serial == serial) {
        std::string const tag = std::string("|") + rule + "|";
        if (gAudit.tripped.find(tag) != std::string::npos) return;
        gAudit.tripped += tag;
    }
    log::Info("conversation world: audit: {}: {} (at {:.1f} s)", rule, detail, atS);
}

std::uint32_t AuditSerial() {
    return gAudit.serial;
}

unsigned AuditCuts() {
    return gAudit.cuts;
}

// The audit's totals as ME1's summary has them (AuditJson's fields where the sequels measure them).
std::string AuditJson() {
    SceneAudit::Face total;
    int unknown = 0;
    for (auto const& [who, f] : gAudit.faces) {
        if (f.AxisUnknown()) {
            ++unknown;
            continue;
        }
        total.sum += f.sum;
        total.n += f.n;
        total.over35 += f.over35;
        total.maxDeg = std::max(total.maxDeg, f.maxDeg);
    }
    return std::format("{{\"gapMaxM\": {:.2f}, \"gapOverS\": {:.1f}, \"lookAtBodyS\": {:.1f}, \"faceOffMeanDeg\": {:.0f}, \"faceOffMaxDeg\": {:.0f}, "
                       "\"faceOver35\": {}, \"faceSamples\": {}, \"faceAxisUnknown\": {}, \"speakerBehindS\": {:.1f}, \"closeMinM\": {:.2f}, "
                       "\"sampledS\": {:.1f}, \"sightCheckedS\": {:.1f}, \"personUndrawnS\": {:.1f}, \"personUndrawn\": \"{}\", "
                       "\"nearOverS\": {:.1f}, \"nearMax\": {:.0f}, \"walkAuditedM\": {:.2f}, \"walkThroughWall\": {}, \"walkWallBy\": \"{}\", "
                       "\"walkOffLedge\": {}, \"walkLedgeM\": {:.2f}, \"walkAcrossTrigger\": {}, \"walkTriggerBy\": \"{}\", \"walkEyesOverDrop\": {}, "
                       "\"walkEyesDropM\": {:.2f}, \"eyeCheckedS\": {:.1f}, \"eyeOffS\": {:.1f}, \"eyeOffMaxM\": {:.2f}, {}, \"looks\": {}, "
                       "\"tripped\": \"{}\"}}",
        gAudit.gapMaxM, gAudit.gapOverS, gAudit.lookAtBodyS, total.n != 0 ? total.sum / total.n : 0.0, total.maxDeg, total.over35, total.n,
        unknown, gAudit.speakerBehindS, gAudit.closeMinM, gAudit.sampledS, gAudit.sightCheckedS, gAudit.personUndrawnS,
        JsonText(gAudit.personUndrawn), gAudit.nearOverS, gAudit.nearMax, gC.walk.audit.auditedUnits / 100.0, gC.walk.audit.wall,
        JsonText(gC.walk.audit.wallBy), gC.walk.audit.ledge, gC.walk.audit.ledgeUnits / 100.0, gC.walk.audit.trigger,
        JsonText(gC.walk.audit.triggerBy), gC.walk.audit.eyesDrop, gC.walk.audit.eyesDropUnits / 100.0, gAudit.eye.checkedS, gAudit.eye.offS,
        gAudit.eye.offMaxM, ContinuityAuditFields(), cw::LookAuditJson(gAudit.looks), gAudit.tripped);
}

// The test hides (`mevr convo hide`), each tick of a held scene: hidden while switched on, shown again when off.
void SetTestHidden(int slot, ue3::Object* mesh, bool hide) {
    ue3::Function* const fn = gPrimitiveSetHidden.Get();
    if (mesh == nullptr || !ue3::runtime::IsAlive(mesh) || fn == nullptr) {
        gHiddenForTest[slot] = ue3::Kept();
        return;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.SetBool("NewHidden", hide)) return;
    ue3::runtime::Call(mesh, fn, p);
    gHiddenForTest[slot] = hide ? ue3::Kept(mesh) : ue3::Kept();
    log::Info("conversation world: {} {}'s mesh for a broken run", hide ? "hid" : "showed again", slot == 0 ? "the player's body" : "a person");
}

void ShowTestHidden() {
    for (int slot : {0, 1}) {
        if (ue3::Object* const mesh = gHiddenForTest[slot].Live()) SetTestHidden(slot, mesh, false);
        gHiddenForTest[slot] = ue3::Kept();
    }
}

void ApplyTestHides(ue3::Object* controller, ue3::Object* owner) {
    if (gHideBodyTest && !gHiddenForTest[0]) {
        SetTestHidden(0, player::Mesh(player::Pawn(controller)), true);
    } else if (!gHideBodyTest && gHiddenForTest[0]) {
        if (ue3::Object* const mesh = gHiddenForTest[0].Live()) SetTestHidden(0, mesh, false);
        gHiddenForTest[0] = ue3::Kept();
    }
    if (gHidePersonTest && !gHiddenForTest[1] && owner != nullptr && IsPerson(owner)) {
        SetTestHidden(1, PersonMesh(owner), true);
    } else if (!gHidePersonTest && gHiddenForTest[1]) {
        if (ue3::Object* const mesh = gHiddenForTest[1].Live()) SetTestHidden(1, mesh, false);
        gHiddenForTest[1] = ue3::Kept();
    }
}

// Where a move track's walk ends (engine/ConversationHooks' MoveTrackEnd: its position curve's last key). Game thread.
std::optional<ue3::Vector> TrackEnd(void const* track, void const* instance) {
    float place[3];
    if (!engine::conversation_hooks::MoveTrackEnd(track, instance, place)) return std::nullopt;
    return ue3::Vector{place[0], place[1], place[2]};
}
// The counts of this session (the lane's report): held in first person, left on the 3D screen and why.
unsigned gMomentsHeld = 0;
unsigned gMomentsNoTrack = 0;
unsigned gMomentsWatched = 0;  // ... of them watched in first person (worldWatch)
unsigned gMomentsHidden = 0;
unsigned gMomentsNotFromView = 0;
unsigned gMomentsRemote = 0;  // remote shots sent to the 3D screen (ME1's DeclineRemote)

bool HideShepard(ue3::Object* pawn, bool hide) {
    ue3::Function* const function = gSetHidden.Get();
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn) || function == nullptr) return false;
    ue3::Params p(ue3::runtime::Get(), function);
    return p.Valid() && p.SetBool("bNewHidden", hide) && ue3::runtime::Call(pawn, function, p);
}

// ---- The player's head drives Shepard (the owner's "Your head drives him", 2026-11-20; research/le2-conversations-in-world.md
// section 13; core cw::StepHeadDrive, ME1's rule): in a held scene with the view with him (a moment: his pawn shown, within 0.4 m of
// the player's place; a conversation shown in the world: his pawn is the player's place), not seated and not under a dip, arm IK
// drives his body by the player's head as on foot (BodyAway's headDrives: the view's frame whatever his animated head does, the
// torso's wider bend; his arms the controllers', the scene's only in the broken run, torsoOnly). Where the body can't reach, his drawn head more than
// 0.6 m (flat) from the drawn eyes for 0.25 s, his pawn is hidden for the player, shown again once it is within 0.4 m for 0.25 s.
// While this rule hides him his mesh is posed each tick (ForceSkelUpdate: a hidden mesh isn't, and its head would never come back).
ue3::FunctionRef gHeadDriveForceSkel{"Engine.SkeletalMeshComponent.ForceSkelUpdate", ue3::kEveryGame};
std::optional<bool> gHeadDriveOverride;  // `mevr convo headdrive on|off` (a test's switch); none: the rule (on)
bool gSceneArmsTrace = false;  // `mevr convo headdrive arms trace on|off`
// The scene's arms in a moment (lane FPC8's ik::scene_hands, FPC7's carry): the broken run only since the owner's rule (Shepard's
// authored animation never plays on the body the player is, 2026-11-20; research/76 Phase 1 item 1): his arms are the controllers'
// in every held moment. `mevr convo headdrive arms blend|carry` gives them back to the scene for this session, `arms controllers` the
// rule again. Never a setting.
bool gSceneArmsOn = false;
ULONGLONG gSceneArmsTraceMs = 0;
bool HeadDriveOn() {
    return gHeadDriveOverride.value_or(true);
}

void HeadDriveSummary() {
    if (gHead.scene == 0 || gHead.drivenS <= 0.0) return;
    log::Info("conversation world: {} {}: the player's head drove Shepard's body for {:.1f} s (his drawn head at most {:.2f} m from the "
              "eyes), hidden {} times for {:.1f} s", gHead.kind, gHead.scene, gHead.drivenS, gHead.maxGapM, gHead.hides, gHead.hiddenS);
}

// The scene is over (or another began): a hide of this rule is let go, the next scene starts afresh.
void ReleaseHeadDrive(char const* why) {
    if (gHead.hid) {
        HideShepard(gShepardPawn, false);
        log::Info("conversation world: {} {}: Shepard's body shown again ({})", gHead.kind, gHead.scene, why);
    }
    HeadDriveSummary();
    gHead = {};
}

// One tick of a held scene: `withHim` (the view with him), `seated` (StepSeat has him), the drawn eyes; `otherHide`: the
// scene's own rule hides him now (a moment's view apart from him), which a release of this rule hands him to.
#ifdef MEVR_MOD_DLL
enum class CutProbe { Off, Trace, Resume, Placement };
CutProbe gCutProbe = CutProbe::Off;
#endif
void StepHeadDriveTick(char const* kind, std::uint32_t serial, ue3::Object* pawn, bool withHim, bool seated,
    std::optional<ik::Vec3> const& eyes, bool torsoOnly, bool* otherHide) {
    std::uint64_t const now = GetTickCount64();
    if (gHead.scene != serial) {
        ReleaseHeadDrive("another scene");
        gHead.scene = serial;
        gHead.kind = kind;
        gHead.cutSeen = gCutSerial;
    }
    double const dt = gHead.ms != 0 ? std::clamp(static_cast<double>(now - gHead.ms) / 1000.0, 0.0, 0.25) : 0.0;
    gHead.ms = now;
    if (gCutSerial != gHead.cutSeen) {
        gHead.cutSeen = gCutSerial;
        gHead.cutMs = now;
    }
    cw::HeadDriveFacts facts;
    facts.scene = HeadDriveOn() && pawn != nullptr && ue3::runtime::IsAlive(pawn);
    facts.withHim = withHim;
    facts.seated = seated;
    facts.dip = gHead.cutMs != 0 && now - gHead.cutMs < 400;  // the host's dip (TransitionFade, 0.35 s) after a cut
    std::optional<HeadPose> const head = facts.scene ? HeadPoseOf(pawn) : std::nullopt;
    facts.headFromEyesM = head && eyes ? std::hypot(head->at.x - eyes->x, head->at.y - eyes->y) / 100.0
                                       : std::numeric_limits<double>::quiet_NaN();
    facts.dtS = dt;
    cw::HeadDriveStep step = cw::StepHeadDrive(gHead.state, facts);
#ifdef MEVR_MOD_DLL
    if (gCutProbe != CutProbe::Off && gC.on && !gM.on && !torsoOnly && gHead.cutMs && now - gHead.cutMs <= 700) {
        double const gap = head && eyes ? std::hypot(head->at.x - eyes->x, head->at.y - eyes->y, head->at.z - eyes->z) / 100.0 : -1.0;
        bool const ready = cw::MayResumeDrive(facts, gHead.state, gap);
        if (ready && gCutProbe == CutProbe::Resume) step.drive = true;
        auto const hands = arm_ik::MeasureHands();
        auto const ago = facts.scene ? DrawnAgoS(player::Controller(), player::Mesh(pawn)) : std::nullopt;
        log::Info("cut probe: scene {} cut {} ms {} elapsed {} gap {:.3f} left {:.3f} right {:.3f} age {:.3f} ready {} drive {}",
            serial, gCutSerial, now, now - gHead.cutMs, gap,
            hands && hands->valid[0] ? hands->fromGripM[0] : -1.0, hands && hands->valid[1] ? hands->fromGripM[1] : -1.0,
            ago.value_or(-1.0), ready, step.drive);
    }
#endif
    gHead.gapM = facts.headFromEyesM;
    gHead.drive = step.drive;
    gHead.torsoOnly = step.drive && torsoOnly;
    if (step.drive) {
        gHead.drivenS += dt;
        if (std::isfinite(facts.headFromEyesM)) gHead.maxGapM = std::max(gHead.maxGapM, facts.headFromEyesM);
        if (!gHead.driveLogged) {
            gHead.driveLogged = true;
            log::Info("conversation world: {} {}: the player's head drives Shepard's body (the view with him; {}){}", kind, serial,
                torsoOnly ? "his arms the scene's animation" : "his arms on the controllers",
                std::isfinite(facts.headFromEyesM) ? std::format(", his drawn head {:.2f} m from the eyes", facts.headFromEyesM) : std::string());
        }
    }
    if (gHead.hid) {
        gHead.hiddenS += dt;
        // Where the hidden body is, every 2 s (research/114 section 10.6: what carries his drawn head from the eyes): his pawn, the
        // conversation's pin, his drawn head and the eyes, flat, so a run's log says which of them moved apart.
        if (now - gHead.traceMs >= 2000 && head && eyes) {
            gHead.traceMs = now;
            std::optional<ue3::Vector> const at = player::Location(pawn);
            auto const flat = [](double ax, double ay, double bx, double by) { return std::hypot(ax - bx, ay - by) / 100.0; };
            log::Info("conversation world: {} {}: hidden body: pawn ({:.0f}, {:.0f}), pin ({:.0f}, {:.0f}), head ({:.0f}, {:.0f}), eyes "
                      "({:.0f}, {:.0f}); head from pawn {:.2f} m, pawn from pin {:.2f} m, eyes from pin {:.2f} m", kind, serial,
                at ? at->x : 0.0, at ? at->y : 0.0, gC.pin.x, gC.pin.y, head->at.x, head->at.y, eyes->x, eyes->y,
                at ? flat(head->at.x, head->at.y, at->x, at->y) : -1.0, at ? flat(at->x, at->y, gC.pin.x, gC.pin.y) : -1.0,
                flat(eyes->x, eyes->y, gC.pin.x, gC.pin.y));
        }
    }
    if (step.change == cw::HeadDriveChange::Hid) {
        // Never over a hide of the script's own (its bHidden): a pawn the scene hides stays the scene's.
        if (!gHiddenField.ReadBool(pawn).value_or(true) && HideShepard(pawn, true)) {
            gHead.hid = true;
            ++gHead.hides;
            log::Info("conversation world: {} {}: Shepard's drawn head stays {:.2f} m from the player's eyes, past what his body can take: "
                      "his body hidden for the player (the head drive's fallback)", kind, serial, facts.headFromEyesM);
        }
    } else if (step.change == cw::HeadDriveChange::Shown && gHead.hid) {
        gHead.hid = false;
        if (otherHide != nullptr && !withHim && !seated && facts.scene && !*otherHide) {
            *otherHide = true;  // the view left him: the scene's own rule keeps him hidden from here
            log::Info("conversation world: {} {}: the view left Shepard while his body was hidden by the head drive: the scene's rule keeps it "
                      "hidden", kind, serial);
        } else {
            HideShepard(pawn, false);
            log::Info("conversation world: {} {}: Shepard's body shown again ({})", kind, serial,
                !facts.scene ? "the scene ended" : seated ? "he sits: the seat keeps the view with his head"
                : !withHim ? "the view left him" : std::format("his drawn head back within 0.4 m of the eyes, {:.2f} m", facts.headFromEyesM));
        }
    }
    if (gHead.hid) {
        // A hidden mesh isn't posed by itself: posed here, with the writer's drive, so his drawn head is measured where it is.
        if (ue3::Function* const force = gHeadDriveForceSkel.Get()) {
            if (ue3::Object* const mesh = player::Mesh(pawn)) {
                ue3::Params parms(ue3::runtime::Get(), force);
                ue3::runtime::Call(mesh, force, parms);
            }
        }
    }
}

// ---- Walking along (ME1's StepWalkAlongTick, research/69 "Walking along"; core cw::StepWalkAlong): when someone the moment's
// matinee also moves walks within 5 m of where it has Shepard, and the player's eyes fall worldWalkAlongPauseM behind, the
// matinee pauses (its own SeqAct_Interp.bPaused) at the end of a line if one is playing (ME2: someone's FaceFX; ME3's
// IsPlayingFaceFXAnim takes a name, and its sound tracks are Wwise: no line read there, the pause comes at once), and goes on
// once the player is back within worldWalkAlongResumeM. ME2's cutscenes park Shepard's pawn at the world's origin and walk a
// stand-in (research/le2-conversations-in-world.md 6.2), so nobody walks within 5 m of the pawn there: it never pauses; ME3's
// moments walk his real pawn (research/le3-conversations-in-world.md 5.5).
ue3::ClassRef gSeqInterpClass{"Engine.SeqAct_Interp", ue3::kEveryGame};
ue3::FieldRef gInterpPaused{"Engine.SeqAct_Interp", "bPaused", ue3::kEveryGame};
ue3::FieldRef gInterpIsPlaying{"Engine.SeqAct_Interp", "bIsPlaying", ue3::kEveryGame};
ue3::FieldRef gInterpGroupInst{"Engine.SeqAct_Interp", "GroupInst", ue3::kEveryGame};
ue3::FieldRef gGroupInstActor{"Engine.InterpGroupInst", "GroupActor", ue3::kEveryGame};
ue3::FieldRef gGroupInstTracks{"Engine.InterpGroupInst", "TrackInst", ue3::kEveryGame};
ue3::ClassRef gTrackInstMoveClass{"Engine.InterpTrackInstMove", ue3::kEveryGame};
#if defined(MEVR_GAME_LE2)
ue3::FunctionRef gFaceFxPlaying{"Engine.SkeletalMeshComponent.IsPlayingFaceFXAnim", ue3::kEveryGame};
#endif

struct WalkAlong {
    ue3::Kept matinee;               // the SeqAct_Interp walking Shepard (written: bPaused)
    bool pausedByUs = false;
    cw::WalkAlongState state;
    int companions = 0;
    double gapUnits = 0.0;
    bool logged = false;
};
WalkAlong gWalkAlong;

void PauseWalk(bool paused, std::string const& why) {
    ue3::Object* const seq = gWalkAlong.matinee.Live();
    if (seq == nullptr) {
        gWalkAlong.pausedByUs = false;
        return;
    }
    if (gInterpPaused.WriteBool(seq, paused)) {  // (journalled by FieldRef)
        gWalkAlong.pausedByUs = paused;
        log::Info("conversation world: moment {}: walk along: {} ({})", gM.serial, paused ? "the walk pauses" : "the walk goes on", why);
    } else {
        log::Warn("conversation world: moment {}: walk along: could not {} the matinee", gM.serial, paused ? "pause" : "resume");
    }
}

void ReleaseWalkAlong(char const* why) {
    if (gWalkAlong.pausedByUs) PauseWalk(false, why);
    if (gWalkAlong.state.pauses != 0) {
        log::Info("conversation world: moment {}: walk along: {} pause{} of {:.1f} s in all{}", gM.serial, gWalkAlong.state.pauses,
            gWalkAlong.state.pauses == 1 ? "" : "s", gWalkAlong.state.pausedTotalS,
            gWalkAlong.state.gaveUp ? "; one ran out (worldWalkAlongMaxS)" : "");
    }
    gWalkAlong = {};
}

// The view goes with Shepard under a dip: the player stands where he stands. `hisWay`: facing as he does (another level: the scene
// goes on from there); else the player's own facing is kept (a few metres in the same place).
// `fell`: another level (cw::StepReach): the view faces his way and stands where his walk ends when that is near him there (Earth's
// slide parks him in the wreck for five seconds first, 5 m from the ledge he gets up on).
bool Fell() { return gM.fell && (gM.fellTrack == nullptr || gM.fellTrack == gShepardTrack); }
void StepFell(ue3::Vector const& at) {
    if (!gM.fell || gM.fellTrack != nullptr || gShepardTrack == nullptr) return;
    gM.fellTrack = gShepardTrack;
    auto const end = TrackEnd(gShepardTrack, gShepardTrackInstance);
    if (!end || std::abs(end->x) + std::abs(end->y) + std::abs(end->z) <= 1.0) return;
    double const flat = std::hypot(end->x - at.x, end->y - at.y);
    if (flat >= 1500.0 || std::abs(end->z - at.z) >= 800.0) return;
    gM.feet = *end;
    ++gCutSerial;
    log::Info("conversation world: moment {}: after the fall the view stands where Shepard's walk ends, {:.2f} m from him and {:+.2f} m "
              "in height", gM.serial, flat / 100.0, (end->z - at.z) / 100.0);
}
void JoinShepard(ue3::Object* pawn, ue3::Vector const& at, bool fell, std::string const& why) {
    if (fell) {
        gM.fell = true;
        gM.fellTrack = nullptr;
    }
    double const flat = std::hypot(at.x - gM.feet.x, at.y - gM.feet.y), height = at.z - gM.feet.z;
    if (auto const rot = fell ? player::Rotation(pawn) : std::nullopt) {
        double const turn = (rot->yaw - gM.facing.yaw) * (2.0 * 3.14159265358979323846 / 65536.0);
        double const c = std::cos(turn), s = std::sin(turn);
        ue3::Vector const ex = gM.eyeOffset;
        gM.eyeOffset.x = static_cast<float>(ex.x * c - ex.y * s);
        gM.eyeOffset.y = static_cast<float>(ex.x * s + ex.y * c);
        gM.facing.yaw = rot->yaw;
    }
    gM.feet = at;
    gM.reach = {};
    gM.blocked = {};
    ++gM.reachJoins;
    ++gCutSerial;
    log::Info("conversation world: moment {}: {}: the view goes with him under a dip, {:.2f} m away and {:+.2f} m in height{} "
              "(worldReachJoins)", gM.serial, why, flat / 100.0, height / 100.0, fell ? ", facing his way" : "");
}

void StepWalkAlong(ue3::Object* pawn, std::optional<ue3::Vector> const& at, double dt) {
    if (Fell()) {
        if (gWalkAlong.pausedByUs) ReleaseWalkAlong("the view went down with Shepard and stands where his walk ends");
        return;
    }
    if (!gSettings.walkAlong) {
        if (gWalkAlong.pausedByUs) ReleaseWalkAlong("worldWalkAlong is off");
        return;
    }
    if (!gWalkAlong.matinee) {
        auto* const inst = static_cast<ue3::Object*>(const_cast<void*>(gShepardTrackInstance));
        ue3::Class* const cls = gSeqInterpClass.Get();
        if (inst == nullptr || cls == nullptr || !ue3::runtime::IsAlive(inst)) return;
        ue3::Object* const seq = ue3::runtime::Get().OuterOfA(inst, cls);
        if (seq == nullptr) return;
        gWalkAlong.matinee = ue3::Kept(seq);
    }
    ue3::Object* const seq = gWalkAlong.matinee.Live();
    if (seq == nullptr || !at) {
        gWalkAlong.pausedByUs = false;
        return;
    }
    int companions = 0;
    bool line = false;
    std::string beside;
    if (auto const groups = gInterpGroupInst.ElementsOf(seq, 64); groups && groups->stride == static_cast<std::int32_t>(sizeof(void*))) {
        for (std::int32_t i = 0; i < groups->count; ++i) {
            ue3::Object* const group = *static_cast<ue3::Object**>(groups->At(i));
            if (group == nullptr || !ue3::runtime::IsAlive(group)) continue;
            bool moves = false;
            if (auto const tracks = gGroupInstTracks.ElementsOf(group, 64); tracks && tracks->stride == static_cast<std::int32_t>(sizeof(void*))) {
                for (std::int32_t k = 0; k < tracks->count && !moves; ++k) {
                    ue3::Object* const track = *static_cast<ue3::Object**>(tracks->At(k));
                    moves = track != nullptr && ue3::runtime::IsAlive(track) && ue3::IsA(track, gTrackInstMoveClass);
                }
            }
            ue3::Object* const actor = gGroupInstActor.Read<ue3::Object*>(group).value_or(nullptr);
            if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor) || !IsPerson(actor)) continue;
#if defined(MEVR_GAME_LE2)
            if (!line) {
                if (ue3::Object* const mesh = PersonMesh(actor); mesh != nullptr && gFaceFxPlaying.Get() != nullptr) {
                    ue3::Params p(ue3::runtime::Get(), gFaceFxPlaying.Get());
                    if (p.Valid() && ue3::runtime::Call(mesh, gFaceFxPlaying.Get(), p)) line = p.ReturnBool().value_or(false);
                }
            }
#endif
            auto const place = player::Location(actor);
            if (moves && place && std::hypot(place->x - at->x, place->y - at->y) <= 500.0) {
                ++companions;
                beside += (beside.empty() ? "" : ", ") + ShortName(actor);
            }
        }
    }
    if (!gInterpIsPlaying.ReadBool(seq).value_or(false) && !gWalkAlong.pausedByUs) companions = 0;  // the matinee is over
    // Shepard's pawn far from the view is no walk the player follows: ME2's ANIMCUTSCENEs park it at the world's origin, and the
    // matinee's groups read six people within 5 m of it in Tali's reintroduction (180 m from the player's place, 2026-11-20: "a line
    // is playing: the walk pauses at its end"); past 30 m it never pauses (ME1's walks keep within a room).
    ik::Vec3 const viewEyes = gDrawnEyes.value_or(V(gM.held));
    if (std::hypot(viewEyes.x - at->x, viewEyes.y - at->y) > 3000.0 && !gWalkAlong.pausedByUs) companions = 0;
    if (companions != 0 && !gWalkAlong.logged) {
        gWalkAlong.logged = true;
        log::Info("conversation world: moment {}: walk along: {} walk{} beside Shepard: the walk waits for a player {:.1f} m behind", gM.serial,
            beside, companions == 1 ? "s" : "", gSettings.walkAlongSettings.pauseUnits / 100.0);
    }
    ik::Vec3 const eyes = gDrawnEyes.value_or(V(gM.held));
    double const gap = std::hypot(eyes.x - at->x, eyes.y - at->y);
    gWalkAlong.companions = companions;
    gWalkAlong.gapUnits = gap;
    switch (cw::StepWalkAlong(gWalkAlong.state, gap, companions, line, std::clamp(dt, 0.0, 0.25), gSettings.walkAlongSettings)) {
    case cw::WalkAlongStep::Pause:
        PauseWalk(true, std::format("the player is {:.1f} m behind Shepard, {} beside him", gap / 100.0, companions));
        break;
    case cw::WalkAlongStep::Resume:
        PauseWalk(false, gWalkAlong.state.gaveUp ? std::format("{:.0f} s paused: worldWalkAlongMaxS", gWalkAlong.state.pausedS)
                         : companions == 0 ? std::string("nobody walks beside Shepard any more")
                                           : std::format("the player caught up, {:.1f} m from Shepard", gap / 100.0));
        break;
    case cw::WalkAlongStep::WaitLine:
        log::Info("conversation world: moment {}: walk along: the player is {:.1f} m behind; a line is playing: the walk pauses at its end",
            gM.serial, gap / 100.0);
        break;
    case cw::WalkAlongStep::Nothing:
        break;
    }
    // The walk waits for a player who pushes toward him and can't get there: never a wait without a way (the wounded on Earth, 102 s).
    if (gSettings.reachJoins && cw::StepBlockedWalk(gM.blocked, gWalkAlong.pausedByUs, gap, gM.pushesToHim, std::clamp(dt, 0.0, 0.25))) {
        JoinShepard(pawn, *at, false, "the walk waits, and the player pushes toward Shepard and comes no nearer");
    }
}

void EndMoment(conversation_world::Link const& link, char const* why, bool publishOff) {
    if (!gM.on) return;
    scene_lighting::Release("the moment ended");
    ReleaseWalkAlong(why);
    if (!gM.provisional) {
        if (StancesOn()) log::Info("conversation world: {}", WriteStance("moment-end", true));
        ue3::Object* const controller = player::Controller();
        EyesEnd(controller, NearPawns(controller, gDrawnEyes.value_or(V(gM.held)), 2000.0, 24), "moment", gM.serial);
    }
    ShowTestHidden();
    gDrawnEyes.reset();
    std::uint64_t const now = GetTickCount64();
    ue3::Object* const pawn = gShepardPawn;
    auto at = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Location(pawn) : std::nullopt;
    // ME1's parking rule (its moment: "a parking place ..., never a place to go"): a cutscene that ends with his pawn still parked at
    // the world's origin (ME2's hideout return on Omega: the conversation that follows begins inside the same imported scene) is
    // joined where the scene last drew him, else the player stays where he stands. Joined at the origin, that conversation and the
    // moment after it played in the void 241 m from the scene (no floor, Zaeed 0.35 m off by his parked pawn, the hands 1-2 m off).
    if (!gM.provisional && at && ParkedAtOrigin(*at)) {
        std::optional<ue3::Vector> const drawn = gM.scenePlace ? gM.scenePlace : ScenePlaceOfShepard(pawn, *at);
        log::Info("conversation world: moment {}: {}: his pawn is parked at the world's origin, never a place to go: {}", gM.serial, why,
            drawn ? std::format("the end goes by where the scene last drew him ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the player", drawn->x,
                        drawn->y, drawn->z, std::hypot(drawn->x - gM.feet.x, drawn->y - gM.feet.y) / 100.0)
                  : std::string("nowhere drawn, the player stays where he stands"));
        at = drawn.value_or(gM.feet);
    }
    ReleaseHeadDrive("the moment ended");
    if (gM.hid) HideShepard(pawn, false);
    // A conversation straight after it, not under the game's black: the player stays where he stands, and the conversation's
    // opening judges from there (Stay, WalkIn or Cut, once). Joined to Shepard first, ME3's walk to the elevator dipped 2.5 m and
    // then walked in 7.5 m (2026-12-04). Under the game's black the black's move stands (worldBlackMoves).
    // Only on a floor that stayed still, at the player's height: on what moved under Shepard this moment (a lift, a shuttle: RideBase
    // carries only one standing on it) or a floor apart, he joins Shepard as before (the same walk's lift rose 6 m with Shepard on it
    // while the player, left on the floor below, caught up by two dips). A base that never moved is floor (ME2's Tali reintroduction
    // ends with Shepard on a BlockingVolume: judged a lift by its being a base, it dipped 4 m, 2026-12-04).
    bool const black = gBlackMs != 0 && now - gBlackMs < 1500;
    ue3::Object* const base = at ? gActorBase.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    bool const carried = gRide.units > 1.0;
    bool const sameFloor = at && std::abs(at->z - gM.feet.z) < 50.0;
    if (!gM.provisional && at && carried) {
        log::Info("conversation world: moment {}: what Shepard stands on ({}) carried him {:.2f} m: the view joins him (it carries only one "
                  "standing on it)", gM.serial, base != nullptr && ue3::runtime::IsAlive(base) ? ue3::runtime::FullName(base) : std::string("gone"),
            gRide.units / 100.0);
    }
    if (!gM.provisional && at && std::string_view(why) == "a conversation began" && !black && !carried && sameFloor) {
        double const apart = std::hypot(at->x - gM.feet.x, at->y - gM.feet.y);
        log::Info("conversation world: moment {}: {} after {:.1f} s: the view stays where the player stands, {:.2f} m from Shepard (the "
                  "conversation's opening judges from there; walked {:.2f} m, {} floor marker{})", gM.serial, why,
            static_cast<double>(now - gM.startMs) / 1000.0, apart / 100.0, gM.walkedUnits / 100.0, gM.markers, gM.markers == 1 ? "" : "s");
        log::Info("conversation world: {}", WalkSummary(gM.walk, "moment", gM.serial));
        gFoot = {true, gM.feet, now};
        gFootPov = {true, ue3::Vector{gM.feet.x + gM.eyeOffset.x, gM.feet.y + gM.eyeOffset.y, gM.feet.z + gM.eyeOffset.z}, gM.facing, gM.fov};
        gEndedShownMs = now;
        NoteFootWorld();
    } else if (!gM.provisional && at) {
        double const apart = std::hypot(at->x - gM.feet.x, at->y - gM.feet.y);
        bool const cut = apart > cw::OpeningLimits{}.stayUnits;
        if (cut) ++gCutSerial;  // the next scene's state (the conversation that follows) dips from black
        log::Info("conversation world: moment {}: {} after {:.1f} s: the view joins Shepard {:.2f} m away{} (walked {:.2f} m, at most "
                  "{:.2f} m apart, turned {:.0f} deg; {} floor marker{}; went with him under the game's black {} times)", gM.serial, why,
            static_cast<double>(now - gM.startMs) / 1000.0, apart / 100.0, cut ? " under a dip" : "", gM.walkedUnits / 100.0,
            gM.apartMaxUnits / 100.0, gM.turnedDeg, gM.markers, gM.markers == 1 ? "" : "s", gM.blackFollowed);
        log::Info("conversation world: {}", WalkSummary(gM.walk, "moment", gM.serial));
        // Where the player now stands, for what follows (a conversation's opening judges from there; ME1: the moment leaves its
        // place as the place on foot).
        gFoot = {true, *at, now};
        gFootPov = {true, ue3::Vector{at->x + gM.eyeOffset.x, at->y + gM.eyeOffset.y, at->z + gM.eyeOffset.z}, gM.facing, gM.fov};
        gEndedShownMs = now;
        NoteFootWorld();  // ... in this world (End's note)
    }
    view_anchor::Hold(std::nullopt);
    if (gDof.IsOff()) gDofBackOwed = true;
    if (publishOff) PublishOff(link);
    if (gRide.units > 0.0) log::Info("conversation world: moment {}: the player rode {:.2f} m with what Shepard stood on", gM.serial, gRide.units / 100.0);
    gRide.units = 0.0;
    gRide.logged = false;
    gRideMomentDelta = {};
    bool const declined = gM.declined;
    gM = {};
    gM.declined = declined;
    gMomentHeld = false;
    gShepardTrack = nullptr;
    gShepardTrackInstance = nullptr;
}

// One tick of the cinematic mode with the world wanted: true while the moment holds the view (the caller returns).
bool TickMoment(float deltaSeconds, conversation_world::Link const& link, ue3::Object* controller, std::optional<std::uint8_t> mode) {
    bool const cinematic = mode && engine::adapter::GameMode(*mode) == engine::adapter::Mode::Cinematic;
    if (!cinematic || !WorldWanted() || link.publish == nullptr) {
        // Into a conversation shown in the world, its opening publishes this tick: no "off" between the two.
        bool const intoConversation = mode && engine::adapter::IsConversationMode(*mode) && WorldWanted();
        EndMoment(link, !cinematic ? "the cinematic mode ended" : "the world mode is off", !intoConversation);
        if (!cinematic) gM.declined = false;
        return false;
    }
    if (gM.declined) return false;
    std::uint64_t const now = GetTickCount64();
    ue3::Object* const pawn = gShepardPawn;
    if (!gM.on) {
        // Begun from the player's own view: on foot a moment ago, or a conversation shown in the world just before.
        // In the same world: a save's load from gameplay begins its cutscene in another (the conversation guard's rule, 2026-12-04).
        ue3::Object* const worldNow = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
        bool const footHere = worldNow != nullptr && worldNow == gFootWorld && ue3::runtime::Get().IndexOf(worldNow) == gFootWorldIndex;
        bool const fromView = footHere && gFootPov.valid && gFoot.valid && now - gFoot.ms < 1500 &&
            (gLastFootRunMs >= 3000 || (gEndedShownMs != 0 && now - gEndedShownMs < 1500));
        if (!fromView || pawn == nullptr) {
            gM.declined = true;
            ++gMomentsNotFromView;
            log::Info("conversation world: a cutscene begins not from the player's own view (around a load, a movie or a screen): "
                      "the 3D screen");
            return false;
        }
        gM.on = true;
        gM.provisional = true;
        gM.serial = ++gSerial;
        gM.walkCutSeen = gCutSerial;  // (the walk's latch counts the cuts from here: SequelWalk.inc)
        gStances = {};
        gM.startMs = now;
        gM.stepMs = now;
        gM.feet = gFoot.pawn;
        gM.eyeOffset = {gFootPov.location.x - gFoot.pawn.x, gFootPov.location.y - gFoot.pawn.y, gFootPov.location.z - gFoot.pawn.z};
        gM.facing = ue3::Rotator{0, gFootPov.rotation.yaw, 0};
        gM.fov = gFootPov.fov;
    }
    double const sinceS = static_cast<double>(now - gM.startMs) / 1000.0;
    auto const at = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Location(pawn) : std::nullopt;
    if (gM.provisional) {
        // ME1's presence rule: Shepard's pawn hidden by the script has no place for the player in this scene.
        if (gHiddenField.ReadBool(pawn).value_or(false)) {
            ++gMomentsHidden;
            log::Info("conversation world: moment {}: Shepard's pawn is hidden in this cutscene (no place for the player): the 3D screen",
                gM.serial);
            gM.declined = true;
            EndMoment(link, "Shepard hidden", true);
            return false;
        }
        bool cameraOfItsOwn = false;
        if (ue3::Object* const camera = player::Camera(controller)) {
            if (void* const target = gViewTargetField.Address(camera)) {
                ue3::Object* const actor = gViewTargetActor.Read<ue3::Object*>(target).value_or(nullptr);
                cameraOfItsOwn = actor != nullptr && actor != pawn && actor != controller;
            }
        }
        // A scene action's matinee (game/SceneAction: in the table, held before Shepard's hand key) is held in first person at
        // once: held, it never moves him, and the player performs it (research/75-scene-actions.md).
        if (scene_action::Claimed()) {
            gM.provisional = false;
            ++gMomentsHeld;
            log::Info("conversation world: moment {}: a scene action's matinee {:.1f} s into the cutscene: held in first person (the "
                      "player performs Shepard's action)", gM.serial, sinceS);
            if (gSettings.dofOff) gDof.Off("a moment held in the world (the matinee's camera focuses for its own shot)");
        }
        switch (!gM.provisional ? cw::Provisional::Wait : cw::StepProvisional(TrackMovedLately(pawn, 300), cameraOfItsOwn, sinceS)) {
        case cw::Provisional::Moment:
            // Someone acts on him in it (the acted-on table, research/76 section 10): not held, the 3D screen.
            if (std::string const acted = acted_on::PlayingMatinee(kGameNumber); !acted.empty()) {
                ++gActedOnMoments;
                log::Info("conversation world: moment {}: someone acts on Shepard in this cutscene ({}: the acted-on table, the census's "
                          "other-actor kind): the 3D screen", gM.serial, acted);
                gM.declined = true;
                EndMoment(link, "someone acts on Shepard", true);
                return false;
            }
            gM.provisional = false;
            gM.actedOnMs = now;
            ++gMomentsHeld;
            log::Info("conversation world: moment {}: a matinee's move track walks Shepard {:.1f} s into the cutscene: held in first "
                      "person (the script's Shepard walks, the view is the player's)", gM.serial, sinceS);
            if (gSettings.dofOff) gDof.Off("a moment held in the world (the matinee's camera focuses for its own shot)");
            break;
        case cw::Provisional::NotOne:
            if (std::string const acted = acted_on::PlayingMatinee(kGameNumber);
                cw::WatchCutscene(gSettings.watch, gHiddenField.ReadBool(pawn).value_or(false), !acted.empty())) {
                // A cutscene with no track for Shepard, watched where the player stands (worldWatch, 2026-12-04): the view stays the
                // player's, the stick walks; a camera filming far off goes to the screen by the remote-shot rule below.
                gM.provisional = false;
                gM.actedOnMs = now;
                ++gMomentsHeld;
                ++gMomentsWatched;
                log::Info("conversation world: moment {}: no track walks Shepard ({}): watched in first person where the player stands "
                          "(worldWatch = on; the scene's camera ignored, the stick walks)", gM.serial,
                    cameraOfItsOwn ? "the scene's camera has the view" : "6 s");
                if (gSettings.dofOff) gDof.Off("a cutscene watched in the world (the matinee's camera focuses for its own shot)");
                break;
            }
            ++gMomentsNoTrack;
            log::Info("conversation world: moment {}: no track walks Shepard ({}): a cutscene for the 3D screen", gM.serial,
                cameraOfItsOwn ? "the scene's camera has the view" : "6 s");
            gM.declined = true;
            EndMoment(link, "not a moment", true);
            return false;
        case cw::Provisional::Wait:
            break;
        }
    }
    // Held: a matinee where someone acts on him that starts later in the same cutscene (another matinee of its sequence) ends the
    // hold for the 3D screen (the host's dip covers the change). A scene action's own matinee is the player's: never looked at.
    if (!gM.provisional && !scene_action::Claimed() && now - gM.actedOnMs >= 1000) {
        gM.actedOnMs = now;
        if (std::string const acted = acted_on::PlayingMatinee(kGameNumber); !acted.empty()) {
            ++gActedOnMoments;
            log::Info("conversation world: moment {}: someone acts on Shepard in a matinee that began {:.1f} s into the held cutscene ({}: "
                      "the acted-on table): the rest on the 3D screen", gM.serial, sinceS, acted);
            gM.declined = true;
            EndMoment(link, "someone acts on Shepard", true);
            return false;
        }
    }
    double const dt = deltaSeconds > 0.0f && std::isfinite(deltaSeconds)
        ? std::clamp(static_cast<double>(deltaSeconds), 0.0, 0.1)
        : std::clamp(static_cast<double>(now - gM.stepMs) / 1000.0, 0.0, 0.1);
    gM.stepMs = now;
    // A moment held in the world: its lighting tracks off and the people they light in the level's light, as a conversation's.
    if (!gM.provisional && gSettings.lightingOff) scene_lighting::Hold("a moment held in the world");
    if (!gM.provisional) {
        RideBase(pawn);  // ME1's RideBase in a moment: what Shepard stands on carries the view
        gM.feet.x += gRideMomentDelta.x;
        gM.feet.y += gRideMomentDelta.y;
        gM.feet.z += gRideMomentDelta.z;
    }
    gRideMomentDelta = {};
    if (!gM.provisional && at) {
        // ME1's black move in a moment: a jump of Shepard's pawn (past 30 units in a tick, ME1's kJumpUnits) while the game's fade
        // is black or was within 1.5 s (the camera's, gBlackMs) takes the view with him whatever the distance, at the same place
        // relative to him, turned to his facing there, under a dip (worldBlackMoves; ME1's curated walks have no sequel entries).
        // Without the black a jump is the script's move: the view stays the player's and joins him at rest (worldMoments = view).
        if (gM.lastAt && std::hypot(at->x - gM.lastAt->x, at->y - gM.lastAt->y) + std::abs(at->z - gM.lastAt->z) > 30.0) {
            bool const black = gSettings.blackMoves && gBlackMs != 0 && now - gBlackMs < 1500;
            double const jump = Distance(*at, *gM.lastAt);
            // ME2's ANIMCUTSCENEs park his pawn at the world's origin for the cutscene (section 6.2): never a place to go.
            bool const parked = std::abs(at->x) + std::abs(at->y) + std::abs(at->z) < 1.0f;
            if (black && !parked) {
                ue3::Vector const offset{gM.feet.x - gM.lastAt->x, gM.feet.y - gM.lastAt->y, 0.0f};
                double turn = 0.0;
                if (auto const rot = player::Rotation(pawn)) {
                    turn = (rot->yaw - gM.facing.yaw) * (2.0 * 3.14159265358979323846 / 65536.0);
                    gM.facing.yaw = rot->yaw;
                }
                double const c = std::cos(turn), s = std::sin(turn);
                ue3::Vector const ex = gM.eyeOffset;
                gM.eyeOffset.x = static_cast<float>(ex.x * c - ex.y * s);
                gM.eyeOffset.y = static_cast<float>(ex.x * s + ex.y * c);
                gM.feet = {static_cast<float>(at->x + offset.x * c - offset.y * s), static_cast<float>(at->y + offset.x * s + offset.y * c),
                    at->z};
                // A walk under one black (ME3's booth walk: 18 m in half a second, 0.3-0.6 m a tick) is followed tick by tick under
                // one dip: the dip and the log line once per black, every step followed.
                bool const first = gM.blackFollowMs == 0 || now - gM.blackFollowMs > 1500;
                gM.blackFollowMs = now;
                ++gM.blackFollowed;
                if (first) {
                    ++gCutSerial;
                    log::Info("conversation world: moment {}: under the game's fade to black the script moved Shepard {:.2f} m: the view "
                              "goes with him (worldBlackMoves; ME1's moment rule), facing his way, under a dip", gM.serial, jump / 100.0);
                }
            } else {
                log::Info("conversation world: moment {}: the script moved Shepard {:.2f} m in a tick{}: the view stays the player's and "
                          "joins him at rest", gM.serial, jump / 100.0,
                    parked ? " (parked at the world's origin for the cutscene)" : ", not under the game's black");
            }
        }
        // Put on another level than the player's (Earth's slide): no way to walk there, so the view goes with him once he is down.
        if (gSettings.reachJoins && !ParkedAtOrigin(*at) && !Fell() &&
            cw::StepReach(gM.reach, std::hypot(at->x - gM.feet.x, at->y - gM.feet.y), at->z - gM.feet.z,
                gM.lastAt ? at->z - gM.lastAt->z : 0.0, !gM.lastAt, dt)) {
            JoinShepard(pawn, *at, true, "the script put Shepard where the player can't walk to");
        }
        StepFell(*at);
        gM.lastAt = *at;
        // Shepard's place in the scene: his pawn's, or in an imported cutscene (his pawn parked at the world's origin) where its
        // animation draws him (research/85 "Why the root positions"; ParkedScenePlace). The walk's circle, the remote-shot rule and
        // the floor marker go by it: by the parked pawn the player could never walk (the circle 700 m off) and every shot was
        // remote once the scene walked on (ME3's walk to the elevator, 2026-12-04: to the screen after 13.4 s).
        std::optional<ue3::Vector> const scenePlace = ScenePlaceOfShepard(pawn, *at);
        ue3::Vector const place = scenePlace.value_or(*at);
        if (scenePlace) gM.scenePlace = *scenePlace;
        if (scenePlace && !gM.parkedLogged && ParkedAtOrigin(*at)) {
            gM.parkedLogged = true;
            log::Info("conversation world: moment {}: his pawn parked at the world's origin, Shepard drawn where the cutscene's animation "
                      "puts him ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the player: the walk, the marker and the remote-shot rule go by "
                      "it", gM.serial, place.x, place.y, place.z, std::hypot(place.x - gM.feet.x, place.y - gM.feet.y) / 100.0);
        }
        if (gSettings.remoteScreen && !gM.provisional && !Fell()) {
            ue3::Object* const camera = player::Camera(controller);
            auto const pov = camera != nullptr ? player::CameraPov(camera) : std::nullopt;
            if (pov && pov->location != nullptr) {
                ue3::Vector const cam = *pov->location;
                ue3::Vector const eyes{gM.feet.x + gM.eyeOffset.x, gM.feet.y + gM.eyeOffset.y, gM.feet.z + gM.eyeOffset.z};
                bool const parkedNow = !scenePlace;  // (parked with no drawn place: nothing to measure from)
                double const toPlayer = Distance(cam, eyes) / 100.0;
                double const toShepard = parkedNow ? 1e9 : Distance(cam, place) / 100.0;
                gM.remoteS = std::min(toPlayer, toShepard) > gSettings.remoteShotM ? gM.remoteS + dt : 0.0;
                if (gM.remoteS >= 0.3) {
                    // ME1's DeclineRemote (research/69 item 46): the 3D screen until the cutscene ends; what follows opens from the
                    // player's place, never from his parked pawn's.
                    Foot const feet{true, gM.feet, now};
                    FootPov const footPov{true, eyes, gM.facing, gM.fov};
                    ++gMomentsRemote;
                    log::Info("conversation world: moment {}: the game's camera films a place {:.0f} m from the player{} (past {:.0f} m for "
                              "0.3 s): a remote shot, on the 3D screen until the cutscene ends; the player's place kept", gM.serial,
                        toPlayer, parkedNow ? " (Shepard parked at the world's origin)" : std::format(" and {:.0f} m from Shepard", toShepard),
                        gSettings.remoteShotM);
                    gM.declined = true;
                    EndMoment(link, "a remote shot", true);
                    gFoot = feet;
                    gFootPov = footPov;
                    return false;
                }
            }
        }
        vr::controllers::State const pads = vr::controllers::Latest();
        vr::host_view::State const view = vr::host_view::Latest();
        if ((pads.active || WalkOverrideOn()) && view.valid && dt > 0.0) {
            gM.pushesToHim = false;
            if (pads.active) TurnByStick(gM.facing, gM.feet, gM.snap, gM.turnedDeg, pads.right.stickX, dt, now, "moment", gM.serial);
            // The head's facing in the world through the held frame (as the conversation's walk takes it).
            ue3::Vector const eyes{gM.feet.x + gM.eyeOffset.x, gM.feet.y + gM.eyeOffset.y, gM.feet.z + gM.eyeOffset.z};
            engine::TrackingFrame const frame = engine::FromCameraView(engine::UnrealVector{eyes.x, eyes.y, eyes.z},
                engine::UnrealRotation{0, gM.facing.yaw, 0}, {view.lookPitch, view.lookYaw, 0},
                {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
            engine::UnrealVector const forward = engine::Apply(frame.rotation, engine::ToBasis(view.head.orientation).forward);
            double const yawDeg = std::atan2(forward.y, forward.x) * (180.0 / 3.14159265358979323846);
            // The walk (SequelWalk.inc): ME1's step inside the circle round Shepard's place, the seat and (under the owner's
            // direction) the imperative holds, the floor and walls (the view walks alone: no trigger is touched).
            WalkMomentTick(pawn, place, pads, yawDeg, dt);
        }
        // His body goes with the player (ME1's worldBody = player, research/69 "The body stays with the player"; research/76
        // section 2 B's note; the owner's ME2 prologue, 2026-11-26: the walk with Joker had no body at all): arm IK keeps the
        // view's frame and the body follower slides the whole body under the player wherever the script walks his pawn
        // (BodyAway().on). His pawn is hidden only while his DRAWN head stays apart from the player's drawn eyes (ME1's
        // StepAwayBody: past 1 m for 0.2 s, back within 0.6 m for 0.5 s), where the slide can't bring him (no tracked
        // controllers, no first person); never shown where the script hid it. Hidden, his mesh is posed each tick
        // (ForceSkelUpdate), else his head would never be measured back.
        double const apart = std::hypot(at->x - gM.feet.x, at->y - gM.feet.y);
        gM.apartMaxUnits = std::max(gM.apartMaxUnits, apart);
        std::optional<HeadPose> const drawn = HeadPoseOf(pawn);
        if (drawn && gDrawnEyes && cw::StepAwayBody(gM.away, std::hypot(drawn->at.x - gDrawnEyes->x, drawn->at.y - gDrawnEyes->y) / 100.0, dt)) {
            double const apartM = std::hypot(drawn->at.x - gDrawnEyes->x, drawn->at.y - gDrawnEyes->y) / 100.0;
            if (gM.away.hidden && !gM.hid && !gHiddenField.ReadBool(pawn).value_or(false)) {
                gM.hid = HideShepard(pawn, true);
                if (gM.hid) {
                    log::Info("conversation world: moment {}: Shepard's drawn body stands {:.1f} m from the player's eyes (the body can't "
                              "follow the player here): hidden while it stands apart (research/76)", gM.serial, apartM);
                }
            } else if (!gM.away.hidden && gM.hid) {
                HideShepard(pawn, false);
                gM.hid = false;
                log::Info("conversation world: moment {}: Shepard's body is back with the player, {:.2f} m", gM.serial, apartM);
            }
        }
        if (gM.hid) {
            if (ue3::Function* const force = gHeadDriveForceSkel.Get()) {
                if (ue3::Object* const mesh = player::Mesh(pawn)) {
                    ue3::Params parms(ue3::runtime::Get(), force);
                    ue3::runtime::Call(mesh, force, parms);
                }
            }
        }
        // The view at the floor he walks on once it is under the player (a stair in the walk): his height, near him.
        if (apart < 120.0) gM.feet.z = at->z;
        // The view sits with him while it is with him (core cw::StepSeat, ME1's numbers); apart, the seat is the script's alone.
        double const seatDt = gM.seatMs != 0 ? std::clamp(static_cast<double>(now - gM.seatMs) / 1000.0, 0.0, 0.1) : 0.0;
        gM.seatMs = now;
        if ((apart < 40.0 && !Fell()) || SeatHolding(gM.seat, gM.seatPlace)) {
            if (std::optional<ik::Vec3> const head = ShepardSceneHead(pawn); head && !gSeatFollow) {
                gCutSerial += SeatDip(SeatPlaceTick(gM.seatPlace, pawn, ik::Vec3{head->x - at->x, head->y - at->y, head->z - at->z},
                                          head->z - at->z, seatDt, gM.eyeOffset, "moment", gM.serial),
                    false, "moment", gM.serial);
            } else if (head) {
                double const h = head->z - at->z;
                cw::SeatStep const step = cw::StepSeat(gM.seat, cw::Vec3{head->x, head->y, head->z}, h,
                    gPawnCrouched.ReadBool(pawn).value_or(false), seatDt);
                if (step.sat) {
                    log::Info("conversation world: moment {}: Shepard sits down (his head {:.2f} m above his place): the view goes with his "
                              "head", gM.serial, h / 100.0);
                }
                if (step.stood) {
                    log::Info("conversation world: moment {}: Shepard gets up: the view comes up with him, {:.2f} m followed", gM.serial,
                        gM.seat.followedUnits / 100.0);
                }
                gM.eyeOffset.x += static_cast<float>(step.move.x);
                gM.eyeOffset.y += static_cast<float>(step.move.y);
                gM.eyeOffset.z += static_cast<float>(step.move.z);
            }
        }
    }
    {
        // The held view's height: the floor lock's on foot (ME1's StepHeldHeight; research/69 item 50): at Shepard within 1.2 m of his
        // pawn (the feet on his floor, above), else apart at the floor under the player's own place; nothing while the seat sets it.
        double const apartNow = at ? std::hypot(at->x - gM.feet.x, at->y - gM.feet.y) : 1e9;
        StepHeldHeight(pawn, {true, SeatHolding(gM.seat, gM.seatPlace), apartNow >= 120.0}, gM.feet, gM.eyeOffset,
            ue3::Rotator{0, gM.facing.yaw, 0}, "moment", gM.serial);
    }
    gM.held = {gM.feet.x + gM.eyeOffset.x, gM.feet.y + gM.eyeOffset.y, gM.feet.z + gM.eyeOffset.z};
    gMomentHeld = true;
    vr::host_view::State const view = vr::host_view::Latest();
    std::optional<engine::TrackingFrame> frame;
    if (view.valid) {
        frame = engine::FromCameraView(engine::UnrealVector{gM.held.x, gM.held.y, gM.held.z}, engine::UnrealRotation{0, gM.facing.yaw, 0},
            {view.lookPitch, view.lookYaw, 0}, {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
    } else if (!gM.provisional && view.timeMs != 0 && now - view.timeMs < 250) {
        // ME3's host publishes the head but no world view while a held moment's camera is still the gameplay camera in the
        // cinematic mode (its first seconds; a scene action's held matinee throughout: research/75-scene-actions.md section 7),
        // though it draws the held place head-tracked: the frame from the held place and the fresh head, life-size, no look.
        frame = engine::FromCameraView(engine::UnrealVector{gM.held.x, gM.held.y, gM.held.z}, engine::UnrealRotation{0, gM.facing.yaw, 0},
            {0, 0, 0}, {0.0f, 0.0f, 0.0f}, view.head, 100.0);
        if (!gM.headOnlyFrameLogged) {
            gM.headOnlyFrameLogged = true;
            log::Info("conversation world: moment {}: the host's view is no world view yet: the held frame from the held place and the "
                      "fresh head", gM.serial);
        }
    }
    // The floor marker (cw::StepMarker): where Shepard's walk ends, while the player follows it.
    MarkerOut marker;
    if (!gM.provisional && at) {
        vr::floor_lock::PawnSample const sample = player::FloorLockSample();
        bool const parkedPawn = std::abs(at->x) + std::abs(at->y) + std::abs(at->z) < 1.0f;
        double const half = parkedPawn ? player::CollisionHalfHeight(pawn).value_or(90.0)
                            : sample.floorValid && sample.floorZ < at->z ? at->z - sample.floorZ : 90.0;
        if (parkedPawn) {
            // An imported cutscene: no track says where his walk ends, so the marker follows where the animation draws him (it
            // follows small moves; a jump makes a new marker).
            if (std::optional<ue3::Vector> const drawnAt = ScenePlaceOfShepard(pawn, *at)) {
                gM.walkEnd = ue3::Vector{drawnAt->x, drawnAt->y, static_cast<float>(drawnAt->z - half)};
            }
        } else if (gShepardTrack != nullptr && gShepardTrack != gM.endTrack && TrackMovedLately(pawn, 500)) {
            gM.endTrack = gShepardTrack;
            auto const end = TrackEnd(gShepardTrack, gShepardTrackInstance);
            // A place the track can't have meant (the origin, or far from where it walks him now) is no walk's end: logged, no marker.
            double const fromHim = end ? std::hypot(end->x - at->x, end->y - at->y) : 0.0;
            if (end && (std::abs(end->x) + std::abs(end->y) + std::abs(end->z) > 1.0) && fromHim < 6000.0) {
                gM.walkEnd = ue3::Vector{end->x, end->y, static_cast<float>(end->z - half)};
            } else {
                log::Info("convo: marker: moment {}: the track's last key gave {} ({:.0f} units from Shepard): no walk's end, no marker",
                    gM.serial, end ? std::format("({:.0f}, {:.0f}, {:.0f})", end->x, end->y, end->z) : std::string("nothing"), fromHim);
            }
        }
        cw::MarkerFacts facts;
        facts.scene = true;
        if (gM.walkEnd) facts.walkEnd = cw::Vec3{gM.walkEnd->x, gM.walkEnd->y, gM.walkEnd->z};
        facts.player = cw::Vec3{gM.feet.x, gM.feet.y, gM.feet.z - half};
        cw::Marker const m = cw::StepMarker(gM.marker, facts, dt);
        if (m.changed) {
            ++gM.markers;
            log::Info("convo: marker: moment {}: {} ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the player", gM.serial, cw::Name(m.need),
                m.at.x, m.at.y, m.at.z, std::hypot(m.at.x - facts.player.x, m.at.y - facts.player.y) / 100.0);
        }
        if (m.alpha > 0.0 && frame) {
            marker.on = true;
            marker.need = m.need;
            marker.at = engine::ToTracking(*frame, engine::UnrealVector{m.at.x, m.at.y, m.at.z});
            marker.alpha = static_cast<float>(m.alpha);
        }
    }
    PublishHeld(link, controller, gM.serial, gCutSerial, gM.held, gM.facing, gM.fov, marker);
    if (frame) view_anchor::Hold(*frame, view);
    gM.frameValid = frame.has_value();
    if (frame) gM.frame = *frame;
    if (!gM.provisional) {
        // The player's head drives Shepard while the view is with him (his pawn shown, within 0.4 m: a drink's matinee lays his
        // head on the bar), his arms the controllers' (the owner's rule: no authored Shepard in first person; the scene's arms only
        // as the broken run, gSceneArmsOn); hidden where his body can't reach (cw::StepHeadDrive).
        double const apart = at ? std::hypot(at->x - gM.feet.x, at->y - gM.feet.y) : 1e9;
        std::optional<ik::Vec3> const eyes =
            frame ? std::optional<ik::Vec3>{ik::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z}} : std::nullopt;
        gM.withHim = at && !gM.hid && apart < 40.0;
        // A scene action (game/SceneAction) gives his arms to the controllers: his body is the player's, as on foot.
        StepHeadDriveTick("moment", gM.serial, pawn, gM.withHim, SeatHolding(gM.seat, gM.seatPlace), eyes,
            gSceneArmsOn && !scene_action::OwnsArms(), &gM.hid);
        // `mevr convo headdrive arms trace on`: the scene's hands four times a second (each hand's source and distances, the props).
        if (gSceneArmsTrace && gHead.torsoOnly && now - gSceneArmsTraceMs >= 250) {
            gSceneArmsTraceMs = now;
            log::Info("conversation world: moment {} at {:.2f} s: scene hands {}", gM.serial,
                static_cast<double>(now - gM.startMs) / 1000.0, arm_ik::SceneHandsJson());
        }
    }
    if (!gM.provisional) StepWalkAlong(pawn, at, dt);  // a matinee with someone beside Shepard waits for the player (ME1's)
    if (!gM.provisional) {
        // The looks at the player's drawn eyes (ME1's StepEyes in a moment: everyone shown within 20 m), the records from above.
        gDrawnEyes = frame ? std::optional<ik::Vec3>{ik::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z}} : std::nullopt;
        EyesStep(controller, NearPawns(controller, gDrawnEyes.value_or(V(gM.held)), 2000.0, 24), gDrawnEyes, "moment", gM.serial);
        if (StancesOn()) {
            double const s = static_cast<double>(now - gM.startMs) / 1000.0;
            if (gStances.written == 0) {
                log::Info("conversation world: {}", WriteStance("moment-begin", true));
            } else if (s - gStances.lastS >= 1.5) {
                log::Info("conversation world: {}", WriteStance("moment", true));
            }
        }
    }
    return true;
}

} // namespace

void TryStartup() {
    if (gStarted || !ue3::runtime::Up()) return;
    ue3::Function* const update = gUpdateCamera.Get();
    if (update == nullptr) return;
    engine::process_event::AddPostHandler(update, &OnUpdateCamera);
    if (ue3::Function* const black = gScriptBlackScreen.Get()) engine::process_event::AddPostHandler(black, &OnScriptBlackScreen);
    gStarted = true;
}


// The vantage (worldVantage; core cw::VantageCandidates / cw::VantageValid): instead of a cut to `mark` (Shepard's place in the scene,
// out of the player's sight, too far or a deck away), a place to watch the scene from: rings round its people (the conversation's
// owner, else the mark), best first, each with a floor (conversation_walk::FloorZ), a clear line from eye height there to the owner's
// head (nothing but people between), and a clear line from the player's eyes to it (a walk he can see). `player` is the player's
// pawn centre, `eyes` his eyes. Read only: nothing is written into the game.
std::optional<ue3::Vector> FindVantage(ue3::Object* pawn, ue3::Object* owner, ue3::Vector const& mark, ue3::Vector const& player,
                                       ue3::Vector const& eyes, char const* when) {
    ue3::Vector centre = mark;
    std::optional<double> facingDeg;
    if (owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner)) {
        if (auto const at = player::Location(owner)) centre = *at;
        if (auto const r = player::Rotation(owner)) facingDeg = r->yaw * (360.0 / 65536.0);
    }
    ue3::Vector const look{centre.x, centre.y, centre.z + 64.0f};
    float const half = static_cast<float>(player::CollisionHalfHeight(pawn).value_or(90.0));
    cw::VantageLimits limits;
    limits.walkMaxUnits = gSettings.vantageWalkUnits;
    limits.riseMaxUnits = gSettings.vantageRiseUnits;
    cw::Vec3 const from{player.x, player.y, player.z};
    std::vector<cw::Vec3> const places = cw::VantageCandidates(cw::Vec3{centre.x, centre.y, centre.z}, from, facingDeg, limits);
    int noFloor = 0, noSight = 0, unseen = 0, outOfReach = 0, tooFar = 0, otherFloor = 0;
    double nearestOutM = 0.0, riseOutM = 0.0;  // the nearest too far, the smallest rise past the limit: what option C would need
    for (cw::Vec3 const& c : places) {
        cw::VantageProbe probe;
        auto const floor = conversation_walk::FloorZ(pawn, cw::Vec3{c.x, c.y, c.z + 40.0}, true, true);
        probe.floor = floor.has_value();
        if (!probe.floor) {
            ++noFloor;
            continue;
        }
        probe.at = cw::Vec3{c.x, c.y, *floor + half};
        // The cheap tests first: the walk's length and rise need no trace.
        double const walkUnits = std::hypot(probe.at.x - from.x, probe.at.y - from.y), riseUnits = std::abs(probe.at.z - from.z);
        if (walkUnits > limits.walkMaxUnits || riseUnits > limits.riseMaxUnits) {
            ++outOfReach;
            if (walkUnits > limits.walkMaxUnits) {
                ++tooFar;
                nearestOutM = tooFar == 1 ? walkUnits / 100.0 : std::min(nearestOutM, walkUnits / 100.0);
            }
            if (riseUnits > limits.riseMaxUnits) {
                ++otherFloor;
                riseOutM = otherFloor == 1 ? riseUnits / 100.0 : std::min(riseOutM, riseUnits / 100.0);
            }
            continue;
        }
        ue3::Vector const atEyes{static_cast<float>(probe.at.x), static_cast<float>(probe.at.y), static_cast<float>(probe.at.z) + 64.0f};
        Blocker const toPeople = BlockerBetween(pawn, atEyes, look);
        probe.sightToPeople = InSight(pawn, atEyes, look) && (toPeople.name.empty() || toPeople.name.starts_with("SFXStuntActor"));
        if (!probe.sightToPeople) {
            ++noSight;
            continue;
        }
        Blocker const toIt = BlockerBetween(pawn, eyes, atEyes);
        probe.sightFromPlayer = InSight(pawn, eyes, atEyes) && toIt.name.empty();
        if (!probe.sightFromPlayer) {
            ++unseen;
            continue;
        }
        if (!cw::VantageValid(probe, from, limits)) continue;
        ue3::Vector const at{atEyes.x, atEyes.y, static_cast<float>(probe.at.z)};
        log::Info("conversation world: conversation {}: vantage ({}): ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the player ({:+.2f} m up), "
                  "{:.2f} m from the scene's people, sight ok both ways ({} places tried)", gC.serial, when, at.x, at.y, at.z,
            std::hypot(at.x - player.x, at.y - player.y) / 100.0, (at.z - player.z) / 100.0,
            std::hypot(at.x - centre.x, at.y - centre.y) / 100.0, noFloor + noSight + unseen + outOfReach + 1);
        return at;
    }
    log::Info("conversation world: conversation {}: vantage ({}): none ({} places: {} no floor, {} out of reach ({} farther than {:.0f} m, "
              "the nearest {:.1f} m; {} more than {:.1f} m up or down, the least {:.1f} m), {} no sight of the scene's people, {} out of "
              "the player's sight): the cut stands", gC.serial, when, places.size(), noFloor, outOfReach, tooFar,
        limits.walkMaxUnits / 100.0, nearestOutM, otherFloor, limits.riseMaxUnits / 100.0, riseOutM, noSight, unseen);
    return std::nullopt;
}

// The scene's place for Shepard after the opening, judged where it comes to rest (research/96, worldStartPlace = scene): the stage
// places him again during lines (withheld at the source: the player's place is the player's) and a line may walk him (a root motion
// the pin undoes), so the drawn scene goes on composed round a Shepard who is not where the player is. Once that place has rested a
// second more than "where he stands" from the player's place, ME1's opening rule decides (cw::DecideOpening): within 1.5 m nothing;
// in sight (three lines, and nothing but people between the eyes and there), on a floor, within a walk: a walk-in (the boundary
// around it, the floor marker on it; the player walks there himself); else another space: the player is put there under a dip,
// facing the conversation's owner (ME1's Cut).
void StepScenePlace(ue3::Object* pawn, std::uint64_t now) {
    if (!gSettings.startPlaceScene || pawn == nullptr) return;
    // Where the drawn scene has Shepard now: the stage's latest placement of him (withheld at the source; ME2 places him by the
    // stage, its walking gestures never moved his pawn: research/96 section 1.5) once it has rested a second; else the summed
    // walk the pin undid, once that has rested a second. The stage's place is a floor point: his centre stands his half height
    // above it.
    std::optional<ue3::Vector> want;
    // ME1's parking rule: a track that wants him at the world's origin parks him for an imported cutscene (its people drawn by their
    // animations' roots, research/85), never a place to go. Taken as one, ME2's hideout return cut the player 241 m into the void
    // (no floor, its parked people "within 10 m" there) a second into the conversation, 2026-12-06.
    if (gC.sceneWantsShepard && ParkedAtOrigin(gC.sceneWants)) {
        if (!gC.parkedWantLogged) {
            gC.parkedWantLogged = true;
            log::Info("conversation world: conversation {}: the scene's track wants Shepard at the world's origin (parked for an imported "
                      "cutscene): never a place to go, the player stays", gC.serial);
        }
    } else if (gC.sceneWantsShepard && gC.sceneAskMs != 0 &&
        cw::StepWantRest(gC.sceneRest, cw::Vec3{gC.sceneWants.x, gC.sceneWants.y, gC.sceneWants.z}, now) >= 1000) {
        want = gC.sceneWants;
        auto const half = player::CollisionHalfHeight(pawn);
        if (half && gC.pin.z - want->z > *half * 0.5) want->z += static_cast<float>(*half);
    } else if (gC.gameMoveMs != 0 && now - gC.gameMoveMs >= 1000) {
        want = ue3::Vector{gC.markAt.x + gC.gameWalk.x, gC.markAt.y + gC.gameWalk.y, gC.markAt.z + gC.gameWalk.z};
    }
    if (!want) return;
    ue3::Vector const at = *want;
    // Decided already (in three dimensions: a shaft's foot lies straight under its top).
    if (std::hypot(at.x - gC.sceneDecidedAt.x, at.y - gC.sceneDecidedAt.y, at.z - gC.sceneDecidedAt.z) <= cw::OpeningLimits{}.stayUnits) return;
    gC.sceneDecidedAt = at;
    cw::OpeningFacts facts;
    facts.known = true;
    facts.markUnits = std::hypot(at.x - gC.pin.x, at.y - gC.pin.y);
    facts.riseUnits = at.z - gC.pin.z;
    ue3::Vector const eyes = gDrawnEyes ? ue3::Vector{static_cast<float>(gDrawnEyes->x), static_cast<float>(gDrawnEyes->y), static_cast<float>(gDrawnEyes->z)}
                                        : ue3::Vector{gC.pin.x, gC.pin.y, gC.pin.z + 64.0f};
    ue3::Vector const head{at.x, at.y, at.z + 64.0f};
    Blocker const between = BlockerBetween(pawn, eyes, head);
    // Nothing but people between (BlockerBetween walks past pawns; ME3's stunt actors are people too, not pawns).
    bool const personBetween = between.name.starts_with("SFXStuntActor");
    facts.sightToMark = InSight(pawn, eyes, head) && (between.name.empty() || personBetween);
    // The floor: the world's static geometry (FastTrace), else anything a trace with actors meets (ME3's elevator halls: FastTrace
    // found no floor at a place 6 m on at the player's own height, 2026-12-04), from 60 units over the place (a floor point or a
    // centre) to past the feet.
    float const halfUnits = static_cast<float>(player::CollisionHalfHeight(pawn).value_or(90.0));
    Blocker const floorHit =
        BlockerBetween(pawn, ue3::Vector{at.x, at.y, at.z + 60.0f}, ue3::Vector{at.x, at.y, at.z - halfUnits - 60.0f});
    bool const floorStatic = FloorUnder(pawn, pawn, at);
    facts.floorAtMark = floorStatic || !floorHit.name.empty();
    facts.peopleNearMark = 0;
    for (ue3::Object* const o : NearPawns(player::Controller(), ik::Vec3{at.x, at.y, at.z}, 1000.0, 24)) {
        if (auto const p = player::Location(o); p && std::abs(p->z - at.z) <= 300.0) ++facts.peopleNearMark;
    }
    // The walk guard's triggers on the way there (a walk-in it would stop short of is no walk-in).
    std::optional<std::string> const guardedEdge =
        cwalk::GuardedEdgeOnWay(WalkStepFacts(pawn, gC.pin, gC.pin, true, gC.serial), cw::Vec3{gC.pin.x, gC.pin.y, gC.pin.z}, cw::Vec3{at.x, at.y, at.z});
    facts.wayGuarded = guardedEdge.has_value();
#ifdef MEVR_MOD_DLL
    if (gCutProbe != CutProbe::Off) {
        bool local = false;
        for (auto* actor : Speakers(gC.controller, ConversationPlayer(gC.controller))) {
            if (actor == pawn || !IsPerson(actor)) continue;
            auto const pos = player::Location(actor);
            if (!pos || gActorHiddenRead.ReadBool(actor).value_or(true) ||
                std::hypot(pos->x - gC.pin.x, pos->y - gC.pin.y) > 1000.0 || std::abs(pos->z - gC.pin.z) > 300.0 ||
                std::hypot(pos->x - at.x, pos->y - at.y) <= 1000.0) {
                local = false;
                break;
            }
            local = true;
        }
        bool const recentBlack = gBlackMs != 0 && now - gBlackMs <= 1500;
        // Capture inputs before either placement decision. Coordinates in game units (cm).
        log::Info("director input: {{\"scene\":{},\"ms\":{},\"entry\":{},\"placement\":{{\"distanceCm\":{},\"riseCm\":{},"
                  "\"floor\":{},\"sight\":{},\"guarded\":{},\"people\":{},\"local\":{},\"recentBlack\":{}}}}}",
            gC.serial, now - gC.startMs, gEntryNow.Read<std::int32_t>(gC.controller).value_or(-1),
            facts.markUnits, facts.riseUnits, facts.floorAtMark, facts.sightToMark, facts.wayGuarded, facts.peopleNearMark, local, recentBlack);
        bool const keep = cw::KeepLocalCast(facts, local, recentBlack);
        log::Info("cut probe: destination {:.2f} m, nearby people {}, cast local {}, would stay {}, placement enabled {}",
            facts.markUnits / 100.0, facts.peopleNearMark, local, keep, gCutProbe == CutProbe::Placement);
        if (keep && gCutProbe == CutProbe::Placement) return;
    }
#endif
    cw::Opening const place = cw::DecideOpening(facts, cw::OpeningRule::Auto);
    if (guardedEdge) {
        log::Info("conversation world: conversation {}: the way to the scene's place crosses a trigger's edge the walk guard stops at ({}): "
                  "no walk-in there", gC.serial, *guardedEdge);
    }
    log::Info("conversation world: conversation {}: the scene's place for Shepard rests {:.2f} m from the player ({:+.2f} m up, {}, "
              "between: {}, {}, {} of the scene's people within 10 m): {} (worldStartPlace = scene)", gC.serial, facts.markUnits / 100.0,
        facts.riseUnits / 100.0, facts.sightToMark ? "in sight" : "out of sight", between.name.empty() ? std::string("nothing") : between.name,
        floorStatic ? std::string("a floor there") : !floorHit.name.empty() ? std::format("a floor there ({})", floorHit.name) : std::string("no floor there"),
        facts.peopleNearMark,
        place == cw::Opening::Stay ? (facts.markUnits > cw::OpeningLimits{}.stayUnits || std::abs(facts.riseUnits) > cw::OpeningLimits{}.stayUnits
                                          ? "parked out of the scene's camera (no floor, nobody near): the player stays"
                                          : "where he stands") : place == cw::Opening::WalkIn ? "a walk-in: the boundary and the floor marker there"
                                                                                       : "another space: the player goes there under a dip");
    if (place == cw::Opening::Stay) return;
    if (place == cw::Opening::Cut && gSettings.vantage && cw::VantageWanted({place, facts, gC.actedOnLines})) {
        ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr);
        if (auto const v = FindVantage(pawn, owner, at, gC.pin, eyes, "the scene's place")) {
            gC.scenePlace = *v;
            gC.start = *v;
            gC.sceneVantage = true;
            gC.circleFollow = {};
            ++gC.vantages;
            return;
        }
        ++gC.vantagesNone;
    }
    gC.sceneVantage = false;
    gC.scenePlace = at;
    if (place == cw::Opening::WalkIn) {
        gC.start = at;
        gC.circleFollow = {};  // the walk's circle begins again round the scene's place (cw::FollowSceneWalk)
        ++gC.sceneWalkIns;
        return;
    }
    gC.sceneCutUnits += facts.markUnits;
    ++gC.sceneCuts;
    gC.pin = at;
    gC.start = at;
    gC.circleFollow = {};
    gC.scenePlace.reset();  // he is there: no marker
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr);
    if (auto const ownerAt = owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
        ownerAt && std::hypot(ownerAt->x - at.x, ownerAt->y - at.y) > 10.0) {
        double const yawDeg = std::atan2(ownerAt->y - at.y, ownerAt->x - at.x) * (180.0 / 3.14159265358979323846);
        std::int32_t const yaw = static_cast<std::int32_t>(yawDeg * 65536.0 / 360.0);
        // The eyes' offset from his pawn turns with the facing (it is in the world's axes).
        double const turn = (yaw - gC.facing.yaw) * (2.0 * 3.14159265358979323846 / 65536.0);
        double const ox = gC.eyeOffset.x, oy = gC.eyeOffset.y;
        gC.eyeOffset.x = static_cast<float>(ox * std::cos(turn) - oy * std::sin(turn));
        gC.eyeOffset.y = static_cast<float>(ox * std::sin(turn) + oy * std::cos(turn));
        gC.facing.yaw = yaw;
    }
    ++gCutSerial;
}

// An acted-on line reached (the owner, 2026-12-02: "first person until that line"): the rest of the conversation on the 3D screen,
// under one dip. While it was held the stage's placements of Shepard and of the people kept where they stood were withheld
// (KeepAtSource), and the circle may have walked people: under the dip they go back to the stage's places (Shepard's latest, else his
// opening mark, facing the nearest of them; each person's latest ask, else where the scene first had it), so the line's two-person
// animation plays where it was authored. The hold then ends as at a conversation's end (End: its summaries, looks, lighting, the
// circle let go), and the conversation stays followed as skipped: its next ticks leave it to the game.
void ActedOnToScreen(conversation_world::Link const& link, ue3::Object* conversation, std::int32_t entry, std::int32_t reply) {
    std::uint32_t const serial = gC.serial;
    std::uint64_t const startMs = gC.startMs;
    std::uint64_t const now = GetTickCount64();
    // The stage's places, taken before End forgets them (End turns Shepard to the held facing: he is placed after it).
    struct Put {
        ue3::Object* actor;
        ue3::Vector at;
        double yawDeg;
    };
    std::vector<Put> puts;
    std::string shepard = "Shepard not moved (no view held yet)";
    ue3::Object* const pawn = gShepardPawn != nullptr && ue3::runtime::IsAlive(gShepardPawn) ? gShepardPawn : nullptr;
    std::optional<Put> shepardPut;
    if (gC.placed) {
        for (Kept const& k : gC.kept) {
            if (k.actor == nullptr || !ue3::runtime::IsAlive(k.actor) || k.actor == gShepardPawn) continue;
            std::optional<ue3::Vector> place;
            if (auto const it = gMotion.people.find(k.actor); it != gMotion.people.end()) {
                place = it->second.stageAt ? it->second.stageAt : it->second.homeAt;
            }
            if (!place && k.wantMs != 0) place = k.wantAt;
            auto const rot = player::Rotation(k.actor);
            if (place) puts.push_back({k.actor, CentreOverFloor(k.actor, *place), rot ? rot->yaw * (360.0 / 65536.0) : 0.0});
        }
        char const* from = "";
        auto const place = pawn != nullptr ? ShepardScenePlace(pawn, from) : std::nullopt;
        auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
        if (place && at) {
            auto const rot = player::Rotation(pawn);
            double yaw = rot ? rot->yaw * (360.0 / 65536.0) : 0.0;
            double nearest = 1e9;
            for (Put const& p : puts) {
                double const d = std::hypot(p.at.x - place->x, p.at.y - place->y);
                if (d < nearest && d > 1.0) {
                    nearest = d;
                    yaw = std::atan2(p.at.y - place->y, p.at.x - place->x) * (180.0 / 3.14159265358979323846);
                }
            }
            shepardPut = Put{pawn, *place, yaw};
            shepard = std::format("Shepard to {} ({:.2f} m from the player's place){}", from,
                std::hypot(place->x - at->x, place->y - at->y) / 100.0,
                nearest < 1e9 ? std::format(", facing the nearest of them ({:.2f} m)", nearest / 100.0) : std::string());
        } else {
            shepard = "Shepard not moved (the scene never placed him)";
        }
    }
    End(link, "an acted-on line: the rest on the 3D screen");
    unsigned put = 0;
    for (Put const& p : puts) {
        auto const at = ue3::runtime::IsAlive(p.actor) ? player::Location(p.actor) : std::nullopt;
        if (!at || std::hypot(p.at.x - at->x, p.at.y - at->y) < 30.0) continue;  // where the stage has it already
        if (PutPersonAt(p.actor, p.at, p.yawDeg)) ++put;
    }
    if (shepardPut && !PutPersonAt(shepardPut->actor, shepardPut->at, shepardPut->yawDeg)) shepard += ": refused (SetLocation)";
    log::Info("conversation world: conversation {}: an acted-on line at {:.1f} s ({} {}): the rest on the 3D screen under a dip; {}; {} "
              "of its people put back where the stage had them", serial, static_cast<double>(now - startMs) / 1000.0,
        reply >= 0 ? "Shepard's reply" : "entry", reply >= 0 ? reply : entry, shepard, put);
    gC.on = true;
    gC.serial = serial;
    gC.controller = conversation;
    gC.startMs = startMs;
    gC.why = "an acted-on line: the rest on the 3D screen";
    gC.skipped = true;
    ++gActedOnConversations;
    ++gActedOnSwitches;
    ++gCutSerial;  // the host's dip from black over the switch (FootCut: the counter with no scene held)
    if (link.publish != nullptr) {
        cw::State s{};
        s.cut = gCutSerial;
        link.publish(&s);
    }
}

// The streamed levels of the player's world that are still loading or being shown (cw::AfterLoadFacts::streaming); ReflectCheck's
// rows: CheckLe2CaptureRig (ME2), CheckLe3MountedGun (ME3).
ue3::FieldRef gStreamingLevels{"Engine.WorldInfo", "StreamingLevels", ue3::kEveryGame};
ue3::ClassRef gLevelStreamingClass{"Engine.LevelStreaming", ue3::kEveryGame};
ue3::FieldRef gStreamPackage{"Engine.LevelStreaming", "PackageName", ue3::kEveryGame};
ue3::FieldRef gStreamLoaded{"Engine.LevelStreaming", "LoadedLevel", ue3::kEveryGame};
ue3::FieldRef gStreamShouldLoad{"Engine.LevelStreaming", "bShouldBeLoaded", ue3::kEveryGame};
ue3::FieldRef gStreamShouldShow{"Engine.LevelStreaming", "bShouldBeVisible", ue3::kEveryGame};
ue3::FieldRef gStreamVisible{"Engine.LevelStreaming", "bIsVisible", ue3::kEveryGame};

// The first streamed level still loading or being shown ("" none); nullopt when the list can't be read (then: wait).
std::optional<std::string> StreamingNow(ue3::Object* world) {
    auto const list = world != nullptr ? gStreamingLevels.ElementsOf(world, 4096) : std::nullopt;
    if (!list || list->stride != sizeof(ue3::Object*)) return std::nullopt;
    ue3::Reflection& r = ue3::runtime::Get();
    for (int i = 0; i < list->count; ++i) {
        ue3::Object* const level = *static_cast<ue3::Object**>(list->At(i));
        if (level == nullptr || !r.IsAlive(level) || !ue3::IsA(level, gLevelStreamingClass)) continue;
        auto const shouldLoad = gStreamShouldLoad.ReadBool(level);
        auto const shouldShow = gStreamShouldShow.ReadBool(level);
        auto const visible = gStreamVisible.ReadBool(level);
        auto const loadedAt = gStreamLoaded.Read<ue3::Object*>(level);
        if (!shouldLoad || !shouldShow || !visible || !loadedAt) return std::nullopt;
        bool const loaded = *loadedAt != nullptr && r.IsAlive(*loadedAt);
        if ((*shouldLoad && !loaded) || (*shouldShow && !*visible)) {
            auto const name = gStreamPackage.Read<ue3::Name>(level);
            return std::format("{} ({})", name ? r.ToString(*name) : std::string("a level"), *shouldLoad && !loaded ? "loading" : "being shown");
        }
    }
    return std::string();
}

// A conversation the load guard alone left on the 3D screen goes into the world once the world is settled (cw::DecideAfterLoad; the
// owner's report 2026-11-29-204442: ME2's Lazarus shuttle opens 0.1 s after a 14 s movie, in the same world, with no load). The
// opening then runs as any other's from here, a Cut (the place on foot is from before the movie): his place under the host's dip
// from the screen, his seat by the seat rule.
void StepAfterLoad(ue3::Object* controller, std::uint64_t now) {
    if (!gSettings.afterLoad || controller == nullptr) return;
    ue3::Object* const world = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    cw::AfterLoadFacts facts;
    facts.guardOnly = true;
    facts.sameWorld = world != nullptr && world == gFootWorld && ue3::runtime::Get().IndexOf(world) == gFootWorldIndex;
    facts.worldKnown = world != nullptr && ue3::runtime::IsAlive(world);
    std::optional<std::string> const streaming = StreamingNow(world);
    facts.streaming = !streaming || !streaming->empty();
    facts.drawnS = gDrawnSinceMs != 0 ? static_cast<double>(now - gDrawnSinceMs) / 1000.0 : 0.0;
    facts.sinceOpenS = static_cast<double>(now - gC.startMs) / 1000.0;
    cw::AfterLoadLimits limits;
    limits.otherWorlds = gSettings.afterLoad >= 2;
    cw::AfterLoad const verdict = cw::DecideAfterLoad(facts, limits);
    if (verdict == cw::AfterLoad::Never) {
        gC.guardOnly = false;
        log::Info("conversation world: conversation {}: stays on the 3D screen: {}", gC.serial,
            world == nullptr ? "the world isn't known"
                             : "another world than the last one on foot (a save's load or a level change; worldAfterLoad = 1)");
        return;
    }
    if (verdict == cw::AfterLoad::Wait) {
        double const drawnNeeded = facts.sameWorld ? limits.drawnS : std::max(limits.drawnS, limits.otherWorldDrawnS);
        std::string const why = !streaming ? std::string("the streamed levels can't be read")
                                : !streaming->empty() ? "a streamed level: " + *streaming
                                : facts.drawnS < drawnNeeded ? std::format("the world not drawn for {:.0f} s yet", drawnNeeded)
                                                             : std::string("not 2 s into it yet");
        if (why != gC.afterLoadWhy) {
            gC.afterLoadWhy = why;
            log::Info("conversation world: conversation {}: on the 3D screen at {:.1f} s, the world to follow when settled: waits for {}",
                gC.serial, facts.sinceOpenS, why);
        }
        return;
    }
    gC.skipped = false;
    gC.handedOver = true;
    ++gAfterLoadHandovers;
    log::Info("conversation world: conversation {}: the world is settled {:.1f} s into it ({}, nothing streaming, "
              "drawn {:.1f} s): from the 3D screen into the world, first person (worldAfterLoad); the opening a Cut to his place",
        gC.serial, facts.sinceOpenS,
        facts.sameWorld ? "the same world as on foot" : "a world new since the last stretch on foot: a load, a level change or a new game",
        facts.drawnS);
}

// The scene's people but Shepard, each shown or hidden (the actor's bHidden or its mesh's HiddenGame), as the presence rules see
// them; `hidden` counts the hidden ones.
std::string PeopleShown(ue3::Object* conversation, ue3::Object* pawn, int* hidden = nullptr) {
    std::string people;
    for (ue3::Object* const actor : Speakers(conversation, ConversationPlayer(conversation))) {
        if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor) || !IsPerson(actor)) continue;
        ue3::Object* const mesh = PersonMesh(actor);
        bool const h = gActorHiddenRead.ReadBool(actor).value_or(false) || (mesh != nullptr && gMeshHiddenGame.ReadBool(mesh).value_or(false));
        if (h && hidden != nullptr) ++*hidden;
        people += std::format("{}{} {}", people.empty() ? "" : ", ", ShortName(actor), h ? "hidden" : "shown");
    }
    return people.empty() ? std::string("none but Shepard") : people;
}

#ifdef MEVR_MOD_DLL
#include "SequelObserver.inc"
#endif

void Tick(float deltaSeconds, conversation_world::Link const& link) {
    // A tick that holds no view in the world says so to the host's floor lock (StepHeldHeight says the word when one is held).
    struct HeldWordEnd {
        ~HeldWordEnd() {
            if (!gHeldWordSet) {
                player::SetHeldView(vr::floor_lock::HeldStand::None, 0.0, false);
                gHeldStandLogged = vr::floor_lock::HeldStand::None;
            }
            gHeldWordSet = false;
        }
    } heldWordEnd;
    gFloorNow = link.floor;
    TryStartup();
    RefreshSettings();
    ue3::Object* const controller = player::Controller();
    gShepardPawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    // The source hooks' questions are ours while the world mode is wanted (Mod.cpp installs the hooks then).
    engine::conversation_hooks::SetKeepProvider(WorldWanted() && gSourceOn ? &KeepAtSource : nullptr);
    engine::conversation_hooks::SetMoveTrackProvider(WorldWanted() && gSourceOn ? &OnMoveTrack : nullptr);
    auto const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    bool const conversationMode = mode && engine::adapter::IsConversationMode(*mode);
#ifdef MEVR_MOD_DLL
    if (gObserver.armed) ObserveDirector(controller, conversationMode);
#endif
    if (world_drawn::Now(1500)) {
        if (gDrawnSinceMs == 0) gDrawnSinceMs = GetTickCount64();
    } else {
        gDrawnSinceMs = 0;
    }
    if (mode && *mode == 0) {
        // Not his pawn parked at the world's origin (a tick of mode 0 between an imported cutscene and the conversation it runs
        // into: ME2's hideout return took the origin as the player's place, and the conversation opened in the void).
        auto const footAt = player::Location(player::Pawn(controller));
        bool const parkedFoot = footAt && ParkedAtOrigin(*footAt);
        if (footAt && !parkedFoot) gFoot = {true, *footAt, GetTickCount64()};
        gFootWorld = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
        gFootWorldIndex = gFootWorld != nullptr ? ue3::runtime::Get().IndexOf(gFootWorld) : -1;
        if (ue3::Object* const local = gLocalPlayer.Read<ue3::Object*>(controller).value_or(nullptr)) {
            if (auto const plane = gNearClip.Read<float>(local); plane && std::isfinite(*plane) && *plane > 0.0f && *plane < 50.0f) {
                gFootNear = *plane;  // the player's plane on foot (a conversation's is a metre or more)
            }
        }
        if (gOnFootSinceMs == 0) gOnFootSinceMs = GetTickCount64();
        gLastFootRunMs = GetTickCount64() - gOnFootSinceMs;
        gOnlyScenesSinceFoot = true;
        if (WorldWanted() && !parkedFoot) CircleNoteFoot();  // where the squad stands with the player (ME1's Foot::squad)
        ue3::Object* const camera = player::Camera(controller);
        auto const pov = camera != nullptr && !parkedFoot ? player::CameraPov(camera) : std::nullopt;
        if (pov && pov->location != nullptr && pov->rotation != nullptr && pov->fov != nullptr) {
            // The eyes on foot where the renderer draws them, at the recenter point (the held view's frame origin: the drawn
            // eye midpoint without the player's own lean), else the game's camera. ME3's renderer draws the first-person eyes
            // about 28 units above the game's camera on foot and nothing above a held view (2026-11-20: a conversation held
            // from the camera drew the eyes 0.32 m low), so a held place taken from the camera starts low; from the drawn eyes it
            // is the view on foot. ME2's drawn eyes are its camera (FPC3's runs), so nothing changes there.
            ue3::Vector eyes = *pov->location;
            if (auto const frame = view_anchor::Current(); frame && vr::host_view::Latest().valid) {
                engine::UnrealVector const origin = engine::OriginWorld(*frame);
                ue3::Vector const drawn{static_cast<float>(origin.x), static_cast<float>(origin.y), static_cast<float>(origin.z)};
                double const apart = Distance(drawn, *pov->location);
                if (apart < 80.0) {
                    eyes = drawn;
                    static double s_loggedApart = -1.0;
                    if (std::abs(apart - s_loggedApart) > 5.0) {
                        s_loggedApart = apart;
                        log::Info("conversation world: on foot the eyes are drawn {:.0f} units from the game's camera ({:+.0f}, {:+.0f}, {:+.0f}): "
                                  "a scene held from the view on foot keeps the drawn eyes", apart, drawn.x - pov->location->x,
                            drawn.y - pov->location->y, drawn.z - pov->location->z);
                    }
                }
            }
            gFootPov = {true, eyes, *pov->rotation, *pov->fov};
            if (WorldWanted()) {
                ue3::Object* const pawn = player::Pawn(controller);
                std::optional<ik::Vec3> const animated = ShepardSceneHead(pawn);
                LearnEyeFromHead(pawn, eyes, *pov->rotation,
                    animated ? std::optional<engine::UnrealVector>(engine::UnrealVector{animated->x, animated->y, animated->z}) : std::nullopt);
            }
        }
    } else if (mode && engine::adapter::IsFootOrWheelMode(*mode) && gOnFootSinceMs != 0) {
        // The power or weapon wheel is open over the world on foot (no load can sit behind it): the stretch on foot goes on.
        // Wilson's second conversation (report 2026-11-29-203801, 2026-12-02): both wheels open for 16 s, then 0.7 s on foot
        // before the medi-gel tutorial's conversation, which was left on the 3D screen as if a load had opened it.
        gLastFootRunMs = GetTickCount64() - gOnFootSinceMs;
    } else {
        gOnFootSinceMs = 0;
        if (mode) {
            auto const context = engine::adapter::GameMode(*mode);
            if (context != engine::adapter::Mode::Cinematic && context != engine::adapter::Mode::Conversation) gOnlyScenesSinceFoot = false;
        } else {
            gOnlyScenesSinceFoot = false;
        }
    }
    // The level's light on foot (the owner, 2026-12-06: "on foot too"): the people a lighting track lit, in a scene held in the
    // world or shown on the 3D screen, walk on in the level's light; not on foot, the director's lighting is left alone and the
    // people its tracks light are noted (game/SceneLighting). Whatever the conversation mode: the screen's scenes leave it too.
    if (gSettings.lightingOff && mode) {
        if (*mode == 0) {
            scene_lighting::OnFoot();
        } else {
            scene_lighting::Survey();
        }
    }
    if (gDofBackOwed && gOnFootSinceMs != 0 && GetTickCount64() - gOnFootSinceMs >= 3000) {
        gDofBackOwed = false;
        gDof.Back("the conversation in the world ended (after 3 s on foot)");  // sent once the world is drawn (game/WorldDrawn)
    }
    gDof.Step();
    if (!conversationMode || !WorldWanted() || link.publish == nullptr) {
        End(link, !conversationMode ? "the game left its conversation mode" : !WorldWanted() ? "the world mode is off" : "an older host");
        StepFootage(controller, mode);  // a remote shot: the 3D screen at half rate (research/85; PublishArmed sends it)
        // A level cutscene that walks Shepard (a moment, ME1's worldMoments = view): its own held view.
        if (TickMoment(deltaSeconds, link, controller, mode)) return;
        std::uint64_t const nowMs = GetTickCount64();
        bool const armed = WorldWanted() && mode && *mode == 0 && gOnFootSinceMs != 0 && nowMs - gOnFootSinceMs >= 3000 && gFootPov.valid;
        bool const handover = gEndedShownMs != 0 && nowMs - gEndedShownMs < 300 && mode && !conversationMode;
        PublishArmed(link, armed, handover);
        return;
    }
    EndMoment(link, "a conversation began", false);  // the conversation's opening holds the view from the moment's place
    // A cutscene declined for the 3D screen stays declined until the cinematic mode ends, and TickMoment never sees the
    // conversation mode: without this the decline outlived the conversation after it, and the next cutscene went to the screen
    // unjudged (ME3's opening, 2026-12-04: the intro crawl's decline kept the walk to the elevator after proear_walk2trial_m
    // off the moment rule, so the elevator's conversation opened with a cut from the screen).
    if (gM.declined) {
        gM.declined = false;
        log::Info("conversation world: a conversation began: the next cutscene is judged afresh (the last one's 3D screen let go)");
    }
    ue3::Object* const conversation = LiveConversation(controller);
    if (conversation == nullptr) {
        End(link, "no live conversation");
        return;
    }
    std::uint64_t const now = GetTickCount64();
    if (!gC.on || conversation != gC.controller) {
        End(link, "another conversation began");
        // On foot in this same world: a save's load from gameplay (ME3's docking ride, Save_0090 loaded from the Citadel,
        // 2026-12-04) opened its conversation 1.4 s after the player stood in the old world, and the guard took those minutes on
        // foot for a stretch before it: the ride was held in the world and the load after it never finished. A load makes
        // another world (WorldInfo and its index), so the old stretch doesn't count (worldAfterLoad decides once it settles).
        ue3::Object* const worldNow = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
        bool const footHere = worldNow != nullptr && worldNow == gFootWorld && ue3::runtime::Get().IndexOf(worldNow) == gFootWorldIndex;
        // Or straight after a scene held in this world (a conversation or a moment, the moment rule's "a conversation shown in the
        // world just before"): its end is the player's own view. ME3's opening after a load chains conversation, held cutscene,
        // conversation with no stretch on foot, and each conversation went to the screen for the guard's 2 s and opened with a cut
        // (2026-12-04).
        bool const afterHeld = footHere && gFoot.valid && gEndedShownMs != 0 && GetTickCount64() - gEndedShownMs < 1500 &&
                               GetTickCount64() - gFoot.ms < 1500;
        gFootSettledAtStart = afterHeld || (footHere && gLastFootRunMs >= 3000 && gFoot.valid &&
                                            (GetTickCount64() - gFoot.ms < 2000 || gOnlyScenesSinceFoot));
        if (!footHere && gLastFootRunMs >= 3000 && gFoot.valid && GetTickCount64() - gFoot.ms < 2000) {
            log::Info("conversation world: a conversation opens in another world than the stretch on foot {:.1f} s ago (a save's load "
                      "from gameplay): the load guard's, not a stretch on foot before it", (GetTickCount64() - gFoot.ms) / 1000.0);
        }
        gC.on = true;
        gC.serial = ++gSerial;
        gC.walkCutSeen = gCutSerial;  // a Cut opening's dip is a cut for the walk's latch; a Stay or WalkIn's isn't (SequelWalk.inc)
        gC.controller = conversation;
        gC.startMs = now;
        gStances = {};
        gC.why = "the opening settling";
        gC.skipped = !gFootSettledAtStart;
        // No place for the player in it (the generated presence table, cw::NoPlaceForPlayer): the 3D screen, by rule.
        std::string const name = ue3::runtime::FullName(ConversationData(conversation));
        bool const inTable = cw::NoPlaceForPlayer(name, kGameNumber);
        bool const noPlace = inTable && !gSettings.noPlacePresence;
        gC.noPlaceStrict = inTable && !noPlace;
        // Someone acts on him in one of its lines (the census's other-actor kind): held in the world until that line (ActedOnToScreen,
        // the owner 2026-12-02); the whole conversation on the 3D screen only when a line's node is not known (research/76 10.1).
        bool const actedOnAny = !noPlace && acted_on::On() && cw::OthersActOnPlayer(name, kGameNumber);
        bool const actedOn = actedOnAny && cw::ActedOnWhole(name, kGameNumber);
        gC.actedOnLines = actedOnAny && !actedOn;
        gC.actedOnName = gC.actedOnLines ? name : std::string();
        gC.curated = cw::IsCuratedWalk(name, gSettings.curated);
        if (noPlace) {
            gC.skipped = true;
            ++gNoPlaceScreens;
        }
        gC.guardOnly = gC.skipped && !noPlace && !actedOn;
        if (actedOn) {
            if (!gC.skipped) ++gActedOnConversations;  // counted where it would have been held
            gC.skipped = true;
        }
        log::Info("conversation world: conversation {} ({}) begins: {}", gC.serial, name,
            noPlace      ? "none of its lines acts on the player (the presence table): no place for the player, on the 3D screen"
            : gC.noPlaceStrict && !gC.skipped
                ? "none of its lines acts on the player (the presence table): held for the presence rules at the opening "
                  "(worldNoPlace = presence: overheard where the player stands when one of its people is near and in sight)"
            : actedOn    ? "someone acts on Shepard in one of its lines (the acted-on table, the census's other-actor kind: a kiss, a "
                           "hug, a blow, a grab, a fall): on the 3D screen, the whole conversation"
            : gC.skipped ? (gSettings.afterLoad ? "the game opened it around a load (not 3 s on foot before it): on the 3D screen until "
                                                   "the world is settled (worldAfterLoad)"
                                                 : "the game opened it around a load (not 3 s on foot before it): left on the 3D screen")
                         : "shown in the world, first person");
    }
    if (gC.skipped && gC.guardOnly && !gC.byHand) StepAfterLoad(controller, now);
    if (gC.skipped && gC.hiddenRecheckMs != 0 && now >= gC.hiddenRecheckMs) {
        int hidden = 0;
        std::string const people = PeopleShown(conversation, gShepardPawn, &hidden);
        log::Info("conversation world: conversation {}: its people {:.1f} s in, after a screen for hidden people: {} ({})", gC.serial,
            static_cast<double>(now - gC.startMs) / 1000.0, people, hidden == 0 ? "everyone shown now: the screen was early" : "still hidden");
        gC.hiddenRecheckMs = ++gC.hiddenRechecks < 2 ? now + 5000 : 0;
    }
    if (gC.skipped) return;
    // The director's lighting withheld from the conversation's first tick (game/SceneLighting): each line's lighting key falls at
    // its start, and switched off once the player was placed (1.7 s in) the first line's light had been set and stayed.
    if (gSettings.lightingOff) scene_lighting::Hold("a conversation begun in the world");
    if (gC.actedOnLines) {
        // An acted-on line's node now (its entry begun, or its reply chosen and spoken): the rest on the 3D screen.
        std::int32_t const entry = gEntryNow.Read<std::int32_t>(conversation).value_or(-1);
        std::int32_t const reply = thespian::ChosenReply(conversation);
        if (cw::ActedOnLineAt(gC.actedOnName, kGameNumber, entry, reply)) {
            ActedOnToScreen(link, conversation, entry, reply);
            return;
        }
    }
    ue3::Object* const pawn = player::Pawn(controller);
    // His head as the scene animates it (arm IK's animated head when fresh, else the bone: before our writes, the same), the
    // measure the eyes from it were learned against.
    std::optional<ik::Vec3> const sceneHead = ShepardSceneHead(pawn);
    auto head = sceneHead ? std::optional<engine::UnrealVector>(engine::UnrealVector{sceneHead->x, sceneHead->y, sceneHead->z}) : HeadOf(pawn);
    auto const rotation = pawn != nullptr ? player::Rotation(pawn) : std::nullopt;
    if (!gC.placed) {
        // His head must stand over his pawn before a Cut's eyes are taken from it: the stage's teleport at the opening moves the
        // pawn at once and his posed mesh a tick or more later (ME3's refugee leader, lane FPC6: the eyes taken 4 m behind his
        // pawn from the head bone's old place, the body 4 m off the eyes all scene). ME1's openings wait 1.5 s for the mesh after
        // putting him back; here the opening waits as long, then takes his head over his pawn.
        double const settleMs = gSettings.settleS * 1000.0;
        constexpr double kHeadOffPawnUnits = 80.0;   // ME2's and ME3's standing head bone is within 35 units of the pawn (flat)
        constexpr double kHeadWaitMs = 1500.0;
        constexpr double kHeadOverPawnUnits = 76.0;  // the standing head over the pawn's place (ME3's records: 0.75 m)
        auto const pawnNow = pawn != nullptr ? player::Location(pawn) : std::nullopt;
        double const headOff = head && pawnNow ? std::hypot(head->x - pawnNow->x, head->y - pawnNow->y) : 0.0;
        bool const headAway = headOff > kHeadOffPawnUnits;
        if (headAway && static_cast<double>(now - gC.startMs) >= settleMs) {
            if (static_cast<double>(now - gC.startMs) < settleMs + kHeadWaitMs) {
                if (!gC.headWait) {
                    gC.headWait = true;
                    log::Info("conversation world: conversation {}: his head bone stands {:.0f} units from his pawn (the stage's teleport, "
                              "the mesh not posed there yet): the opening waits for it", gC.serial, headOff);
                }
                if (gFootPov.valid && !gC.handedOver) {  // after a movie the view on foot is from before it
                    gC.held = gFootPov.location;
                    gC.facing = ue3::Rotator{0, gFootPov.rotation.yaw, 0};
                    gC.fov = gFootPov.fov;
                    gC.early = true;
                    Publish(link, controller);
                }
                return;
            }
            log::Info("conversation world: conversation {}: his head bone still {:.0f} units from his pawn after {:.1f} s: the eyes from "
                      "his head over his pawn", gC.serial, headOff, (settleMs + kHeadWaitMs) / 1000.0);
            head = engine::UnrealVector{pawnNow->x, pawnNow->y, pawnNow->z + kHeadOverPawnUnits};
        } else if (gC.headWait && !headAway && static_cast<double>(now - gC.startMs) >= settleMs) {
            log::Info("conversation world: conversation {}: his head bone over his pawn after {:.2f} s ({:.0f} units)", gC.serial,
                static_cast<double>(now - gC.startMs) / 1000.0, headOff);
            gC.headWait = false;
        }
        if (static_cast<double>(now - gC.startMs) < settleMs) {
            // The stage's first placements settle; meanwhile the view on foot is held (ME1's armed opening: no frame of the
            // director's first shot, no 3D screen).
            if (gFootPov.valid && !gC.handedOver) {
                gC.held = gFootPov.location;
                gC.facing = ue3::Rotator{0, gFootPov.rotation.yaw, 0};
                gC.fov = gFootPov.fov;
                gC.early = true;
                Publish(link, controller);
            }
            return;
        }
        auto const pawnAt = pawn != nullptr ? player::Location(pawn) : std::nullopt;
        if (!head || !rotation || !pawnAt) {
            gC.why = "Shepard's head bone not posed";
            return;
        }
        // The run-time presence rules, once the stage has placed everyone (cw::PresenceAtOpening: ME1's two from its Begin, and
        // the owner's rule (a) of 2026-11-20: every one of the scene's people but Shepard hidden, ME3's Khalisah interview and the
        // video calls): no place for the player, the 3D screen ([Cinematics] worldAutoScreen = on, ME1's key; log: logged only).
        if (gSettings.autoScreen != 0 || gC.noPlaceStrict) {
            cw::PresenceFacts presence;
            presence.shepardHidden = gActorHiddenRead.ReadBool(pawn).value_or(false);
            ue3::Object* const owner = gOwner.Read<ue3::Object*>(conversation).value_or(nullptr);
            auto const ownerAt = owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
            if (ownerAt) {
                presence.ownerUnits = Distance(*pawnAt, *ownerAt);
                presence.ownerInSight = LineOfSight(pawn, ue3::Vector{pawnAt->x, pawnAt->y, pawnAt->z + 60.0f},
                    ue3::Vector{ownerAt->x, ownerAt->y, ownerAt->z + 60.0f});
            }
            std::string people;
            for (ue3::Object* const actor : Speakers(conversation, ConversationPlayer(conversation))) {
                if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor) || !IsPerson(actor)) continue;
                ue3::Object* const mesh = PersonMesh(actor);
                bool const hidden = gActorHiddenRead.ReadBool(actor).value_or(false) ||
                    (mesh != nullptr && gMeshHiddenGame.ReadBool(mesh).value_or(false));
                ++presence.others;
                if (hidden) ++presence.othersHidden;
                people += std::format("{}{} {}", people.empty() ? "" : ", ", ShortName(actor), hidden ? "hidden" : "shown");
                // The nearest shown one, for a conversation of the presence table (worldNoPlace = presence: overheard or the screen).
                if (!hidden && gC.noPlaceStrict) {
                    if (auto const at = player::Location(actor)) {
                        double const units = Distance(*pawnAt, *at);
                        if (presence.nearestShownUnits < 0.0 || units < presence.nearestShownUnits) {
                            presence.nearestShownUnits = units;
                            presence.nearestShownInSight = LineOfSight(pawn, ue3::Vector{pawnAt->x, pawnAt->y, pawnAt->z + 60.0f},
                                ue3::Vector{at->x, at->y, at->z + 60.0f});
                        }
                    }
                }
            }
            cw::Presence const verdict = cw::PresenceAtOpening(presence, gSettings.absentUnits, gSettings.absentSightUnits);
            // A conversation that never places Shepard (the presence table), let into the world by worldNoPlace = presence: the player
            // overhears it where they stand only with one of its people shown near and in sight; else the 3D screen, as the table's.
            if (gC.noPlaceStrict && !gC.byHand && !cw::OverheardHere(presence, gSettings.absentUnits, gSettings.absentSightUnits)) {
                log::Info("conversation world: conversation {}: no place for the player in this scene (a conversation that never places "
                          "Shepard, nobody of it near and in sight: worldNoPlace = presence; its people: {}; the nearest shown {}): on the "
                          "3D screen",
                    gC.serial, people.empty() ? std::string("none but Shepard") : people,
                    presence.nearestShownUnits < 0.0 ? std::string("none")
                                                     : std::format("{:.1f} m away, {}", presence.nearestShownUnits / 100.0,
                                                           presence.nearestShownInSight ? "in sight" : "out of sight"));
                gC.skipped = true;
                gC.guardOnly = false;
                gC.early = false;
                if (presence.othersHidden > 0) gC.hiddenRecheckMs = now + 3000;
                ++gPresenceScreens;
                PublishOff(link);
                return;
            }
            if (gC.noPlaceStrict) {
                log::Info("conversation world: conversation {}: overheard where the player stands (a conversation that never places "
                          "Shepard, worldNoPlace = presence; the nearest shown {:.1f} m away, in sight)",
                    gC.serial, presence.nearestShownUnits / 100.0);
            }
            if (gSettings.autoScreen == 0) {
                // worldAutoScreen = off: the presence rules' own verdict is not asked
            } else if (verdict == cw::Presence::Here) {
                log::Info("conversation world: conversation {}: the presence rules at the opening: {} (its people: {})", gC.serial,
                    cw::Name(verdict), people.empty() ? std::string("none but Shepard") : people);
            } else {
                bool const screen = gSettings.autoScreen >= 2 && !gC.byHand;
                log::Info("conversation world: conversation {}: no place for the player in this scene ({}: the presence rules at the "
                          "opening; its people: {}; the owner {}): {}",
                    gC.serial, cw::Name(verdict), people.empty() ? std::string("none but Shepard") : people,
                    presence.ownerUnits < 0.0 ? std::string("not measured")
                                              : std::format("{:.1f} m away, {}", presence.ownerUnits / 100.0,
                                                    !presence.ownerInSight ? "out of sight"
                                                    : gSettings.absentSightUnits > 0.0 && presence.ownerUnits > gSettings.absentSightUnits
                                                        ? std::format("a clear line but past the sight range ({:.0f} m, worldAbsentSightM)",
                                                              gSettings.absentSightUnits / 100.0)
                                                        : std::string("in sight")),
                    screen      ? "on the 3D screen (worldAutoScreen = on)"
                    : gC.byHand ? "held in the world by hand (mevr convo world on)"
                                : "logged only, held in the world (worldAutoScreen = log)");
                if (screen) {
                    gC.skipped = true;
                    // The presence rules' screen, not the load guard's: worldAfterLoad never hands it back (2026-12-04: a handed-over
                    // call 284 m off went world, screen, world... every tick, 470 times in the headset tour's ME2 runs of 2026-12-03).
                    gC.guardOnly = false;
                    gC.early = false;  // the 3D screen's: no handover into a GUI screen after it
                    if (verdict == cw::Presence::OthersHidden) gC.hiddenRecheckMs = now + 3000;
                    ++gPresenceScreens;
                    PublishOff(link);
                    return;
                }
            }
        }
        // ME1's parking rule: a conversation staged inside an imported cutscene keeps his pawn parked at the world's origin (the scene's
        // people too, each drawn by its animation's root: research/85); the opening judges where the scene draws him, else where the
        // player stood (the presence rules above compare parked pawns with parked pawns and stand as they are).
        ue3::Vector stageAt = *pawnAt;
        if (ParkedAtOrigin(*pawnAt)) {
            std::optional<ue3::Vector> const drawn = ScenePlaceOfShepard(pawn, *pawnAt);
            stageAt = drawn ? *drawn : gFoot.valid ? gFoot.pawn : *pawnAt;
            ++gC.parkedOpenings;
            log::Info("conversation world: conversation {}: his pawn is parked at the world's origin, never a place to go: the opening "
                      "judges {}", gC.serial,
                drawn ? std::format("where the scene draws him ({:.0f}, {:.0f}, {:.0f})", drawn->x, drawn->y, drawn->z)
                      : std::string("where the player stood (nowhere drawn)"));
        }
        // ME1's opening rule: where the player stood against where the stage put Shepard.
        cw::OpeningFacts facts;
        facts.known = gFoot.valid && now - gFoot.ms < 10000 && !gC.handedOver;  // after a movie: another space (a Cut)
        double const dx = stageAt.x - gFoot.pawn.x, dy = stageAt.y - gFoot.pawn.y;
        facts.markUnits = std::sqrt(dx * dx + dy * dy);
        facts.riseUnits = stageAt.z - gFoot.pawn.z;
        facts.sightToMark = InSight(pawn, ue3::Vector{gFoot.pawn.x, gFoot.pawn.y, gFoot.pawn.z + 64.0f},
            ue3::Vector{stageAt.x, stageAt.y, stageAt.z + 64.0f});
        gC.opening = cw::DecideOpening(facts, cw::OpeningRule::Auto);
        // Where the scene starts Shepard against where the player stood (research/96): kept for the records and the log.
        gC.footAt = gFoot.pawn;
        gC.markAt = stageAt;
        gC.sceneDecidedAt = stageAt;  // the scene's place rule judges later places against the opening's mark
        gC.markUnits = facts.markUnits;
        gC.riseUnits = facts.riseUnits;
        gC.sightToMark = facts.sightToMark;
        gC.footKnown = facts.known;
        if (facts.known && facts.markUnits > cw::OpeningLimits{}.stayUnits) {
            Blocker const b = BlockerBetween(pawn, ue3::Vector{gFoot.pawn.x, gFoot.pawn.y, gFoot.pawn.z + 64.0f},
                ue3::Vector{stageAt.x, stageAt.y, stageAt.z + 64.0f});
            gC.markBlocker = b.name;
            gC.markBlockerUnits = b.units;
            log::Info("conversation world: conversation {}: the stage's mark for Shepard is {:.2f} m from where the player stood "
                      "({:+.2f} m up), {}; between them: {}", gC.serial, facts.markUnits / 100.0, facts.riseUnits / 100.0,
                facts.sightToMark ? "in sight" : "out of sight",
                b.name.empty() ? std::string("nothing") : std::format("{} at {:.2f} m", b.name, b.units / 100.0));
        }
        // A cut only for distance, sight or height becomes a walk to a vantage (worldVantage): the player keeps his place and eyes,
        // the boundary and the floor marker go to a place in sight of the scene's people, the lines play while he walks there.
        std::optional<ue3::Vector> vantageAt;
        if (gC.opening == cw::Opening::Cut && gSettings.vantage && cw::VantageWanted({gC.opening, facts, gC.actedOnLines})) {
            ue3::Object* const owner = gOwner.Read<ue3::Object*>(conversation).value_or(nullptr);
            ue3::Vector const footEyes = gFootPov.valid ? gFootPov.location : ue3::Vector{gFoot.pawn.x, gFoot.pawn.y, gFoot.pawn.z + 64.0f};
            vantageAt = FindVantage(pawn, owner, stageAt, gFoot.pawn, footEyes, "the opening");
            if (vantageAt) {
                gC.opening = cw::Opening::WalkIn;
            } else {
                ++gC.vantagesNone;
            }
        }
        gC.pin = gC.opening == cw::Opening::Cut ? stageAt : gFoot.pawn;
        if (gC.opening != cw::Opening::Cut) gC.mark = stageAt;
        gC.start = gC.pin;
        if (vantageAt) {
            gC.start = *vantageAt;
            gC.scenePlace = *vantageAt;
            gC.sceneVantage = true;
            ++gC.vantages;
            log::Info("conversation world: conversation {}: the opening's cut is a walk to the vantage (worldVantage): the boundary "
                      "around it and the floor marker on it; Shepard's mark stays {:.2f} m away", gC.serial, facts.markUnits / 100.0);
        } else if (gSettings.startPlaceScene && gC.opening == cw::Opening::WalkIn) {
            // The scene's place (research/96; ME1's walk-in boundary, research/69 item 39): the player walks in himself, the boundary
            // around Shepard's mark and the floor marker on it until he stands there. His body stays under the player (the pin).
            gC.start = stageAt;
            gC.scenePlace = stageAt;
            gC.sceneDecidedAt = stageAt;
            ++gC.sceneWalkIns;
            log::Info("conversation world: conversation {}: the scene's place (worldStartPlace = scene): a walk-in to Shepard's mark "
                      "{:.2f} m away: the boundary around it and the floor marker on it", gC.serial, facts.markUnits / 100.0);
        }
        // The eyes (ME1's opening: the view on foot when it was Shepard's a moment ago, else his eyes from his head bone facing
        // where his pawn faces): Stay and WalkIn keep the player's own eyes and facing, never turned at the opening.
        if (gC.opening != cw::Opening::Cut && facts.known && gFootPov.valid) {
            gC.eyeOffset = {gFootPov.location.x - gFoot.pawn.x, gFootPov.location.y - gFoot.pawn.y, gFootPov.location.z - gFoot.pawn.z};
            gC.facing = ue3::Rotator{0, gFootPov.rotation.yaw, 0};
            gC.eyesFrom = "the view on foot";
        } else {
            // ME1's FinishOpening: at his mark the eyes face the conversation's owner (the one the player came to talk to),
            // else where his pawn faces (Samara's starter on the Normandy faced the window: 2026-11-20).
            gC.facing = ue3::Rotator{0, rotation->yaw, 0};
            ue3::Object* const owner = gOwner.Read<ue3::Object*>(conversation).value_or(nullptr);
            auto const ownerAt = owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
            if (ownerAt && std::hypot(ownerAt->x - head->x, ownerAt->y - head->y) > 10.0) {
                double const yawDeg = std::atan2(ownerAt->y - head->y, ownerAt->x - head->x) * (180.0 / 3.14159265358979323846);
                gC.facing.yaw = static_cast<std::int32_t>(yawDeg * 65536.0 / 360.0);
            }
            ue3::Vector const eyes = EyeAtHead(*head, gC.facing);
            gC.eyeOffset = {eyes.x - stageAt.x, eyes.y - stageAt.y, eyes.z - stageAt.z};
            gC.eyesFrom = gEyeFromHead.learned ? "his head bone (the eyes as learned on foot)" : "his head bone (the game's measure)";
        }
        // The held view is a view on foot: the FOV on foot, never the director's shot's (the camera's POV here is his: 23.9
        // degrees in the 2026-11-29 report, clamped to 60, which ME2's renderer then kept as a cutscene's narrow window: a black
        // box round the scene). The camera's own only without a view on foot.
        ue3::Object* const camera = player::Camera(controller);
        auto const pov = camera != nullptr ? player::CameraPov(camera) : std::nullopt;
        gC.fov = gFootPov.valid ? std::clamp(gFootPov.fov, 60.0f, 110.0f)
                 : pov && pov->fov != nullptr ? std::clamp(*pov->fov, 60.0f, 110.0f) : 90.0f;
        gC.placed = true;
        gC.placedMs = now;
        if (gC.opening == cw::Opening::Cut) ++gCutSerial;  // another space: the player is put at his mark under a dip (ME1's)
        gC.stepMs = now;
        // Only for a conversation begun after 3 s on foot (not one the game opens around a load, the docking officer's).
        if (gSettings.dofOff && (gFootSettledAtStart || gC.handedOver)) {  // handed over: the world drawn (DepthOfFieldHold waits for it too)
            gDofBackOwed = false;
            gDof.Off("a conversation held in the world (the director's depth of field blurs the room)");
        }
        log::Info("conversation world: conversation {}: opening {} (the stage put Shepard {:.0f} units from where the player stood, "
                  "{:+.0f} up{}): the player's place is {}, Shepard kept there; the eyes from {} ({:.0f}, {:.0f}, {:.0f} from his "
                  "pawn); the left stick walks him within {:.0f} units",
            gC.serial, cw::Name(gC.opening), facts.markUnits, facts.riseUnits, facts.known ? "" : "; where he stood isn't known",
            gC.opening == cw::Opening::Cut ? "his mark (another space)" : "where the player stood", gC.eyesFrom, gC.eyeOffset.x,
            gC.eyeOffset.y, gC.eyeOffset.z, gSettings.leashUnits);
    } else if (gSettings.move) {
        // ME1's worldMove (SequelWalk.inc): the left stick along the head's facing, inside the circle, never into people, on the
        // floor, not through walls nor across a trigger's edge; when it walks is cw::DecideWalk's (the wheel, the latch, the seat, the
        // black, a ride, a scene action: the owner's rule of 2026-11-28).
        // Use the engine's per-tick deltaSeconds (like ME1's MovePlayer), never GetTickCount64() whose 15.6 ms timer quantization
        // stepped the view 0, 2.2, 0, 2.2 uu on alternating frames at 90-144 fps and drove +-2-5 cm sawtooth hand jitter.
        double const dt = deltaSeconds > 0.0f && std::isfinite(deltaSeconds)
            ? std::clamp(static_cast<double>(deltaSeconds), 0.0, 0.1)
            : std::clamp(static_cast<double>(now - gC.stepMs) / 1000.0, 0.0, 0.1);
        vr::controllers::State const pads = vr::controllers::Latest();
        vr::host_view::State const view = vr::host_view::Latest();
        auto const frame = HeldFrame();
        // ME1's turn: the right stick turns the held facing about the drawn eyes ([Comfort] turn: smooth or snap).
        if (pads.active && frame && view.valid && dt > 0.0) {
            TurnByStick(gC.facing, gC.pin, gC.snap, gC.turnedDeg, pads.right.stickX, dt, now, "conversation", gC.serial);
        }
        // Where the head faces in the world (the held frame); without a VR view, the held facing (ME1's fallback).
        double yawDeg = gC.facing.yaw * (360.0 / 65536.0);
        if (frame && view.valid) {
            engine::UnrealVector const forward = engine::Apply(frame->rotation, engine::ToBasis(view.head.orientation).forward);
            yawDeg = std::atan2(forward.y, forward.x) * (180.0 / 3.14159265358979323846);
        }
        if (dt > 0.0) WalkConversationTick(controller, pawn, pads, yawDeg, dt);
        gC.stepMs = now;
    }
    if (gC.placed) RideBase(pawn);  // what Shepard stands on carries the place (ME1's RideBase)
    if (gC.placed) StepSeatTick(pawn, now);  // the view sits with him (ME1's StepSeat)
    if (gC.placed) StepBlackMove(now);  // the game's fade to black moves the player with Shepard (ME1's worldBlackMoves)
    if (gC.placed) StepScenePlace(pawn, now);  // the scene's own walk of Shepard judged at rest (worldStartPlace = scene)
    // The director's per-shot lighting (a relight of the speaker for each camera angle) withheld while the scene is in the world,
    // and the scene's people in the level's light (the owner, 2026-12-06), logged as it changes (research 20.1a).
    if (gC.placed && !gC.skipped) {
        std::vector<ue3::Object*> people = Speakers(gC.controller, pawn);
        people.push_back(pawn);
        if (gSettings.lightingOff) scene_lighting::Hold("a conversation held in the world", people);
        scene_lighting::Watch(people, "conversation world");
    }
    bool const seated = gSeatFollow ? gC.seat.following : cw::SeatHolds(gC.seatPlace);
    if (gC.placed && now > gC.placedMs && !seated) {
        // The old rule's easing: only in the broken run `mevr convo eyeheight old` (research/69 item 50).
        double const dt = gC.eyeMs != 0 ? std::clamp(static_cast<double>(now - gC.eyeMs) / 1000.0, 0.0, 0.1) : 0.0;
        StepEyeHeight(pawn, now, dt);
    }
    gC.eyeMs = now;
    // The eyes at the player's own height over the floor under Shepard (kept on the pin): the floor lock's on foot, every frame
    // (ME1's StepHeldHeight). Before he is placed the view on foot is held (its base the floor lock's): no word.
    StepHeldHeight(pawn, {gC.placed, seated, false}, gC.pin, gC.eyeOffset, gC.facing, "conversation", gC.serial);
    ue3::Vector const apart = WalkViewApart();  // (`mevr convo walkpin hold`'s broken run, SequelWalk.inc; zero by the rule)
    gC.held = {gC.pin.x + gC.eyeOffset.x + apart.x, gC.pin.y + gC.eyeOffset.y + apart.y, gC.pin.z + gC.eyeOffset.z};
    MarkerOut marker;
    if (gC.placed) {
        // The floor marker (cw::StepMarker): the black-move source above; the player's feet are the pin's floor.
        ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
        auto const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder) : std::nullopt;
        double const h = half && *half > 0.0f && *half < 300.0f ? *half : 90.0;
        cw::MarkerFacts facts;
        facts.scene = true;
        if (gC.blackMarker) facts.blackMove = cw::Vec3{gC.blackMarker->x, gC.blackMarker->y, gC.blackMarker->z - h};
        // The scene's place for a walk-in (worldStartPlace = scene): where the player walks to, until he stands there.
        if (gC.scenePlace) {
            cw::Vec3 const place{gC.scenePlace->x, gC.scenePlace->y, gC.scenePlace->z - h};
            (gC.sceneVantage ? facts.vantage : facts.walkEnd) = place;  // a vantage is shown as one (worldVantage)
        }
        // The scene waits for the player at a level trigger (need (a)): around where the scene wants Shepard, withheld.
        if (std::optional<ue3::Vector> const wanted = gC.sceneWantsShepard ? std::optional<ue3::Vector>(gC.sceneWants) : gC.mark;
            wanted && Distance(*wanted, gC.pin) > cw::MarkerLimits{}.inUnits) {
            if (auto const waits = scene_waits::Find(*wanted, pawn, gC.pin)) facts.waits = cw::Vec3{waits->at.x, waits->at.y, waits->at.z - h};
        }
        facts.player = cw::Vec3{gC.pin.x, gC.pin.y, gC.pin.z - h};
        double const dt = gC.markerMs != 0 ? std::clamp(static_cast<double>(now - gC.markerMs) / 1000.0, 0.0, 0.1) : 0.0;
        gC.markerMs = now;
        cw::Marker const m = cw::StepMarker(gC.marker, facts, dt);
        if (m.changed) {
            ++gC.markers;
            log::Info("convo: marker: conversation {}: {} ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the player", gC.serial, cw::Name(m.need),
                m.at.x, m.at.y, m.at.z, std::hypot(m.at.x - facts.player.x, m.at.y - facts.player.y) / 100.0);
        }
        if (gC.marker.stoodIn && gC.blackMarker) gC.blackMarker.reset();  // reached: the need passes (it fades out)
        if (gC.marker.stoodIn && (gC.marker.need == cw::MarkerNeed::WalkEnd || gC.marker.need == cw::MarkerNeed::Vantage) && gC.scenePlace) {
            gC.scenePlace.reset();
            gC.sceneVantage = false;
        }
        if (m.alpha > 0.0) {
            if (auto const markerFrame = HeldFrame()) {
                marker.on = true;
                marker.need = m.need;
                marker.at = engine::ToTracking(*markerFrame, engine::UnrealVector{m.at.x, m.at.y, m.at.z});
                marker.alpha = static_cast<float>(m.alpha);
            }
        }
    }
    Publish(link, controller, marker);
    // Arm IK in the held frame once the host's view is the held one (a head-tracked view; nothing while it is still cinematic).
    auto const frame = HeldFrame();
    if (frame) view_anchor::Hold(frame, vr::host_view::Latest());
    gDrawnEyes = frame ? std::optional<ik::Vec3>{ik::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z}} : std::nullopt;
    if (gC.placed) {
        // The player's head drives Shepard while the view is with him (his pawn at the player's place), his arms on the
        // controllers; hidden where his body can't reach (cw::StepHeadDrive).
        auto const at = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Location(pawn) : std::nullopt;
        bool const withHim = at && std::hypot(at->x - gC.pin.x, at->y - gC.pin.y) < 40.0;
        StepHeadDriveTick("conversation", gC.serial, pawn, withHim, SeatHolding(gC.seat, gC.seatPlace), gDrawnEyes, false, nullptr);
    }
    if (gC.placed) {
        // The looks at the player's drawn eyes (ME1's worldLookEyes), ME1's role-based look-at (worldTurn = roles), the broken runs'
        // hides, and the records from above.
        std::vector<ue3::Object*> const people = Speakers(gC.controller, ConversationPlayer(gC.controller));
        EyesStep(controller, people, gDrawnEyes, "conversation", gC.serial);
        if (!gC.skipped) RoleLookStep(controller, pawn, people, gDrawnEyes);
        StepCircle(controller, pawn, now);  // the conversational circle and the squad's formation (game/SequelCircle.inc)
        ApplyTestHides(controller, gOwner.Read<ue3::Object*>(gC.controller).value_or(nullptr));
        StanceStep(people);
        if (!gC.skipped) AuditStep(controller, pawn, people);  // ME1's live audit: the end's summary (a log only)
        ContinuityTick(people, pawn);  // the people's bodies through the inertial blend (game/SequelContinuity.inc)
    }
}

void Shutdown(conversation_world::Link const& link) {
    End(link, "the mod is shutting down");
    engine::scene_pose::Clear();
    gScenePosePublished = false;
    ReleaseHeadDrive("the mod is shutting down");
    ReleaseWalkAlong("the mod is shutting down");
    engine::conversation_hooks::SetKeepProvider(nullptr);
    engine::conversation_hooks::SetMoveTrackProvider(nullptr);
    gShepardPawn = nullptr;
    gStarted = false;
}

bool InWorld() {
    return gC.on && gC.placed;
}

bool WantsPoseHook() {
    ReadContinuitySettings();
    return WorldWanted() && PoseBlendOn() && gC.on && gC.placed && !gC.skipped;
}

void NoteMainMenu(bool open) {
    if (open && !gTrail.menuWasOpen) {
        ReadContinuitySettings();
        if (gContinuity.trail) log::Info("conversation world: our menu opened: {}", WriteTrail("our menu opened"));
    }
    gTrail.menuWasOpen = open;
}

bool WantsHooks() {
    RefreshSettings();
    return WorldWanted();
}

bool MomentViewOn() {
    return gM.on && !gM.provisional;
}

MomentFacts Moment() {
    MomentFacts m;
    m.on = gM.on;
    m.held = gM.on && !gM.provisional;
    m.serial = gM.serial;
    m.sinceS = gM.on ? static_cast<double>(GetTickCount64() - gM.startMs) / 1000.0 : 0.0;
    m.withHim = m.held && gM.withHim;
    m.frameValid = m.held && gM.frameValid;
    if (m.frameValid) m.frame = gM.frame;
    return m;
}

bool WalkLegsMoving() {
    return gWalkLegs.moving;
}

conversation_world::BodyAwayState BodyAway() {
    // ME1's worldBody = player (research/69 "The body in scenes in the world", "The body that stayed at the mark"): in every
    // conversation shown in the world and in a moment, the body is the player's, slid by the body follower to where the view
    // stands; the legs stand by leg IK while the view rests, and keep the animation's walk while the stick walks it (ME1's
    // worldLegs = stand).
    conversation_world::BodyAwayState away;
    bool const moment = gM.on && !gM.provisional;
    if (!(gC.on && gC.placed) && !moment) return away;
    if (gBodyAwayTestOff) return away;  // (`mevr convo bodyaway off`, a broken run: SequelWalk.inc)
    away.on = true;
    if (moment) {
        auto const at = gShepardPawn != nullptr && ue3::runtime::IsAlive(gShepardPawn) ? player::Location(gShepardPawn) : std::nullopt;
        away.riseUnits = at ? gM.feet.z - at->z : 0.0;
        if (auto const half = player::CollisionHalfHeight(gShepardPawn)) away.riseFloorZ = -*half;
    }
    vr::controllers::State const pads = vr::controllers::Latest();
    bool const walking = pads.active && std::hypot(pads.left.stickX, pads.left.stickY) > 0.2;
    // The legs stand under the player by leg IK (ME1's worldLegs = stand, cw::LegsStandWanted; research/76 Phase 1 item 2: since the
    // owner's rule the sequels' arm IK applies it too): not while the stick walks (the walk's legs) nor seated (the seat's).
    bool const seated = (gC.on && SeatStick(gC.seat, gC.seatPlace)) || (moment && SeatHolding(gM.seat, gM.seatPlace));
    // A conversation: from the walk's own smoothed speed, eased (ME1's TrackViewSpeed; SequelWalk.inc's WalkLegsStep); a moment, whose
    // stick walks the view alone, by the stick.
    away.legsStand = moment ? cw::LegsStandWanted({.viewAway = true, .seated = seated, .walking = walking})
                            : (seated ? 0.0 : gWalkLegs.stand);
    away.walkSpeedUps = seated ? 0.0 : (moment ? (walking ? gSettings.speedUnitsPerS : 0.0) : gWalkLegs.speedUps);
    // A seat is a place (research/76 section 11): the seat's frame under the player's upper body, from the cut down to the cut up.
    if (!gSeatFollow) {
        cw::SeatPlaceState const& sp = moment ? gM.seatPlace : gC.seatPlace;
        away.seatCapture = sp.phase == cw::SeatPhase::SittingDown;
        away.seatedBody = cw::SeatedBody(sp);
        away.seatSerial = sp.seats + (moment ? 0x10000u * gM.serial : 0x10000u * gC.serial);
    }
    // The player's head drives Shepard (cw::StepHeadDrive, this tick's answer of the scene's own step).
    bool const fresh = gHead.ms != 0 && GetTickCount64() - gHead.ms < 500;
    away.headDrives = fresh && gHead.drive;
    away.torsoOnly = away.headDrives && gHead.torsoOnly;
    return away;
}

namespace {
// One vtable slot of a live object: the function it holds, as an exe offset, whether it is a function start (.pdata) and its
// first bytes (ME2's placement and interruption are virtuals whose class vtable holds _purecall: the live objects' tell which
// function the game calls; research/le2-conversations-in-world.md section 2). Guarded reads.
bool ReadSlot(void const* object, std::size_t slot, std::uintptr_t* table, std::uintptr_t* function, unsigned char* head) noexcept {
    __try {
        *table = *reinterpret_cast<std::uintptr_t const*>(object);
        *function = reinterpret_cast<std::uintptr_t const*>(*table)[slot / sizeof(void*)];
        for (int i = 0; i < 16; ++i) head[i] = reinterpret_cast<unsigned char const*>(*function)[i];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string SlotOf(char const* what, void const* object, std::size_t slot) {
    if (object == nullptr) return std::format("{}: none", what);
    auto const image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    std::uintptr_t table = 0, function = 0;
    unsigned char head[16] = {};
    if (!ReadSlot(object, slot, &table, &function, head)) return std::format("{}: unreadable", what);
    DWORD64 base = 0;
    auto const* const entry = RtlLookupFunctionEntry(static_cast<DWORD64>(function), &base, nullptr);
    bool const start = entry != nullptr && base + entry->BeginAddress == function;
    std::string bytes;
    for (unsigned char const b : head) bytes += std::format("{:02X} ", b);
    return std::format("{}: vtable exe+0x{:X}, slot 0x{:X} -> exe+0x{:X}{} {}", what, table - image, slot, function - image,
        start ? " (a function start)" : " (not a function start)", bytes);
}
} // namespace

namespace {
// A test's start of a conversation's other start (research/110 section 11.1, `mevr convo startat <name> <entry>`): the game takes
// the first entry of BioConversation.m_StartingList whose condition holds, so a line only another start reaches (Lazarus's E4,
// Miranda's walk-in) is played by moving that start to the list's front; the list is put back as the conversation ends, by
// `startat off`, or when the object is gone (a level change). Never in a player's scene: a console verb only.
ue3::FieldRef gStartList{"SFXGame.BioConversation", "m_StartingList", ue3::kEveryGame};
struct StartAt {
    ue3::Kept conversation;
    std::vector<std::int32_t> original;
    std::int32_t entry = -1;
};
std::optional<StartAt> gStartAt;

void StartAtPutBack(char const* why) {
    if (!gStartAt) return;
    StartAt const s = *gStartAt;
    gStartAt.reset();
    ue3::Object* const conv = s.conversation.Live();
    auto const list = conv != nullptr ? gStartList.ElementsOf(conv, 512) : std::nullopt;
    if (!list || list->count != static_cast<std::int32_t>(s.original.size())) {
        log::Info("conversation world: startat: E{}'s start not put back ({}): the conversation is gone or its list changed", s.entry, why);
        return;
    }
    for (std::int32_t i = 0; i < list->count; ++i) {
        auto* const slot = static_cast<std::int32_t*>(list->At(i));
        *slot = s.original[static_cast<std::size_t>(i)];
        write_journal::Wrote("SequelConversationWorld.startat(put back)", slot, sizeof(std::int32_t));
    }
    log::Info("conversation world: startat: {}'s starting list put back ({})", ue3::runtime::FullName(conv), why);
}

std::string StartAtConsole(std::string_view rest) {
    std::istringstream words{std::string(rest)};
    std::string name;
    std::int32_t entry = -1;
    words >> name;
    if (name == "off") {
        bool const was = gStartAt.has_value();
        StartAtPutBack("startat off");
        return was ? "conversation world: startat: put back" : "conversation world: startat: nothing to put back";
    }
    words >> entry;
    if (name.empty() || entry < 0) {
        return "usage: mevr convo startat <conversation name or part> <entry> | off (a test: the conversation's next start plays from that "
               "start of its m_StartingList; put back as it ends)";
    }
    if (gC.on) return "conversation world: startat: a conversation runs now (ask before its start)";
    StartAtPutBack("another startat");
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = r.FindClass("SFXGame.BioConversation");
    if (cls == nullptr || gStartList.Get() == nullptr) return "conversation world: startat: BioConversation.m_StartingList not found";
    ue3::Object* found = nullptr;
    int matches = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) continue;
        std::string const full = r.FullName(o);
        if (full.find("Default__") != std::string::npos || full.find(name) == std::string::npos) continue;
        ++matches;
        if (found == nullptr) found = o;
    }
    if (found == nullptr) return std::format("conversation world: startat: no loaded BioConversation's name holds '{}'", name);
    if (matches > 1) return std::format("conversation world: startat: {} loaded conversations' names hold '{}' (name it fully)", matches, name);
    auto const list = gStartList.ElementsOf(found, 512);
    if (!list || list->count <= 0) return std::format("conversation world: startat: {} has no starting list", r.FullName(found));
    StartAt s{ue3::Kept(found), {}, entry};
    std::int32_t at = -1;
    std::string starts;
    for (std::int32_t i = 0; i < list->count; ++i) {
        std::int32_t const v = *static_cast<std::int32_t const*>(list->At(i));
        s.original.push_back(v);
        starts += std::format(" {}", v);
        if (v == entry && at < 0) at = i;
    }
    if (at < 0) return std::format("conversation world: startat: E{} is not one of {}'s starts (they are:{})", entry, r.FullName(found), starts);
    if (at > 0) {  // the start moved to the front, the ones before it one place on (their order kept)
        for (std::int32_t i = at; i > 0; --i) *static_cast<std::int32_t*>(list->At(i)) = s.original[static_cast<std::size_t>(i - 1)];
        *static_cast<std::int32_t*>(list->At(0)) = entry;
        write_journal::Wrote("SequelConversationWorld.startat", list->At(0), sizeof(std::int32_t) * static_cast<std::size_t>(at + 1));
    }
    gStartAt = std::move(s);
    log::Info("conversation world: startat: {}'s next start plays E{} (its starts were:{}; put back as it ends)", r.FullName(found), entry, starts);
    return std::format("conversation world: startat: {} starts at E{} next (its starts were:{}; put back as it ends or by `startat off`)",
        r.FullName(found), entry, starts);
}
} // namespace

// `mevr convo zone <x> <y> <z> [Package.Class]` (the test runner's way into a scene, research/119: Shepard set 1 m outside the zone
// that starts it and walked in, as a player arrives, instead of a long scripted walk or the start fired directly): the volume
// (Engine.Volume, or the class named) nearest the point, by the distance from the point to its box (0 inside), within 20 m, as JSON:
// its name, its collision component's box (the bounds' origin and extent, world space, axis-aligned) and how far the point is. Reads
// only.
ue3::FieldRef gCollisionComponent{"Engine.Actor", "CollisionComponent", ue3::kEveryGame};
ue3::FieldRef gPrimBounds{"Engine.PrimitiveComponent", "Bounds", ue3::kEveryGame};
ue3::FieldRef gBoundsOrigin{gPrimBounds, "Origin"};
ue3::FieldRef gBoundsExtent{gPrimBounds, "BoxExtent"};

std::string ZoneConsole(std::string const& rest) {
    std::istringstream words(rest);
    double x = 0.0, y = 0.0, z = 0.0;
    std::string clsPath;
    if (!(words >> x >> y >> z)) return "usage: mevr convo zone <x> <y> <z> [Package.Class] (the volume nearest the point)";
    words >> clsPath;
    if (clsPath.empty()) clsPath = "Engine.Volume";
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = r.FindClass(clsPath);
    if (cls == nullptr) return std::format("{{\"zone\": null, \"why\": \"no class {}\"}}", JsonText(clsPath));
    ue3::Object* const controller = player::Controller();
    ue3::Object* const world = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    ue3::Object* best = nullptr;
    ue3::Vector bestOrigin{}, bestExtent{};
    double bestD = 2000.0;
    int seen = 0;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, cls)) continue;
        if (world != nullptr && gActorWorldInfo.Read<ue3::Object*>(o).value_or(nullptr) != world) continue;  // (no class defaults)
        ue3::Object* const comp = gCollisionComponent.Read<ue3::Object*>(o).value_or(nullptr);
        void const* const bounds = comp != nullptr && r.IsAlive(comp) ? gPrimBounds.Address(comp) : nullptr;
        auto const origin = bounds != nullptr ? gBoundsOrigin.Read<ue3::Vector>(bounds) : std::nullopt;
        auto const extent = bounds != nullptr ? gBoundsExtent.Read<ue3::Vector>(bounds) : std::nullopt;
        if (!origin || !extent) continue;
        ++seen;
        double const dx = std::max(0.0, std::abs(x - origin->x) - extent->x);
        double const dy = std::max(0.0, std::abs(y - origin->y) - extent->y);
        double const dz = std::max(0.0, std::abs(z - origin->z) - extent->z);
        double const d = std::sqrt(dx * dx + dy * dy + dz * dz);
        // Nearest first; among those as near (the point inside both), the smallest: a level-wide volume of the same class contains
        // the scene's trigger (BioTriggerVolume_13 of 13560x25320 units around the Citadel's taligarrus trigger, 2026-12-05).
        double const area = extent->x * extent->y;
        bool const asNear = best != nullptr && std::abs(d - bestD) <= 1.0;
        if (asNear ? area < bestExtent.x * bestExtent.y : d < bestD) best = o, bestD = d, bestOrigin = *origin, bestExtent = *extent;
    }
    if (best == nullptr) {
        return std::format("{{\"zone\": null, \"why\": \"none within 20 m of ({:.0f}, {:.0f}, {:.0f}) ({} {} with bounds)\"}}", x, y, z, seen,
            JsonText(clsPath));
    }
    return std::format("{{\"zone\": \"{}\", \"origin\": [{:.0f}, {:.0f}, {:.0f}], \"extent\": [{:.0f}, {:.0f}, {:.0f}], "
                       "\"fromPointUnits\": {:.0f}}}",
        JsonText(r.FullName(best)), bestOrigin.x, bestOrigin.y, bestOrigin.z, bestExtent.x, bestExtent.y, bestExtent.z, bestD);
}

std::string Console(std::string_view args) {
    std::string a(args);
    a.erase(0, a.find_first_not_of(' '));
#if defined(MEVR_GAME_LE2)
    if (a == "portrait-gaze" || a.rfind("portrait-gaze ", 0) == 0)
        return PortraitGazeConsole(std::string_view(a).substr(13));
#endif
    // Continuity (lane POSE1): `poseblend on|off|auto`, `facing on|off|auto`, `motion`, `trail`.
    if (auto const continuity = ContinuityConsole(a)) return *continuity;
    if (a == "vtables") {
        ue3::Object* const controller = player::Controller();
        ue3::Object* const world = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
        ue3::Object* const conversation = controller != nullptr ? LiveConversation(controller) : nullptr;
        return SlotOf("the live conversation's placement", conversation, 0x2B8) + "; " +
            SlotOf("the world info's interruption", world, 0x8D0) + "; the move track hook " +
            (engine::conversation_hooks::MoveTrackInstalled() ? "in" : "not in") + ", the placement hook " +
            (engine::conversation_hooks::Installed() ? "in" : "not in");
    }
    // The records from above and the tests' switches (ME1's console words; research/69 "Stances from above", "Broken runs").
    if (a.rfind("stances", 0) == 0) {
        std::string v = a.substr(7);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gStancesOverride = v == "on";
        if (v == "auto") gStancesOverride.reset();
        RefreshSettings();
        return std::format("conversation world: stances {} ({}); {} written this scene", StancesOn() ? "on" : "off",
            gStancesOverride ? "mevr convo stances" : "[Cinematics] worldStances", gStances.written);
    }
    // The A/B of the level's light in one launch (the block plan's phase 2, step 4): `director` keeps the director's lighting (as
    // [Cinematics] worldLighting = 1), `level` the level's light, `auto` the setting again.
    if (a.rfind("lighting", 0) == 0) {
        std::string v = a.substr(8);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "director" || v == "level") gLightingOverride = v == "level";
        if (v == "auto") gLightingOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: lighting {} ({})", gSettings.lightingOff ? "the level's" : "the director's",
            gLightingOverride ? "mevr convo lighting" : "[Cinematics] worldLighting");
    }
    if (a.rfind("stance", 0) == 0) {
        std::string tag = a.size() > 6 ? a.substr(6) : std::string();
        tag.erase(0, tag.find_first_not_of(' '));
        bool const moment = !gC.on && gM.on && !gM.provisional;
        return WriteStance(tag.empty() ? "asked" : tag, moment);
    }
    if (a.rfind("source", 0) == 0) {
        std::string v = a.substr(6);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gSourceOn = v == "on";
        return std::format("conversation world: the source hooks {} (placements and track moves {})", gSourceOn ? "answer" : "stand down",
            gSourceOn ? "withheld as the rules say" : "never withheld: a test");
    }
    if (auto walk = WalkConsole(a)) return *walk;  // `mevr convo walk|walktriggers|walkguard|walking` (SequelWalk.inc, research/97)
    if (a.rfind("remote", 0) == 0) {
        // ME1's `mevr convo remote screen|follow|auto` (research/69 item 46).
        std::string v = a.substr(6);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "screen" || v == "follow") gRemoteOverride = v == "screen";
        if (v == "auto") gRemoteOverride.reset();
        gSettingsMs = 0;  // (read again now, not within the 2 s throttle)
        RefreshSettings();
        return std::format("conversation world: remote shots {} ({} so far on the 3D screen)", gSettings.remoteScreen
            ? "on the 3D screen, the player's place kept" : "followed (worldRemoteShots = follow)", gMomentsRemote);
    }
    if (a.rfind("footage", 0) == 0) {
        // ME1's `mevr convo footage on|off|auto` (research/85: the host's half-rate hold tested without a remote shot).
        std::string v = a.substr(7);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gFootageForce = v == "on";
        if (v == "auto") gFootageForce.reset();
        return std::format("conversation world: footage {} ({} remote shots so far, now {})", !gFootageForce ? "by the camera's distance"
            : *gFootageForce ? "forced on in the cinematic mode" : "forced off", gFootage.shots, gFootage.on ? "on" : "off");
    }
    if (a.rfind("absentsight", 0) == 0) {
        // `mevr convo absentsight <metres>|auto` (lane FIX2's A/B): the absent rule's sight range; 0 is the trace alone, as before.
        std::string v = a.substr(11);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "auto") gAbsentSightOverride.reset();
        else if (auto const m = ini::Number(v)) gAbsentSightOverride = std::clamp(*m, 0.0, 1000.0) * 100.0;
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: the absent rule's sight range {} ({}): an owner farther than worldAbsentM ({:.0f} m) and "
                           "out of sight goes to the 3D screen ({} by the presence rules this session)",
            gSettings.absentSightUnits > 0.0 ? std::format("{:.0f} m", gSettings.absentSightUnits / 100.0) : std::string("none (the trace alone)"),
            gAbsentSightOverride ? "mevr convo absentsight" : "[Cinematics] worldAbsentSightM", gSettings.absentUnits / 100.0,
            gPresenceScreens);
    }
    if (a.rfind("vantage", 0) == 0) {
        // `mevr convo vantage on|off|auto`: a cut to a mark out of sight becomes a walk to a place in sight of the scene's people
        // ([Cinematics] worldVantage).
        std::string v = a.substr(7);
        v.erase(0, v.find_first_not_of(' '));
        if (v.rfind("reach", 0) == 0) {
            // `mevr convo vantage reach <walk m> <rise m>|auto` (runs only: the owner's option C, research/119 section 4).
            std::string r = v.substr(5);
            r.erase(0, r.find_first_not_of(' '));
            if (r == "auto") {
                gVantageReachOverride.reset();
            } else {
                std::istringstream in(r);
                double walkM = 0.0, riseM = 0.0;
                if (!(in >> walkM >> riseM) || walkM < 1.0 || walkM > 300.0 || riseM < 0.0 || riseM > 20.0) {
                    return "conversation world: vantage reach: give the walk (1..300 m) and the rise (0..20 m), or auto";
                }
                gVantageReachOverride = std::make_pair(walkM * 100.0, riseM * 100.0);
            }
            gSettingsMs = 0;
            RefreshSettings();
            return std::format("conversation world: the vantage's reach: walks up to {:.0f} m, {:.1f} m up or down ({})",
                gSettings.vantageWalkUnits / 100.0, gSettings.vantageRiseUnits / 100.0,
                gVantageReachOverride ? "mevr convo vantage reach" : "[Cinematics] worldVantageWalkM / worldVantageRiseM");
        }
        if (v == "on" || v == "off") gVantageOverride = v == "on";
        if (v == "auto") gVantageOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: worldVantage {} ({}): a cut to a mark out of sight, too far or a deck away {} (this "
                           "conversation: {} walk{} to a vantage, {} with none)",
            gSettings.vantage ? "on" : "off", gVantageOverride ? "mevr convo vantage" : "[Cinematics] worldVantage",
            gSettings.vantage ? "is a walk to a place in sight of the scene's people, the floor marker on it" : "stays a cut",
            gC.vantages, gC.vantages == 1 ? "" : "s", gC.vantagesNone);
    }
    if (a.rfind("zone", 0) == 0) return ZoneConsole(a.substr(4));
    if (a.rfind("watch", 0) == 0) {
        // `mevr convo watch on|off|auto`: a cutscene with no track for Shepard watched in first person ([Cinematics] worldWatch).
        std::string v = a.substr(5);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gWatchOverride = v == "on";
        if (v == "auto") gWatchOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: worldWatch {} ({}): a cutscene with no track for Shepard {} ({} watched, {} to the screen "
                           "this session)",
            gSettings.watch ? "on" : "off", gWatchOverride ? "mevr convo watch" : "[Cinematics] worldWatch",
            gSettings.watch ? "watched in first person where the player stands" : "on the 3D screen", gMomentsWatched, gMomentsNoTrack);
    }
    if (a.rfind("noplace", 0) == 0) {
        // `mevr convo noplace screen|presence|auto`: the presence table's conversations (Shepard never placed) on the 3D screen, or
        // overheard in first person when one of their people is shown near and in sight ([Cinematics] worldNoPlace, 2026-12-04).
        std::string v = a.substr(7);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "screen" || v == "presence") gNoPlaceOverride = v == "presence";
        if (v == "auto") gNoPlaceOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: worldNoPlace {} ({}): the conversations that never place Shepard {}",
            gSettings.noPlacePresence ? "presence" : "screen", gNoPlaceOverride ? "mevr convo noplace" : "[Cinematics] worldNoPlace",
            gSettings.noPlacePresence ? "overheard where the player stands when one of their people is near and in sight, else the 3D screen"
                                      : "on the 3D screen");
    }
    if (a.rfind("circle", 0) == 0 || a.rfind("squad", 0) == 0) {
        bool const circle = a.rfind("circle", 0) == 0;
        return CircleConsole(circle ? "circle" : "squad", a.substr(circle ? 6 : 5));
    }
    if (a.rfind("seat", 0) == 0) {
        // `mevr convo seat [place|follow]`: a seat is a place (the rule, research/76 section 11); follow is the broken run (the view
        // follows his authored sit-down) for this session.
        std::string v = a.substr(4);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "place" || v == "follow") {
            gSeatFollow = v == "follow";
            gC.seat = {};
            gC.seatPlace = {};
            gM.seat = {};
            gM.seatPlace = {};
        }
        cw::SeatPlaceState const& sp = gM.on ? gM.seatPlace : gC.seatPlace;
        return std::format("conversation world: seats: {} ({}: phase {}, seats {}, the view moved {:.2f} m)",
            gSeatFollow ? "follow (the broken run: the view follows his sit-down)" : "a place (the rule: one move under a dip)",
            gM.on ? "the moment" : "the conversation", cw::Name(sp.phase), sp.seats, sp.movedUnits / 100.0);
    }
    if (a.rfind("legs", 0) == 0) {
        // `mevr convo legs [on|off]`: the legs standing under the player in held scenes (the rule); off is the broken run.
        std::string v = a.substr(4);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") arm_ik::SetSceneLegs(v == "on");
        return std::format("conversation world: the legs stand under the player in held scenes: {} (now {:.2f})",
            arm_ik::SceneLegsOn() ? "on (the rule)" : "off (the broken run: the scene's animated legs)", BodyAway().legsStand);
    }
    if (a.rfind("eyeheight", 0) == 0) {
        // `mevr convo eyeheight old|live` (ME1's): old brings back the old rule (eased toward the player's height, no held lock in
        // the host) for a broken run; live is the rule (the floor lock's height every frame; research/69 item 50).
        std::string v = a.substr(9);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "old" || v == "live") {
            gEyeHeightOld = v == "old";
            log::Info("conversation world: eyeheight {} ({})", v, gEyeHeightOld ? "a fixed bug brought back for a broken run" : "as built");
        }
        return std::format("conversation world: the held view's height: {}", gEyeHeightOld ? "old (eased toward the player's: a broken run)"
                                                                                           : "live (the floor lock's on foot, every frame)");
    }
#ifdef MEVR_MOD_DLL
    if (a == "observe off") {
        EndObservation("window");
        return "observer off";
    }
    if (a == "observe cinema" || a == "observe world") {
        auto* const pc = player::Controller();
        bool const world = a == "observe world";
        if (gObserver.armed || !pc || player::GameMode(pc).value_or(-1) != 0 || !player::Pawn(pc) ||
            gC.on || gM.on || WorldWanted() != world || gCutProbe != CutProbe::Off)
            return "observer refused: set matching world mode on foot with probes off";
        gObserver = {};
        gObserver.world = world;
        gObserver.armed = true;
        return "observer armed";
    }
    if (a == "cutprobe trace" || a == "cutprobe resume" || a == "cutprobe placement" || a == "cutprobe off") {
        gCutProbe = a == "cutprobe placement" ? CutProbe::Placement : a == "cutprobe resume" ? CutProbe::Resume :
            a == "cutprobe trace" ? CutProbe::Trace : CutProbe::Off;
        return std::format("conversation world: {}", a);
    }
#endif
    if (a.rfind("headdrive", 0) == 0) {
        // `mevr convo headdrive [on|off|auto]`: the player's head drives Shepard in a held scene (on by rule); off is the old
        // rule's broken run (his body the animation's wherever it leans: eyes-off-body must catch it).
        std::string v = a.substr(9);
        v.erase(0, v.find_first_not_of(' '));
        if (v.rfind("arms", 0) == 0) {
            // `mevr convo headdrive arms [blend|carry] [nearM farM [swingS]] | controllers | trace on|off`: the broken run of the owner's
            // rule (research/76 Phase 1 item 1): the scene's hands in a moment for this session, retargeted by what they're near (blend,
            // lane FPC8's) or lane FPC7's animated place carried with the body (carry); `controllers` the rule again.
            std::istringstream in(v.substr(4));
            std::string mode;
            in >> mode;
            if (mode == "trace") {
                std::string onOff;
                in >> onOff;
                gSceneArmsTrace = onOff != "off";
                return std::format("conversation world: the scene's hands traced {} in moments", gSceneArmsTrace ? "four times a second" : "no longer");
            }
            std::optional<double> nearM;
            std::optional<double> farM;
            std::optional<double> swingS;
            double n = 0.0;
            double f = 0.0;
            double w = 0.0;
            if (in >> n) nearM = n;
            if (in >> f) farM = f;
            if (in >> w) swingS = w;
            if (mode == "controllers") {
                gSceneArmsOn = false;
            } else if (mode == "blend" || mode == "carry") {
                gSceneArmsOn = true;
                arm_ik::SetSceneArms(mode == "blend" ? arm_ik::SceneArms::Blend : arm_ik::SceneArms::Carry, nearM, farM, swingS);
            } else if (!mode.empty()) {
                return "usage: mevr convo headdrive arms [blend | carry] [nearM farM [swingS]] | controllers | trace on|off";
            }
            return gSceneArmsOn ? "conversation world: the scene's arms in a head-driven moment (the broken run of the owner's rule): " +
                                      arm_ik::SceneArmsStatus()
                                : std::string("conversation world: his arms are the controllers' in every held moment (the rule; `mevr "
                                              "convo headdrive arms blend|carry` is the broken run)");
        }
        if (v == "on" || v == "off") gHeadDriveOverride = v == "on";
        if (v == "auto") gHeadDriveOverride.reset();
        return std::format("conversation world: the player's head drives Shepard in held scenes: {}{}; now {} (his drawn head {} from the "
                           "eyes, at most {:.2f} m this scene; hidden {} times, now {})",
            HeadDriveOn() ? "on" : "off", gHeadDriveOverride ? " (mevr convo headdrive)" : " (the rule)",
            gHead.drive ? "driving" : "not driving",
            std::isfinite(gHead.gapM) ? std::format("{:.2f} m", gHead.gapM) : std::string("unknown"), gHead.maxGapM, gHead.hides,
            gHead.hid ? "hidden" : "shown");
    }
    if (a.rfind("startplace", 0) == 0) {
        // `mevr convo startplace player|scene|auto` over [Cinematics] worldStartPlace (research/96): the A/B of the scene's place.
        std::string v = a.substr(10);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "player" || v == "scene") gStartPlaceOverride = v == "scene";
        if (v == "auto") gStartPlaceOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: start positions {} ({}); this conversation: {} walk-ins and {} moves under a dip to the "
                           "scene's place", gSettings.startPlaceScene ? "by the scene's place (scene)" : "the player's (player)",
            gStartPlaceOverride ? "mevr convo startplace" : "[Cinematics] worldStartPlace", gC.sceneWalkIns, gC.sceneCuts);
    }
    if (a.rfind("seatmark", 0) == 0) {
        // `mevr convo seatmark on|off|auto` over [Cinematics] worldSeatAtMark (the owner, 2026-12-01): the A/B of the seat that is the
        // scene's (off: he sits where the player stands, the rule of 2026-11-21).
        std::string v = a.substr(8);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gSeatAtMarkOverride = v == "on";
        if (v == "auto") gSeatAtMarkOverride.reset();
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("conversation world: a seat away from the scene's place {} ({}); this conversation: {} seats moved the player "
                           "{:.2f} m in all", gSettings.seatAtMark ? "takes the player there under its dip" : "stays where the player stands",
            gSeatAtMarkOverride ? "mevr convo seatmark" : "[Cinematics] worldSeatAtMark", gC.seatMoves, gC.seatMoveUnits / 100.0);
    }
    if (a.rfind("nearplane", 0) == 0) {
        std::string v = a.substr(9);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gNearPlaneTestOff = v == "off";
        return std::format("conversation world: the on-foot near plane {} in held conversations ({})",
            gSettings.nearPlane && !gNearPlaneTestOff ? "kept" : "not kept: the director's drawn",
            gNearPlaneTestOff ? "mevr convo nearplane off, a broken run" : "[Cinematics] worldNearPlane");
    }
    if (a.rfind("endfacing", 0) == 0) {
        std::string v = a.substr(9);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gEndFacing = v == "on";
        return std::format("conversation world: at a held conversation's end the controller and the pawn {} turned to the held facing",
            gEndFacing ? "are" : "are not");
    }
    if (a.rfind("camera", 0) == 0) {
        std::string v = a.substr(6);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gCameraOverride = v == "on";
        if (v == "auto") gCameraOverride.reset();
        RefreshSettings();
        return std::format("conversation world: the game's camera {} at the player's place ({}); {} writes", CameraHeld() ? "held" : "not held",
            gCameraOverride ? "mevr convo camera" : "[Cinematics] worldCamera", gCameraHoldWrites);
    }
    if (a.rfind("eyes", 0) == 0) {
        std::string v = a.size() > 4 ? a.substr(4) : std::string();
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") gEyesOverride = v == "on";
        if (v == "auto") gEyesOverride.reset();
        return std::format("conversation world: eyes stand-in {} ({}); now {} (Shepard's head {:.2f} m from the drawn eyes); {} looks moved, "
                           "{} kept by the game", gEyesOverride.value_or(gSettings.lookEyes) ? "on" : "off",
            gEyesOverride ? "mevr convo eyes" : "[Cinematics] worldLookEyes", gEyesState.on ? "standing in for Shepard's body" : "not needed",
            gEyesState.gapUnits / 100.0, gEyesState.swapped, gEyesState.refused);
    }
#if defined(MEVR_GAME_LE3)
    if (a == "subtitles") return "conversation world: the game's subtitles: " + GameSubtitles(player::Controller());
    if (a == "subtitles on" || a == "subtitles off") {
        // A test aid: the player's subtitle option for this session, set as the options screen sets it (the profile's setting 30:
        // 0 on, 1 off; SFXProfileSettings.GetSubtitleConfigOption), then the controller's cache of it updated. The runner's
        // restore puts the profile file back if the game writes it.
        static ue3::FunctionRef setValue{"Engine.OnlinePlayerStorage.SetProfileSettingValueId", ue3::kEveryGame};
        static ue3::FunctionRef updateCache{"SFXGame.BioPlayerController.UpdateLocalProfileSettingsCache", ue3::kEveryGame};
        ue3::Object* const controller = player::Controller();
        ue3::Object* const profile = controller != nullptr ? gProfileSettings.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
        if (profile == nullptr || setValue.Get() == nullptr || updateCache.Get() == nullptr) return "conversation world: no profile settings";
        ue3::Params p(ue3::runtime::Get(), setValue.Get());
        bool const set = p.Valid() && p.Set("ProfileSettingId", static_cast<std::int32_t>(30)) &&
            p.Set("Value", static_cast<std::int32_t>(a == "subtitles on" ? 0 : 1)) && ue3::runtime::Call(profile, setValue.Get(), p);
        ue3::Params u(ue3::runtime::Get(), updateCache.Get());
        bool const updated = u.Valid() && ue3::runtime::Call(controller, updateCache.Get(), u);
        log::Info("conversation world: the subtitle option set {} (a test's): set {}, cache updated {}", a.substr(10), set, updated);
        return std::format("conversation world: subtitle option {}: set {}, cache {}; now {}", a.substr(10), set, updated, SubtitleOption(controller));
    }
#endif
    if (a == "people") {
        // What the reader and the world's pawn list give now (a diagnostic): the conversation's people, then every pawn within 20 m.
        ue3::Object* const controller = player::Controller();
        ue3::Object* const conversation = controller != nullptr ? LiveConversation(controller) : nullptr;
        ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
        std::string out = std::format("conversation world: people: the conversation {}", conversation != nullptr ? ue3::runtime::FullName(conversation) : "none");
        if (conversation != nullptr) {
            for (auto const& [label, field] : {std::pair<char const*, ue3::FieldRef*>{"owner", &gOwner}, {"speaker", &gSpeakerNow}, {"listener", &gListenerNow}, {"player", &gPlayer}}) {
                ue3::Object* const o = field->Read<ue3::Object*>(conversation).value_or(nullptr);
                out += std::format("; {} {}{}", label, o != nullptr ? ue3::runtime::FullName(o) : "none", o != nullptr && IsPerson(o) ? " (a person)" : "");
            }
            for (ue3::Object* const o : Speakers(conversation, ConversationPlayer(conversation))) out += "; speaker list: " + ue3::runtime::FullName(o);
        }
        auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
        int n = 0;
        for (ue3::Object* const o : LivePeople(controller)) {
            ++n;
            auto const p = player::Location(o);
            if (!at || !p || std::hypot(p->x - at->x, p->y - at->y) > 2000.0) continue;
            static ue3::FieldRef hiddenGame{"Engine.PrimitiveComponent", "HiddenGame", ue3::kEveryGame};
            static ue3::FieldRef ownerNoSee{"Engine.PrimitiveComponent", "bOwnerNoSee", ue3::kEveryGame};
            static ue3::FieldRef onlyOwnerSee{"Engine.PrimitiveComponent", "bOnlyOwnerSee", ue3::kEveryGame};
            ue3::Object* const mesh = PersonMesh(o);
            auto const drawn = DrawnAgoS(controller, mesh);
            auto const flag = [&](ue3::FieldRef& f) { auto const v = mesh != nullptr ? f.ReadBool(mesh) : std::nullopt; return v ? (*v ? 1 : 0) : -1; };
            out += std::format("\n  {} person={} hidden={} {:.1f} m; mesh {} drawn {} s ago, HiddenGame={} bOwnerNoSee={} bOnlyOwnerSee={}",
                ue3::runtime::FullName(o), IsPerson(o) ? 1 : 0,
                gActorHiddenRead.ReadBool(o).has_value() ? (gActorHiddenRead.ReadBool(o).value() ? 1 : 0) : -1, std::hypot(p->x - at->x, p->y - at->y) / 100.0,
                mesh != nullptr ? ShortName(mesh) : std::string("none"), drawn ? std::format("{:.1f}", *drawn) : std::string("?"), flag(hiddenGame),
                flag(ownerNoSee), flag(onlyOwnerSee));
        }
        return out + std::format("\n  {} people in the world (pawns, ME3's stunt actors)", n);
    }
    if (a.rfind("startat", 0) == 0) return StartAtConsole(std::string_view(a).substr(7));
    if (a.rfind("pick", 0) == 0) {
        // A test aid (ME1's `mevr convo pick`): the reply at a position taken as the stick and A take it, the wheel's own
        // SelectConversationEntry on the location that holds it (m_nSlotsUsed[location] == position); only with the wheel up.
        // ME3's spoken-reply commands wait for the host's input lease, which the fake headset never gives (no input focus).
        static ue3::FieldRef slotsUsed{"SFXGame.BioSFHandler_Conversation", "m_nSlotsUsed", ue3::kEveryGame};
        static ue3::FunctionRef select{"SFXGame.BioSFHandler_Conversation.SelectConversationEntry", ue3::kEveryGame};
        int position = -1;
        std::istringstream(a.substr(4)) >> position;
        ue3::Object* const controller = player::Controller();
        ue3::Object* const handler = WheelHandler(controller);
        if (handler == nullptr || !gDisplayingWheel.ReadBool(handler).value_or(false) || select.Get() == nullptr) {
            return "conversation world: no wheel up (mevr convo pick <position> picks only on a wheel)";
        }
        std::string slots;
        for (int location = 0; location < 6; ++location) {
            std::int32_t const* const slot = slotsUsed.At<std::int32_t>(handler, location);
            slots += std::format(" {}", slot != nullptr ? *slot : -9);
            if (slot != nullptr && *slot == position && position >= 0) {
                ue3::Params p(ue3::runtime::Get(), select.Get());
                bool const called = p.Valid() && p.Set("nWheelLocation", static_cast<std::uint8_t>(location)) &&
                    ue3::runtime::Call(handler, select.Get(), p);
                log::Info("conversation world: mevr convo pick {}: SelectConversationEntry({}) called {} (a test's pick)", position, location, called);
                return std::format("conversation world: picked position {} at wheel location {}: {}", position, location, called ? "called" : "not called");
            }
        }
        return std::format("conversation world: no wheel location holds position {} (the locations hold:{})", position, slots);
    }
    if (a.rfind("actedon", 0) == 0) {
        std::string v = a.substr(7);
        v.erase(0, v.find_first_not_of(' '));
        if (v == "on" || v == "off") acted_on::SetOn(v == "on");
        std::string const playing = acted_on::PlayingMatinee(kGameNumber);
        return std::format("conversation world: scenes where someone acts on Shepard {} (the acted-on table; `off` is the broken run, "
                           "this session only); this session {} conversations ({} of them at the acted-on line, in the world until "
                           "then) and {} moments to the 3D screen; a matinee of the table playing now: {}",
            acted_on::On() ? "go to the 3D screen at that line" : "are held in the world", gActedOnConversations, gActedOnSwitches,
            gActedOnMoments, playing.empty() ? std::string("none") : playing);
    }
    if (a.rfind("hide", 0) == 0) {
        std::istringstream words(a.substr(4));
        std::string what, v;
        words >> what >> v;
        bool* const flag = what == "body" ? &gHideBodyTest : what == "person" ? &gHidePersonTest : nullptr;
        if (flag == nullptr || (v != "on" && v != "off")) return "conversation world: mevr convo hide body|person on|off (a broken run)";
        *flag = v == "on";
        return std::format("conversation world: {} {} hidden in a scene held in the world (a broken run: the audit's "
                           "body-not-drawn / person-not-drawn must catch it)", what == "body" ? "the player's body" : "the owner", *flag ? "is" : "is no longer");
    }
    std::string refused;
    if (a == "on" || a == "off" || a == "on force") {
        gOverride = a == "off" ? 0 : 1;
        // Asked for by hand: the conversation now (one a hot reload found mid-way) is held too. Never one the game opened around a
        // load unless forced: holding it stopped the load that followed (the ME3 slice at the Citadel's arrival, 2026-11-19; the
        // docking officer's cab ride twice on 2026-11-20; research/le2-conversations-in-world.md 11.2; the mechanism [verify]).
        if (a != "off" && gC.on && gC.skipped && !gFootSettledAtStart && a != "on force") {
            refused = std::format("conversation {} is not held: the game opened it around a load, and holding such a conversation stopped "
                                  "the load after it (`mevr convo world on force` holds it anyway)\n", gC.serial);
            log::Info("conversation world: conversation {} not held by hand: the game opened it around a load (holding it stopped the "
                      "load after it); `mevr convo world on force` to hold it anyway", gC.serial);
        } else if (a != "off" && gC.on && gC.skipped) {
            gC.skipped = false;
            gC.byHand = true;
            log::Info("conversation world: conversation {} held in the world on request (mevr convo world on)", gC.serial);
        }
    } else if (a == "auto") {
        gOverride = -1;
    }
    RefreshSettings();
    engine::conversation_hooks::Stats const hooks = engine::conversation_hooks::Totals();
    return refused + std::format("conversations in the world (the sequels' module, " MEVR_GAME_NAME_A "): {} ({}); people kept {}; near plane kept {} "
                       "({} writes); source hooks: placement {} ({} calls, {} withheld), move track {} ({} calls, {} withheld); this "
                       "session: {} conversations with no place for the player on the 3D screen ({} by the presence rules at the "
                       "opening), {} where someone acts on Shepard, {} from the screen into the world after a movie (worldAfterLoad); moments {} held, {} without a "
                       "track of Shepard's, {} with his pawn hidden, {} not from the player's view, {} where someone acts on him, {} remote shots on "
                       "the 3D screen{}; now: "
                       "{}; last: {}",
        WorldWanted() ? "on" : "off", gOverride < 0 ? "[Cinematics] conversations" : "this session's override",
        gSettings.stay ? "on" : "off", gSettings.nearPlane ? "on" : "off", gNearWrites,
        engine::conversation_hooks::Installed() ? "in" : "not in", hooks.placements, hooks.kept,
        engine::conversation_hooks::MoveTrackInstalled() ? "in" : "not in", hooks.trackMoves, hooks.trackKept,
        gNoPlaceScreens + gPresenceScreens, gPresenceScreens, gActedOnConversations, gAfterLoadHandovers,
        gMomentsHeld, gMomentsNoTrack, gMomentsHidden, gMomentsNotFromView, gActedOnMoments, gMomentsRemote,
        gM.on ? std::format(" (moment {} {}, {:.2f} m walked)", gM.serial, gM.provisional ? "waiting for a track" : "held",
                    gM.walkedUnits / 100.0)
              : std::string(),
        gC.on ? std::format("conversation {} {}", gC.serial,
                    gC.placed ? std::format("held at ({:.0f}, {:.0f}, {:.0f}), {} kept actors, {} undone", gC.held.x, gC.held.y,
                                    gC.held.z, gC.kept.size(), gC.undoneTotal)
                              : "not placed yet: " + gC.why)
              : std::string("none"),
        gLast);
}

// ---- game/ConversationExit's questions (people leaving a conversation; research/conversation-exits.md section 9) ---------------
ue3::Object* ScenePeople(std::vector<ue3::Object*>& people) {
    people.clear();
    ue3::Object* const controller = player::Controller();
    ue3::Object* const conversation = controller != nullptr ? LiveConversation(controller) : nullptr;
    if (conversation == nullptr) return nullptr;
    people = Speakers(conversation, ConversationPlayer(conversation));
    return conversation;
}

void DipFromBlack() {
    ++gCutSerial;  // published with the held scene's state, or on foot with the armed word (PublishArmed)
}

std::uint32_t CutCount() {
    return gCutSerial;
}

} // namespace mevr::game::sequel_conversation_world

#endif  // MEVR_GAME_LE2 || MEVR_GAME_LE3
