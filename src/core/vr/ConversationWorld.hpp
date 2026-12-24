// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/InteractLabel.hpp"

#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// LE1 conversations played in the world, in first person (research/59, `[Cinematics] conversations = world`): during a
// conversation (game mode 5) the player keeps their own head-tracked view at Shepard's place instead of the director's camera.
// The game runs the conversation unchanged (its camera included); the mod holds the main view at Shepard's eyes at render time
// (as the galaxy map and the world screens do), and the host keeps the world in VR, puts the conversation movie's UI on the HUD
// panel and cuts its two parts out of it: the subtitle under the speaker's face, the dialogue wheel at the left hand (its stick
// steers it). Shared by the host (plugin/ConversationWorld, plugin/HalcyonOverlays) and the mod (game/ConversationWorld); the
// pure parts are unit-tested.
namespace mevr::vr::conversation_world {

// ---- What the mod publishes (HostServices v33 setConversationWorld) -----------------------------------------------------------
struct State {
    std::uint32_t size = sizeof(State);  // the publisher's struct size: host and mod must match
    std::uint8_t active = 0;      // a conversation the mod plays in the world: the host shows the world as on foot
    std::uint8_t wheel = 0;       // the dialogue wheel is up (BioSFHandler_Conversation.m_bDisplayingWheel)
    std::uint8_t subtitle = 0;    // subtitleAt holds where the speaker's line goes
    std::uint8_t wheelHand = 0;   // 0 the left hand, 1 the right, 2 in front of the head
    float subtitleAt[3] = {};     // tracking space, metres: the subtitle's centre (under the speaker's face)
    float subtitleHeightDeg = 0.0f;  // the subtitle band's angular height ([Cinematics] subtitleHeightDeg)
    float subtitleCrop[4] = {};   // x, y, width, height of the HUD frame; width 0: DefaultSubtitleCrop
    float wheelCrop[4] = {};      // the same for the wheel; width 0: DefaultWheelCrop
    float wheelWidthM = 0.0f;     // the wheel's quad width
    float wheelDistanceM = 0.0f;  // above the hand (the weapon wheel's placement)
    std::uint32_t speakerSerial = 0;  // changes when the speaker does (logs)
    std::uint32_t conversation = 0;   // counts the conversations: a new one is placed again
    // The view held at Shepard's at render time (the director's camera keeps serving the game): the host swaps these into the
    // player camera's POV around the main view's CalcSceneView (Halcyon's [MEVR] seam, as the galaxy map's hold does).
    std::uint8_t holdRender = 0;
    // holdPad[0]: "armed" (with active 0): the player is on foot and the mod would show a conversation or a moment that begins
    // now in the world. The game's mode changes a tick before the mod's state can follow: armed, the host keeps the on-foot
    // presentation over that tick instead of showing the 3D screen for it (a flash and two dips at every scene's start).
    // holdPad[1]: "handing over" (with active 0): a conversation shown in the world ended under 300 ms ago; a GUI screen the game
    // opens now (a merchant's shop) keeps the world's presentation until the mod publishes it in the room, instead of a frame of
    // the flat panel (research/69 item 38).
    // holdPad[2]: "footage" (with active 0): the game's camera films a place far from Shepard and from the player's place on foot in
    // a cinematic (a remote shot, research/85): the 3D screen shows it at half the game's rate ([Cinematics] remoteRate). An
    // older mod sends 0 (full rate); an older host ignores the byte.
    std::uint8_t holdPad[3] = {};
    std::uint32_t cut = 0;  // counts the player's re-placements inside the conversation (the opening): the host dips from black on a change
    float holdLocation[3] = {};
    std::int32_t holdRotation[3] = {};  // pitch, yaw, roll (Unreal units)
    float holdFov = 0.0f;
    std::uint64_t povLocationAddress = 0;  // FVector
    std::uint64_t povRotationAddress = 0;  // FRotator
    std::uint64_t povFovAddress = 0;       // float
    std::uint64_t sequence = 0;   // set by Publish
    std::uint64_t timeMs = 0;     // GetTickCount64 when published (set by Publish)
    // The floor marker (StepMarker below; the owner's yes, 2026-11-19): a quiet ring on the floor where the player's place matters,
    // drawn by the host with squad placement's renderer (plugin/SquadPlaceDraw, its own layer: no other swapchain).
    std::uint8_t marker = 0;      // 1: draw it (markerAlpha > 0)
    std::uint8_t markerNeed = 0;  // MarkerNeed (the snapshot's and the log's)
    std::uint8_t markerPad[2] = {};
    float markerAt[3] = {};       // tracking space (OpenXR axes, metres), on the floor
    float markerAlpha = 0.0f;     // 0..1, the fade
    float markerRadiusM = 0.0f;
};

void Publish(State const& state);
// The latest state if active and published within `maxAgeMs`.
std::optional<State> Latest(std::uint64_t maxAgeMs = 300);
// The host's trust in the mod's last word (research/69 item 40): the mod sends every game tick, so its word stands `freshMs`
// without another, and longer while the game thread has not finished a tick since (`ticksSince`, the engine ticks begun since
// the publish: 1 while the tick after it still runs), up to `stallMs`. A stalled tick's frame is presented before the mod's
// tick sends again: past 1.5 s of stall (Virmire on the fake headset at 9 frames a second, 2026-11-14) that frame showed the 3D
// screen and dipped twice.
bool StillFresh(std::uint64_t ageMs, std::uint64_t ticksSince, std::uint64_t freshMs, std::uint64_t stallMs);
// The mod's last word was "armed" (State::holdPad[0] with active 0) and no older than maxAgeMs: on foot, and a scene that
// begins now would be shown in the world.
bool Armed(std::uint64_t maxAgeMs = 150);
// The mod's last word was "handing over" (State::holdPad[1] with active 0), no older than maxAgeMs.
bool HandingOver(std::uint64_t maxAgeMs = 150);
// The mod's last word was "footage" (State::holdPad[2] with active 0), no older than maxAgeMs.
bool Footage(std::uint64_t maxAgeMs = 500);
// The cut counter of the mod's last word with active 0 (on foot, "armed": the same counter a scene publishes), no older than
// maxAgeMs and not 0: a change is a dip from black on foot (game/ConversationExit: a person's removal the player kept looking at;
// research/conversation-exits.md). Nullopt: no such word, or an older mod that sends 0 there.
std::optional<std::uint32_t> FootCut(std::uint64_t maxAgeMs = 300);
void Reset();

// ---- [Cinematics] conversations ----------------------------------------------------------------------------------------------
enum class Mode : std::uint8_t {
    Vr = 0,      // Halcyon's VR cine (the director's camera filling the view)
    Screen = 1,  // the 3D cinema screen (research/52)
    World = 2,   // in the world, first person (research/59)
};
// "world", "screen", "vr" or a number (0 = VR cine, 1 = the 3D screen, 2 = world); anything else: `fallback`.
Mode ParseMode(char const* text, Mode fallback);
char const* Name(Mode mode);

// ---- The conversation movie's parts on the HUD frame -------------------------------------------------------------------------
// The conversation movie (GUI_SF_Conversation) shows its 1280x720 stage across the HUD frame's width, centred top to bottom
// (measured 2026-11-06, research/59; unlike the HUD movie, whose bottom widgets sit on the frame's bottom, research/41). Authored
// places (pchud.cpp, from the movie's SWF): SubtitleConversation at (639, 605.6), ConversationWheel at (639.7, 643.3); measured:
// the wheel's rows at stage y 590..680, a one-row line at 564..575.
// The subtitle's band: the line (up to three rows) above the wheel.
interact::Rect DefaultSubtitleCrop(std::uint32_t width, std::uint32_t height);
// The wheel's band around its centre: the ring and the six replies' text, up to about 45 characters a reply (540 stage px to each
// side of the centre).
interact::Rect DefaultWheelCrop(std::uint32_t width, std::uint32_t height);
// The wheel quad's width in metres for a band `cropWidth` of the frame wide (interact::Rect's units): `wheelWidthM`
// ([Cinematics] wheelWidthM) is the width of the ring's 620 stage px, so a wider band shows its text at the same size. 0 if
// either is not positive.
float WheelQuadWidth(float wheelWidthM, float cropWidth);

// ---- Placement -----------------------------------------------------------------------------------------------------------------
// Where the subtitle goes for a speaker: `belowM` under the face (the head bone), moved `towardM` toward the eyes so it isn't
// inside the speaker's body, in tracking space. False if the speaker is at the eyes.
bool SubtitlePoint(XrVector3f const& face, XrVector3f const& eyes, float belowM, float towardM, XrVector3f& out);

// The player's place follows Shepard's head bone when it jumps (a stage placing him, a cut to a new mark), never for the head's
// own small moves (gestures, breathing: the player's real head replaces them): past `threshold` (Unreal units) from where it was
// when the place was last set, the place moves by the same jump and the head is the new anchor. Unreal units.
struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};
struct Follow {
    Vec3 place;
    Vec3 anchor;
    bool jumped = false;
};
Follow FollowHead(Vec3 const& place, Vec3 const& anchor, Vec3 const& headNow, double threshold);
// The same, taken only once the head has stayed past `threshold` from the anchor for `settle` calls in a row (once a tick): when
// the mod puts Shepard's pawn back after the game's placement (people kept in place), his mesh catches up a tick later, so his
// head bone reads a jump there and back within a tick (2 m and back, measured 2026-11-06); a lasting jump (his mesh put back on
// his pawn) is followed. True when it moved the place.
struct FollowState {
    Vec3 place;
    Vec3 anchor;
    int away = 0;  // calls in a row past the threshold
};
bool FollowHeadSettled(FollowState& state, Vec3 const& headNow, double threshold, int settle);
// What Shepard's head bone may do to the player's place this tick (research/69 "The hearing that went third person",
// 2026-11-11). Anchor: the anchor takes the bone's place and the view stays the player's. Follow: a lasting jump moves the
// place (FollowHeadSettled). The bone is no measure while his mesh catches up after the mod moved or showed him (`settling`),
// nor while the player's view walks to him with his pawn hidden (`viewWalksToHim`: a hidden mesh is not posed; in the council's
// hearing it read 3.9 m from his pawn and then "jumped" 21.5 m and 17 m, and following that put the view 4 m behind and 2 m
// above his body: third person for the whole hearing), nor, after an opening without a cut, for moves under `stayMaxUnits`
// (his own gestures and steps). `moveUnits`: the bone's distance from the anchor.
enum class HeadFollow { Anchor, Follow };
HeadFollow HeadFollowFor(bool settling, bool viewWalksToHim, bool openedWithoutCut, double moveUnits, double stayMaxUnits);

// ---- Walking to lasting stage marks (prototype) ------------------------------------------------------------------------------
// Positions/distances are in Unreal units; times are monotonic seconds. Each observed native placement is a NEW request,
// even for the same mark. End consumes it (arrival, timeout or cancellation): no retry until another placement.
enum class WalkPhase { Idle, Waiting, Walking };
class MarkWalk {
public:
    void Jump(Vec3 wanted, Vec3 standing, double nowS, double minUnits);
    bool StartIfSettled(Vec3 standing, double nowS, double settleS, double minUnits);
    void End() { phase_ = WalkPhase::Idle; }
    WalkPhase Phase() const { return phase_; }
    Vec3 Wanted() const { return wanted_; }
    double WantedAtS() const { return wantedAtS_; }

private:
    Vec3 wanted_;
    double wantedAtS_ = 0.0;
    WalkPhase phase_ = WalkPhase::Idle;
};

struct WalkStep {
    Vec3 place;
    Vec3 velocity;  // units per second, from the actual step (including the shorter final step)
    bool arrived = false;
};
WalkStep StepTowardMark(Vec3 standing, Vec3 mark, double speedUnitsPerS, double dtS);
// The AI's walk to a mark (research/69 "Walking to marks"): the game's AI acts only with its enable counters above 0
// (BioEpicPawnBehavior's m_nALLEnabled, m_nStackEnabled: each switch-off counts down, each switch-on up, so -1 means switched
// off twice). How much a counter must rise for the walk: 0 when it is already on; lowered by as much after the walk.
int AiEnableDeficit(int counter);
// Whether a mark is worth a walk by the AI (2026-11-11, the validation saves: the Spectre ceremony's 0.8-0.95 m asks turned
// people up to 179 degrees to walk a step and turned them back, a pivot the owner doesn't want): a long way (at least
// `longUnits`), or a step no more than `stepOffDeg` off where the person faces. Else it keeps its place, as before walking.
bool WalkWorthIt(double distanceUnits, double offFacingDeg, double longUnits, double stepOffDeg);

// Whether a body may re-face for the player at all (2026-11-11, Joker's cockpit scene: the player stood where the stage puts
// Shepard, behind the pilot's seat, and the rule turned Joker in his chair 134 degrees, four times). The composition is the
// stage's while the player stands where it composed Shepard (within `atMarkUnits` of his mark, on the floor), and a seated
// person (its head bone less than `seatedHeadUnits` above its own location: 55 units in a chair, 70-82 standing) is never
// turned. Otherwise the re-facing rule decides (cw::StepAttention).
bool MayReface(double playerFromMarkUnits, double headAboveLocationUnits, double atMarkUnits = 100.0, double seatedHeadUnits = 62.0);

// A flowed scene's line on screen (research/69 "The subtitle of a line played as a bark", 2026-11-11): the game builds an
// ambient line's text and draws none, so a walk-up scene that was a subtitled conversation lost its subtitles. The mod hands the
// line's text to the game's own subtitle display again and again with a short life while the line plays, so it goes when the
// line does. When to hand it over: the setting on, the player's subtitle option showing subtitles (0, as the game's own
// conversations take it), a line with text; a new line at once, the same one every `everyS`.
struct BarkSubtitleState {
    std::uint64_t text = 0;  // the line shown (a hash; 0 none)
    double shownS = -1.0;    // when it was last handed over
};
bool ShowBarkSubtitle(BarkSubtitleState& state, bool enabled, int subtitlesOption, std::uint64_t textHash, double nowS, double everyS);
// Distance outside the segment a walk could have covered since the last observation; tolerates collision stopping short.
double BeyondWalk(Vec3 standing, Vec3 actual, Vec3 mark, double speedUnitsPerS, double elapsedS);

// ---- Everyone in sight (research/59 "Part B") ----------------------------------------------------------------------------------
// From the player's eyes at `player` facing `facingYawDeg` (degrees, Unreal's yaw about Z, 0 along +X): is `person` within
// `halfAngleDeg` of the facing and between `minUnits` and `maxUnits` away (horizontally)? Line of sight is the game's.
bool InView(Vec3 const& player, double facingYawDeg, Vec3 const& person, double halfAngleDeg, double minUnits, double maxUnits);
// Seats for `count` people who must come into view: on an arc of `radiusUnits` around the player, centred on the owner's
// bearing (the owner keeps its place in the middle), alternately right and left of it, `spacingDeg` apart, never beyond
// `halfAngleDeg`; each seat faces the player. The arc lies in the player's horizontal plane (the caller finds the floor).
struct ArcSeat {
    Vec3 at;
    double yawDeg = 0.0;  // facing the player
};
std::vector<ArcSeat> ArcSeats(Vec3 const& player, Vec3 const& owner, int count, double radiusUnits, double spacingDeg, double halfAngleDeg);
// The composition of a group (research/69 item 7, 2026-11-11). Its middle: the mean of the player's place, the owner's and the
// seats' (horizontally; z the player's). People standing together face it, as a circle does, not each the player.
Vec3 GroupMiddle(Vec3 const& player, Vec3 const& owner, std::vector<ArcSeat> const& seats);
// Each seat turned to face `middle` (one standing on the middle keeps its yaw).
void FaceToward(std::vector<ArcSeat>& seats, Vec3 const& middle);
// Seats for the squad beside the player rather than in front: alternately on the facing's negative-yaw and positive-yaw
// side (the order ArcSeats takes), `lateralUnits` out and `backUnits` behind the player's place, a second pair a further
// `lateralUnits` out; each facing `lookAt` (the group's middle).
std::vector<ArcSeat> SquadSeats(Vec3 const& player, double facingYawDeg, Vec3 const& lookAt, int count, double lateralUnits,
    double backUnits);

// A provisional moment (research/69 "The scripted walks, named", 2026-11-11): the cinematic mode began on foot and the view is
// held while it waits for a matinee's track to move Shepard. Noveria's scene after the squad falls switches the mode, waits a
// second, fades to black, moves Shepard 5.7 m in sight and only then starts its matinee, 3.3 s in: with a quarter of a second's
// wait the 3D screen came and went under two dips in one space. It waits on while nothing of the cutscene's own is shown (the
// game's camera still the player's), up to `maxS`; a camera of its own (a director's shot: the krogan's entrance on Therum)
// ends it after `graceS`, as before.
// A ride (2026-11-11, Eden Prime's tram arriving at the far station: its track carries Shepard 0.3-0.45 m a tick for 11 s): a
// step of the script's longer than a jump (`jumpUnits`) that follows another step the tick before, both no longer than
// `maxRideUnits`, is motion, not a teleport: the view rides with him. A lone step past a jump stays a teleport (the same space
// or another composition, cw::DecideOpening).
bool IsRideStep(double stepUnits, double previousStepUnits, double jumpUnits, double maxRideUnits = 200.0);
enum class Provisional { Wait, Moment, NotOne };
// A cutscene watched where the player stands ([Cinematics] worldWatch, the three games; 2026-12-04, the owner's goal "total
// immersion": cinematics the player is in). A provisional moment that turns out not to be one (no track walks Shepard: a ship
// lands, an enemy walks in, the others act) went to the 3D screen; with the key on it is held in first person instead: the view
// the player's where they stood, the stick walking, the scene's camera ignored. Never with Shepard's pawn hidden (no place for
// the player) nor while a matinee of the acted-on table plays; a camera filming far off is the remote-shot rule's (the screen).
bool WatchCutscene(bool watchOn, bool shepardHidden, bool actedOn);
Provisional StepProvisional(bool trackMoved, bool cameraOfItsOwn, double sinceSwitchS, double graceS = 0.25, double maxS = 6.0);

// Seats for the pairs (research/69 item 7, "Seats for the pairs", 2026-11-11). Who talks to whom: a line's two ends as the
// conversation numbers them (its speaker and listener: -2 the player, -1 the owner, 0.. its speaker list); each pair of different
// people once, with the number of lines either way, the most talkative first.
struct LineEnds {
    int speaker = 0;
    int listener = 0;
};
struct TalkPair {
    int a = 0;  // a < b
    int b = 0;
    int lines = 0;
};
std::vector<TalkPair> CountPairs(std::vector<LineEnds> const& lines);
// Someone in the arrangement: standing where it is (the player, the owner, people already in view: `at`, `yawDeg`) or one of
// those to be seated (its place and facing are then the seat's). `looks` false for one whose look doesn't count (the player:
// the head is the player's own).
struct GroupMember {
    Vec3 at;
    double yawDeg = 0.0;
    bool looks = true;
};
// Which seat each of `seated` (indices into `members`) takes, the seats' facings as given: the order in which the pairs (over
// `members`' indices) can look at each other most easily, each line counting its turn away from the person's facing, and four
// times over beyond `reachDeg` (what the game's look-at chain reaches). On a tie the seat order stands, so with no pairs among
// them nothing changes. Every order is tried for up to 7 people; more keep the seat order. The result: seat index per seated
// member (-1 when there are fewer seats than people).
std::vector<int> SeatsForPairs(std::vector<GroupMember> const& members, std::vector<int> const& seated,
    std::vector<ArcSeat> const& seats, std::vector<TalkPair> const& pairs, double reachDeg);
// The cost SeatsForPairs weighs (lower is easier), for logging the choice: `seatOf` as SeatsForPairs returns it.
double PairLookCost(std::vector<GroupMember> const& members, std::vector<int> const& seated, std::vector<ArcSeat> const& seats,
    std::vector<int> const& seatOf, std::vector<TalkPair> const& pairs, double reachDeg);

// The set pieces (research/59 "The scan", "Marking the rest"): the 21 conversations whose lines are a quarter or more authored
// camera work (a director track or a moving camera: Saren, Sovereign, the Council, Anderson's briefing...) or where the game walks
// Shepard himself (the Council endings, Kirrahe): composed for a camera elsewhere, or moving the player's place.
// In the world mode they go to the 3D screen (`[Cinematics] worldSetPieces = screen`). `name` is the conversation's object
// name in any form ("BioConversation nor10_comm_room_d.nor10_comm_room_dlg", "nor10_comm_room_dlg", "nor10_comm_room"), any case.
bool IsSetPiece(std::string_view name);
// The sequels' conversations with no place for the player (the owner, 2026-11-19: the 3D screen, from a table generated from the
// scan, presence-based): none of the lines the game plays in its conversation mode acts on the player (no track's actor
// "Player", no group named for him). core/vr/ConversationPresence.inc, generated by tools/conversation-presence.py over each
// game's scan (research/le2-conversations-in-world.md section 7). `game` 2 (ME2) or 3 (ME3); ME1 keeps IsSetPiece and its
// run-time presence rules (the same criterion for ME1 is a proposal). `name` in any form ConversationKey takes.
bool NoPlaceForPlayer(std::string_view name, int game);
// The scenes where someone acts on Shepard (the owner's answer Q4 (a), 2026-11-21, research/76-no-authored-shepard.md section 9:
// "held scenes where someone acts on him go to the 3D screen, by a rule from the census kind"): the hands census's kind
// `other-actor` (research/74: a two-person animation, a kiss, a hug, a punch, a shove, a grab, a fight; a damage gesture, a fall, a
// get-up), from core/vr/ActedOnTable.inc, generated by tools/acted-on-scenes.py. `game` 1 (ME1), 2 or 3; `name` in any form
// ConversationKey takes. Since 2026-12-02 (the owner: "first person until that line") such a conversation is held in the world
// until one of those lines is reached (ActedOnLineAt), then goes to the 3D screen for the rest under one dip; only a conversation
// with a line whose node the census could not find goes whole (ActedOnWhole).
bool OthersActOnPlayer(std::string_view name, int game);
// A line of the table whose node is not known: the whole conversation on the 3D screen from its opening (the rule before 2026-12-02).
bool ActedOnWhole(std::string_view name, int game);
// The node now is one of the table's lines: `entry` the conversation's m_nCurrentEntry (an m_EntryList index), `reply` the reply
// chosen (an m_ReplyList index), either -1 when none. A line's own node only: a reply that would lead to one is not a line yet.
bool ActedOnLineAt(std::string_view name, int game, int entry, int reply);
// The same rule for a level matinee: `objectPath` the SeqAct_Interp's path ending "<package>.<matinee>" as the census names it (a
// class before it, "SeqAct_Interp BioD_X.TheWorld...", is fine; case-insensitive), as the scene actions' table matches.
bool MatineeActsOnPlayer(std::string_view objectPath, int game);
// The run-time presence rules at a conversation's opening, read from the live scene once the stage has placed everyone: ME1's two
// (game/ConversationWorld's Begin, worldAutoScreen: research/69 items 3 and 10: Shepard's pawn hidden, or Shepard farther than
// worldAbsentM from the owner with no line between them) and the owner's rule (a) of 2026-11-20 for the sequels: every one of the
// conversation's people but Shepard hidden at the opening (ME3's Khalisah interview speaks from off screen, the video calls): no
// place for the player, the 3D screen. Not a list of scenes. ME1 keeps its own inline rules (the third is not ME1's: reported).
struct PresenceFacts {
    bool shepardHidden = false;  // his pawn hidden by the script
    double ownerUnits = -1.0;    // Shepard to the conversation's owner (flat); below 0: no owner to measure from
    bool ownerInSight = true;    // a clear line between them
    int others = 0;              // the conversation's people but Shepard (the owner, speakers, listeners, found actors)
    int othersHidden = 0;        // of them, those hidden (the actor or its body)
    double nearestShownUnits = -1.0;  // Shepard to the nearest of them shown (flat); below 0: none shown or not measured
    bool nearestShownInSight = false; // a clear line to that one
};
enum class Presence : std::uint8_t {
    Here,           // a place for the player: first person
    ShepardHidden,  // ME1's: his pawn hidden
    ShepardAbsent,  // ME1's: far from the owner and out of its sight
    OthersHidden,   // the owner's (a): nobody of the scene but Shepard is shown
};
// `absentUnits` ME1's worldAbsentM in units (0: that rule off). With nobody but Shepard found at all, OthersHidden never holds (a
// conversation with a terminal or a hologram that isn't a person keeps its place). `sightUnits` (above 0; the sequels'
// worldAbsentSightM): an owner farther than this is out of sight whatever the trace says. A clear line is no sight of a person
// across a void: ME2's video call after Freedom's Progress (`profre_illusive_d`) found the Illusive Man 284 m away "in sight"
// and was held in first person, its twin `procer_illusive_intro_d` out of sight and on the 3D screen (lane FIX2, research/96
// section 8).
Presence PresenceAtOpening(PresenceFacts const& facts, double absentUnits, double sightUnits = 0.0);
// A conversation none of whose lines acts on the player (the presence table), left to the presence rules (the sequels'
// worldNoPlace = presence, 2026-12-04): overheard in first person only when the rules above find a place for the player and one of
// its people is shown within `absentUnits` (worldAbsentM, above 0) with a clear line to it, or it has no people but Shepard at all
// (voices only: ME2's Omega gang log, EDI over the ship's speakers; 2026-12-04, the first in-game run: its log played on the screen
// with "its people: none but Shepard"). Its people all hidden, or everyone far or out of sight (a call, a hologram elsewhere, a
// scene the game's camera shows in another place): the 3D screen.
bool OverheardHere(PresenceFacts const& facts, double absentUnits, double sightUnits = 0.0);
char const* Name(Presence presence);
// The conversation's key in the tables above: the object's own name, lower case, without its "_dlg"/"_d" suffix
// ("BioConversation sta70_garrus_D.sta70_garrus_dlg" -> "sta70_garrus").
std::string ConversationKey(std::string_view name);
// The scenes whose authored places matter (the owner, 2026-11-11: "for some scenes the composition requires some NPC's to be in
// certain locations (speech in virmire by the captain)"): their opening accepts the stage's placements under a dip (the player
// at Shepard's mark: "if we have to do the black fade in/out I recognize that it's acceptable for now"), people walk to the
// stage's marks, and no conversational circle forms. `extra`: more keys, comma separated ([Cinematics] worldStaged).
bool IsStagedScene(std::string_view name, std::string_view extra = {});
// The scenes where the game sits Shepard down (the owner, 2026-11-16: the dancer at Chora's Den, "any of the types of sit down
// based interactions that happen across all three games"): played in first person as a staged scene, the player's view going
// down into the seat and up again with Shepard's head, no walking while he sits. A table, as the staged scenes'.
bool IsSeatedScene(std::string_view name);

// A scene the script shows only under its black screen, though the player walks up to it in first person (research/69 item 36,
// "The council during the walk", 2026-11-13: the hearing's level is loaded but hidden, and its people hidden, all through the walk
// with Anderson; the owner: "the council haven't spawned in the assets ... that's not desirable"): shown as the walk begins. A table
// of exceptions (research/69 keeps per-scene rules to those): the moment's matinee (the package its move track lives in and its
// "<sequence>.SeqAct_Interp_N"), the streaming level to show, and the tags of that level's people to show. Who isn't listed stays
// as the script has them (Saren, a hologram only once the hearing attaches its effect; the hearing's own Anderson, who would stand
// at the podium while the walk's Anderson still walks beside the player).
struct ShownEarly {
    std::string_view matineeLevel;
    std::string_view matinee;
    std::string_view level;
    std::array<std::string_view, 6> tags{};
};
// The entry for a moment's move track instance, by its full path ("InterpTrackInstMove <package>.TheWorld.PersistentLevel.
// Main_Sequence.<sequence>.SeqAct_Interp_N.<group>..." as FullName gives it), or null.
ShownEarly const* ShownEarlyFor(std::string_view trackPath);
// Whether `tag` is one of the entry's people (case-insensitive).
bool ShownEarlyTag(ShownEarly const& entry, std::string_view tag);

// The curated walks (the owner, 2026-11-16): everywhere else the game's fade to black moves the player with Shepard to wherever
// the script put him (`[Cinematics] worldBlackMoves`); in these the player walks on to him, as the scene is built for it. `what`
// is a moment's move track path (as ShownEarlyFor takes it) or a conversation's name (any form ConversationKey takes). Built in:
// the walk with Anderson to the Council. `extra`: more, comma separated, each a part of the path or a conversation key, any case
// (`[Cinematics] worldCuratedWalks`).
bool IsCuratedWalk(std::string_view what, std::string_view extra = {});

// ---- The conversational circle (research/69 "The conversational circle", the owner's design, 2026-11-11) ----------------------
// "I understand the squad being stationary if they aren't talking but if they ever engage then they should slowly walk up to
// form a conversational circle. This needs to feel organic." Nobody moves at a scene's start; a person joins when it first
// speaks or is spoken to, and walks (the game's AI and walk) to a spot on a circle with the player, the player's own place one
// point of it; those standing don't shuffle; the circle re-gathers around the player when the player has walked off and stood
// still. Units are Unreal units, angles degrees about +Z (yaw), all on the horizontal plane (z is the caller's).
struct CircleSettings {
    double gapUnits = 110.0;         // a person's share of the circle's rim (shoulder to shoulder with a little room)
    double minRadiusUnits = 75.0;    // two people 1.5 m apart at the least
    double maxRadiusUnits = 220.0;
    double ownerNearUnits = 250.0;   // the first one engaged, nearer the player than this, stays where it stands
    double arriveUnits = 60.0;       // nearer its spot than this: no walk, it joins where it stands
    double maxWalkUnits = 1200.0;    // farther than this from its spot: it stays where it is (not a walk to start mid-line)
    double regatherUnits = 250.0;    // the player this far from where the circle formed ...
    double stillSeconds = 2.0;       // ... and standing still this long: the circle re-gathers around the player
    double staggerSeconds = 0.6;     // walkers set off one after another, not in step
    // The owner's answers (2026-11-11 late): the one the player talks to "stays put unless something in the scene requires
    // dynamic movement" (the player walked up to them); the player has a boundary instead of a circle that follows (no
    // re-gathering by default); someone already within talking range joins where they stand.
    bool ownerAlwaysStays = true;
    double inRangeUnits = 350.0;
    bool regather = false;
    // The formation (the owner, 2026-11-22: "when we have people who are placed that are starting mostly stationary, we need to
    // all be forming a type of triangle, octagon, square, where we can all see each other in view ... instead of lines"):
    // MakeFormation's ring goes through the player and the one the player talks to, the others' places on it; someone within
    // talking range stays where it stands only where it forms no line (SeeEachOther), else it takes its place too.
    bool formation = true;
    double lineDeg = 20.0;  // two people closer than this, seen from a third, stand in a line (one behind or beside the other)
    // The clusters (the owner, 2026-11-22: "people form in clusters around primary speakers ... if there's 5 speakers they could
    // do like 3 x 2, the focus is speaker visibility and naturalism"; research/69 item 48, Kendon's F-formation): PlanFormation's
    // shapes by the number of speakers, the primaries across from the player, the silent in a second ring, a score to choose.
    bool clusters = true;
    double spacingMinUnits = 120.0;  // neighbours closer than this (personal distance) cost
    double spacingMaxUnits = 200.0;  // ... farther than this (beyond social distance) cost a little
    double clearUnits = 40.0;        // a person this near the line of sight between two others hides one from the other
    double viewDeg = 60.0;           // a speaker farther than this from a viewer's facing (the group's middle) is out of view
    double outerUnits = 90.0;        // the second ring: this far behind the gap between two of the speakers' ring
    double silentNearUnits = 350.0;  // a silent person of the conversation (not the squad) this near the player or the owner is of
                                     // the group; farther, it stays where it is
};
struct ConversationCircle {
    bool made = false;
    Vec3 player;           // where the player stood when it formed
    Vec3 centre;
    double radius = 0.0;
    double playerDeg = 0.0;  // the player's place on it
    int people = 2;          // the places round it (the player's included): evenly spaced
    struct Member {
        int id = 0;
        double angleDeg = 0.0;
        Vec3 at;          // where it stands in the formation (its place, or where it stayed)
        int place = -1;   // the formation place it took (an index into `places`), -1 none
    };
    std::vector<Member> members;  // those who joined, by the caller's ids
    // A formation (MakeFormation): the ring through the player and the one the player talks to (the owner), and the angles of
    // the places for the others, about `centre`. Empty: MakeCircle's evenly spaced places.
    bool formation = false;
    double ownerDeg = 0.0;
    std::vector<double> places;
    // A cluster (PlanFormation): each place's point (the shapes are not one ring: a 3 x 2 is an oval), the places before
    // `innerPlaces` the speakers' (Kendon's p-space), the rest the silent's second ring; and who was given which place.
    std::vector<Vec3> spots;
    int innerPlaces = -1;  // -1: every place is a speaker's
    struct Planned {
        int id = 0;
        int place = -1;
        std::uint8_t role = 0;  // FormationRole
    };
    std::vector<Planned> plan;
    std::string shape;   // "a triangle", "two rows of 3 and 3" ...: for the log
    double score = 0.0;  // PlanFormation's score of it: lower is better
};
// The radius for `people` (the player included): `gapUnits` of rim each, within the settings' bounds.
double CircleRadius(int people, CircleSettings const& s);
// A circle with the player at `player` and its centre toward `anchor` (the one the player talks to).
ConversationCircle MakeCircle(Vec3 const& player, Vec3 const& anchor, int people, CircleSettings const& s);
struct CircleSpot {
    Vec3 at;                 // where it stands in the circle (z: `from`'s)
    double angleDeg = 0.0;
    double faceYawDeg = 0.0; // toward the centre
    double walkUnits = 0.0;  // from `from` to `at`
    bool walk = false;       // false: it joins where it stands (near enough), or stays out (tooFar)
    bool tooFar = false;     // not a member: too far for a walk
    bool already = false;    // a member before this call: nothing changes
};
// The formation (CircleSettings::formation): a ring through the player and the owner (who stays: the player walked up to it),
// so everyone on it sees everyone (from a point of a circle, every other point of it lies at a bearing of its own: nobody stands
// behind another), as many places as `people` (the player and the owner included): a triangle for three, a square for four
// (the player across from the owner), a circle for more. Its radius is the circle's for `people`, at least half the way to the
// owner; with room to spare its centre lies on the side where most of `others` (the rest, where they stand) are, and the
// places are shared out between the two arcs from the player to the owner as evenly as they go, more on the side more of them
// stand. `ownerAt` nearly on the player (under 10 units): MakeCircle's circle.
ConversationCircle MakeFormation(Vec3 const& player, Vec3 const& ownerAt, std::vector<Vec3> const& others, int people,
    CircleSettings const& s);
// The angle under which two people must stand apart, seen from any third, for `people` in a formation: lineDeg, or less where a
// ring of that many is tighter (0.8 of the angle two neighbours on it make from a third: 180 / people).
double FormationLineDeg(int people, CircleSettings const& s);
// Whether everyone at `at` sees everyone else: from each of them, no two others within `lineDeg` of each other's bearing (in a
// line, one behind or just beside the other). `viewer`, `a`, `b`: the first such three, for a log.
bool SeeEachOther(std::vector<Vec3> const& at, double lineDeg, int* viewer = nullptr, int* a = nullptr, int* b = nullptr);
// "a triangle" (3), "a square" (4), "a ring of N": for the log.
std::string FormationName(int people);
// A place of the formation, in the world (z: `z`).
Vec3 FormationPlace(ConversationCircle const& c, double angleDeg, double z);
// Place `place` (an index into `places`) in the world: a cluster's own point, else the ring's at its angle (z: `z`).
Vec3 PlacePoint(ConversationCircle const& c, int place, double z);

// A spot for `id`, standing at `from`: of the circle's evenly spaced places (the player's one of them), the free one nearest its
// own bearing from the centre, so nobody crosses the circle (beyond the places it was made for: a gap from everyone). `first`
// (the one the player talks to) stays where it stands when within ownerNearUnits of the player; anyone nearer its place than
// arriveUnits joins where it stands; farther than maxWalkUnits it stays out. In a formation (MakeFormation) the places are its
// own; someone within inRangeUnits of the player joins where it stands only if everyone then sees everyone (the player, those
// who joined, it, and the places still free), else it takes the free place nearest its bearing (a line becomes the shape).
CircleSpot JoinCircle(ConversationCircle& circle, int id, Vec3 const& from, bool first, CircleSettings const& s);
// A formation's places nobody has taken yet (indices into `places`).
std::vector<int> FreePlaces(ConversationCircle const& circle);
// JoinCircle for someone given a place of the formation (FreePlaces' index, from AssignSpots: several people at once, the least
// walking in all, nobody crossing behind the player to the other side), with JoinCircle's rules otherwise (it stays where it
// stands within talking range if nobody then stands in a line). Not a formation, or the place taken: JoinCircle's own choice.
CircleSpot JoinCirclePlace(ConversationCircle& circle, int id, Vec3 const& from, int place, CircleSettings const& s);

// ---- Clusters round the speakers (research/69 item 48; the owner, 2026-11-22) -------------------------------------------------
// Kendon's F-formation: the group faces a shared empty middle (the o-space); the speakers stand on the ring round it (the
// p-space); the rest stand behind them (the r-space). The player is a fixed point of the ring and the conversation's owner another
// (the player walked up to it); the primaries (the owner and whoever has the most lines still ahead) take the places most in
// front of the player, across the middle; the shape follows the count of the ring (the player, the owner and the speakers):
// 2 face to face, 3 a triangle, 4 a square (a diamond: the player across from the owner), 5 and 6 an oval wider than deep that
// reads as two rows facing each other (6: the owner's 3 x 2), 7 and more FPC9's ring (MakeFormation). The silent (squadmates and
// people of the conversation with no lines) stand in a looser second ring behind the gaps between the speakers, never between
// the player and a speaker. Of the candidates (widths, sides, who takes which place) the one with the lowest score wins:
// every speaker seen by everyone (nobody within clearUnits of a line of sight; within viewDeg of each viewer's facing), no line
// (SeeEachOther), neighbours spacingMin..MaxUnits apart, the least walking in all, nobody crossing another's walk or the player,
// the most lines in front of the player.
enum class FormationRole : std::uint8_t {
    Primary,  // the owner, and the speaker with the most lines ahead
    Speaker,  // a speaker with lines ahead
    Silent,   // no lines ahead: a squadmate not of the conversation, a bystander of it
};
char const* Name(FormationRole role);
struct FormationPerson {
    int id = 0;
    Vec3 at;
    FormationRole role = FormationRole::Speaker;
    int lines = 0;        // its lines still ahead (LinesAhead)
    bool walks = true;    // false: it takes part where it stands (seated, on a pedestal, an authored walk): an obstacle
};
// The cluster for these people (not the player, not the owner). The owner nearly on the player: MakeCircle's circle. 7 and more
// on the ring: MakeFormation's ring, the places shared by the least walking. The plan's places are taken by JoinCircle /
// JoinCirclePlace (a person with a planned place takes it), with their rules otherwise (someone within talking range who forms
// no line and hides nobody stays where it stands).
ConversationCircle PlanFormation(Vec3 const& player, Vec3 const& ownerAt, std::vector<FormationPerson> const& people,
    CircleSettings const& s);
// The place the plan gave `id`, or -1.
int PlannedPlace(ConversationCircle const& c, int id);
// The plan's role for `id` (Speaker if unplanned).
FormationRole PlannedRole(ConversationCircle const& c, int id);
// Whether someone at `at` (other than the two) stands within `clearUnits` of the line of sight from at[viewer] to at[target],
// between them. The first such person in `by`.
bool LineOfSightBlocked(std::vector<Vec3> const& at, int viewer, int target, double clearUnits, int* by = nullptr);
// The score PlanFormation gives a finished layout: `at` everyone's place (the player first), `speaker[i]` whether i is a speaker
// (whether everyone sees it counts), `weight[i]` how much its place in front of the player matters (its share of the lines
// ahead, 0..1), `from[i]` where it walks from (its place: no walk), `middle` the group's middle everyone faces. Lower is better;
// `why` (if given) names its parts.
double FormationScore(std::vector<Vec3> const& at, std::vector<bool> const& speaker, std::vector<double> const& weight,
    std::vector<Vec3> const& from, Vec3 const& middle, CircleSettings const& s, std::string* why = nullptr);

// ---- Out of the way where a walk ends (lane CIRC1, 2026-11-28; research/96 section 6) ---------------------------------------------
// The owner's rule for the circle: nobody who walks into it stands between the player and the one speaking, nor in the player's face.
// The plan's places keep it (FormationScore); the game's AI does not always reach them: on ME2 a walk that bumps round Shepard's
// pawn ends 0.8-1.1 m short (MoveToGoal's own stop), and wherever it ended the walker stood (Jacob 0.38 m from the eyes between the
// player and Miranda; Wilson on the line to her in the doorway). So where a walker comes to rest is judged: in the player's face
// (nearer the drawn eyes than `eyesClearUnits`, the player's own walk's clearance), or between the eyes and a speaker (within
// `lineClearUnits` of the line of sight to one, between them and more than `endUnits` from either end: the room the player's walk
// needs to pass two people as well). The caller walks it on: to its place, else to a place out of the way (AsideCandidates).
struct WaySettings {
    double eyesClearUnits = 70.0;  // worldMoveClearM: the player's walk keeps this far from people too
    double lineClearUnits = 70.0;  // CircleSettings::clearUnits (40) hides a speaker; 70 leaves two people a walk's way between them
    double endUnits = 30.0;        // LineOfSightBlocked's: shoulder to shoulder with either end hides nothing
    double marginUnits = 25.0;     // a place to step to is out of the way by this much more (the AI's own stop, a head's lean)
    double spacingUnits = 75.0;    // ... and this far from everyone else (two pawns' cylinders and a little)
};
enum class InWay : std::uint8_t {
    No,
    NearEyes,  // in the player's face
    Between,   // between the player and a speaker
};
char const* Name(InWay why);
struct WayJudgement {
    InWay why = InWay::No;
    int speaker = -1;    // Between: the index into `speakers`
    double units = 0.0;  // NearEyes: from the eyes; Between: from the line of sight
};
// Where `at` stands, against the player's drawn `eyes` and the `speakers` (where they stand): the face first, then the nearest line.
// `margin` is added to both clearances. Flat (z ignored).
WayJudgement InTheWay(Vec3 const& eyes, Vec3 const& at, std::span<Vec3 const> speakers, WaySettings const& s, double margin = 0.0);
// Where a walker that came to rest in the way at `at` can step to, best first: `place` (its place in the circle) when out of the way
// with the margin and clear of `others`, then points round `at` (rings 40 to 220 units, every 15 degrees) out of the way with the
// margin, `spacingUnits` from each of `others` (everyone else standing there: the circle's people, Shepard's pawn), cheapest first
// (the distance from `place` and half the walk: it stays near its place in the circle and walks little). The caller takes the first
// the game's floor and walls allow. Empty: nowhere near is out of the way.
std::vector<Vec3> AsideCandidates(Vec3 const& eyes, Vec3 const& at, Vec3 const& place, std::span<Vec3 const> speakers,
    std::span<Vec3 const> others, WaySettings const& s);
// A walk's straight leg from `from` to `to` that passes the player's drawn `eyes` closer than `eyesClearUnits` plus the margin
// goes by a point beside them first (2026-12-06: the circle walked Miranda 9.1 m into its ring through the player's face; only
// where a walk ends was judged): the point off the leg's nearest approach, on the leg's own side of the eyes, far enough that both
// legs through it keep `eyesClearUnits`. None: the straight leg keeps the clearance, starts or ends inside it (the end's own rule,
// InTheWay, judges that), or no such point keeps both legs clear. Flat; the point takes `from`'s height.
std::optional<Vec3> DetourAroundEyes(Vec3 const& eyes, Vec3 const& from, Vec3 const& to, WaySettings const& s);
// A squadmate the conversation is with (its owner) that the game left inside the player's clearance (closer to the `eyes` than
// `eyesClearUnits`; 2026-12-06: twrmwa_hideout_returnobj's transition put Zaeed 0.3 m and Garrus 0.4 m behind the player): where
// it steps to, `toUnits` from the eyes along its own bearing from them, so the step never passes the player. A squadmate's place is
// the game's follow or teleport, never the scene's mark (ME1's rule that the owner stays is about the mark). On top of the eyes
// (under 1 unit) it steps back against `facingYawDeg`. None when it stands clear already. Flat; the place keeps `owner`'s height.
std::optional<Vec3> OwnerOutOfClearance(Vec3 const& eyes, Vec3 const& owner, double facingYawDeg, double eyesClearUnits,
                                        double toUnits);

// ---- Squadmates walk while talking, and catch up out of sight (the owner, 2026-12-06: "Jacob would talk wherever he was standing,
// even if I was far away. The ideal state is that he'd walk towards his ideal state while talking"; and a squadmate 30 m behind,
// out of view, may be put close behind the player for the scene) ------------------------------------------------------------------
// A squadmate of the party (never one the scene lends the squad: its place is the director's) that a conversation needs, standing
// far from the player: within walking range it walks to its place while its lines play (the conversation never waits for it);
// beyond walking range and out of the player's sight it is put out of his sight near him first, then walks in; in his sight and
// beyond walking range it stays where it is (nobody vanishes in view). The player is never moved.
struct SquadReachSettings {
    double farUnits = 300.0;        // worldSquadTalkWalkFarM: a squadmate owner farther from the eyes than this walks in
    double nearUnits = 180.0;       // worldSquadTalkWalkToM: ... to this far from the eyes, on its own bearing
    double walkMaxUnits = 1200.0;   // walking range (the circle's worldCircleMaxWalkM); beyond it only the catch-up reaches
    double catchUpUnits = 250.0;    // worldSquadCatchUpM: the catch-up puts it this far from the eyes
    double behindDeg = 120.0;       // ... at least this far off where the player faces (behind him, never beside his view)
    double joinDeg = 70.0;          // a caught-up owner walks to its place this far off the player's facing, on its own side
};
enum class SquadReach {
    Stays,      // near enough already, or in sight beyond walking range
    Walks,      // walks to its place while the lines play
    CatchesUp,  // put out of sight near the player, then walks in
};
// What a squadmate the conversation needs does, `distanceUnits` from its place (flat), `seen` whether the player sees it now.
SquadReach DecideSquadReach(double distanceUnits, bool seen, SquadReachSettings const& s);
// Where a squadmate owner standing at `owner` walks to while its lines play: `nearUnits` from the eyes on its own bearing from them.
// None when it stands within `farUnits` (the circle forms round it where it is, ME1's rule). `meetHalfway` (a walk-in opening: the
// floor marker asks the player to walk to it too): it walks half the way, never nearer the eyes than `nearUnits`.
std::optional<Vec3> TalkWalkPlace(Vec3 const& eyes, Vec3 const& owner, SquadReachSettings const& s, bool meetHalfway = false);
// Where the catch-up may put a squadmate: `catchUpUnits` from the eyes, behind the player (at least `behindDeg` off `facingYawDeg`),
// on the side of `toward` (where it will walk to; its first choice the nearest such bearing to it) then the other side, every 15
// degrees. The adapter takes the first with floor under it, out of the player's sight, with a clear way to `toward`. Flat; the
// places take `eyes`' height.
std::vector<Vec3> CatchUpCandidates(Vec3 const& eyes, double facingYawDeg, Vec3 const& toward, SquadReachSettings const& s);
// Where a caught-up owner walks to from `hidden`: `nearUnits` from the eyes, `joinDeg` off the player's facing on `hidden`'s side,
// so it walks into view beside him rather than from behind into his face.
Vec3 CatchUpJoinPlace(Vec3 const& eyes, double facingYawDeg, Vec3 const& hidden, SquadReachSettings const& s);

// ---- Authored formations (the owner, 2026-11-22: "If their formation is animated to intentionally be a different type of
// formation, then we shouldn't treat those as movable objects ... with Kirrahe, when he's giving his speech and they're all kind of
// facing in formation, we would not want to change that at all in any capacity") ----------------------------------------------
// A group the scene arranges on purpose, recognised by rule from where people stand and face as the scene composed them: an
// audience (AuthoredSettings::members or more people each facing one person of the scene within faceDeg: Kirrahe's men before
// him, the crew before Anderson at the drop), a rank (as many standing together and facing the same way within faceDeg, with the
// owner or a speaker among them or before them: the councillors on their podium), or a group facing you (as many near the player, not the owner,
// facing the player: Tali's quarians). Squadmates never count (the stage and our gathering face them to the speaker), nor do the
// seated (they keep their seats and look at the speaker as the game's look-at lets them: the owner, 2026-11-22); the player and
// Shepard are not passed. A group facing you keeps its people (they never walk into the clusters); an audience or a rank keeps the
// whole scene as composed (worldAuthored = keep).
struct AuthoredPerson {
    Vec3 at;
    double yawDeg = 0.0;
    bool squad = false;
    bool focus = false;   // one the scene could face others toward: the owner, a speaker
    bool ofScene = true;  // a person of the conversation (else a bystander near it)
    bool seated = false;  // seated (its head low over its place): never part of a formation
    bool owner = false;   // the conversation's owner
};
struct AuthoredSettings {
    int members = 3;
    double faceDeg = 20.0;
    double focusUnits = 1200.0;  // an audience stands within this of its focus
    double rankUnits = 500.0;    // a rank's people stand within this of one another (chained)
    double facingYouUnits = 500.0;  // a group facing you stands within this of the player
};
struct AuthoredFormationResult {
    bool authored = false;
    char const* kind = "";      // "an audience", "a rank", "a group facing you"
    int focus = -1;             // an audience's focus (an index into the people)
    std::vector<int> members;   // who stands in it
    bool facingYou = false;     // a group facing you: its people keep their places, the rest of the scene forms as usual
};
// `player`: the player's drawn eyes (null: no group facing you is looked for).
AuthoredFormationResult AuthoredFormation(std::vector<AuthoredPerson> const& people, Vec3 const* player = nullptr,
    AuthoredSettings const& s = {});
// Whether the circle should re-gather around the player: `player` moved past regatherUnits from where it formed and has stood
// (moved under 10 units) for stillSeconds. Call once a tick with the tick's seconds.
struct RegatherState {
    Vec3 last;
    double stillFor = 0.0;
    bool have = false;
};
bool ShouldRegather(RegatherState& state, ConversationCircle const& circle, Vec3 const& player, double dt, CircleSettings const& s);
// The n-th walker's head start (0 for the first): they set off one after another.
double StaggerSeconds(int order, CircleSettings const& s);

// ---- Who speaks soon (the owner: someone "necessary via walk up" should "start walking much before their line, ideally a few
// seconds gap so it feels natural") ---------------------------------------------------------------------------------------------
// A conversation's graph: each entry (an NPC's line) with its speaker and listener (indices into the speaker list; -1 the
// owner, -2 the player) and the replies it leads to; each reply (the player's line) with the entries it leads to.
struct DialogGraph {
    struct Entry {
        int speaker = -1;
        int listener = -1;
        std::vector<int> replies;
    };
    std::vector<Entry> entries;
    std::vector<std::vector<int>> replyEntries;
};
struct Upcoming {
    int index = 0;       // the speaker list index (-1 the owner)
    int linesAway = 0;   // lines until it speaks or is spoken to (1: the next line)
};
// The people (not the player) who speak or are spoken to within `depth` lines after entry `entry`, on any branch, each with the
// nearest line; a reply counts as a line. Sorted by linesAway, then index.
std::vector<Upcoming> UpcomingPeople(DialogGraph const& graph, int entry, int depth);
// Whether the player speaks (a reply) or is spoken to within `depth` lines after `entry`.
bool PlayerSoon(DialogGraph const& graph, int entry, int depth);
// The lines still ahead per speaker index (DialogGraph::Entry::speaker; -1 the owner; never the player) within `depth` lines after
// `entry` on any branch (each line once; the current line counts): {index, lines}, most lines first (then the lower index).
std::vector<std::pair<int, int>> LinesAhead(DialogGraph const& graph, int entry, int depth);

// ---- The squad's relaxed formation (the owner: "the squad should have a relaxed formation", "squad should be gathered") ------
// At a conversation's start the squad gathers loosely beside and a little behind the player, facing the conversation: one to
// each side `sideUnits` out and `backUnits` back, a third further back on the right, each place and start time varied a
// little (`seed`), so nobody arrives in step or on a grid. The first of them sets off after about half a second.
struct FormationSpot {
    Vec3 at;
    double faceYawDeg = 0.0;
    double delaySeconds = 0.0;
};
std::vector<FormationSpot> SquadFormation(Vec3 const& player, Vec3 const& lookAt, int count, double sideUnits, double backUnits,
    std::uint32_t seed);
// Which spot each squadmate takes: the assignment with the least walking in all (each on its own side; nobody crosses behind
// the player to the other: Khalisah's interview, 2026-11-12, seen from above). `result[i]` is the spot of the one at `from[i]`.
// Up to 6 people by trying every order; beyond that in the order given. More spots than people (up to 7): the n of them with the
// least walking in all.
std::vector<int> AssignSpots(std::vector<Vec3> const& from, std::vector<FormationSpot> const& spots);
// The squad's step-up (the owner, 2026-12-03, Tali's re-introduction on ME2: an authored formation kept, the quarians' rank, "this
// wasn't a friendly encounter"; Jacob and Miranda left 161 and 146 degrees behind the player, Miranda speaking from there): where a
// scene's own arrangement is kept and nobody of ours moves its people, a squadmate standing more than `behindDeg` off the bearing
// from the player to the scene's focus (the owner) still walks to its side of the relaxed formation (SquadFormation). Squadmates
// are never part of an authored formation (AuthoredFormation), so the scene's composition stays as it is. `[Cinematics]
// worldSquadStepUp` (an option, off by default), `worldSquadStepUpDeg`.
double OffFocusDeg(Vec3 const& player, Vec3 const& focus, Vec3 const& at);
bool SquadStepsUp(Vec3 const& player, Vec3 const& focus, Vec3 const& at, double behindDeg);

// ---- Walking along (research/69 "Walking along", 2026-11-12; the owner: "ideally we would know that Shepard should be walking
// alongside some of the other characters. If we fall too behind the conversation should likely pause") ---------------------------
// A scripted walk (a matinee walking Shepard's hidden pawn while the view stays the player's) with someone walking beside him
// pauses while the player's eyes are more than `pauseUnits` from where it has Shepard, at the end of a line if one is playing,
// and goes on once they are back within `resumeUnits`, when nobody walks beside him any more, or after `maxPauseS` (then it does
// not pause again).
struct WalkAlongSettings {
    double pauseUnits = 300.0;
    double resumeUnits = 150.0;
    double maxPauseS = 120.0;  // 0: no limit
};
struct WalkAlongState {
    bool paused = false;
    bool waitingLine = false;  // behind, but a line is playing: the pause comes at its end
    bool gaveUp = false;       // a pause ran out: no more this walk
    double pausedS = 0.0;      // this pause so far
    double pausedTotalS = 0.0;
    int pauses = 0;
};
enum class WalkAlongStep { Nothing, Pause, Resume, WaitLine };
WalkAlongStep StepWalkAlong(WalkAlongState& state, double gapUnits, int companions, bool linePlaying, double dt,
    WalkAlongSettings const& settings);

// ---- A place the player can't walk to (2026-12-24; the owner's reports of 2026-12-20 and -22 on ME3's Earth) ---------------------
// The view of a held moment is the player's: it stays where they stand and they walk to Shepard. Two cases leave them no way to him,
// and the view then goes with him under a dip (the owner's rule on dips: "a place nobody can walk to").
//
// 1. The script put him on another level: the slide down the collapsed building left the view at the top, 31 m over him. Out of reach:
// more than `heightUnits` above or below the player and steeper than `slope` from there (stairs and ramps are walked). A slide or a
// fall is watched to its end: joined once his height has kept still for `restS`; at once where the hold begins (`opening`).
struct ReachLimits {
    double heightUnits = 200.0;
    double slope = 1.0;            // height over flat distance: 45 degrees
    double restUnitsPerS = 150.0;  // his height moves slower than this: at rest (a walk down a ramp is)
    double restS = 0.3;
};
struct ReachState {
    double restS = 0.0;
};
bool OutOfReach(double flatUnits, double heightUnits, ReachLimits const& limits = {});
// `heightMovedUnits`: his height's change since the last tick. True: the view joins him now (the state starts over).
bool StepReach(ReachState& state, double flatUnits, double heightUnits, double heightMovedUnits, bool opening, double dt,
    ReachLimits const& limits = {});
// 2. A walk that waits for them (StepWalkAlong's pause) while they push toward him and get no nearer (a ledge, a wall, a fence the
// walk's guard refuses): the wounded at the foot of that slope waited 102 s for a player 4 m away. Only pushes toward him count, and
// only while they bring him no nearer; a metre gained starts the count over. A player who stands or looks around is waited for.
struct BlockedWalkState {
    double blockedS = 0.0;
    double nearestUnits = -1.0;  // the nearest they came this pause (-1: no pause)
    double lastUnits = -1.0;
};
bool StepBlockedWalk(BlockedWalkState& state, bool paused, double gapUnits, bool pushedToward, double dt, double blockedS = 2.5);
// Whether the stick (x right, y forward, from the head's yaw) pushes toward `to` within 60 degrees.
bool PushesToward(double stickX, double stickY, double headYawDeg, Vec3 const& from, Vec3 const& to, double pushed = 0.3);

// ---- Flowing conversations (research/59 "Flowing conversations", 2026-11-09) ---------------------------------------------------
// A conversation's play from a start entry that can never reach a dialogue wheel (a scene watched: Garrus arguing with the
// Executor, Udina's arrival, the trigger lines on a walk up) is a chain. The game plays a start whose first entry is flagged
// ambient as its own barks (UBioConversation::StartConversation copies the start entry's bAmbient and skips the conversation
// mode, the camera and the stage; the first-person player keeps walking, within the interrupt range), so the mod flags the
// chain starts' entries before the level's script starts them. The entries per conversation come from the scan's
// `--flow-list` (chain starts' entries no conversation start reaches, left ordinary by the game; set pieces, transmissions and
// the game's own narration left out): empty for a conversation not in the table. `name` as IsSetPiece takes it.
std::span<int const> FlowEntries(std::string_view name);

// ---- Walking during a conversation (research/59 "Walking during conversations", 2026-11-09) ---------------------------------
// The owner: a conversation should feel like the game itself, where "I can somewhat move around", with "some sort of barrier
// to ensure that the conversation just doesn't get ejected". In the world mode the mod moves Shepard's pawn and the held view
// by the left stick while the wheel is down: this is the step. The stick (x right, y forward, -1..1; a dead zone of 0.15) moves
// `place` along the head's world yaw (`headYawDeg`, Unreal's: 0 along +X, 90 along +Y) at `speedUnitsPerS` for `dtS`, kept
// within `leashUnits` of `anchor` horizontally: a step that would leave the circle slides along it (`atLeash`), and a place
// already outside (the anchor moved) may only come nearer. The z is the caller's (the floor). `moved` is false for a stick in
// the dead zone or no time.
struct PlayerStep {
    Vec3 place;
    bool moved = false;
    bool atLeash = false;
};
PlayerStep StepPlayer(Vec3 const& place, Vec3 const& anchor, double leashUnits, double stickX, double stickY, double headYawDeg,
    double speedUnitsPerS, double dtS);

// The boundary reaches the conversation's people (the owner, 2026-12-02, Ashley's culmination: she stood at the door 6.9 m off,
// her walk to her mark refused by the game's AI, and the 4 m boundary stopped the player short of her): the leash, at least
// `leashUnits`, reaches within `nearUnits` of each of `people` from `anchor` (horizontally), at most `maxUnits`. No leash (0)
// stays none.
double LeashReaching(double leashUnits, Vec3 const& anchor, std::span<Vec3 const> people, double nearUnits, double maxUnits);

// ---- The romance ride (the owner, 2026-12-02) --------------------------------------------------------------------------------
// A special exception to the general rule that Shepard's authored animation never plays on the body the player sees (research/76),
// for the romance scenes only: from the line where the love interest acts on Shepard, and through the love scene's cutscenes
// (lying down too), the view rides Shepard's head: his body plays the game's animation, the player has no control of it, and the
// player's own head looks around on top. The view takes his head's place and the body's facing, never its tilt (the player's head
// supplies pitch and roll, so the horizon stays level). Experimental, off by default ([Cinematics] romanceRide).
// The romance conversations whose acted-on lines ride (ME1: Ashley's, Liara's and Kaidan's squad conversations on the Normandy;
// the sequels: none yet). `name` as ActedOnLineAt takes it (a trailing _dlg is ignored).
bool IsRomanceConversation(std::string_view name, int game);
// The love scenes' level cutscenes (ME1: every ANIMCUTSCENE_ROM_ matinee: the clearing, the lead-in, the finale, the morning
// after), by a SeqAct_Interp's full path.
bool IsRomanceMatinee(std::string_view path, int game);
// A pawn that plays Shepard in a romance cutscene in his stead (ME1's finales: Human_Male_Naked, Human_Female_Naked), by its tag.
bool IsRideStandIn(std::string_view tag, int game);
// The ride's eye: `aheadUnits` in front of the head bone along the body's facing (yaw, Unreal degrees) and `upUnits` above it.
Vec3 RideEye(Vec3 const& headBone, double yawDeg, double aheadUnits, double upUnits);
// A world offset turned into the frame of a yaw (and back): the player's eyes against the held place, kept across the ride.
Vec3 ToYawFrame(Vec3 const& world, double yawDeg);
Vec3 FromYawFrame(Vec3 const& local, double yawDeg);
// Where the held place goes so the drawn eyes, `eyesLocal` from it in the yaw's frame, land on `eye`.
Vec3 RideHold(Vec3 const& eye, Vec3 const& eyesLocal, double yawDeg);
// The ride's facing from the face (the head bone's forward axis, `face`, world): its yaw in degrees, or nothing when the face
// points more than `steepDeg` up or down (lying on his back: its level direction means nothing; keep the facing there was). The
// cutscenes leave the body's own rotation at 0 while the animation turns him (the owner's first ride, 2026-12-03: "the angle
// was always a little strange", facing 0 logged at 4 of 6 cuts).
std::optional<double> RideFaceYawDeg(Vec3 const& face, double steepDeg = 60.0);
// The ride's eye along the face itself: `aheadUnits` in front of the head bone along `face` (lying down too: the eye in front of
// his face, not inside his head), `upUnits` above. A zero `face` falls back to the head bone.
Vec3 RideEyeAlong(Vec3 const& headBone, Vec3 const& face, double aheadUnits, double upUnits);

// A walk-in nobody walks (research/69 "The guided walk-in", 2026-11-10): the opening left the player where he stood and
// wants him at Shepard's mark; a player who does not use the stick for `patienceS` is walked there at the walk's own pace,
// by the same step as the stick's (floor, walls, people, triggers). The stick takes the walk back at once and starts the
// wait again. Blocked for `blockedMaxS` in a row (a wall, a ledge, a trigger's edge), the guide gives up for this
// conversation: he hears it from where he is. patienceS < 0: never guided.
struct GuideState {
    double idleS = 0.0;
    double blockedS = 0.0;
    bool guiding = false;
    bool gaveUp = false;
};
enum class Guide : std::uint8_t { Wait, Walk, GaveUp };
// `wanted`: a mark is wanted and he is not there. `stickUsed`: the player's own stick is out of its dead zone.
// `progressed`: the last guided step moved him (ignored unless the last answer was Walk).
Guide StepGuide(GuideState& state, bool wanted, bool stickUsed, bool progressed, double dtS, double patienceS, double blockedMaxS = 2.0);

// Who turns, and how (research/69 "Who turns, and how"; the owner's headset notes, 2026-11-10: everyone pivoting on the spot
// toward each speaker looked unnatural, a twist should look like the body's own, and the composition should carry the scene).
// The game's own look-at chain turns a person's eyes, head, neck and chest toward whom they look at (HMM_PLR_lookAt_Def: 25,
// 50, 50 and 50 degrees, at 1, 0.55, 0.25 and 0.125 strength in a conversation), so the body keeps the facing the scene
// composed and re-faces only when its look-at target has been more than `comfortDeg` off its facing for `dwellS`; then it
// turns only until the target is `settleDeg` off: the body ends between the people it attends to, and the next change of
// speaker needs no turn.
struct AttentionLimits {
    double comfortDeg = 60.0;
    double settleDeg = 25.0;
    double dwellS = 1.0;
};
struct AttentionState {
    double outsideS = 0.0;
    bool turning = false;
};
struct AttentionStep {
    bool began = false;      // this step started a body turn
    bool turning = false;    // the body is turning, toward goalYawDeg
    double goalYawDeg = 0.0;
    double offDeg = 0.0;     // the target's bearing off the body's facing, signed
};
// `bearingDeg`: the yaw from the person to whom they look at; nullopt: nobody (the body stays, the state starts over).
AttentionStep StepAttention(AttentionState& state, double bodyYawDeg, std::optional<double> bearingDeg, double dtS, AttentionLimits const& limits = {});
// One tick of a body turn nothing animates (the fallback when the game's own turn is refused): at most rateDegPerS, slower
// near the goal, never under a fifth of the rate (so it ends). Returns the signed step toward diffDeg.
double TurnStepDeg(double diffDeg, double dtS, double rateDegPerS);
enum class TurnRule : std::uint8_t { Roles, Look, Always, Off };
// "roles" (the default since 2026-11-10 evening): the rule above, by each person's part in the line (below). "look": the
// rule above for whoever the game gives a look-at target, whatever their part. "always": the body turns toward the look-at
// target every tick (until 2026-11-10). "off": the game's own facings stand.
TurnRule ParseTurnRule(std::string_view text, TurnRule fallback);

// Who attends to whom, by their part in the line (research/69 "Who attends to whom"; the owner, 2026-11-10: "when Udina
// speaks there's no reason that Anderson would need to face him as much"). The game names each line's speaker and whom
// they speak to (BioConversation.m_pSpeaker, m_pListener); everyone else in the scene is a bystander. One rule for every
// scene, no data per scene:
//  - the speaker looks at whom they speak to, and the one spoken to at the speaker: an engaged pair, whose bodies may
//    re-face (StepAttention) when the other stays outside what the look-at chain covers;
//  - a bystander looks at the speaker only where a glance reaches (the speaker within `glanceDeg` of the body's facing, kept
//    until past `glanceKeepDeg`), a moment later than the pair, and its body never turns: it keeps the facing the scene
//    composed. Someone speaking behind or beside a bystander is heard, not looked at.
// A look-at target the game itself gives someone (an authored look-at track) stands in place of the part's.
enum class Role : std::uint8_t { Speaker, Addressed, Bystander };
char const* Name(Role role);
// Ids are opaque (pointers); 0 is nobody. Someone who is both (a line spoken to oneself) is the speaker.
Role RoleOf(std::uint64_t who, std::uint64_t speaker, std::uint64_t listener);
// Whom that part attends to: the speaker to the listener, everyone else to the speaker; 0: nobody (no speaker, or oneself).
std::uint64_t PartnerOf(std::uint64_t who, std::uint64_t speaker, std::uint64_t listener);
struct RoleLimits {
    double glanceDeg = 70.0;
    double glanceKeepDeg = 85.0;
    double pairDelayS = 0.15;       // the engaged pair turn their heads this long after the line began ...
    double bystanderDelayS = 0.45;  // ... a bystander this long, plus up to bystanderSpreadS by who they are (not in unison)
    double bystanderSpreadS = 0.6;
    // One of the pair whose body cannot turn for it looks at the other only within this of its body's facing: past it the
    // look-at chain cranks the head over the shoulder as far as it goes (the ceremony's first line: Udina toward a player
    // 8 m behind him).
    double pairReachDeg = 120.0;
};
struct RoleState {
    bool glancing = false;  // a bystander is looking at the speaker
};
struct RoleAttention {
    bool look = false;         // looks at its partner (the engaged pair: always, when there is one)
    bool bodyMayTurn = false;  // its body may re-face toward whom it looks at (never a bystander's)
    double delayS = 0.0;       // how long after the partner changed the look begins
};
// `partnerOffDeg`: the partner's bearing off the body's facing (signed or not); nullopt: no partner. `bodyCanTurn`: whether
// the body may turn for this partner at all (the game layer's: only for the player, only near); returned as bodyMayTurn
// for one of the pair.
RoleAttention AttendAs(RoleState& state, Role role, std::uint64_t who, std::optional<double> partnerOffDeg, bool bodyCanTurn = true,
    RoleLimits const& limits = {});
// How far the game's look-at chain leaves the head short of a target `offDeg` off the body's facing (read from the game's
// code, research/69 "How far a head turns"): each link, from the chest to the head, turns by its strength times what is
// left, what is left taken as at most the link's limit (`links`: strength and limit per link, chest first; the humanoid
// definition: 0.125/50, 0.25/50, 0.55/50), the eyes (25 degrees) taking the rest. Measured in the game at 77 to 79 degrees
// off the body: 21 to 36 short (the animation's own twist adds to it). Returns what is left for the eyes, in degrees.
// StrongerLink: a link's strength with `gain` of the rest added (the pair's heads reach further: 0.55 with 0.4 is 0.73).
struct LookLink {
    double strength = 0.0;
    double limitDeg = 0.0;
};
double HeadShortDeg(double offDeg, std::span<LookLink const> links);
double StrongerLink(double strength, double gain);

// Where a speaker's voice comes from (research/69 "The voices, placed"; the owner, 2026-11-10: "for the council we would
// expect it to sound a little like an intercom. But for other scenes it should be spatial"). The game plays most dialogue
// in the centre, wherever the speaker stands. Someone who speaks within `withinUnits` of the listener (kept until past
// `keepUnits`, so a step back mid-line changes nothing) is heard from where their head is; someone further away is left
// as the game mixes it: in the centre and at full level, a voice carried across a hall. The audio engine only pans a
// placed voice (measured: one 8.6 m away is as loud as the centred mix), so the loudness is ours: full within `nearUnits`,
// then `falloffDb` quieter for each doubling of the distance, at most `floorDb` quieter (half the law of the open air:
// a conversation stays a conversation).
struct VoiceLimits {
    double withinUnits = 800.0;
    double keepUnits = 1000.0;
    double nearUnits = 200.0;
    double falloffDb = 3.0;
    double floorDb = 6.0;
};
struct VoiceState {
    bool placed = false;
};
struct VoiceAt {
    bool placed = false;        // false: the game's own mix (the centre)
    Vec3 at;                    // where the voice is put: the speaker's head (placed only)
    double gain = 1.0;          // times the game's volume (placed only)
    double distanceUnits = 0.0; // the speaker's head from the listener
};
VoiceAt PlaceVoice(VoiceState& state, Vec3 const& listener, Vec3 const& head, VoiceLimits const& limits = {});

// The left stick steers the conversation wheel while it is up, and is still where it picked the reply as the wheel closes:
// it walks again only once it has been let go (the owner's headset session, 2026-11-10: Shepard lurched half a metre in the
// reply's direction after every pick). True: the stick may walk the player this tick.
struct StickLatch {
    bool held = false;
};
bool StickWalks(StickLatch& latch, bool wheelUp, double magnitude, double releasedBelow = 0.25);

// When the left stick walks the player in the sequels' scenes held in the world (research/97 section 5.6; the owner's answers of
// 2026-11-28). One rule: "When wheel is up we'll maintain not being able to walk" (the wheel-up walk they were offered is gone),
// and "Yes" to holding the walk where it is imperative. The stick walks only while the wheel is down, latched after a pick until let
// go (StickWalks; a stick still out through a cut the same), and never while he is seated, during the game's black screen or fade
// or our dip (and its grace), while what he stands on moves (a lift, a ride) or while a scene action has his hands. ME1's
// game/ConversationWorld keeps StickWalks and its seat (bringing this rule there is a later batch with its regression set).
struct WalkFacts {
    bool wheelUp = false;
    double magnitude = 0.0;  // the left stick's deflection, 0..1
    bool seated = false;     // a seat holds him (SeatHolds, PlayerSeated)
    bool black = false;      // the game's black screen or fade now or within its grace, or the mod's dip running
    bool riding = false;     // what he stands on moved this tick or just before (RideBase)
    bool action = false;     // a scene action owns his hands (vr::scene_action)
    bool cut = false;        // a cut moved the view this tick: a stick still out walks only once let go
};
enum class WalkHold : std::uint8_t { None, Wheel, Latched, Seat, Black, Ride, Action };
char const* Name(WalkHold hold);
struct WalkDecision {
    bool walks = false;
    WalkHold hold = WalkHold::None;  // why not (None when it walks, or the stick rests)
};
WalkDecision DecideWalk(StickLatch& latch, WalkFacts const& facts);

// The walk's circle in a scene that walks Shepard (a walk-and-talk: his track withheld at the source, where the scene wants him
// kept; the owner's "Yes", 2026-11-28): the circle's centre follows where the scene wants him while that place moves continuously
// (a walk: under `jumpUnits` between two asks), so the player can walk along; a jump (a place for a shot, a teleport) leaves the
// centre where it was. With no ask the centre stays where the conversation began. Returns the centre. A caller that moves the
// circle's start (a move under the black, a cut) starts a new CircleFollow.
struct CircleFollow {
    bool have = false;
    bool asked = false;  // `last` holds an ask
    Vec3 last;           // the scene's last ask
    Vec3 centre;
    double followedUnits = 0.0;
    unsigned jumps = 0;
};
Vec3 FollowSceneWalk(CircleFollow& state, Vec3 const& start, std::optional<Vec3> const& sceneWants, double jumpUnits = 150.0);

// What a script's black screen covered (research/69 "The second blink"): the people shown in the player's view before it
// and after it. Someone gone, moved at once or new in view wants the mod's dip in the black screen's place; nothing changed
// wants nothing (the Spectre ceremony's black screen covered a teleport the first-person view never makes: a blink in the
// middle of the player's own walk, for nothing).
struct Seen {
    std::uint64_t id = 0;
    Vec3 at;
};
struct Covered {
    int gone = 0;
    int moved = 0;
    int appeared = 0;
    int Total() const { return gone + moved + appeared; }
};
Covered CoveredChanges(std::span<Seen const> before, std::span<Seen const> after, double movedUnits = 150.0);
// How near the nearest of those changes is to `eye` (units; infinity: no change): someone gone or moved counts from where
// they stood, someone new from where they stand. A blink is worth it for a change near the player; people appearing at the
// far end of a hall are not (the owner, 2026-11-10: the blink on the Council's walkway, in the middle of his own walk,
// "wasn't that comfortable"; what it covered was the Council appearing 20 m ahead).
double NearestChange(std::span<Seen const> before, std::span<Seen const> after, Vec3 const& eye, double movedUnits = 150.0);

// The way Shepard went (research/69 "The script's Shepard, the player's view"): while the player's view walks to a pawn the
// script moved, the guided walk follows the places the pawn passed through (stairs, a walkway between railings) instead of
// the straight line to him, which a ledge or a railing blocks. Where to head for from `at`: the trail's point `aheadUnits`
// along it past the one nearest to `at`; nullopt once the trail's end is that near (then: the pawn himself).
std::optional<Vec3> TrailTarget(std::span<Vec3 const> trail, Vec3 const& at, double aheadUnits = 150.0);

// How a walk-in is walked (research/69 "The view walks", 2026-11-10). Body: Shepard is put back under the player and the
// two walk to the mark together (his body under the player; every step moves the pawn, so it ends and begins touches,
// which is why it stops at trigger edges, and why putting him back ended the council's hearing). View: Shepard stays
// where the stage has him, hidden, and only the player's view walks to him (no move of the pawn, so nothing of the
// level's is touched; no body under the player until he arrives). Auto: the view when a moment's walk was still on its
// way as the conversation began, or when the mark stands inside a trigger the player is outside of; the body otherwise.
enum class WalkInRule : std::uint8_t { Auto, Body, View };
enum class WalkInWay : std::uint8_t { Body, View };
struct WalkInFacts {
    bool midMoment = false;          // the conversation began while a moment's walk was on its way
    bool markBehindTrigger = false;  // the mark is inside a trigger that where the player stands is outside of
    bool putRefused = false;         // Shepard couldn't be put back where the player stood (SetLocation refused: Hackett's call
                                     // at the galaxy map, 2026-11-11): the view walks instead of a cut within one space
};
WalkInWay DecideWalkIn(WalkInFacts const& facts, WalkInRule rule);
WalkInRule ParseWalkInRule(std::string_view text, WalkInRule fallback);
char const* Name(WalkInWay way);

// People in the way (2026-11-09, after the first walk in the game went straight through Garrus: the pawn is moved with
// SetLocation, which collides with nothing). A step from `place` to `next` that would end within `clearUnits` of one of
// `people` (horizontally) is pushed out to that distance along the line from the person: the leash's slide turned inside out,
// so the player walks around them. A place already that close (someone walked up) may only step away. `held` says a person
// held the step; `moved` is false when nothing of the step is left. Several people: passes on the nearest, at most four; two
// people closer together than two clearances leave no way between them, and the step is held where it started.
struct ClearStep {
    Vec3 place;
    bool moved = false;
    bool held = false;
};
ClearStep KeepClear(Vec3 const& place, Vec3 const& next, std::span<Vec3 const> people, double clearUnits);

// ---- Scene rules: another conversation during a flowed scene (research/69 item 1, 2026-11-09) -----------------------------------
// The first rules of a scene's description that are data, not code in the game module (the owner: "we likely would codify this
// as a part of our new scene builder so we can try to avoid these one-off fixes"): the game module gathers the facts, this
// decides, and a per-scene table can later hand in a scene's own rule in place of the setting's.
//
// The game ends an ambient conversation for any conversation that wants to start, and refuses every newcomer while a
// conversation that is not ambient runs. A flowed scene was such a conversation, so:
//   Through  the newcomer ends the scene (the game's behaviour for barks; the scene's remaining lines are lost)
//   Refuse   the newcomer is refused, as the game refuses it during the conversation the scene was authored as (a bystander's
//            bark: nothing of value is lost)
//   Hold     refused now, and its start action fired again once the scene and what follows it are over: nothing is lost on
//            either side (in the game on 2026-11-09 a level banter let through cut the Garrus argument off after 0.5 s)
enum class NewcomerRule : std::uint8_t { Through, Refuse, Hold };
NewcomerRule ParseNewcomerRule(std::string_view text, NewcomerRule fallback);
char const* Name(NewcomerRule rule);
struct NewcomerFacts {
    bool sceneOurs = false;       // the current conversation is ambient because of our flags (the line it is on is one we flagged)
    bool same = false;            // the newcomer is the scene itself
    bool gameBark = false;        // the newcomer's every start is ambient by the game's own data
    bool hasStartAction = false;  // a level's start action started it: it can be fired again
};
// `scenes`: the rule for a newcomer that is another scene of the level (the setting's, or the scene's own). A bark is refused
// under Hold and Refuse alike; a newcomer no action started (code started it) can't be fired again, so Hold lets it through.
NewcomerRule DecideNewcomer(NewcomerFacts const& facts, NewcomerRule scenes);

// The opening of a conversation on a stage (research/69 "Authored scenes"; the owner, 2026-11-09: no cut unless the scene's
// composition is completely different). The game puts everyone on the stage's marks when the conversation starts. In first
// person that is a cut only when it has to be:
//   Stay    Shepard's mark is about where the player stands: nobody's view moves, nothing is cut
//   WalkIn  the mark is farther but in the same space (in sight, on a floor, within a walk): the player keeps his place
//           and walks there himself; the conversation goes on meanwhile and its wheel waits for him
//   Cut     another composition (out of sight or reach, no floor, no body, or the people he was looking at put elsewhere):
//           the player is put at the mark under a dip from black, as before
// `worldOpening = accept` (always Cut), `keep` (always Stay) or `auto` (this rule).
enum class OpeningRule : std::uint8_t { Accept, Keep, Auto };
enum class Opening : std::uint8_t { Stay, WalkIn, Cut };
OpeningRule ParseOpeningRule(std::string_view text, OpeningRule fallback);
char const* Name(OpeningRule rule);
char const* Name(Opening opening);
struct OpeningFacts {
    bool known = false;              // where the player stood before the stage moved Shepard is known
    double markUnits = 0.0;          // from there to Shepard's mark, on the ground
    double riseUnits = 0.0;          // and up or down
    bool sightToMark = false;        // a clear line from the player's eyes to Shepard's head at the mark
    bool floorAtMark = true;         // a floor under the mark
    bool shepardHidden = false;      // the pawn is hidden: no body in this scene
    double peopleMovedUnits = 0.0;   // the farthest the stage moved someone who was in the player's view
    // The game's own black screen or a matinee's fade covered the change (it turned black within the last 1.5 s): the owner,
    // 2026-11-13, "If we do a fade to black, I don't think it's unreasonable to teleport Shepard" (the council hearing's end,
    // Shepard moved 12.5 m to Anderson and Udina under its black screen, the player left on the podium to walk there).
    bool coveredByBlack = false;
    // The scene's people within reach of the mark (within 10 m, a storey up or down), -1 unknown: a place over no floor with
    // nobody there is where the scene parks Shepard out of its camera (ME3's elevator ride, proear_elevator_v, 2026-12-04: 51 m
    // down a shaft, 39 m from everyone): no place for the player, who stays (research/114 section 10.6).
    // People standing there count as a floor for a walk-in (they stand on something; the elevator's halls are a set no trace meets).
    int peopleNearMark = -1;
    // The walk guard would stop the player on the way to the mark (a trigger's edge the level's script listens to): a walk-in there
    // is never reached, so the player goes there under a dip as the stage put Shepard (Veetor's scene at Freedom's Progress, the
    // owner's report of 2026-12-10: "There's kind of like a line on the ground, so I can't enter into the building").
    bool wayGuarded = false;
};
struct OpeningLimits {
    double stayUnits = 150.0;        // a mark this near is "where he stands"
    double walkMaxUnits = 4000.0;    // a walk-in at most this far
    double riseMaxUnits = 600.0;     // and this much up or down (a stair, not another deck)
    double peopleMaxUnits = 300.0;   // people in view put farther than this: another composition
};
Opening DecideOpening(OpeningFacts const& facts, OpeningRule rule, OpeningLimits const& limits = {});

// Where the scene wants Shepard, at rest: the time it has stayed within `sameUnits` of where it last settled. A move track asks
// every tick even while it holds him at one point, so "a second without an ask" never comes while a track plays (the elevator's
// last 15 s: the track held him beside the people and the player stayed 64 m away, 2026-12-04); a walk moves the place on and
// starts the count again.
struct WantRest {
    bool have = false;
    Vec3 anchor{};
    std::uint64_t sinceMs = 0;
};
std::uint64_t StepWantRest(WantRest& rest, Vec3 const& want, std::uint64_t nowMs, double sameUnits = 25.0);

// A placement the game repeats: undone, it is back at the same place the next tick (a walk's last step snapping onto its
// goal: 0.33 m for Lieutenant Durand, undone 512 times in 22 s, 2026-11-10; a floor the engine settles a pawn onto). Asked
// for `ticks` ticks in a row at the same place (within sameUnits), no farther than maxUnits (small enough not to read as a
// teleport), it is the game's own move: Insists says true and the caller accepts it. Farther placements are never accepted
// this way (a stage mark is what keeping people in place is for). A tick without a placement starts the count again (Calm).
// Two ticks: a placement made once is undone once and stays undone; one that comes back is accepted at its second asking
// (with three, the two undone ones each reached a drawn frame: she flickered 0.35 m twice).
struct Insistence {
    Vec3 at;
    int count = 0;
};
struct InsistLimits {
    int ticks = 2;
    double sameUnits = 5.0;
    double maxUnits = 100.0;
};
bool Insists(Insistence& state, Vec3 const& wanted, double movedUnits, InsistLimits const& limits = {});

// The floor marker (the owner's yes, 2026-11-19; their wish of 2026-11-11, research/69 item 8): in first-person conversations
// and scripted walks only, a small quiet ring on the floor where the player's place matters, never in an ordinary conversation:
//   Waits      the scene goes on only once the player is somewhere (the script waits for him in a trigger or volume; a mark
//              inside a trigger; the lift behind worldBlackMoves)
//   BlackMove  a place the game would otherwise teleport the player to under its own black screen
//   WalkEnd    a scripted walk the player follows: where Shepard's walk ends
// (that order when more than one holds). It fades in when needed and out once the player stands in it (inUnits, about 0.3 m)
// or the need passes; it comes back when the player walks off it again (againUnits). No pause and no guided walk.
//   Vantage    a place to watch the scene from (VantageCandidates below): the opening would have cut the player to a mark he
//              can't see or reach, so he walks to a place in sight of the scene's people instead while it plays
enum class MarkerNeed : std::uint8_t { None, Waits, BlackMove, WalkEnd, Vantage };
char const* Name(MarkerNeed need);
struct MarkerFacts {
    bool scene = false;                 // a conversation shown in the world, or a moment, in first person
    std::optional<Vec3> waits;          // the place the scene waits for the player at
    std::optional<Vec3> blackMove;      // the place the game's black screen would take the player to
    std::optional<Vec3> walkEnd;        // where the script's walk the player follows ends
    std::optional<Vec3> vantage;        // the place chosen to watch the scene from (worldVantage)
    Vec3 player;                        // the player's feet (world units)
};
struct MarkerLimits {
    double inUnits = 30.0;              // standing in it
    double againUnits = 60.0;           // walked off it again
    double movedUnits = 50.0;           // a new place (the need moved): a new marker
    double fadeInS = 0.4;
    double fadeOutS = 0.5;
};
struct MarkerState {
    MarkerNeed need = MarkerNeed::None;
    Vec3 at;
    double alpha = 0.0;
    bool stoodIn = false;
};
struct Marker {
    MarkerNeed need = MarkerNeed::None;  // what it shows for (the one fading out after its need passed)
    Vec3 at;
    double alpha = 0.0;
    bool changed = false;                // a new need or place this step (log it)
};
Marker StepMarker(MarkerState& state, MarkerFacts const& facts, double dtS, MarkerLimits const& limits = {});
inline void Calm(Insistence& state) { state.count = 0; }

// The vantage (the night plan of 2026-12-04, research/119; the owner's choice "a marker, the scene plays as you walk"): where
// DecideOpening says Cut only because the mark is out of sight, too far or a deck away, while the scene is still the same space
// (no black screen covered it, Shepard is drawn, nobody in view was put elsewhere), the player is not put at the mark: a place to
// watch from is chosen near the scene's people, on a floor, in sight of them and in sight of the player, and the opening becomes a
// walk-in to it (the boundary and the floor marker there; the lines play while he walks). Seated, acted-on and remote scenes are
// never given one (their screen rules stand). No place passes: the Cut stands. `worldVantage` (off by default) turns it on.
struct VantageLimits {
    double nearUnits = 200.0;      // the closest ring round the scene's people
    double farUnits = 500.0;       // the farthest ring
    int rings = 3;                 // rings from near to far
    int bearings = 12;             // places on each ring
    double walkMaxUnits = 8000.0;  // the player walks at most this far to it (a straight line he can see)
    double riseMaxUnits = 150.0;   // and this much up or down from where he stands (the same floor, a step or a ramp)
    double behindDeg = 100.0;      // a place more than this off the owner's facing is behind him
    double behindPenaltyUnits = 400.0;  // ... and counts as this much farther away
};
struct VantageWant {
    Opening opening = Opening::Stay;   // DecideOpening's verdict
    OpeningFacts facts;                // what it was decided from
    bool held = false;                 // a seat, an acted-on line or a remote shot holds the scene: never a vantage
};
// A vantage only replaces a Cut that is about distance, sight or height: never another composition (unknown place, no body,
// people moved), never a black-screen move, never a held scene.
bool VantageWanted(VantageWant const& want, OpeningLimits const& opening = {});
// The places to try, best first: rings round the scene's centre (its people, else the mark), each place scored by its flat
// distance to the player plus twice its ring's radius (the near ring on his side first), plus a penalty for standing behind the
// owner (owner facing in degrees, when known).
std::vector<Vec3> VantageCandidates(Vec3 const& centre, Vec3 const& player, std::optional<double> ownerFacingDeg,
                                    VantageLimits const& limits = {});
// What the adapter found at one place (its traces).
struct VantageProbe {
    Vec3 at;                    // the place, its z the floor found there
    bool floor = false;         // a floor under it
    bool sightToPeople = false; // a clear line from eye height there to the scene's people (or the mark, with nobody)
    bool sightFromPlayer = false;  // a clear line from the player's eyes to it: a walk he can see
};
bool VantageValid(VantageProbe const& probe, Vec3 const& player, VantageLimits const& limits = {});

// The marker's Waits need (lane FPC5): a level trigger the script waits on for the player, found from where the scene wants
// Shepard. A trigger is armed when its touch event is enabled and one-shot with a touch left (an unlimited one is a door's or an
// ambient line's, never a scene's wait); the scene waits there when it is armed, contains where the scene wants Shepard (the stage's
// mark or a track's place, withheld), and neither his pawn (the script's Shepard went in himself) nor the player's feet stand in it.
struct WaitTrigger {
    bool enabled = false;        // the touch event's bEnabled
    int triggerCount = 0;        // ... how often it fired
    int maxTriggerCount = 0;     // ... at most (0: without end)
    bool wantedInside = false;
    bool shepardInside = false;
    bool playerInside = false;
};
bool Armed(WaitTrigger const& trigger);
// The first trigger the scene waits on (its index), or -1.
int WaitingTrigger(std::span<WaitTrigger const> triggers);

// The view goes on from the held facing (lane FPC4's finding on the sequels, ME1's conversation end since lane FPC5): as a held view
// lets go, the game's camera on foot takes the controller's yaw (and the pawn's), which a Cut opening facing the owner or the right
// stick's turns left behind; turned to the held yaw, the first frame on foot looks where the last held one did. The yaw (degrees,
// -180..180) to turn to when `nowYawDeg` differs from `heldYawDeg` by more than `toleranceDeg`, else nullopt.
std::optional<double> FacingOnFoot(double heldYawDeg, double nowYawDeg, double toleranceDeg = 0.5);

// ---- The eyes in a held scene (research/69 item 44; research/le2-conversations-in-world.md section 7) ------------------------
// The eyes at the player's own height over the floor under Shepard (the owner, 2026-11-17, at the council hearing's podium: "I'm
// still floating above where I should be"): the drawn eye centre (the host's view.centreZ: the held place, the framing and the
// head's own pose) is brought to `floorZ` (his cylinder's floor, Location.z - CollisionHeight) plus the player's live standing
// eye `eyeM` (the floor lock's STAGE eye): `openingRateMS` for the opening's first seconds (under its dip), `rateMS` after,
// nothing within `deadbandUnits`; nothing when `eyeM` isn't a standing eye (the fake headset's floor reads 0). The step in
// Unreal units, + up, to add to the held place's height.
struct EyeHeightFacts {
    double floorZ = 0.0;
    double eyeM = 0.0;
    double drawnZ = 0.0;
    double unitsPerMeter = 100.0;
    double dtS = 0.0;
    bool opening = false;
};
struct EyeHeightLimits {
    double openingRateMS = 1.0;
    double rateMS = 0.3;
    double deadbandUnits = 1.0;
    double minEyeM = 0.5;
    double maxEyeM = 2.6;
};
double EyeHeightStep(EyeHeightFacts const& facts, EyeHeightLimits const& limits = {});
// The live audit's eye-height rule on the three games (research/69 "The view that floated", 2026-11-13; item 50): independent of
// the floor lock, the drawn eyes over the floor traced under them (`eyesZ`, `floorZ`, Unreal units) against the player's own eyes
// (AuditEyeM: the headset's eyes over the real floor, else Shepard's standing eyes at the drawn body's size). Each sample adds
// `dtS` to `checkedS`, keeps the largest signed error (+ floating) and adds `dtS` to `offS` while `tripM` or more off; the rule
// trips once `offS` reaches `tripS`. nullopt (nothing counted) without an expected eye or units.
struct EyeHeightAudit {
    double checkedS = 0.0;
    double offS = 0.0;
    double offMaxM = 0.0;  // signed: + too high (floating), - too low (sunk)
};
struct EyeHeightVerdict {
    double offM = 0.0;
    bool trip = false;
};
std::optional<double> AuditEyeM(std::optional<double> headsetEyeM, std::optional<double> shepardEyeM, double bodyScale);
std::optional<EyeHeightVerdict> EyeHeightAuditStep(EyeHeightAudit& audit, double eyesZ, double floorZ, std::optional<double> expectedM,
    double unitsPerMeter, double dtS, double tripM = 0.3, double tripS = 1.0);
// The live audit's looks at the player, judged per look on the three games (research/110 section 13, 2026-12-03). A face sampled
// now and then measures where a turn happens to be, not whether it arrives: Miranda read 38 or 75 degrees off the eyes in Lazarus
// depending on which side of her Jacob stood, the look she was turning from. So each look meant for the player (its target his
// eyes or Shepard) is followed from the sample it begins to the one it ends: the angle it had to turn (`fromDeg`), when the face came
// within `onDeg` of the eyes and stayed `settleHoldS` (settled), the nearest it came, and how long it strayed past `offDeg` once
// settled. Its turn's time (`allowedS`) is `graceS` plus the turn from `onDeg` at `turnDegPerS`. Judged at its end (the open ones as
// if they ended now):
//  - settled: on the eyes, within its turn's time or from a start within `offDeg` (no turn to make: Tali at 22 degrees);
//  - slow: on the eyes after its turn's time, from a start past `offDeg` (a real turn, slowly);
//  - drifted: settled, then off the eyes `driftS` or more while the look still held (the face meant for the player pointing past);
//  - off: never settled, and past `offDeg` for `driftS` or more after its turn's time, or never within `offDeg` and less than
//    `minProgress` of its turn made in its time (it never turned toward the player: Wilson's 114 degrees held by his gun pose);
//  - near: within `offDeg` at some point, never settled (no finding, as the snapshots' 35 degrees had it);
//  - short: ended before its turn's time, or after it still turning (Jacob from 109 to 37 degrees in 2.7 s): not judged.
// Samples further apart than `gapS` (a cut's settle, a pause) end a look at the last one seen; a person missing from a sample ends
// theirs. One call per audit sample with everyone the audit looks at.
struct LookSample {
    std::uintptr_t who = 0;
    std::string name;
    bool meant = false;              // the look is meant for the player
    std::optional<double> offDeg;    // the face's angle off the eyes (nullopt: no head pose this sample)
};
struct LookAuditLimits {
    double onDeg = 20.0;             // scene_audit's looks_at: a face within 20 degrees looks at the player
    double offDeg = 35.0;            // the snapshots' FACE_OFF_DEG
    double settleHoldS = 0.2;
    double turnDegPerS = 45.0;
    double graceS = 0.5;
    double driftS = 1.0;             // a look never on the eyes, past offDeg this long after its turn's time: off
    // A face on the eyes that the person's own performance then turns away while the look holds: gaze aversion, part of how people
    // speak (a glance at a console, a turn in thought), drifted only when it stays away this long (the owner, 2026-12-04: "make sure
    // we don't go too wild with the ruleset"; the five such findings of 2026-12-03/04 lasted 1.1 to 4.5 s).
    double aversionS = 5.0;
    double minProgress = 0.5;
    double gapS = 0.5;
    std::size_t maxLooks = 64;
};
enum class LookVerdict : std::uint8_t { Short, Settled, Near, Slow, Off, Drifted };
char const* Name(LookVerdict verdict);
struct LookResult {
    std::string who;
    double startS = 0.0;
    double durationS = 0.0;
    double fromDeg = 0.0;            // the angle off the eyes at its first sample
    double allowedS = 0.0;           // graceS plus its turn at turnDegPerS
    double settleS = -1.0;           // from its start to the face settled on the eyes (-1: never)
    double nearestDeg = 180.0;
    double driftS = 0.0;             // the longest stretch past offDeg once settled
    double driftMaxDeg = 0.0;
    double awayS = 0.0;              // the longest stretch past offDeg after its turn's time, not settled
    bool open = false;               // still held at the last sample (judged as if it ended there)
    LookVerdict verdict = LookVerdict::Short;
};
struct LookAudit {
    struct Track {
        std::uintptr_t who = 0;
        LookResult look;
        double lastS = 0.0;
        double onSinceS = -1.0;
        double driftRunS = 0.0;
        double awayRunS = 0.0;
    };
    std::vector<Track> open;
    std::vector<LookResult> done;
    double lastS = -1.0;
    unsigned dropped = 0;            // looks past maxLooks, not kept
};
void LookAuditSample(LookAudit& audit, double atS, std::span<LookSample const> people, LookAuditLimits const& limits = {});
LookVerdict JudgeLook(LookResult const& look, LookAuditLimits const& limits = {});
// Every look so far in start order, the open ones judged as if they ended at the last sample.
std::vector<LookResult> LookAuditLooks(LookAudit const& audit, LookAuditLimits const& limits = {});
// The looks as JSON, the same on the three games (the stance records' and the summary's `looks`): {"judged", "settled", "near",
// "slow", "off", "drifted", "short", "dropped", "list": [{"who", "startS", "durationS", "fromDeg", "allowedS", "settleS", "nearestDeg",
// "driftS", "driftMaxDeg", "awayS", "open", "verdict"}]}.
std::string LookAuditJson(LookAudit const& audit, LookAuditLimits const& limits = {});
// Where the first-person eyes are drawn from Shepard's head bone (forward, right, up in the view's yaw; Unreal units), learned on
// foot from the game's own first-person camera (its POV: the renderer's lean comes after it) against his animated head bone,
// for a scene held at his mark when no view on foot is fresh (ME1's eyeFromHead, a constant measured the same way: forward 8.9,
// right 1.7, up 29.3). The sequels' skeletons and cameras differ (ME2 on foot: about 24 forward, 13 up; the ME3 slice's guess of
// 8 forward, 4 up put the eyes inside Shepard's shoulders, research/le2-conversations-in-world.md 6.6): a sample counts only with
// the head at the recenter point (the host's view offset under `stillUnits`: the body follower slides the body with a lean) and
// within the sanity box; it is smoothed (`gain` per sample, the first taken whole).
struct EyeFromHead {
    bool learned = false;
    Vec3 eye{};
    int samples = 0;
};
struct EyeFromHeadLimits {
    double stillUnits = 5.0;
    double maxForwardUnits = 60.0;
    double maxRightUnits = 30.0;
    double minUpUnits = -45.0;
    double maxUpUnits = 60.0;
    double gain = 0.05;
};
// True when the sample was taken.
bool NoteEyeFromHead(EyeFromHead& state, Vec3 const& sample, double leanUnits, EyeFromHeadLimits const& limits = {});
// The eyes from his head bone: the learned place, else `fallback` (each game's measure).
Vec3 EyeFromHeadOr(EyeFromHead const& state, Vec3 const& fallback);

// The eyes stand-in (ME1's worldLookEyes, research/69 "Heads that look past the player" and "Heads at the drawn eyes"): a
// look-at target at the player's drawn VR eyes takes Shepard's place so every look aimed at him lands on the player's actual
// eyes (X, Y and Z, even while walking or leaning 0.3-0.5 m from Shepard's animated head). When `onUnits <= 0` (the default
// since 2026-12-11), the stand-in stays active whenever worldLookEyes is on; with a positive threshold, `onUnits` switches it
// on and under `offUnits` switches it off again. `on` is the stand-in's state before this step; the result is its state after.
struct EyesStandInLimits {
    double onUnits = 0.0;
    double offUnits = 0.0;
};
bool EyesStandIn(bool on, double flatUnits, EyesStandInLimits const& limits = {});

// The view sits with him (ME1's StepSeat, research/69 item 43; the owner, 2026-11-16: "any of the types of sit down based
// interactions that happen across all three games"): his head as the scene animates it against his pawn's place. Standing (the
// head `standUnits` or more above it, not crouched) learns his standing height (smoothed by `standGain`) and his head's place;
// `sitDropUnits` under that (or under `sitUnits` without a standing sample) he sits: the held view follows his head from where it
// last stood, at `rateUnitsPerS`, outside `deadbandUnits`; `upAgainUnits` from standing again (or `standUnits` without a sample)
// he gets up and the view comes up with him. The step is added to the held place; while he sits the stick does not walk.
struct SeatLimits {
    double standUnits = 70.0;
    double sitUnits = 62.0;
    double sitDropUnits = 15.0;
    double upAgainUnits = 8.0;
    double standGain = 0.1;
    double rateUnitsPerS = 100.0;
    double deadbandUnits = 4.0;
};
struct SeatState {
    bool on = false;           // he sits
    bool following = false;    // the view follows his head (down, or up again until it is there)
    bool haveStand = false;
    double standUnits = 0.0;   // his head above his place, standing
    Vec3 headAtStand{};
    Vec3 ref{};                // where the view's follow has got to
    double followedUnits = 0.0;
};
struct SeatStep {
    bool sat = false;          // he sat down this step
    bool stood = false;        // he got up this step
    Vec3 move{};               // add to the held place
};
SeatStep StepSeat(SeatState& state, Vec3 const& head, double headAbovePlaceUnits, bool crouched, double dtS,
    SeatLimits const& limits = {});

// A seat is a place (research/76 Q2 (a), the owner's answer of 2026-11-21; section 11): StepSeat's view followed his authored
// sit-down, so the player's view rode Shepard's animation. Here the view moves once, under a dip, after the sit-down is over:
// his head as the scene animates it (the pose before the player's base) is watched as StepSeat watches it (standing learns his
// standing height; `sitDropUnits` under it, or under `sitUnits` without a standing sample, he sits down). While he sits down
// nothing moves; once his head has held still (`stillUnits` for `stillS`, or `maxWaitS` after the sit began) the step says
// SeatCut::Down: the view goes to his seated head by `scale` times his head's move since he last stood (the player's own size:
// the caller's eye height over his standing height above the floor), and the body takes its seated frame there (game/BodyBase).
// Getting up is the same back: his head `riseUnits` above where it sat begins it, back at standing height (`upAgainUnits` under
// it, `standUnits` without a sample) and still (or `maxWaitS` there) is SeatCut::Up by `scale` times his head's move since the
// seat. A sit-down he stands up from before it settles, or a rise he sits back from, moves nothing. A crouch is never a seat.
// `head` is his head relative to his pawn's place (head minus Location): a teleport under the game's black, a ride or a stage's
// placement between his standing and his seat moves the view by its own rule, never twice.
struct SeatPlaceLimits {
    double standUnits = 70.0;
    double sitUnits = 62.0;
    double sitDropUnits = 15.0;
    double upAgainUnits = 8.0;
    double standGain = 0.1;
    double riseUnits = 10.0;
    double stillUnits = 1.5;
    double stillS = 0.4;
    double maxWaitS = 2.5;
    // A head this far (flat) from his pawn's place is no pose of his: the mesh not yet moved after a teleport under the game's
    // black (ME3's knock-out drink read 66 m for a tick); a matinee may draw him a few metres off it (the booth, 2.6 m). Skipped.
    double maxFlatUnits = 400.0;
    // After a cut nothing new begins for this long (ME3's knock-out: the black move back to the bar read his head down and up
    // for half a second after the cut up).
    double cooldownS = 1.0;
};
enum class SeatPhase : std::uint8_t { Standing, SittingDown, Seated, GettingUp };
char const* Name(SeatPhase phase);
enum class SeatCut : std::uint8_t { None, Down, Up };
struct SeatPlaceState {
    SeatPhase phase = SeatPhase::Standing;
    bool haveStand = false;
    double standUnits = 0.0;   // his head above his place, standing (smoothed)
    Vec3 from{};               // his head where the view last went (the last standing tick, or the seat)
    double seatedUnits = 0.0;  // his head above his place when the view went down
    Vec3 stillAt{};            // the settle's reference
    double stillS = 0.0;
    double waitS = 0.0;        // since the sit-down or the rise began
    std::uint32_t seats = 0;   // Down cuts so far (each seat's frame is its own: game/BodyBase)
    double movedUnits = 0.0;   // the view's moves, in all
    double sinceCutS = 1e9;    // since the last cut
};
struct SeatPlaceStep {
    SeatCut cut = SeatCut::None;
    Vec3 move{};               // add to the held place at the cut (with a dip from black)
    bool began = false;        // a sit-down or a rise began this step
    bool undone = false;       // ... and was given up before its cut
};
SeatPlaceStep StepSeatPlace(SeatPlaceState& state, Vec3 const& head, double headAbovePlaceUnits, bool crouched, double dtS,
    double scale = 1.0, SeatPlaceLimits const& limits = {});
// The seat holds the scene (the stick doesn't walk, the eye height and the head drive stand down): any phase but Standing.
bool SeatHolds(SeatPlaceState const& state);
// The body sits (the seated frame under the player's upper body): from the Down cut until the Up cut.
bool SeatedBody(SeatPlaceState const& state);
// The seat is the scene's (the owner, 2026-12-01, of ME2's meeting with Jacob on Lazarus: Shepard crouched behind cover beside him
// while the player stood 8 m off, "I would expect to just see a fade to black transition so that we can be placed exactly where Jacob
// needs us to be placed for that type of a scene"). A seat holds the stick, so a seat taken at the player's place while the scene's
// place for Shepard is elsewhere leaves the player seated where nothing of the scene is, unable to walk there. When the seat's cut
// comes (SeatCut::Down) and the scene's place for him is farther than OpeningLimits::stayUnits from the player's place (flat), and
// not another deck (riseMaxUnits), the dip that takes the view into the seat also takes the player there. Within stayUnits he sits
// where he stands (research/76 section 6.2, the rule of 2026-11-21, kept for the near seat). Unknown or not finite: where he stands.
struct SeatPlaceFacts {
    bool known = false;        // the scene's place for Shepard is known (the stage's mark, or its later placement of him)
    double flatUnits = 0.0;    // from the player's place to it, on the ground
    double riseUnits = 0.0;    // and up or down
};
bool SeatAtScenePlace(SeatPlaceFacts const& facts, OpeningLimits const& limits = {});

// The screen to the world after a movie (the sequels; the owner's report 2026-11-29-204442, ME2's Lazarus shuttle: "when I'm in
// the actual shuttle it should go into first person"). A conversation the game opens with under 3 s on foot before it, or with a
// movie, a load or a GUI between, is left on the 3D screen by the load guard: holding one the game opened around a load stopped
// the load after it (the docking officer's, ME3, 2026-11-19 and -20). It goes into the world once that can't be so: only one the
// load guard alone left there (not the presence or acted-on rules), in the world the player last stood in on foot, once no
// streamed level is still loading or being shown and the world has been drawn without a break for `drawnS`, `sinceOpenS` into
// the conversation. Not finite: wait. Another world (a save's load, a level change, a new game: ME3's opening on Earth, the
// owner's play 2026-12-03) is never handed over with `otherWorlds` off; with it on (worldAfterLoad = 2, 2026-12-04), once the
// world is known and drawn `otherWorldDrawnS` (the opening is a Cut to his place under the host's dip, as a load's own fade).
struct AfterLoadFacts {
    bool guardOnly = false;   // on the 3D screen by the load guard alone
    bool sameWorld = false;   // the world of the last stretch on foot
    bool worldKnown = false;  // the world now is read (WorldInfo)
    bool streaming = false;   // a streamed level wanted loaded and not loaded, or wanted shown and not shown
    double drawnS = 0.0;      // the world drawn without a break this long (game/WorldDrawn)
    double sinceOpenS = 0.0;  // the conversation's age
};
struct AfterLoadLimits {
    double drawnS = 2.0;
    double sinceOpenS = 2.0;
    bool otherWorlds = false;       // hand over in another world than the last one on foot too
    double otherWorldDrawnS = 3.0;  // and then after the world drawn this long
};
enum class AfterLoad { Never, Wait, Hand };
AfterLoad DecideAfterLoad(AfterLoadFacts const& facts, AfterLoadLimits const& limits = {});
char const* Name(AfterLoad verdict);
// The view's scale for a seat's move: the player's standing eye (metres) over his standing head above the floor (units, his
// place's `headAbovePlace` plus the cylinder's half height), in units of the drawn world; 1 when either is unknown; 0.7..1.4.
double SeatScale(double eyeM, double unitsPerMeter, double standAboveFloorUnits);

// The player's head drives Shepard (the owner's "Your head drives him", 2026-11-20; research/le2-conversations-in-world.md
// section 13, research/69 item 45): in a held scene (a moment, or a conversation shown in the world) with the view with him
// (his pawn under the view), not seated (the seat keeps StepSeat) and not under a dip, his body is driven by the player's head
// as on foot (`drive`: arm IK keeps the view's frame whatever his animated head does, the torso's bend widens to
// ik::kHeadDriveBendDegrees; the view never moves for it). Where the body can't reach (the slide's bodyMoveMaxM, the spine's
// bend, the legs' room) and his drawn head stays more than `hideAboveM` (flat) from the drawn eyes for `dwellS`, his body is
// hidden for the player (`hidden`); shown again once the head is within `showBelowM` for `dwellS`. Out of the scene, apart
// from him or seated, a hide of this rule is let go at once; under a dip nothing changes. An unknown distance (NaN) holds.
struct HeadDriveFacts {
    bool scene = false;
    bool withHim = false;
    bool seated = false;
    bool dip = false;
    double headFromEyesM = std::numeric_limits<double>::quiet_NaN();
    double dtS = 0.0;
};
struct HeadDriveLimits {
    double hideAboveM = 0.6;
    double showBelowM = 0.4;
    double dwellS = 0.25;
};
struct HeadDriveState {
    bool hidden = false;
    double overS = 0.0;
    double underS = 0.0;
};
enum class HeadDriveChange : std::uint8_t { None, Hid, Shown };
struct HeadDriveStep {
    bool drive = false;
    bool hidden = false;
    HeadDriveChange change = HeadDriveChange::None;
};
HeadDriveStep StepHeadDrive(HeadDriveState& state, HeadDriveFacts const& facts, HeadDriveLimits const& limits = {});
char const* Name(HeadDriveChange change);

// How far Shepard's legs stand by leg IK under the player in a held scene (1), against the legs the animation plays (0)
// (research/69 "The legs under the player", ME1's worldLegs = stand; research/76 Phase 1 item 2, the owner's rule of 2026-11-20:
// Shepard's authored animation never plays on the body the player is). Only in a held scene (`viewAway`: the view held away from
// his pawn, or a conversation shown in the world: BodyAwayState::on; `withHim`: the view with him, the player's head driving him,
// BodyAwayState::headDrives: ME1's moments once the view rejoined him had kept the matinee's legs), never seated (the seat keeps its legs) nor while the player
// walks (the stick's walk, a guided walk: the walk's legs); by the held view's speed over the floor otherwise (ME1's TrackViewSpeed:
// 1 under 15 units a second, 0 over 60, linear between). StepLegsStand eases it, a quarter of a second from one to the other.
struct LegsStandFacts {
    bool viewAway = false;
    bool withHim = false;
    bool seated = false;
    bool walking = false;
    double viewSpeedUps = 0.0;  // smoothed; NaN or 0 when unknown (standing)
};
double LegsStandWanted(LegsStandFacts const& facts);
double StepLegsStand(double current, double wanted, double dtS);

// The starts held for later (an opaque id each: the start action). HoldStart: false if it was held already (its count grows)
// or eight are held. ReleaseStart: the oldest one to fire now, when nothing that would refuse it is playing (`free`); those
// held longer than maxAgeMs are dropped first (into `expired`).
struct HeldStart {
    std::uint64_t id = 0;
    std::uint64_t heldMs = 0;
    int times = 1;
};
bool HoldStart(std::vector<HeldStart>& held, std::uint64_t id, std::uint64_t nowMs);
std::optional<std::uint64_t> ReleaseStart(std::vector<HeldStart>& held, bool free, std::uint64_t nowMs, std::uint64_t maxAgeMs,
    std::vector<std::uint64_t>* expired = nullptr);

// ---- Shepard's authored body apart from the player in a moment (research/76's rule; research/85 section 2) --------------------
// An imported cutscene plays Shepard's mesh where its animation puts him, metres from the player in first person (the comm room's
// transmission). Hidden while his drawn head stands more than hideM (flat) from the player's drawn eyes for hideAfterS, shown
// again once back within showM for showAfterS. Returns true when `state.hidden` changed.
struct AwayBody {
    bool hidden = false;
    double s = 0.0;   // how long the state has wanted to change
};
struct AwayBodySettings {
    double hideM = 1.0;
    double showM = 0.6;
    double hideAfterS = 0.2;
    double showAfterS = 0.5;
};
bool StepAwayBody(AwayBody& state, double apartM, double dt, AwayBodySettings const& settings = {});

} // namespace mevr::vr::conversation_world
