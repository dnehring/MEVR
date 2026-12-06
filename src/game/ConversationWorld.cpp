// SPDX-License-Identifier: MIT
// LE1 conversations in the world, first person: the game's side (game/ConversationWorld.hpp, research/59).
#include "game/ConversationWorld.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/ik/BodyScale.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/SeatedBody.hpp"
#include "core/ik/Inertial.hpp"
#include "core/vr/Comfort.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/SceneContinuity.hpp"
#include "core/vr/SceneIntent.hpp"
#include "core/vr/StageOnce.hpp"
#include "core/vr/WalkIn.hpp"
#include "engine/BonePose.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ScenePose.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/ConversationHooks.hpp"
#include "engine/NameLookup.hpp"
#include "engine/VoicePlace.hpp"
#include "game/ActedOn.hpp"
#include "game/ArmIk.hpp"
#include "game/AuthoredMoment.hpp"
#include "game/BodyScale.hpp"
#include "game/CallTrace.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Skeleton.hpp"
#include "engine/XrToUnreal.hpp"
#include "game/ConsoleRequest.hpp"
#include "game/ConversationWalk.hpp"
#include "game/GalaxyDump.hpp"
#include "game/HandCalibration.hpp"
#include "game/HandContact.hpp"
#include "game/Player.hpp"
#include "game/SceneAction.hpp"
#include "game/SceneLighting.hpp"
#include "game/SceneWaits.hpp"
#include "game/SequelConversationWorld.hpp"
#include "game/SquadWeapons.hpp"
#include "game/Thespian.hpp"
#include "game/ViewAnchor.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace mevr::game::conversation_world {

namespace {

namespace cw = vr::conversation_world;

constexpr std::uint8_t kModeConversation = 5;
constexpr double kUnitsPerMeter = 100.0;  // research/30: life-size at 100 units per metre
constexpr double kRadToDeg = 57.29577951308232;
constexpr double kRotToDeg = 360.0 / 65536.0;

// The live conversation (SFXGame.BioWorldInfo.m_oCurrentConversation) and what it holds.
ue3::FieldRef gActorWorldInfo{"Engine.Actor", "WorldInfo"};
ue3::FieldRef gWorldStreamingLevels{"Engine.WorldInfo", "StreamingLevels"};  // (cw::ShownEarlyFor's level)
ue3::FieldRef gStreamingPackage{"Engine.LevelStreaming", "PackageName"};
ue3::FieldRef gStreamingLoaded{"Engine.LevelStreaming", "LoadedLevel"};
ue3::FieldRef gStreamingShouldShow{"Engine.LevelStreaming", "bShouldBeVisible"};
ue3::FieldRef gStreamingVisible{"Engine.LevelStreaming", "bIsVisible"};
ue3::FieldRef gActorTagName{"Engine.Actor", "Tag"};
ue3::FieldRef gCurrentConversation{"SFXGame.BioWorldInfo", "m_oCurrentConversation"};
ue3::FieldRef gSpeaker{"SFXGame.BioConversation", "m_pSpeaker"};
ue3::FieldRef gListener{"SFXGame.BioConversation", "m_pListener"};
ue3::FieldRef gOwner{"SFXGame.BioConversation", "m_pConversationOwner"};
ue3::FieldRef gConvPlayer{"SFXGame.BioConversation", "m_pConversationPlayer"};
ue3::FieldRef gStage{"SFXGame.BioConversation", "m_stage"};
ue3::FieldRef gSpeakerList{"SFXGame.BioConversation", "m_SpeakerList"};
ue3::FieldRef gSpeakerActor{gSpeakerList, "aSpeaker"};
// Who says each line to whom (item 7, the seats for the pairs): -2 the player, -1 the owner, 0.. m_SpeakerList; a reply's
// speaker is the player, its listener -3 when it is whoever spoke before (left out).
ue3::FieldRef gPairEntries{"SFXGame.BioConversation", "m_EntryList"};
ue3::FieldRef gPairEntrySpeaker{gPairEntries, "nSpeakerIndex"};
ue3::FieldRef gPairEntryListener{gPairEntries, "nListenerIndex"};
ue3::FieldRef gPairReplies{"SFXGame.BioConversation", "m_ReplyList"};
ue3::FieldRef gPairReplyListener{gPairReplies, "nListenerIndex"};
// The dialogue's graph (the look ahead: who speaks within the next lines, research/69 item 28).
ue3::FieldRef gEntryReplies{gPairEntries, "ReplyListNew"};
ue3::FieldRef gEntryReplyIndex{gEntryReplies, "nIndex"};
ue3::FieldRef gReplyEntries{gPairReplies, "EntryList"};
ue3::FieldRef gLookAtList{"SFXGame.BioConversation", "m_LookAtList"};
ue3::FieldRef gLookActor{gLookAtList, "pActor"};
ue3::FieldRef gLookTarget{gLookAtList, "pLookAtTarget"};
ue3::FieldRef gSavedPositions{"SFXGame.BioConversation", "m_aFSPrevPositions"};
ue3::FieldRef gSavedActor{gSavedPositions, "pActor"};
ue3::FieldRef gSavedPos{gSavedPositions, "vPos"};
ue3::FieldRef gSubtitle{"SFXGame.BioConversation", "m_sCurrentSubTitle"};
ue3::FieldRef gCurrentEntry{"SFXGame.BioConversation", "m_nCurrentEntry"};
ue3::FieldRef gUseFixedCameras{"SFXGame.BioConversation", "bUseFixedCameras"};
// The dialogue wheel: the conversation movie's handler on the GUI manager's panels (as game/WorldUi reads them).
ue3::FieldRef gCachedManager{"Engine.PlayerController", "m_oCachedScaleFormManager"};
ue3::FieldRef gPanels{"Engine.BioSFManager", "m_lstPanels"};
ue3::FieldRef gPanelHandler{"Engine.BioSFPanel", "m_DefaultHandler"};
ue3::ClassRef gConvHandlerClass{"SFXGame.BioSFHandler_Conversation"};
ue3::FieldRef gDisplayingWheel{"SFXGame.BioSFHandler_Conversation", "m_bDisplayingWheel"};
ue3::FieldRef gSlotsUsed{"SFXGame.BioSFHandler_Conversation", "m_bSlotsUsed"};  // byte[6]: which wheel locations hold a reply
ue3::FunctionRef gUpdateCamera{"Engine.Camera.UpdateCamera"};
ue3::FunctionRef gFastTrace{"Engine.Actor.FastTrace"};
ue3::FunctionRef gPrimitiveSetHidden{"Engine.PrimitiveComponent.SetHidden"};  // the audit's broken runs only (mevr convo hide)
ue3::FunctionRef gSelectEntry{"SFXGame.BioSFHandler_Conversation.SelectConversationEntry"};  // mevr convo pick (tests)
ue3::FunctionRef gSkipConversation{"SFXGame.BioSFHandler_Conversation.SkipConversation"};     // mevr convo skip (tests)
// Keeping people where they stand (research/59 "Keeping people in place"): the game's placements are native (no script call or
// event moves them, call trace 2026-11-06), so a jump is undone after it, in the camera update of the same tick, before the draw.
ue3::FunctionRef gSetLocation{"Engine.Actor.SetLocation"};
// The survey's `mevr convo end` (research/59 "The survey"): the conversation's own end, for one that loops past its time.
// `mevr convo end`: the world's own early end (the conversation handler's when a reply can't be queued), never the
// conversation's EndConversation alone (research/69 item 37, "The forced end").
ue3::FunctionRef gEndCurrentConversation{"SFXGame.BioWorldInfo.EndCurrentConversation"};
ue3::FunctionRef gSetRotation{"Engine.Actor.SetRotation"};
ue3::FunctionRef gRequestTurn{"SFXGame.BioPawn.RequestTurnInPlace"};  // the game's own turn on the spot, with its animation
// Whom a pawn looks at, as the game has it (the look-at chain's own target), and the game's function that gives it one
// (research/69 "Who attends to whom").
ue3::FieldRef gPawnLookData{"SFXGame.BioPawn", "m_oLookAtData"};
ue3::FieldRef gLookDataTarget{"SFXGame.BioLookAt", "m_oTarget"};
ue3::FieldRef gLookDataRank{"SFXGame.BioLookAt", "m_nRank"};
ue3::FunctionRef gSetLookAt{"SFXGame.BioPawn.SetLookAtTarget"};
// How far each link of the look-at chain turns: a controller per link, each pointing at its bone's definition in the
// appearance's shared look-at definition (research/69 "How far a head turns").
ue3::FieldRef gLookControllers{"SFXGame.BioLookAt", "m_Controllers"};
ue3::FieldRef gLookDefinition{"SFXGame.BioLookAt", "m_Definition"};
ue3::FieldRef gControllerDefinition{"SFXGame.BioPawnLookAtController", "mc_pDefinition"};
// Where a look-at controller aims, in the world (SkelControlLookAt.TargetLocation; the stances from above: does a head aim at
// the player or at Shepard's body left on his mark).
ue3::FieldRef gLookTargetLocation{"Engine.SkelControlLookAt", "TargetLocation"};
ue3::FieldRef gBoneDefinitions{"SFXGame.BioLookAtDefinition", "BoneDefinitions"};
ue3::FieldRef gLinkStrength{gBoneDefinitions, "m_fConversationStrength"};
// The facing a pawn's own physics turns it to (Actor.DesiredRotation, by BioPawn.SetDesiredRotation): a rotation set without
// it is turned back by the pawn's physics within the tick (the ceremony's Anderson, 2026-11-10: every step of an eased turn).
ue3::FunctionRef gSetDesiredRotation{"SFXGame.BioPawn.SetDesiredRotation"};
ue3::ClassRef gTurnPawnClass{"SFXGame.BioPawn"};
ue3::FunctionRef gTrace{"Engine.Actor.Trace"};  // the floor under an arc seat (Part B)
// The squad's formation, held quietly (research/69 "The squad's formation, held", 2026-11-12): each squadmate's hold place and
// the HOLD formation written into the squad's own member data (BioBaseSquad.Members), where SetMemberHoldPosition and
// SetSquadFollowFormation leave them, without the calls: the formation's call runs BioSquadPlayer.OnSetSquadFollowFormation, which
// makes the squadmate answer the order out loud (research/54's trace). The henchman's follow logic then walks to the hold place
// instead of after Shepard's pawn (which a view walk-in leaves hidden at his mark: Tali walked off after it, 2026-11-12).
ue3::FieldRef gSquadBehavior{"SFXGame.BioPawn", "m_oBehavior"};
ue3::FieldRef gBehaviorSquad{"SFXGame.BioEpicPawnBehavior", "Squad"};
ue3::FieldRef gSquadMembers{"SFXGame.BioBaseSquad", "Members"};
ue3::FieldRef gSquadMemberPawn{gSquadMembers, "SquadMember"};
ue3::FieldRef gSquadMemberHold{gSquadMembers, "vHoldPosition"};
ue3::FieldRef gSquadMemberFormation{gSquadMembers, "eFormation"};
constexpr std::uint8_t kFormationHold = 2;  // BioBaseSquad.EFollowFormation: BIO_FOLLOWFORMATION_HOLD
ue3::FieldRef gWalkController{"Engine.Pawn", "Controller"};
ue3::FieldRef gWalkVelocity{"Engine.Actor", "Velocity"};
// The engine's own walking (worldWalk = 3): the pawn's acceleration toward the mark at walking pace, its physics doing the
// rest (research/69 "Walking to marks": the conversation mode forbids AI movement, bAllowAIMovement).
ue3::FieldRef gWalkAcceleration{"Engine.Actor", "Acceleration"};
ue3::FieldRef gWalkPhysics{"Engine.Actor", "Physics"};
ue3::FieldRef gWalkAccelRate{"Engine.Pawn", "AccelRate"};
ue3::FieldRef gActorBase{"Engine.Actor", "Base"};          // what Shepard stands on: a lift carries the held view (RideBase)
ue3::FieldRef gPawnCrouched{"Engine.Pawn", "bIsCrouched"};  // a crouch is not a seat (PlayerSeated)
ue3::FieldRef gWalkIsWalking{"Engine.Pawn", "bIsWalking"};
ue3::ClassRef gWalkPawnClass{"Engine.Pawn"};
ue3::ClassRef gWalkAiClass{"SFXGame.BioAiController"};
ue3::FunctionRef gPushMove{"SFXGame.BioAiController.PushMoveToPoint"};
// Terminate only the movement action we pushed, never clear the actor's other AI actions.
ue3::ClassRef gMoveDataClass{"SFXGame.BioSeqData_MoveToPoint"};
ue3::FieldRef gMoveTerminate{"SFXGame.BioSeqData_MoveToPoint", "Terminate"};
// The AI's own walk in a conversation (research/69 "Walking to marks", 2026-11-11). The game's move is refused unless the pawn's
// AI is enabled (PushMoveToPoint's native asks BioAiController.CanUseStack: the behaviour's m_nALLEnabled and m_nStackEnabled
// counters above 0; the levels start some people with their AI off, C-Sec's Wrex and officers among them), and a pushed move is
// cancelled every tick while the game mode forbids AI movement (ShouldCancelMove asks DoesGameModeAllowMovement, false in the
// conversation mode; the game's own BioAI_Ambient answers true). For a walker only: its counters raised to 1 for the walk and
// lowered by as much after it, its controller's question answered true while it walks.
ue3::FieldRef gBioComponent{"Engine.Actor", "oBioComponent"};
ue3::ClassRef gEpicBehaviorClass{"SFXGame.BioEpicPawnBehavior"};
ue3::FieldRef gAiAllEnabled{"SFXGame.BioEpicPawnBehavior", "m_nALLEnabled"};
ue3::FieldRef gAiStackEnabled{"SFXGame.BioEpicPawnBehavior", "m_nStackEnabled"};
ue3::FunctionRef gAllowMovement{"SFXGame.BioAiController.DoesGameModeAllowMovement"};
ue3::FunctionRef gAllowMovementHenchman{"SFXGame.BioAI_Henchman.DoesGameModeAllowMovement"};
// ... and the conversation pauses its people's controllers (BioAiController.PauseController: the pawn's desired speed forced to
// 0), while the move state never raises it (normally AdjustGroundSpeed does, once the pawn accelerates): the walker's own
// BioPawn.SetDesiredSpeed(1) while it walks, 0 again after it (as the move state's Cleanup).
ue3::FunctionRef gSetDesiredSpeed{"SFXGame.BioPawn.SetDesiredSpeed"};
// ... and the body's animation: a conversation's gesture track puts each actor it animates in the gesture mode
// (BioPawn.m_bInGestures, set natively when its gesture starts, 0xC904A0), and the animation tree's top action node then plays
// the gestures instead of the posture branch, where locomotion lives (BioAnimNodeBlendByAction's update, 0xBFD3C0: child 10
// "Gestures" over child 0 "Posture"). A walker leaves the gesture mode for its walk; the next gesture the scene gives it
// puts it back (the track's own start, as it does after any gesture mode ended).
ue3::FieldRef gInGestures{"SFXGame.BioPawn", "m_bInGestures"};
bool gAllowAnswerable = false;                  // the answer handler is registered (TryStartup, before the CallFunction hook)
std::vector<ue3::Object*> gWalkingControllers;  // controllers walking one of ours: the game mode's movement ban doesn't cancel it
int gAllowAnswers = 0;                           // times the question was answered for a walker (logged at each walk's end)
int gAiStalled = 0;                              // AI walks the game's AI couldn't make (unavailable, or no move in 2 s): they stayed
int gAiFellBack = 0;                             // ... taken over by the engine's walking (research/110): they walked
int gUnseenTaken = 0;                            // ... neither made it: put on the mark once out of the player's sight
constexpr double kAiArriveUnits = 25.0;          // an AI walk arrives within the move's own tolerance (20) and a little
constexpr double kAiStallS = 2.0;                // ... and slides the rest when it hasn't moved 8 units in this long (a path
                                                 // around a bed paused 1 s in the wake-up scene, 2026-11-11)

// Walking and the level's triggers (research/69 item 5): Actor.SetLocation is UWorld::FarMoveActor, which begins and ends touches
// like any move, so a step may not change which triggers Shepard's cylinder overlaps.
ue3::ClassRef gTriggerClass{"Engine.Trigger"};
ue3::ClassRef gTriggerVolumeClass{"Engine.TriggerVolume"};
ue3::FieldRef gCollisionComponent{"Engine.Actor", "CollisionComponent"};
ue3::FunctionRef gPointCheck{"Engine.Actor.PointCheckComponent"};
ue3::FieldRef gPawnCylinder{"Engine.Pawn", "CylinderComponent"};
ue3::FieldRef gCylinderRadius{"Engine.CylinderComponent", "CollisionRadius"};
ue3::FieldRef gCylinderHeight{"Engine.CylinderComponent", "CollisionHeight"};
// Shepard not in the scene (research/69 item 3).
ue3::FieldRef gActorHidden{"Engine.Actor", "bHidden"};
ue3::FieldRef gWorldOfActor{"Engine.Actor", "WorldInfo"};
ue3::FieldRef gWorldPawns{"Engine.WorldInfo", "PawnList"};
ue3::FieldRef gNextPawnOf{"Engine.Pawn", "NextPawn"};
ue3::FunctionRef gSetHidden{"Engine.Actor.SetHidden"};
// The body's visibility, logged (research/69 "The plan for the blocker", phase A): every flag that stops a pawn being drawn.
ue3::FieldRef gHiddenRequests{"SFXGame.BioPawn", "m_nHiddenRequestCount"};
ue3::FieldRef gCompHiddenGame{"Engine.PrimitiveComponent", "HiddenGame"};
ue3::FieldRef gCompOwnerNoSee{"Engine.PrimitiveComponent", "bOwnerNoSee"};
ue3::FieldRef gCompOnlyOwnerSee{"Engine.PrimitiveComponent", "bOnlyOwnerSee"};
ue3::FieldRef gCompIgnoreOwnerHidden{"Engine.PrimitiveComponent", "bIgnoreOwnerHidden"};
ue3::FieldRef gCompIgnoreMembership{"Engine.PrimitiveComponent", "bIgnoreHiddenActorsMembership"};
ue3::FieldRef gCompLastRender{"Engine.PrimitiveComponent", "LastRenderTime"};
ue3::FieldRef gCompBounds{"Engine.PrimitiveComponent", "Bounds"};
ue3::FieldRef gCompBoundsOrigin{gCompBounds, "Origin"};
ue3::FieldRef gCompBoundsExtent{gCompBounds, "BoxExtent"};
ue3::FieldRef gActorLastRender{"Engine.Actor", "LastRenderTime"};
ue3::FieldRef gWorldSeconds{"Engine.WorldInfo", "TimeSeconds"};
ue3::FieldRef gHiddenActors{"Engine.PlayerController", "HiddenActors"};
// The near plane a conversation's camera carries (research/69 "The first shot").
ue3::FieldRef gBodyLocalPlayer{"Engine.PlayerController", "Player"};
ue3::FieldRef gBodyNearClip{"Engine.LocalPlayer", "NearClipPlane"};
ue3::FieldRef gCameraEnableFading{"Engine.Camera", "bEnableFading"};    // a matinee's fade track sets these (research/69 item 38)
ue3::FieldRef gCameraFadeAmount{"Engine.Camera", "FadeAmount"};
ue3::FieldRef gCameraViewTarget{"Engine.Camera", "ViewTarget"};          // what the game's camera looks from (the player's, or a
ue3::FieldRef gCameraViewTargetActor{gCameraViewTarget, "Target"};       // matinee's camera actor in game mode 0: Chellik's bump)
ue3::ClassRef gConvCameraClass{"SFXGame.BioCameraBehaviorConversation"};
ue3::FieldRef gConvCameraNear{"SFXGame.BioCameraBehaviorConversation", "m_fNearPlane"};
ue3::FieldRef gConvCameraFov{"SFXGame.BioCameraBehaviorConversation", "CAMERA_FOV"};

// ---- Settings ([Cinematics] in LE1MEVR.ini, read every second) -----------------------------------------------------------------
// The scenes where someone acts on Shepard (the acted-on table, cw::OthersActOnPlayer / MatineeActsOnPlayer; research/76 section 10):
// this session's counts, and a cutscene declined for the screen until its cinematic mode ends.
unsigned gActedOnConversations = 0;
unsigned gActedOnMoments = 0;
unsigned gMomentsWatched = 0;  // cutscenes with no track for Shepard held in first person (worldWatch)
bool gActedOnDeclined = false;
// A remote shot (research/69 item 46): a cutscene filmed somewhere the player is not stays on the 3D screen until it ends.
bool gRemoteDeclined = false;
std::optional<bool> gWatchOverride;   // `mevr convo watch on|off|auto` over [Cinematics] worldWatch
std::optional<bool> gRemoteOverride;  // `mevr convo remote screen|follow|auto` over [Cinematics] worldRemoteShots
unsigned gRemoteMoments = 0;

struct Settings {
    cw::Mode mode = cw::Mode::Screen;  // the shipped default (research/52); world is opt-in
    bool follow = true;                // the player's place follows Shepard's head bone when it jumps (worldFollow)
    float subtitleHeightDeg = 4.0f;  // two rows of the line: 3 read small at 2 m (2026-11-06)
    float subtitleBelowM = 0.22f;
    float subtitleTowardM = 0.15f;
    int wheelHand = 2;                 // 0 left, 1 right, 2 in front (the default since the owner's QA, 2026-11-06: at the hand it
                                       // was out of sight with the arm down)
    float wheelWidthM = 0.40f;
    float wheelDistanceM = 0.12f;
    bool stay = true;                  // keep people where they stand: undo the conversation's jumps onto its marks (worldStay)
    bool staySource = true;            // ... and withhold the placements in the game's own placement function (worldStaySource)
    float absentM = 15.0f;             // Shepard this far from the conversation's owner and out of its sight: a cutscene (worldAbsentM, 0 off)
    bool moveTriggers = true;          // the walk never changes which triggers Shepard touches (worldMoveTriggers)
    int autoScreen = 2;                // a scene found at run time to be no place for the player (worldAutoScreen): 0 off, 1 logged
                                       // only, 2 (on, the default since 2026-11-11, research/69 item 10) the presence rules move it to
                                       // the 3D screen and the far shots are logged, 3 (all) both move it
                                       // the 3D screen (worldAutoScreen = off | log | on; research/69 item 3)
    int walk = 1;                     // 0 off, 1 the game's AI (default since 2026-11-11), 2 slide, 3 the engine's walking physics
    float walkSettleS = 2.5f;
    float walkMinM = 0.5f;
    float walkSpeedMS = 1.4f;
    float turnDegPerS = 60.0f;         // a body turn of ours: at most this fast (worldTurnDegPerS; 120 until 2026-11-10)
    // Who turns (research/69 "Who turns, and how"; worldTurn = look | always | off): look: the game's look-at chain does the
    // looking and the body re-faces only past what it covers (cw::StepAttention); always: every body toward its look-at
    // target every tick (until 2026-11-10); off: the game's own facings stand.
    cw::TurnRule turnRule = cw::TurnRule::Roles;
    // Who attends to whom by their part in the line (worldTurn = roles; cw::AttendAs): a bystander looks at the speaker only
    // within worldGlanceDeg of its body's facing (kept to worldGlanceKeepDeg); worldLookRank is the rank our look-at targets
    // are given to the game with.
    float glanceDeg = 70.0f;
    float glanceKeepDeg = 85.0f;
    // (Rank: the game's own look-ats, authored tracks among them, are given at 99999 and a lower rank is refused while
    // one holds; its look at the player in passing is rank 1 or 2. Ours sits between.)
    int lookRank = 100;
    bool lookEyes = true;              // worldLookEyes: heads that would turn to Shepard's body, left on a mark away from the
                                       // player, turn to the player's eyes (research/69 "Heads that look past the player")
    // A scripted walk with someone beside Shepard waits for a player who falls behind (worldWalkAlong; research/69 "Walking
    // along", the owner 2026-11-12): paused past worldWalkAlongPauseM, on again within worldWalkAlongResumeM, at most
    // worldWalkAlongMaxS a pause (0: no limit).
    bool walkAlong = true;
    cw::WalkAlongSettings walkAlongSettings;
    // A scene the script shows only under its black screen, shown as the walk to it begins (worldShowEarly; research/69 item 36,
    // cw::ShownEarlyFor's table: the council during the walk with Anderson).
    bool showEarly = true;
    // The speaker's and the spoken-to's heads reach further than the game's glance: each link of their look-at chain gets
    // this share of what its strength leaves (worldLookReach; 0: the game's strengths for everyone). 0 by default since
    // 2026-11-11 (the owner: authored head movements, "nods for the council", and gestures "must be retained"; a stronger
    // chain pulls the head toward its target over the animation's own nods).
    float lookReach = 0.0f;
    bool turnLog = false;              // worldTurnLog = 1: each looking or turning person's yaw twice a second
    bool walkGestures = true;          // worldWalkGestures = 0: a walker keeps the conversation's gesture mode (no walk cycle)
    bool stances = false;              // worldStances = 1: the scene from above written after its opening, each walk and at
                                       // its end (`mevr convo stance`; research/69 "Stances from above")
    bool walkLog = false;              // worldWalkLog = 1: 1 s into an AI walk, the walker's and its controller's properties
                                       // to %LOCALAPPDATA%\MEVR\walk-probe (research/69 "Walking to marks")
    // Where the voices come from (worldVoices = spatial | game; research/69 "The voices, placed"; cw::PlaceVoice): a speaker
    // within worldVoiceWithinM of the player (kept to worldVoiceKeepM) is heard from where their head is; one further away
    // is left to the game's centred mix (the Council across its chamber: an intercom). The audio engine only pans, so the
    // loudness is ours: full within worldVoiceNearM, worldVoiceFalloffDb quieter per doubling of the distance, at most
    // worldVoiceFloorDb; worldVoiceGain: times that.
    bool voices = true;
    float voiceWithinM = 8.0f;
    float voiceKeepM = 10.0f;
    float voiceNearM = 2.0f;
    float voiceFalloffDb = 3.0f;
    float voiceFloorDb = 6.0f;
    float voiceGain = 1.0f;
    // (60 and 25 until 2026-11-10 evening: the chain's own reach is about 84 degrees, the head taking all but the eyes' 25,
    // and people who stand side by side talk with their heads turned.)
    float turnComfortDeg = 80.0f;      // the look-at chain's business up to here (worldTurnComfortDeg)
    float turnSettleDeg = 40.0f;       // a body turn ends with the target this far off (worldTurnSettleDeg)
    // By their part (worldTurn = roles) a body re-faces only for the player (the one person the scene could not compose),
    // while he stands within worldTurnWithinM, and goes back to the facing the scene composed worldTurnHomeS after the
    // last line that engaged it with him (negative: it stays turned).
    float turnWithinM = 4.0f;
    float turnHomeS = 3.0f;
    float turnDwellS = 1.0f;           // ... and begins after the target was outside for this long (worldTurnDwellS)
    // How a body re-faces (worldTurnWay = desired | game | slide): desired: the pawn's own desired rotation, which its physics
    // turns it to at its own rate; game: BioPawn.RequestTurnInPlace; slide: an eased turn of ours. The first two fall back to
    // the eased turn where nothing comes of them.
    int turnWay = 2;                   // 0 desired, 1 game, 2 slide (the default: the other two turned nobody, 2026-11-10)
    double remoteShotM = 30.0;          // the game's camera farther than this from Shepard and the player: a remote shot (item 46)
    bool remoteScreen = true;           // a remote shot on the 3D screen, the player's place kept (worldRemoteShots = screen | follow;
                                        // screen by default since the owner's yes, 2026-11-22)
    bool setPiecesOnScreen = true;     // the scan's set pieces on the 3D screen, not in the world (worldSetPieces = screen | world)
    // The game's own camera at the player's place too, not only the main view (worldCamera). Off since 2026-11-10 (research/69
    // "The first shot"): the main view's build already feeds culling, streaming and the listener; what this was built for
    // (2026-11-06: assets missing in far shots) was the director's near plane, and with it on Umbra's eye-matrix lever culled
    // the player's own body.
    bool camera = false;
    bool openingAccept = true;         // the stage's opening placements are accepted, the player put at Shepard's mark (worldOpening = accept|keep)
    // worldOpening = auto | accept | keep (research/69): a cut only for another composition. The default since the sampled pass
    // of 2026-11-10 (120 scenes: 30 stay, 29 walk in, 11 cut; with accept every staged opening dipped from black).
    cw::OpeningRule opening = cw::OpeningRule::Auto;
    // Everyone of the conversation (and the squad) brought into the player's view at the opening (worldArrange). Off by default
    // since 2026-11-11: people stay where they stand until they engage, then join the conversational circle (worldCircle).
    bool arrange = false;
    // The conversational circle (worldCircle; research/69 "The conversational circle", the owner's design, 2026-11-11): a person
    // joins when it first speaks or is spoken to and walks into a circle with the player; silent ones stay; it re-gathers
    // around the player. Not in the staged scenes (cw::IsStagedScene, worldStaged), whose authored places matter.
    bool circle = true;
    cw::CircleSettings circleSettings;
    std::string staged;                // worldStaged: more staged scenes, conversation keys, comma separated
    int lookahead = 4;                 // lines read ahead for who speaks soon: they set off early (worldCircleLookahead)
    bool authoredKeep = true;          // worldAuthored = keep (log: named only): an authored formation keeps its places
    // The squad gathers in a relaxed formation beside and a little behind the player at a conversation's start (worldSquadGather;
    // the owner, 2026-11-11: "the squad should have a relaxed formation", "squad should be gathered"). Off by default until it
    // arrives reliably: on the fake headset (2026-11-12, Khalisah from the owner's John00_96) the AI walk took Garrus 2.8 m of
    // 6.9 and Tali 1.6 m the wrong way, toward Shepard's pawn left at his mark by a walk-in by the view (henchmen follow the
    // pawn). Next: the squad's own HOLD formation at each place (game/SquadOrders' way), released at the end (research/69 item 28).
    bool squadGather = true;
    float squadGatherSideM = 1.7f;
    float squadGatherBackM = 0.5f;
    // The step-up (the owner, 2026-12-03; cw::SquadStepsUp): an authored formation kept, a squadmate standing past squadStepUpDeg
    // off the owner's bearing still walks to its side beside the player; the scene's own people stay (worldSquadStepUp, an option).
    bool squadStepUp = false;
    float squadStepUpDeg = 120.0f;
    bool stickTurns = true;            // the right stick turns the player in a conversation, as [Comfort] turn says (worldStickTurns)
    bool faceMiddle = true;            // ... the seated facing the group's middle, not the player (worldFaceMiddle; item 7)
    bool squadBeside = true;           // ... the squad seated beside the player rather than on the arc (worldSquadBeside)
    double squadSideM = 1.0;           // ... that far to each side (worldSquadSideM)
    double squadBackM = 0.3;           // ... and that far behind the player's place (worldSquadBackM)
    double seatWalkMaxM = 8.0;         // an opening without a cut: people out of view within this walk into seats (worldSeatWalkMaxM)
    double walkLongM = 1.5;            // a mark at least this far is walked whatever its direction (worldWalkLongM)
    double walkStepDeg = 60.0;         // ... a nearer one only within this of the person's facing (worldWalkStepDeg)
    float arcM = 2.5f;                 // the seats' distance from the player (worldArcM)
    float viewDeg = 60.0f;             // half the view's angle a person must be within (worldViewDeg)
    bool move = true;                  // the left stick walks Shepard during the conversation while the wheel is down (worldMove)
    // worldMoments = walk | carry | log: a level-script matinee that walks Shepard is held in first person (research/69
    // "Authored scenes"). walk is the default since 2026-11-10: the track's place for him is known even while its move is
    // withheld, so he always ends where the script has him (walked, or carried after the wait). log only measures.
    bool moments = true;
    bool momentCarry = false;          // ... carry: the track moves him and the view goes with him; walk: its move is withheld,
                                       // he walks it himself
    // view (the default since 2026-11-10, later): the script's Shepard is the script's: the track moves his pawn, hidden,
    // through every trigger and onto every mark as authored, and only the player's view is the player's: it stays where he
    // stands, walks by the stick (guided after worldWalkInS) and joins the pawn where it comes to rest. With the move
    // withheld (walk) the ceremony never began for a player who had not walked far enough: the track carries Shepard
    // through the trigger that streams the council's chunk in, and the event that starts the ceremony is fired once.
    bool momentView = true;
    // A cutscene with no track for Shepard, watched where the player stands (worldWatch = 1, cw::WatchCutscene; off by default
    // until the owner's yes, 2026-12-04): held in first person instead of the 3D screen.
    bool watch = false;
    // While the view is away from Shepard's pawn (a scripted walk, a walk-in by the view) his body is drawn where the player
    // stands, not hidden (worldBody = player | hidden): the body follower slides his bones there (BodyAway). The owner,
    // 2026-11-10: no body for a whole walk "will be very immersion breaking".
    bool bodyWithPlayer = true;
    // The on-foot near plane kept while the world view is held (worldNearPlane = 1; 0: the director's, which clips what is near).
    bool nearPlane = true;
    // The script's black screen during a held moment becomes a dip from black only when what it covered is within this
    // far of the player (worldDipWithinM, metres; negative: any change in view, the rule until 2026-11-10). People shown at
    // the far end of a hall appear without a blink.
    float dipWithinM = 8.0f;
    // While the view is away from the pawn the legs stand under the player by leg IK when the view rests, and keep the
    // script's walk animation while it moves (worldLegs = stand; walk: the animation always). The owner, 2026-11-10: "modify
    // the legs to see if we can just use the VRIK".
    bool legsStand = true;
    // `convo: body:` once a second in a scene, every two on foot: the pawn's and his mesh's hidden flags, when they were last
    // rendered and where they are against the view (worldBodyLog = 1; `mevr convo body log on`). A diagnostic: off by default.
    bool bodyLog = false;
    float momentPatienceS = 12.0f;     // walk: how long the script waits for him where it wants him before he is carried there
    float momentCarryMS = 3.0f;        // the speed he is carried at to where the script wants him (worldMomentCarryMS)
    // How far from where the conversation began the walk may go (worldMoveLeashM; until 2026-11-11 3 m around the owner). The
    // owner: "I think we should need a max boundary to make sure we can't just wander off."
    float moveLeashM = 4.0f;
    // The romance ride (cw::IsRomanceConversation, the owner, 2026-12-02: "this experience would only be for the romance scenes"):
    // from a romance conversation's acted-on line and through the love scene's cutscenes the view rides Shepard's head and his body
    // plays the game's animation, instead of the 3D screen. Experimental, off by default ([Cinematics] romanceRide;
    // `mevr convo ride on|off|file`).
    bool romanceRide = false;
    // The walk's speed at full deflection (worldMoveSpeedMS): 1.4 until 2026-11-11, then 0.9 (the owner asked for slower walking
    // in a conversation, "to persuade the user to not move"), 1.4 again since 2026-11-12 (the owner: "we can increase the speed
    // for the dialogue": at 0.9 a player at full stick fell behind the scripted walks' 1.2-1.34 m/s and they waited for him).
    float moveSpeedMS = 1.4f;
    // A walk-in nobody walks: guided to Shepard's mark after this long without the stick (worldWalkInS; 0 at once, -1 never;
    // cw::StepGuide). Never by default since 2026-11-11 (the owner: being walked by the game is "a terrible experience").
    float walkInS = -1.0f;
    cw::WalkInRule walkInWay = cw::WalkInRule::Auto;  // worldWalkInWay = auto | body | view: who walks a walk-in (cw::DecideWalkIn)
    float moveClearM = 0.7f;           // how close the walk may come to a person of the conversation or the squad (worldMoveClearM)
    // The game's fade to black moves the player (worldBlackMoves; the owner, 2026-11-16: "we'll default to fade to black always
    // moving us"): where a script's black screen or a matinee's fade covers a move of Shepard, the player goes with him under a
    // dip, in every conversation in the world and every moment, whatever the distance; a walk to the mark left the player outside
    // an elevator the script had put Shepard in, and the mission could not go on. Exceptions: the curated walks
    // (cw::IsCuratedWalk, worldCuratedWalks: the walk with Anderson to the Council). 0: the rules before (a staged scene's black
    // screen walked to unless the one the player talks to moved; a moment's move within the same space walked to).
    bool blackMoves = true;
    std::string curated;               // worldCuratedWalks: more curated walks, matinee paths or conversation keys, comma separated
    float subtitleCrop[4] = {};
    float wheelCrop[4] = {};
};
Settings gSettings;
std::optional<bool> gStancesOverride;  // `mevr convo stances on|off` over worldStances
std::uint64_t gSettingsMs = 0;
std::string gSettingsText;
std::optional<cw::Mode> gModeOverride;  // `mevr convo world on|off|screen|vr` (tests); not saved

// The continuity layer's keys and the walking rule's (game/ConversationContinuityLe1.inc, game/ConversationWalkLe1.inc: lane
// ME1CONT), read with the rest of [Cinematics].
void ReadContinuity(ini::File const& file);
void ReadWalkRule(ini::File const& file);

void ReadCrop(ini::File const& file, char const* key, float (&out)[4]) {
    std::fill(std::begin(out), std::end(out), 0.0f);
    if (auto const text = ini::Get(file, "Cinematics", key)) {
        std::istringstream words(*text);
        std::string word;
        for (int i = 0; i < 4 && words >> word; ++i) {
            if (auto const n = ini::Number(word)) {
                out[i] = static_cast<float>(std::clamp(*n, 0.0, 1.0));
            }
        }
    }
}

void RefreshSettings() {
    std::uint64_t const now = GetTickCount64();
    if (gSettingsMs != 0 && now - gSettingsMs < 1000) {
        return;
    }
    gSettingsMs = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    Settings s;
    if (auto const text = ini::Get(loaded.file, "Cinematics", "conversations")) {
        s.mode = cw::ParseMode(text->c_str(), cw::Mode::Screen);
    }
    auto number = [&](char const* key, float fallback, float lo, float hi) {
        auto const v = ini::GetNumber(loaded.file, "Cinematics", key);
        return v ? static_cast<float>(std::clamp(*v, static_cast<double>(lo), static_cast<double>(hi))) : fallback;
    };
    s.follow = number("worldFollow", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.subtitleHeightDeg = number("subtitleHeightDeg", s.subtitleHeightDeg, 0.5f, 20.0f);
    s.subtitleBelowM = number("subtitleBelowM", s.subtitleBelowM, 0.0f, 1.0f);
    s.subtitleTowardM = number("subtitleTowardM", s.subtitleTowardM, 0.0f, 1.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "wheelHand")) {
        std::string const w = ini::Lower(ini::Trim(*text));
        s.wheelHand = w == "right" || w == "1" ? 1 : w == "left" || w == "0" ? 0 : 2;
    }
    s.wheelWidthM = number("wheelWidthM", s.wheelWidthM, 0.15f, 1.5f);
    s.wheelDistanceM = number("wheelDistanceM", s.wheelDistanceM, 0.05f, 0.8f);
    s.stay = number("worldStay", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.walk = static_cast<int>(number("worldWalk", 1.0f, 0.0f, 3.0f));
    s.walkSettleS = number("worldWalkSettleS", s.walkSettleS, 0.0f, 60.0f);
    s.walkMinM = number("worldWalkMinM", s.walkMinM, 0.0f, 6.0f);
    s.walkSpeedMS = number("worldWalkSpeedMS", s.walkSpeedMS, 0.1f, 3.0f);
    s.turnDegPerS = number("worldTurnDegPerS", s.turnDegPerS, 10.0f, 1000.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldTurn")) {
        s.turnRule = cw::ParseTurnRule(*text, cw::TurnRule::Roles);
    }
    s.turnLog = number("worldTurnLog", 0.0f, 0.0f, 1.0f) != 0.0f;
    s.walkLog = number("worldWalkLog", 0.0f, 0.0f, 1.0f) != 0.0f;
    s.stances = number("worldStances", 0.0f, 0.0f, 1.0f) != 0.0f;
    s.walkGestures = number("worldWalkGestures", 1.0f, 0.0f, 1.0f) != 0.0f;
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldVoices")) {
        std::string const v = ini::Lower(ini::Trim(*text));
        s.voices = !(v == "game" || v == "off" || v == "0" || v == "centre" || v == "center");
    }
    s.voiceWithinM = number("worldVoiceWithinM", s.voiceWithinM, 0.0f, 1000.0f);
    s.voiceKeepM = number("worldVoiceKeepM", s.voiceKeepM, 0.0f, 1000.0f);
    s.voiceNearM = number("worldVoiceNearM", s.voiceNearM, 0.1f, 100.0f);
    s.voiceFalloffDb = number("worldVoiceFalloffDb", s.voiceFalloffDb, 0.0f, 12.0f);
    s.voiceFloorDb = number("worldVoiceFloorDb", s.voiceFloorDb, 0.0f, 40.0f);
    s.voiceGain = number("worldVoiceGain", s.voiceGain, 0.0f, 4.0f);
    s.turnWithinM = number("worldTurnWithinM", s.turnWithinM, 0.0f, 100.0f);
    s.turnHomeS = number("worldTurnHomeS", s.turnHomeS, -1.0f, 600.0f);
    s.glanceDeg = number("worldGlanceDeg", s.glanceDeg, 0.0f, 180.0f);
    s.glanceKeepDeg = number("worldGlanceKeepDeg", s.glanceKeepDeg, 0.0f, 180.0f);
    s.lookRank = static_cast<int>(number("worldLookRank", static_cast<float>(s.lookRank), 0.0f, 99999.0f));
    s.lookEyes = number("worldLookEyes", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.walkAlong = number("worldWalkAlong", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.showEarly = number("worldShowEarly", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.walkAlongSettings.pauseUnits = number("worldWalkAlongPauseM", 3.0f, 0.5f, 30.0f) * kUnitsPerMeter;
    s.walkAlongSettings.resumeUnits = std::min(number("worldWalkAlongResumeM", 1.5f, 0.2f, 30.0f) * kUnitsPerMeter, s.walkAlongSettings.pauseUnits);
    s.walkAlongSettings.maxPauseS = number("worldWalkAlongMaxS", 120.0f, 0.0f, 3600.0f);
    s.lookReach = number("worldLookReach", s.lookReach, 0.0f, 1.0f);
    s.turnComfortDeg = number("worldTurnComfortDeg", s.turnComfortDeg, 5.0f, 180.0f);
    s.turnSettleDeg = number("worldTurnSettleDeg", s.turnSettleDeg, 0.0f, 90.0f);
    s.turnDwellS = number("worldTurnDwellS", s.turnDwellS, 0.0f, 30.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldTurnWay")) {
        std::string const way = ini::Lower(ini::Trim(*text));
        s.turnWay = way == "desired" ? 0 : way == "game" ? 1 : 2;
    }
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldSetPieces")) {
        s.setPiecesOnScreen = ini::Lower(ini::Trim(*text)) != "world";
    }
    s.camera = number("worldCamera", 0.0f, 0.0f, 1.0f) != 0.0f;
    s.nearPlane = number("worldNearPlane", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.dipWithinM = number("worldDipWithinM", 8.0f, -1.0f, 1000.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldLegs")) {
        s.legsStand = ini::Lower(ini::Trim(*text)) != "walk";
    }
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldOpening")) {
        s.opening = cw::ParseOpeningRule(*text, cw::OpeningRule::Auto);
        s.openingAccept = s.opening != cw::OpeningRule::Keep;  // accept and auto let the stage's first placements stand, then decide
    }
    s.arrange = number("worldArrange", 0.0f, 0.0f, 1.0f) != 0.0f;
    s.circle = number("worldCircle", 1.0f, 0.0f, 1.0f) != 0.0f;
    constexpr double kUnits = 100.0;  // units per metre
    s.circleSettings.gapUnits = number("worldCircleGapM", 1.1f, 0.5f, 3.0f) * kUnits;
    s.circleSettings.ownerNearUnits = number("worldCircleNearM", 2.5f, 0.0f, 20.0f) * kUnits;
    s.circleSettings.maxWalkUnits = number("worldCircleMaxWalkM", 12.0f, 0.0f, 50.0f) * kUnits;
    s.circleSettings.regatherUnits = number("worldCircleRegatherM", 2.5f, 0.5f, 50.0f) * kUnits;
    s.circleSettings.stillSeconds = number("worldCircleStillS", 2.0f, 0.0f, 30.0f);
    s.circleSettings.staggerSeconds = number("worldCircleStaggerS", 0.6f, 0.0f, 10.0f);
    s.circleSettings.inRangeUnits = number("worldCircleInRangeM", 3.5f, 0.0f, 20.0f) * kUnits;
    s.circleSettings.ownerAlwaysStays = number("worldCircleOwnerStays", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.circleSettings.regather = number("worldCircleRegather", 0.0f, 0.0f, 1.0f) != 0.0f;
    // The formation (the owner, 2026-11-22: everyone where everyone sees everyone, never a line; research/69 item 46).
    s.remoteShotM = number("worldRemoteShotM", 30.0f, 5.0f, 1000.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldRemoteShots")) {
        s.remoteScreen = *text != "follow";
    }
    s.remoteScreen = gRemoteOverride.value_or(s.remoteScreen);
    s.circleSettings.formation = number("worldCircleFormation", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.circleSettings.lineDeg = number("worldCircleLineDeg", 20.0f, 1.0f, 60.0f);
    // The clusters round the speakers (the owner, 2026-11-22: "people form in clusters around primary speakers"; research/69
    // item 48) and the authored formations' rule (log: named in the log and the records only, until the owner's yes; keep: such
    // a group keeps its marks and facings, squad included).
    s.circleSettings.clusters = number("worldCircleClusters", 1.0f, 0.0f, 1.0f) != 0.0f;
    // (keep by default since the owner's answers of 2026-11-22: audiences kept, ranks only with a speaker or the owner, a group
    // facing you keeps its people)
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldAuthored")) {
        s.authoredKeep = *text != "log";
    }
    s.lookahead = static_cast<int>(number("worldCircleLookahead", 4.0f, 0.0f, 12.0f));
    s.squadGather = number("worldSquadGather", 1.0f, 0.0f, 1.0f) != 0.0f;  // on since 2026-11-12 (held by the HOLD formation)
    s.squadGatherSideM = number("worldSquadGatherSideM", s.squadGatherSideM, 0.5f, 5.0f);
    s.squadGatherBackM = number("worldSquadGatherBackM", s.squadGatherBackM, -2.0f, 5.0f);
    s.squadStepUp = number("worldSquadStepUp", 0.0f, 0.0f, 1.0f) != 0.0f;
    s.squadStepUpDeg = number("worldSquadStepUpDeg", s.squadStepUpDeg, 60.0f, 180.0f);
    s.stickTurns = number("worldStickTurns", 1.0f, 0.0f, 1.0f) != 0.0f;
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldStaged")) {
        s.staged = *text;
    }
    s.faceMiddle = number("worldFaceMiddle", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.squadBeside = number("worldSquadBeside", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.squadSideM = number("worldSquadSideM", 1.0f, 0.5f, 3.0f);
    s.squadBackM = number("worldSquadBackM", 0.3f, -1.0f, 2.0f);
    s.seatWalkMaxM = number("worldSeatWalkMaxM", 8.0f, 0.0f, 30.0f);
    s.walkLongM = number("worldWalkLongM", 1.5f, 0.0f, 10.0f);
    s.walkStepDeg = number("worldWalkStepDeg", 60.0f, 0.0f, 180.0f);
    s.arcM = number("worldArcM", s.arcM, 1.2f, 6.0f);
    s.viewDeg = number("worldViewDeg", s.viewDeg, 20.0f, 90.0f);
    s.move = number("worldMove", 1.0f, 0.0f, 1.0f) != 0.0f;
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldMoments")) {
        std::string const w = ini::Lower(ini::Trim(*text));
        s.moments = w == "view" || w == "walk" || w == "carry";
        s.momentCarry = w == "carry";
        s.momentView = w == "view";
    }
    s.watch = gWatchOverride.value_or(number("worldWatch", 0.0f, 0.0f, 1.0f) != 0.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldBody")) {
        s.bodyWithPlayer = ini::Lower(ini::Trim(*text)) != "hidden";
    }
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldBodyLog")) {
        s.bodyLog = ini::Number(*text).value_or(0.0) != 0.0;
    }
    s.momentPatienceS = number("worldMomentPatienceS", 12.0f, 0.0f, 120.0f);
    s.momentCarryMS = number("worldMomentCarryMS", 3.0f, 0.5f, 10.0f);
    s.moveLeashM = number("worldMoveLeashM", s.moveLeashM, 0.0f, 20.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "romanceRide")) {
        s.romanceRide = ini::Number(*text).value_or(0.0) != 0.0;
    }
    s.moveSpeedMS = number("worldMoveSpeedMS", s.moveSpeedMS, 0.2f, 4.0f);
    s.walkInS = number("worldWalkInS", s.walkInS, -1.0f, 120.0f);
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldWalkInWay")) {
        s.walkInWay = cw::ParseWalkInRule(*text, cw::WalkInRule::Auto);
    }
    s.moveClearM = number("worldMoveClearM", s.moveClearM, 0.0f, 3.0f);
    s.blackMoves = number("worldBlackMoves", 1.0f, 0.0f, 1.0f) != 0.0f;
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldCuratedWalks")) {
        s.curated = *text;
    }
    s.staySource = number("worldStaySource", 1.0f, 0.0f, 1.0f) != 0.0f;
    s.absentM = number("worldAbsentM", s.absentM, 0.0f, 200.0f);
    s.moveTriggers = number("worldMoveTriggers", 1.0f, 0.0f, 1.0f) != 0.0f;
    if (auto const text = ini::Get(loaded.file, "Cinematics", "worldAutoScreen")) {
        std::string const v = ini::Lower(ini::Trim(*text));
        s.autoScreen = v == "off" || v == "0" ? 0 : v == "all" || v == "3" ? 3 : v == "log" || v == "1" ? 1 : 2;
    }
    ReadCrop(loaded.file, "subtitleCrop", s.subtitleCrop);
    ReadCrop(loaded.file, "wheelCrop", s.wheelCrop);
    ReadContinuity(loaded.file);
    ReadWalkRule(loaded.file);
    std::string const text = std::format("conversations = {}, worldFollow = {}, subtitles {:.1f} deg tall {:.2f} m under the face, the wheel "
                                         "{} {:.2f} m wide, set pieces {}, the game's camera {}, worldWalk = {} (settle {:.2f} s, "
                                         "min {:.2f} m, speed {:.2f} m/s), the opening {}, arrange {} ({:.1f} m, {:.0f} deg), the player's walk {}, "
                                         "placements {}, Shepard absent beyond {:.0f} m, worldAutoScreen = {}, the circle {}, guided walk-in {}, "
                                         "look reach {:.2f}{}, the game's fade to black {}{}",
        cw::Name(s.mode), s.follow ? 1 : 0,
        s.subtitleHeightDeg, s.subtitleBelowM, s.wheelHand == 0 ? "at the left hand" : s.wheelHand == 1 ? "at the right hand" : "in front",
        s.wheelWidthM, s.setPiecesOnScreen ? "on the 3D screen" : "in the world", s.camera ? "at the player's place" : "the director's",
        s.walk, s.walkSettleS, s.walkMinM, s.walkSpeedMS, s.openingAccept ? "accepted" : "kept", s.arrange ? "on" : "off", s.arcM, s.viewDeg,
        s.move ? std::format("on (leash {:.1f} m, {:.2f} m/s, {:.2f} m clear of people, triggers {})", s.moveLeashM, s.moveSpeedMS, s.moveClearM,
                     s.moveTriggers ? "kept" : "free") : std::string("off"),
        s.staySource ? "withheld at the source" : "undone after the fact", s.absentM,
        s.autoScreen == 0 ? "off" : s.autoScreen == 3 ? "all" : s.autoScreen == 2 ? "on" : "log",
        s.circle ? std::format("on (a {:.1f} m share each, the one spoken to stays within {:.1f} m, walks up to {:.0f} m, re-gathers past "
                               "{:.1f} m after {:.1f} s still)", s.circleSettings.gapUnits / 100.0, s.circleSettings.ownerNearUnits / 100.0,
                       s.circleSettings.maxWalkUnits / 100.0, s.circleSettings.regatherUnits / 100.0, s.circleSettings.stillSeconds)
                 : std::string("off"),
        s.walkInS < 0.0f ? std::string("never") : std::format("after {:.0f} s", s.walkInS), s.lookReach,
        s.staged.empty() ? std::string() : ", staged also: " + s.staged,
        s.blackMoves ? "moves the player (but in curated walks)" : "moves the player only where the one spoken to moved",
        s.curated.empty() ? std::string() : ", curated also: " + s.curated);
    if (text != gSettingsText) {
        gSettingsText = text;
        log::Info("convo: [Cinematics] {}", text);
    }
    gSettings = s;
}

cw::Mode CurrentMode() {
    return gModeOverride.value_or(gSettings.mode);
}

// ---- Geometry helpers --------------------------------------------------------------------------------------------------------
ik::Vec3 V(ue3::Vector const& v) {
    return {v.x, v.y, v.z};
}
double Dist(ik::Vec3 a, ik::Vec3 b) {
    return ik::Length(a - b);
}
ik::Vec3 Forward(ue3::Rotator const& r) {
    double const pitch = r.pitch * kRotToDeg / kRadToDeg;
    double const yaw = r.yaw * kRotToDeg / kRadToDeg;
    return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
}
double YawDeg(ue3::Rotator const& r) {
    double y = std::fmod(r.yaw * kRotToDeg, 360.0);
    return y < 0.0 ? y + 360.0 : y;
}
double AngleDeg(ik::Vec3 a, ik::Vec3 b) {
    double const la = ik::Length(a);
    double const lb = ik::Length(b);
    if (!(la > 1e-6) || !(lb > 1e-6)) {
        return 0.0;
    }
    return std::acos(std::clamp(ik::Dot(a, b) / (la * lb), -1.0, 1.0)) * kRadToDeg;
}
double YawDiffDeg(double a, double b) {
    double d = std::fmod(a - b + 540.0, 360.0) - 180.0;
    return d;
}
std::string F(ik::Vec3 const& v) {
    return std::format("({:.0f}, {:.0f}, {:.0f})", v.x, v.y, v.z);
}

std::string ShortName(ue3::Object const* o) {
    if (o == nullptr) {
        return "none";
    }
    ue3::Reflection& r = ue3::runtime::Get();
    return r.NameText(o);
}

// The room as the held view mapped it in the last tick of a conversation in the world (TickConversation's frame).
std::optional<engine::TrackingFrame> gRoomFrame;

// The head bone of a pawn's mesh: its world place and axes (cached per skeletal mesh asset).
struct Head {
    ik::Vec3 at;
    ik::Vec3 axis[3];
};
std::map<ue3::Object const*, int> gHeadBones;  // skeletal mesh asset -> its head bone (-1: none)

std::optional<Head> HeadOf(ue3::Object* actor) {
    if (actor == nullptr || !player::IsBioPawn(actor) || !ue3::runtime::IsAlive(actor)) {
        return std::nullopt;
    }
    ue3::Object* const mesh = player::Mesh(actor);
    ue3::Object* const asset = player::SkeletalMesh(mesh);
    if (asset == nullptr) {
        return std::nullopt;
    }
    auto it = gHeadBones.find(asset);
    if (it == gHeadBones.end()) {
        int index = -1;
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            for (std::size_t i = 0; i < skeleton->names.size() && index < 0; ++i) {
                if (ini::Lower(skeleton->names[i]) == "head") {
                    index = static_cast<int>(i);
                }
            }
        }
        it = gHeadBones.emplace(asset, index).first;
    }
    int const bone = it->second;
    auto const bases = engine::skeleton::SpaceBases(mesh);
    if (bone < 0 || static_cast<std::size_t>(bone) >= bases.size()) {
        return std::nullopt;
    }
    ik::Affine const toWorld = engine::skeleton::LocalToWorld(mesh);
    ik::Transform const t = engine::skeleton::ToTransform(bases[static_cast<std::size_t>(bone)]);
    Head h;
    h.at = ik::TransformPoint(toWorld, t.translation);
    ik::Vec3 const units[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int a = 0; a < 3; ++a) {
        h.axis[a] = ik::Normalize(ik::TransformDirection(toWorld, ik::Rotate(t.rotation, units[a])), units[a]);
    }
    return h;
}

// Shepard's head where the scene has him: for the player's own pawn the animation's head (game/arm_ik), not the drawn one, which
// the body follower slides under the player (research/69 "The body that stayed at the mark", 2026-11-13: read drawn, the council
// hearing's opening took the place our slide had put his body for his mark, 3.5 m from where the stage animated him, and the
// follower then chased our own writes). The axes stay the drawn head's. Everyone else, and Shepard with nothing written: HeadOf.
// Broken runs the audit must catch (research/69 "Broken runs the audit must catch", tools/conversation-audit-set.json's
// `canaries`): each brings a fixed bug back for the process, until switched on again or the mod reloads. Never set otherwise.
// `mevr convo bodyaway off`: item 35's fix undone whole (the body follower only for a view held away, the player placed by
// Shepard's drawn head, a stick held through a cut walks at once). The body rule alone brought nothing back (2026-11-13).
bool gBodyAwayOldRule = false;
bool gShowEarlyOff = false;     // `mevr convo showearly off`: the council's chamber empty during the walk (item 36's bug back)
// `mevr convo hide body|person on|off` (research/69 "Obvious bugs, measured", 2026-11-13): the player's body mesh, or the
// conversation owner's, hidden while a scene in the world plays (the council's lines that hid the player's body, 2026-11-10; a
// person the culling camera left out, 2026-11-06); `mevr convo nearplane off`: the director's near plane drawn from the eyes
// (2026-11-10, the floor and the body cut away). Shown again when switched on, at the scene's end, or never written otherwise.
bool gHideBodyTest = false;
bool gHidePersonTest = false;
bool gNearPlaneOff = false;
ue3::Object* gHiddenForTest[2] = {};  // the meshes hidden so: the body's, the person's
// `mevr convo stick left|right <x> <y> [seconds]` (tests, research/69 "Obvious bugs, measured"): a controller's stick as the
// conversation's walk and turn read it, through the wheel's latch (`walk` goes round it). The broken runs' `sticklatch off`
// walks the stick that picked a reply at once (the lurch after every reply, 2026-11-10); `stickturn off` turns nobody with the
// right stick (2026-11-11).
struct TestStick {
    float lx = 0.0f, ly = 0.0f, rx = 0.0f;
    std::uint64_t leftUntilMs = 0, rightUntilMs = 0;
};
TestStick gTestStick;
bool gStickLatchOff = false;
bool gStickTurnOff = false;
bool gMatineeFadeShown = false;
// `mevr convo endfacing off`: a broken run: the controller and the pawn left as the game has them at a held conversation's end (the
// view turned in one frame from the held facing to theirs: lane FPC5, the sequels' finding of lane FPC4). Never set otherwise.
bool gEndFacingOff = false;  // `mevr convo matineefade off`: a broken run: a moment's camera fade drawn (the dark Spectre walk)
// `mevr convo stall <ms> [afterS]`: the game thread sleeps once inside the engine's tick (the player camera's update, before the
// frame is drawn), afterS from the command, while a conversation is shown in the world: the host must keep the world through it
// (research/69 item 40, the flash of the 3D screen after a 1.6 s stall on Virmire). A test only.
struct TestStall {
    std::uint32_t ms = 0;
    std::uint64_t atMs = 0;
};
TestStall gTestStall;

vr::controllers::State SticksNow() {
    vr::controllers::State c = vr::controllers::Latest();
    std::uint64_t const now = GetTickCount64();
    if (gTestStick.leftUntilMs > now) {
        c.left.stickX = gTestStick.lx;
        c.left.stickY = gTestStick.ly;
    }
    if (gTestStick.rightUntilMs > now) {
        c.right.stickX = gTestStick.rx;
    }
    return c;
}

std::optional<double> FloorZ(ue3::Object* tracer, ik::Vec3 const& at);
bool gMarkHeadOld = false;  // `mevr convo markhead old`: a broken run: the head scaled about the view's pivot (the floating view)

std::optional<Head> MarkHeadOf(ue3::Object* actor) {
    std::optional<Head> head = HeadOf(actor);
    ue3::Object* const controller = head ? player::Controller() : nullptr;
    if (controller == nullptr || actor != player::Pawn(controller) || gBodyAwayOldRule) {
        return head;
    }
    if (auto const animated = arm_ik::AnimatedHeadComponent()) {
        ik::Vec3 at = ik::TransformPoint(engine::skeleton::LocalToWorld(player::Mesh(actor)), *animated);
        // The player's body is drawn at its size (body scale): his head where a body that size stands on the scene's spot, scaled
        // about the floor under it (traced down from the head). About the view's pivot, on the pawn's own floor, it rose and
        // moved off: the council hearing's view 1.2 m too high, the player floating (research/69 "The view that floated").
        if (double const s = arm_ik::BodyScaleNow(); s != 1.0) {
            if (auto const floor = FloorZ(actor, at - ik::Vec3{0.0, 0.0, 100.0})) {
                at = ik::body_scale::StandingAt(s, at, *floor);
            }
        }
        if (gMarkHeadOld) {
            if (auto const old = arm_ik::AnimatedHeadScaledAboutView()) {
                at = ik::TransformPoint(engine::skeleton::LocalToWorld(player::Mesh(actor)), *old);
            }
        }
        head->at = at;
    }
    return head;
}

// An actor's place for the logs: its head if it has one, else its location.
std::optional<ik::Vec3> FacePoint(ue3::Object* actor) {
    if (auto const head = HeadOf(actor)) {
        return head->at;
    }
    if (auto const at = actor != nullptr ? player::Location(actor) : std::nullopt) {
        return V(*at);
    }
    return std::nullopt;
}

bool LineOfSight(ue3::Object* from, ik::Vec3 start, ik::Vec3 end) {
    if (from == nullptr || gFastTrace.Get() == nullptr) {
        return true;
    }
    ue3::Params trace(ue3::runtime::Get(), gFastTrace.Get());
    trace.Set("TraceEnd", ue3::Vector{static_cast<float>(end.x), static_cast<float>(end.y), static_cast<float>(end.z)});
    trace.Set("TraceStart", ue3::Vector{static_cast<float>(start.x), static_cast<float>(start.y), static_cast<float>(start.z)});
    ue3::runtime::Call(from, gFastTrace.Get(), trace);
    return trace.ReturnBool().value_or(true);
}

// "The same space" for the opening and a moment's teleport: the place is in sight if one of three lines is clear (to it, to a
// point 80 units above it, and that one from 60 units above the eyes). One line alone grazed the stairs' edge in the council
// chamber and said "out of sight" in one run of four (2026-11-10: the hearing opened with a cut from the same place it had
// opened as a walk-in three times); a wall between two rooms stops all three.
bool InSight(ue3::Object* from, ik::Vec3 const& eyes, ik::Vec3 const& target) {
    ik::Vec3 const above = target + ik::Vec3{0.0, 0.0, 80.0};
    return LineOfSight(from, eyes, target) || LineOfSight(from, eyes, above) || LineOfSight(from, eyes + ik::Vec3{0.0, 0.0, 60.0}, above);
}

// ---- The on-foot view and the POV (Engine.Camera.UpdateCamera, after the game's) ----------------------------------------------
struct Foot {
    bool have = false;
    ue3::Vector location{};
    ue3::Rotator rotation{};
    float fov = 90.0f;
    ue3::Vector pawn{};                              // Shepard's pawn at that camera update
    struct Squadmate {
        ue3::Object* pawn = nullptr;
        ue3::Vector at{};
        ue3::Rotator rotation{};
    };
    std::vector<Squadmate> squad;                    // the squad at that camera update (its place before a stage moves it)
    std::optional<engine::TrackingFrame> frame;      // the room as that view maps it
    vr::host_view::State floorView;
    std::uint64_t ms = 0;                            // when
    // The first-person eye from Shepard's head bone, in his yaw frame (forward, right, up; Unreal units): arm IK's log of the first
    // person camera against the head bone with the headset at the recenter point (2026-11-06: forward 8.9, right 1.7, up 29.3). A
    // measure on foot picks up body follow's lean (0.59 m from the head bone, 2026-11-06), so the constant.
    ik::Vec3 eyeFromHead{8.9, 1.7, 29.3};
};
Foot gFoot;

ik::Vec3 YawForward(double yawDeg) {
    double const y = yawDeg / kRadToDeg;
    return {std::cos(y), std::sin(y), 0.0};
}
ik::Vec3 YawRight(double yawDeg) {
    double const y = yawDeg / kRadToDeg;
    return {-std::sin(y), std::cos(y), 0.0};
}
struct PovAt {
    float* location = nullptr;
    ue3::Rotator* rotation = nullptr;
    float* fov = nullptr;
    std::uint64_t ms = 0;
    std::uint64_t pointerMs = 0;  // the addresses above are fresh (taken on foot too: a moment's view begins from there)
    ue3::Vector lastLocation{};  // the director's camera as the game left it (the logs' shots)
    ue3::Rotator lastRotation{};
    float lastFov = 0.0f;
};
PovAt gPov;

// A matinee's camera on foot: the game's camera looking from a camera actor in game mode 0 (set by the camera post-handler).
struct DirectedCamera {
    bool on = false;
    ue3::Object* target = nullptr;  // (compared only, never used)
    std::uint64_t ms = 0;           // the last camera update with it
};
DirectedCamera gDirected;
// The game's camera in any mode: whether its view target is a camera of the scene's own (not the player's controller or pawn),
// at the last camera update (a provisional moment waits on while it isn't: cw::StepProvisional).
bool gOwnCamera = false;

void KeepInPlace(ue3::Object* pawn);
void ContinuityPublish();      // game/ConversationContinuityLe1.inc (lane ME1CONT)
void ContinuityAfterCamera();
bool RestageOn();
std::optional<bool> OutOfSight(ue3::Object* actor, ik::Vec3 const& place);
void NotePlaceUnseen(ue3::Object* actor);
void StanceTick(ue3::Object* pawn);
std::string WriteStance(std::string const& tag);
std::string JsonText(std::string_view s);
bool KeepsTheLiveConversation(ue3::Object* controller);
void StepMatineeFade(ue3::Object* camera);
ue3::Object* ConversationNow(ue3::Object* controller);
bool MomentHeld();  // a moment's view is up (provisional too)

// The game's own camera at the player's place (worldCamera; the owner's QA, 2026-11-06): the host's swap held the main view's build
// only, so the engine's culling and texture streaming still followed the director's camera (in the comm room 5-9 m away behind
// Nihlus with a 10-degree lens: assets missing or blurred from where the player stands). Written into the camera's POV right after
// the game computes it each tick (the director's own POV is read first, for the measurements); set by the tick while the world
// view is up.
struct CameraHold {
    bool on = false;
    ue3::Vector location{};
    ue3::Rotator rotation{};
    float fov = 90.0f;
    std::uint64_t writes = 0;
};
CameraHold gCameraHold;
// The near plane (research/69 "The first shot", 2026-11-10): a conversation's camera sets LocalPlayer.NearClipPlane per shot
// (BioCameraBehaviorConversation.m_fNearPlane: 279.5 units in Avina's first shot, 177.5 on Shepard's line, 67.5 after, against
// 10 on foot), which suits a lens metres away and, from the player's own eyes, cuts away everything within reach: the floor
// under the player, the player's own body, "the assets near me" (the owner, 2026-11-10). While the world view is held the
// on-foot plane is written back after the camera's update, before the draw.
bool gNearHold = false;
float gFootNear = 10.0f;      // the plane on foot (read there each camera update)
float gDrawnNear = -1.0f;     // the plane the last conversation-mode frame was drawn with (after ours; the live audit's)
std::optional<vr::floor::State> gFloorNow;  // the headset's eyes above the real floor, as the last tick had it (the audit's eye height)
bool gFadeUp = false;         // a matinee's camera fade is up in a held moment (StepMatineeFade; ResolveBlack waits it out)
std::uint64_t gFadeDownMs = 0;

// The game's own fade to black (a script's black screen, or a matinee's camera fade we kept off the view) is up or turned black
// within the last 1.5 s: whatever moved meanwhile was covered by it.
bool UnderGameBlack() {
    std::uint64_t const nowMs = GetTickCount64();
    std::uint64_t const blackOn = authored_moment::LastBlackScreenOnMs();
    return (blackOn != 0 && nowMs - blackOn < 1500) || gFadeUp || (gFadeDownMs != 0 && nowMs - gFadeDownMs < 1500);
}
std::uint64_t gFadesHidden = 0;
std::uint64_t gDarkSinceMs = 0;  // the frame drawn half faded or more since (StepMatineeFade's dark-view check)
bool gDarkReported = false;
float gNearReplaced = 0.0f;   // the director's plane last replaced (logged when it changes)
std::uint64_t gNearWrites = 0;
std::uint64_t gArmedSince = 0;  // when the mod last told the host it was armed on foot (set by Arm; 0: not armed)

void OnUpdateCamera(ue3::Object* camera, ue3::Function* /*function*/, void* /*parms*/, void* /*result*/) {
    ue3::Object* const controller = player::Controller();
    if (camera == nullptr || controller == nullptr || player::CameraOwner(camera) != controller) {
        return;
    }
    auto const pov = player::CameraPov(camera);
    if (!pov || pov->location == nullptr || pov->rotation == nullptr || pov->fov == nullptr) {
        return;
    }
    auto const mode = player::GameMode(controller);
    if (gTestStall.ms != 0 && GetTickCount64() >= gTestStall.atMs && gNearHold) {  // (the world view held: worldNearPlane)
        std::uint32_t const ms = gTestStall.ms;
        gTestStall = {};
        log::Info("convo: stall: the game thread sleeps {} ms in the camera's update (a test)", ms);
        Sleep(ms);
    }
    {
        ue3::Object* const viewTarget = gCameraViewTargetActor.Read<ue3::Object*>(gCameraViewTarget.Address(camera)).value_or(nullptr);
        gOwnCamera = viewTarget != nullptr && viewTarget != controller && viewTarget != player::Pawn(controller);
    }
    if (mode && *mode == 0) {
        // A matinee's own camera on foot (its director track sets the view target to a camera actor without the cinematic mode:
        // Chellik's bump on the Citadel, 2026-11-11): no view of the player's. Taken for one until then, it was what the
        // conversation after it opened from: the player's eyes 1.6 m behind Shepard for the whole scene. A moment holds the view
        // (TickMoment); its POV's addresses serve the render-time hold, the on-foot record is the moment's.
        ue3::Object* const target = gCameraViewTargetActor.Read<ue3::Object*>(gCameraViewTarget.Address(camera)).value_or(nullptr);
        bool const directed = target != nullptr && target != controller && target != player::Pawn(controller);
        if (directed != gDirected.on || (directed && target != gDirected.target)) {
            log::Info("moment: on foot the game's camera {}", directed ? "is a matinee's: " + ue3::runtime::FullName(target) + " (no view of the player's)"
                                                                       : std::string("is the player's again"));
        }
        gDirected.on = directed;
        gDirected.target = directed ? target : nullptr;
        if (directed) {
            gDirected.ms = GetTickCount64();
        }
        if (directed || MomentHeld()) {
            gPov.location = reinterpret_cast<float*>(pov->location);
            gPov.rotation = pov->rotation;
            gPov.fov = pov->fov;
            gPov.pointerMs = GetTickCount64();
            return;
        }
        gFoot.location = *pov->location;
        gFoot.rotation = *pov->rotation;
        // Store the corrected base, not the raw animated camera. Common framing is still applied by the held render.
        auto const view = vr::host_view::Latest();
        auto const basis = engine::ToBasis(engine::UnrealRotation{gFoot.rotation.pitch, gFoot.rotation.yaw, gFoot.rotation.roll});
        gFoot.location.z = static_cast<float>(vr::host_view::HoldBaseZ(view, pov->location->z,
            basis.right.z, basis.up.z, basis.forward.z));
        gFoot.fov = *pov->fov;
        if (auto const p = player::Location(player::Pawn(controller))) {
            gFoot.pawn = *p;
        }
        gFoot.squad.clear();
        for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
            auto const at = m.pawn != nullptr ? player::Location(m.pawn) : std::nullopt;
            auto const rot = m.pawn != nullptr ? player::Rotation(m.pawn) : std::nullopt;
            if (at && rot) {
                gFoot.squad.push_back({m.pawn, *at, *rot});
            }
        }
        gFoot.have = true;
        gFoot.ms = GetTickCount64();
        if (ue3::Object* const local = gBodyLocalPlayer.Read<ue3::Object*>(controller).value_or(nullptr)) {
            if (auto const plane = gBodyNearClip.Read<float>(local); plane && std::isfinite(*plane) && *plane > 0.0f && *plane < 50.0f) {
                gFootNear = *plane;
            }
        }
        gPov.location = reinterpret_cast<float*>(pov->location);
        gPov.rotation = pov->rotation;
        gPov.fov = pov->fov;
        gPov.pointerMs = gFoot.ms;
        return;
    }
    // (The cinematic mode too: a moment's first-person view is held there. Until 2026-11-10 the POV was taken in the
    // conversation mode only, so a moment published no view to hold after its first half second and the eyes showed the
    // game's own camera, Shepard from behind: seen in the first snapshots taken of a moment; the logs had said "held".)
    if (mode && (*mode == kModeConversation || *mode == 6)) {
        gPov.location = reinterpret_cast<float*>(pov->location);
        gPov.rotation = pov->rotation;
        gPov.fov = pov->fov;
        gPov.ms = GetTickCount64();
        gPov.pointerMs = gPov.ms;
        gPov.lastLocation = *pov->location;
        gPov.lastRotation = *pov->rotation;
        gPov.lastFov = *pov->fov;
        // Only while the game still plays the conversation we keep people for: when one conversation hands over to the next
        // (the comm room to Anderson's, research/69 item 9), the new stage places Shepard on its mark in the same tick, and
        // the last one's keep-in-place undid it (4.18 m) just before the new opening took the player's place from his head
        // bone, which was still at the mark: the view at one place, his body 4 m off. The mod's tick begins the new one.
        if (*mode == kModeConversation && KeepsTheLiveConversation(controller)) {
            KeepInPlace(player::Pawn(controller));  // after the conversation's placements of this tick, before its draw
            ContinuityPublish();      // the people's bodies to the pose blend (lane ME1CONT)
            ContinuityAfterCamera();  // ... and what is drawn now judged against the last tick (the live audit's pose-jump)
        }
        if (!gCameraHold.on && gArmedSince != 0 && gPov.ms - gArmedSince < 150 && gFoot.have) {
            // The mode's first tick, the mod armed on foot a moment ago and its own tick not yet here: the frame drawn now
            // is the player's view on foot still, not the director's first shot (the host keeps the on-foot presentation).
            *pov->location = gFoot.location;
            *pov->rotation = gFoot.rotation;
            *pov->fov = gFoot.fov;
            write_journal::Wrote("ConversationWorld.cameraPovArmed", pov->location, sizeof(ue3::Vector));
        }
        if (gCameraHold.on) {
            *pov->location = gCameraHold.location;
            *pov->rotation = gCameraHold.rotation;
            *pov->fov = gCameraHold.fov;
            write_journal::Wrote("ConversationWorld.cameraPov", pov->location, sizeof(ue3::Vector));
            if (gCameraHold.writes++ == 0) {
                log::Info("convo: the game's camera held at the player's place too (culling, streaming, sound follow it)");
            }
        }
        if (gNearHold) {
            ue3::Object* const local = gBodyLocalPlayer.Read<ue3::Object*>(controller).value_or(nullptr);
            float* const plane = local != nullptr ? static_cast<float*>(gBodyNearClip.Address(local)) : nullptr;
            if (plane != nullptr && std::isfinite(*plane) && *plane != gFootNear) {
                if (*plane != gNearReplaced) {
                    log::Info("convo: the director's near plane is {:.1f} units ({:.2f} m) in this shot: from the player's eyes it would cut "
                              "away everything nearer; the on-foot plane ({:.1f}) is kept instead ({} writes so far)",
                        *plane, *plane / kUnitsPerMeter, gFootNear, gNearWrites);
                    gNearReplaced = *plane;
                }
                *plane = gFootNear;
                write_journal::Wrote("ConversationWorld.nearClipPlane", plane, sizeof(float));
                ++gNearWrites;
            }
        }
        if (ue3::Object* const local = gBodyLocalPlayer.Read<ue3::Object*>(controller).value_or(nullptr)) {
            gDrawnNear = gBodyNearClip.Read<float>(local).value_or(-1.0f);  // what this frame draws with
        }
        StepMatineeFade(camera);
    }
}

// ---- One conversation, measured ------------------------------------------------------------------------------------------------
struct Tracked {
    ue3::Object* actor = nullptr;
    std::string name;
    ik::Vec3 start;
    double startYaw = 0.0;
    ik::Vec3 logged;    // the place last logged
    double loggedYaw = 0.0;
    double maxMove = 0.0;
    double maxTurn = 0.0;
    std::optional<ik::Vec3> headStart;  // its head bone at the start
    double headMax = 0.0;               // the head bone's largest move from there
};

struct Convo {
    bool on = false;
    ue3::Object* object = nullptr;
    ue3::Object* playerPawn = nullptr;  // retain Shepard's identity even if possession temporarily changes
    std::string name;
    std::uint64_t startMs = 0;
    std::uint32_t number = 0;
    bool world = false;          // shown in the world
    bool setPiece = false;       // one of the scan's set pieces: on the 3D screen instead (worldSetPieces)
    bool actedOnLines = false;   // someone acts on Shepard in a line: in the world until it (cw::ActedOnLineAt; 2026-12-02)
    // The opening (research/59 "Part A"): the stage's first placements are the scene's design and the player hasn't seen the room
    // in this conversation yet, so they are accepted until the first drawn frame of the world view (or openingUntilMs), then the
    // player's place is taken from Shepard's mark and everyone is brought into view (Part B), under a dip from black (`cut`).
    std::uint64_t openingUntilMs = 0;
    bool openingDone = false;
    int openingMoves = 0;        // placements accepted during the opening
    cw::Opening opening = cw::Opening::Cut;  // how the opening ended (the summary's "opening")
    int trackWalks = 0;          // people moved by a matinee's track (authored walks), left to it
    int trackHeld = 0;           // a track's moves of the player's own pawn withheld during this conversation
    int yielded = 0;             // small placements the game repeated tick after tick, accepted (cw::Insists)
    cw::StickLatch wheelStick;   // the left stick is the wheel's until it has been let go after a pick (cw::StickWalks)
    bool wheelStickNoted = false;
    int wheelSticks = 0;         // replies picked with the stick still out as the wheel closed: no walk came of them
    int bodyTurns = 0;           // bodies that re-faced: their look-at target stayed outside what the look-at chain covers
    int reachSamples = 0;        // look-at targets 30 degrees or more off a body's facing, measured after 1.5 s,
    double reachWorstHead = 0.0; // ... the worst angle a head was still off its target then,
    double reachMaxBody = 0.0;   // ... and the widest angle a target stood off a body
    int gameTurns = 0;           // ... of those, turned by the game's own turn in place
    int turnsSlid = 0;           // ... and by an eased turn of ours (the game's refused, or did not move the body)
    int facingsHeld = 0;         // facings the stage set at once mid-conversation, put back (they were for its mark)
    int facingsEased = 0;        // ... and those of people with nobody to look at, taken as a turn instead of at once
    int facingsToEyes = 0;       // ... aimed at Shepard's body away from the player: turned to the player's eyes instead
    // The live audit (research/69 "Auditing scenes by rule"; tools/scene_audit.py's rules, measured each tenth of a second once
    // the scene settled: 1.5 s after its start or a dip): every play of a scene in the world is judged, in the summary.
    struct Audit {
        double nextS = 0.0;          // the next sample
        double settleUntilS = 1.5;   // not before (a start or a dip resets it)
        std::uint32_t cutSeen = 0;
        double gapMaxM = 0.0;        // Shepard's head bone from the drawn eyes, flat, at most (his body with the player)
        double gapOverS = 0.0;       // ... time at BODY_AWAY (0.3 m) or more
        double sampledS = 0.0;       // the time sampled (what gapOverS is out of)
        double thirdPersonS = 0.0;   // arm IK driving with tracked controllers, but by Shepard's head, not in the view's frame
        // Where the drawn hands are (arm_ik::MeasureHands; research/69 "Seeing the body in the audit"): what the body rules
        // stand on. Without arm IK driving nothing of the body was measured (the fake headset without a recording's hands).
        double armDrivenS = 0.0;     // arm IK driving the body
        double handsSampledS = 0.0;  // ... with both drawn wrists and controllers read
        double handsOffS = 0.0;      // ... a drawn wrist 0.3 m or more from its controller's grip
        double handsOffMaxM = 0.0;
        double handsInViewS = 0.0;   // ... both drawn wrists inside the head's view
        // Drawn, not only placed (research/69 "Obvious bugs, measured", 2026-11-13): the engine's LastRenderTime of each mesh
        // (the world's clock when a view last drew it). A body or a person can stand exactly where it should and not be drawn:
        // the player's body vanished on the council's lines (2026-11-10) with every bone in place.
        double bodyCheckedS = 0.0;   // a drawn wrist in view (so the body must be in the picture)
        double bodyUndrawnS = 0.0;   // ... the body's mesh not drawn for 0.3 s or more
        double bodyUndrawnMaxS = 0.0;
        double sightCheckedS = 0.0;  // someone of the scene in view, in sight and within 12 m of the eyes
        double personUndrawnS = 0.0; // ... their mesh not drawn for 0.3 s or more
        std::string personUndrawn;   // ... the first one so
        double nearOverS = 0.0;      // the frame drawn with a near plane over 15 units (the director's: 67-280)
        double nearMax = 0.0;
        // The stick as a player holds it (each tick, settling or not): a reply picked with the left stick still out must not
        // walk the player before it is let go; the right stick held must turn the view.
        double lastInputS = 0.0;
        bool wheelWas = false;
        bool pickWatch = false;
        ik::Vec3 pickEyes;
        double pickAtS = 0.0;
        int picksHeld = 0;           // replies picked with the stick out (what was tested)
        double movedByPickM = 0.0;   // ... the most the eyes moved before it was let go (within 3 s)
        double turnHeldS = 0.0;      // the right stick held over 0.7 now
        double turnFromDeg = 0.0;
        int turnsTested = 0;
        double turnMaxDeg = 0.0;     // ... the most a hold turned the view
        // The eyes' height above the floor under them against the player's own (research/69 "The view that floated",
        // 2026-11-13: the council hearing drew them about 0.7 m too high; no rule looked up and down).
        double eyeCheckedS = 0.0;
        double eyeOffS = 0.0;        // ... 0.3 m or more off
        double eyeOffMaxM = 0.0;     // ... the most, signed (+ too high: floating; - too low)
        double lookAtBodyS = 0.0;    // time someone's look target was Shepard with his head half a metre or more away
        struct Face {                // faces of looks meant for the player, per person: their angle off the eyes
            double sum = 0.0;
            int n = 0;
            int over35 = 0;
            int band = 0;            // ... 80-100 degrees: a head bone whose axis is no face (a hanar: Opold)
            double maxDeg = 0.0;
            bool AxisUnknown() const { return n >= 10 && band * 5 >= n * 4; }
        };
        std::map<ue3::Object*, Face> faces;
        cw::LookAudit looks;         // the looks meant for the player, judged per look (cw::LookAuditSample, research/110 section 13)
        Face FaceTotals(int* unknown = nullptr) const {
            Face t;
            for (auto const& [who, f] : faces) {
                if (f.AxisUnknown()) {
                    if (unknown != nullptr) {
                        ++*unknown;
                    }
                    continue;
                }
                t.sum += f.sum;
                t.n += f.n;
                t.over35 += f.over35;
                t.maxDeg = std::max(t.maxDeg, f.maxDeg);
            }
            return t;
        }
        double speakerBehindS = 0.0; // someone speaking to the player 120 degrees or more from the facing the scene gave him
        double closeMinM = 99.0;     // the nearest person's centre to the eyes
        std::string tripped;         // the rules logged so far (once each)
    };
    Audit audit;
    int voicesPlaced = 0;        // people whose voice was heard from where they stand (cw::PlaceVoice) ...
    int voicesFar = 0;           // ... and people too far for it: the game's centred mix (the intercom)
    int reaches = 0;             // look-at chains of the pair given the further reach (worldLookReach)
    int looksRefused = 0;        // looks of ours the game refused (a look-at of its own held the pawn's at a higher rank)
    int turnsHome = 0;           // bodies that went back to the facing the scene composed after their lines with the player
    int looksSet = 0;            // look-at targets given by a person's part in the line (the pair's, and bystanders' glances)
    int glances = 0;             // ... of those, bystanders' glances at the speaker
    int heardOnly = 0;           // bystanders who heard a speaker outside a glance's reach and kept looking where they looked
    int looksGame = 0;           // look-at targets the game itself gave (an authored look-at): left to it
    double markM = 0.0;          // how far Shepard's mark was from where the player stood
    std::optional<ik::Vec3> wantedMark;  // a walk-in: Shepard's mark, where the player is wanted (the walk's leash is around it)
    std::optional<ik::Vec3> composedAt;  // where the stage composed Shepard (his mark at the opening, or after a jump): cw::MayReface
    std::uint64_t settleUntilMs = 0;     // after an opening without a cut: his mesh catches up with the pawn; no jump is read into it
    int arranged = 0;            // people moved to a seat in view
    // An opening without a cut (item 7): people of the conversation out of view walk into seats in view, by the game's AI.
    struct SeatWalk {
        ue3::Object* actor = nullptr;
        ik::Vec3 seat;
        double yawDeg = 0.0;
    };
    std::vector<SeatWalk> seatWalks;  // planned at the opening, handed to each person's walk once its state exists
    // A staged scene (cw::IsStagedScene): its authored places matter; the stage's opening stands under a dip, no circle.
    bool staged = false;
    bool seated = false;        // a seated scene (cw::IsSeatedScene): staged, the view sits with Shepard (StepSeat)
    // The conversational circle (worldCircle): who joined (ids are indices into circleActors), when it formed, re-gathers.
    cw::ConversationCircle circle;
    cw::RegatherState regather;
    std::vector<ue3::Object*> circleActors;
    int circleJoined = 0;       // joined where they stood or walked in
    int circleWalked = 0;       // ... of them walked
    int circleOut = 0;          // too far to walk: stayed out
    std::vector<int> circleOutIds;
    int circleRegathers = 0;
    int circleEarly = 0;        // walks begun by the look ahead (before the walker's line)
    int circleStill = 0;        // engaged people who can't walk (not on the ground, seated): left where they are
    int circleUnlined = 0;      // people within talking range who stood in a line and took their place in the formation
    // The authored formations' rule (cw::AuthoredFormation; research/69 item 48), judged when the circle would form: what it
    // found (empty: nothing), and whether it kept the scene's places (worldAuthored = keep).
    std::string authoredKind;
    std::string authoredWho;
    bool authoredKept = false;
    bool authoredJudged = false;
    std::vector<ue3::Object*> facingYou;  // a group facing you (cw::AuthoredFormation): its people keep their places
    bool silentJoined = false;  // the silent of the conversation (not the squad) given their places in the clusters (once)
    cw::DialogGraph graph;      // the conversation's lines, read once (the look ahead)
    bool graphRead = false;
    bool squadGathered = false; // the squad's formation asked for (once a conversation)
    int squadWalked = 0;
    int squadPutBack = 0;       // squadmates the conversation's start had moved, put back where they stood
    int squadPlaced = 0;        // ... put straight into the formation under the opening's dip
    int squadHeld = 0;          // squadmates held at their places by the squad's HOLD formation
    int squadSteppedUp = 0;     // squadmates behind the player stepped up beside him, an authored formation kept (worldSquadStepUp)
    struct SquadHold {
        ue3::Object* pawn = nullptr;
        std::uint8_t formation = 0;  // what the squad's member data had before
        ue3::Vector hold{};
    };
    std::vector<SquadHold> squadHolds;  // put back at the end
    std::map<ue3::Object*, std::string> names;  // each speaker's name as its subtitles give it ("Khalisah Al-Jilani: ...")
    bool stanceOpening = false;  // the scene from above after its opening (worldStances), written
    std::string stanceWanted;    // ... after a walk ended: its tag, written at most once a second
    double stanceAtS = -10.0;    // when the last one was written (the conversation's seconds)
    int stances = 0;
    bool stanceBegin = false;    // the scene from above before its opening (where everyone stood as it began)
    std::map<ue3::Object*, std::pair<ik::Vec3, double>> stanceSeen;  // places and facings at the last stance
    ik::Vec3 stancePlayer;
    std::uint32_t stanceCut = 0; // the dips seen
    double stanceCutS = -1.0;    // ... the last one's time, until its stance is written
    int eyesSwapped = 0;         // the game's own looks at Shepard turned to the player's eyes (his body away from the player)
    int eyesRefused = 0;
    double relocateUntilS = -1.0; // a staged scene's new composition under the script's black screen: placements taken until then
    int relocated = 0;             // people placed at once under it
    std::optional<ik::Vec3> sceneWants;  // the mark the stage last asked Shepard onto under the script's black screen
    std::optional<ik::Vec3> shepardAsk;  // ... and outside it (withheld): the walking rule's circle follows a walk-and-talk's asks
    std::optional<ik::Vec3> eyesMeant;   // where an opening at Shepard's mark meant the eyes, checked against the drawn eyes ...
    std::uint64_t eyesMeantFromMs = 0;   // ... from 0.3 s on (a frame or two of the view before it can still be on screen)
    std::uint64_t eyesMeantUntilMs = 0;  // ... to 1.3 s (under its dip)
    double steerPendingS = -1.0;   // ... walked to by the simulated stick from this time
    // The person the player talks to (the owner, the one speaking), kept each tick so the game's placement call can tell them
    // apart without reading the engine; and whether the stage moved them under the black (then the player goes with Shepard to
    // his new mark at once: the owner, 2026-11-14, research/69 "The fade that moves you").
    ue3::Object* talkTo[2] = {};
    bool talkToMovedUnderBlack = false;
    std::optional<ik::Vec3> steerTo;     // the simulated left stick walks the player there (his own stick takes over)
    double steerBest = 0.0;        // ... the nearest it has come, and when
    double steerProgressS = 0.0;
    double steerWalkedUnits = 0.0;
    std::vector<ue3::Object*> squadOnly; // squadmates tracked for the formation only (not people of the conversation)
    std::optional<ik::Vec3> boundaryAt;  // where the conversation began for the player: the walk's boundary is around it
    vr::comfort::SnapTurn snap;          // the right stick's turn
    vr::comfort::YawUnits turnUnits;
    double turnedDeg = 0.0;
    int seatWalked = 0;
    std::uint32_t cut = 0;       // the host dips from black when it changes
    // The player's place for this conversation: the view on foot if it was Shepard's just now, else his eyes from his head bone
    // (a conversation right after a level load or a cutscene); it follows his head bone when that jumps (a stage's placement).
    ik::Vec3 hold;
    ue3::Rotator holdRotation{};
    float holdFov = 90.0f;
    char const* holdFrom = "";
    std::optional<ik::Vec3> anchorHead;  // Shepard's head bone where the hold was last placed
    vr::conversation_world::FollowState follow;  // the hold and its anchor, for FollowHeadSettled
    int reanchors = 0;
    int lines = 0;      // lines spoken (the subtitle field changed to a new text)
    std::map<std::string, int> speakers;  // who spoke, how often
    bool stage = false;
    int kept = 0;       // jumps undone (people kept where they stood)
    int walks = 0;      // walks started (including AI calls that fell back to slide)
    int letGo = 0;      // jumps too long to undo (a scripted entrance)
    std::vector<Tracked> actors;
    ue3::Object* speaker = nullptr;
    std::uint32_t speakerSerial = 0;
    std::string subtitle;
    std::string lookAts;
    int entry = -1;
    std::vector<int> entryPath;        // the entries it passed through, in order (the summary's "entries": the sweep's judge)
    // Shots: each cut of the director's camera.
    int shots = 0;
    ue3::Vector shotLocation{};
    ue3::Rotator shotRotation{};
    bool haveShot = false;
    std::map<std::string, int> shotKinds;
    int shotsHidden = 0;   // shots whose subject can't be seen from Shepard's eyes
    int shotsFar = 0;      // shots framed from far off (the camera past kFarCameraM from Shepard's eyes): a set piece's framing
    double cameraFarM = 0; // the farthest any shot's camera stood from Shepard's eyes
    int wheelOpenings = 0;
    bool wheel = false;
    double eyeToViewMax = 0.0;  // Shepard's head bone from the held view's eyes (the player's), largest
    // The player's walk (research/59 "Walking during conversations"): the left stick moves Shepard's pawn and the held view
    // together, inside a leash around the owner, while the wheel is down.
    double movedUnits = 0.0;    // walked, summed
    int moveSteps = 0;          // ticks that moved
    int leashHits = 0;          // ticks the leash held the step back
    bool leashReachLogged = false;  // the boundary grew to reach the conversation's people (cw::LeashReaching), logged once
    int clearHits = 0;          // ticks a person in the way held the step (worldMoveClearM)
    int triggerHits = 0;        // steps refused because they would begin or end a trigger's touch (worldMoveTriggers)
    std::string triggerName;    // the last such trigger
    // Placements withheld in the game's own placement function (engine/ConversationHooks; research/69 item 4).
    int sourceKept = 0;
    double sourceFarUnits = 0.0;       // the farthest mark a person was not put on
    bool sourceLogged = false;
    std::string absentWhy;             // why this scene is no place for the player, found at run time (research/69 item 3)
    bool autoScreened = false;         // ... and it was moved to the 3D screen for it (worldAutoScreen = on)
    int moveRefused = 0;        // steps refused: no floor, a ledge, a wall, SetLocation
    bool moving = false;        // a velocity is set on the pawn
    cw::GuideState guide;       // a walk-in nobody walks: the guided walk to Shepard's mark
    // The view walks (cw::WalkInWay::View): Shepard stays at his mark, hidden, and `detachedAt` is where the player's feet
    // would be (the pawn's place under the held view, had it come along); the walk moves it and the view, never the pawn.
    bool detached = false;
    ik::Vec3 detachedAt{};
    bool hidPawn = false;       // the mod hid Shepard's pawn (shown again on arrival and at the end)
    bool noJoin = false;        // a moment's track is moving the pawn: the view does not join it until it rests
    bool arrived = false;       // the view reached Shepard and the two are one again
    bool hiddenHeadLogged = false;  // a hidden Shepard's head bone read far off, not followed (logged once a conversation)
    char const* walkInWay = "-";
    bool guideProgressed = false;
    bool guideLogged = false;
    double guidedUnits = 0.0;   // walked by the guide, summed
    bool moveLogged = false;    // the first step logged
};
Convo gC;

// Whether the game's fade to black moves the player with Shepard in this conversation (worldBlackMoves; not a curated walk's).
bool BlackMovesPlayer() {
    return gSettings.blackMoves && !cw::IsCuratedWalk(gC.name, gSettings.curated);
}

// `mevr convo walk <x> <y> [seconds]` (tests without controllers, a flat game included): the stick the walk reads until the time
// is up; the head's facing is the held view's yaw when the host has no VR view.
struct WalkOverride {
    float x = 0.0f;
    float y = 0.0f;
    std::uint64_t untilMs = 0;
    // `mevr convo walk toward <yaw> [s]` / `walk to <x> <y> [s]` (the sequels' test pushes, lane ME1CONT): the stick turned each tick
    // so the walk goes that world way, or straight at that place, whatever the head faces.
    std::optional<double> worldYawDeg;
    std::optional<std::pair<double, double>> worldTo;
};
WalkOverride gWalkOverride;

// Where each person of the conversation is kept, and the yaw shown while they turn.
// A look-at chain given a further reach: each controller's definition pointer put on a copy of ours with a stronger
// strength, and what it pointed at before (put back when the person is no longer one of the pair, and at the end).
struct Reach {
    struct Link {
        ue3::Object* controller = nullptr;
        void* original = nullptr;
        std::unique_ptr<std::uint8_t[]> copy;
    };
    std::vector<Link> links;
    ue3::Object* data = nullptr;  // the pawn's look-at data these controllers belong to
};

struct Stay {
    ue3::Object* actor = nullptr;
    std::string name;
    ik::Vec3 place;
    double shownYaw = 0.0;
    int kept = 0;
    int marksAsked = 0;            // the stage's asks to move it onto another mark (withheld at the source), this conversation
    cw::MarkWalk walk;
    int method = 0;               // the method chosen for this walk (1 AI, 2 slide, 3 the engine's walking)
    std::optional<double> walkFacing;  // the facing the stage gave with the mark (applied at the ask): taken on arrival
    std::optional<bool> wasWalking;    // Pawn.bIsWalking before a walk of method 3, put back after it
    ik::Vec3 progressFrom;             // method 3: where it stood at the last progress check, and when
    double progressS = 0.0;
    int requestedMethod = 0;      // detect a live setting change even after falling back to slide
    ue3::Object* moveAction = nullptr;
    ue3::Object* walkBehavior = nullptr;    // method 1: the behaviour whose AI counters the walk raised, by how much,
    int allRaised = 0;
    int stackRaised = 0;
    ue3::Object* walkController = nullptr;  // ... and the controller whose movement question is answered while it walks
    int answersAtStart = 0;
    std::optional<ik::Vec3> aiRefused;      // a mark the game's AI couldn't walk it to: not tried again this conversation
    bool aiFallback = false;                // the AI refused this walk: the engine's walking (method 3) took it over (research/110)
    std::optional<ik::Vec3> unseenMark;     // ... and neither could make it: taken once it is out of the player's sight (research/110)
    std::optional<double> seatYaw;          // a seat's facing (item 7): taken at the walk's end instead of the stage's
    double probeS = 0.0;                    // worldWalkLog: when this walk's properties are written (0: written or none)
    double gaitS = 0.0;                     // ... the next line of its gait trace, and when the walk began
    double gaitStartS = 0.0;
    int gesturesLeft = 0;                   // times this walk took the walker out of the gesture mode
    double deadlineS = 0.0;
    double speedUnitsPerS = 0.0;
    bool tracked = false;  // a matinee's move track moves this actor (an authored walk): never undone
    cw::Insistence insist; // the same small placement asked tick after tick: the game's own, accepted (cw::Insists)
    // Continuity (lane ME1CONT; game/ConversationContinuityLe1.inc): the facing through the core (cw::StepSceneFacing), a placement
    // of the game's drawn at a walking pace (cw::StepPlaceGlide), the stage's last ask (its move, for the camera's cheats), and what
    // kind of walk this is (the records' `walk.kind`: stage, kept, circle, squad, seat) and where it began.
    cw::FacingState facing;
    cw::PlaceGlide glide;
    std::uint64_t askMs = 0;
    double askUnits = 0.0;
    char const* walkKind = "";
    ik::Vec3 walkFrom;
    cw::AttentionState attention;  // whether its body turns toward whom it looks at (cw::StepAttention)
    std::optional<double> facingGoal;  // a facing the stage set at once, taken as a turn (nobody to look at)
    ue3::Object* lookAt = nullptr; // whom it looks at now, since when, and whether the head's reach was logged for it
    cw::RoleState role;            // its part in the line (cw::AttendAs): a bystander's glance,
    ue3::Object* rolePartner = nullptr;  // ... and at whom
    double traceS = 0.0;           // the next line of the turn trace (worldTurnLog)
    double lookRetryS = 0.0;       // a look the game refused is asked again after this
    double acceptUntilS = -1.0;    // the stage's placement of it under the script's black screen is taken until then
    std::optional<ik::Vec3> relocateMark;  // ... the mark it asked: put there by us if the game's own call did not move it
    std::shared_ptr<Reach> reach;  // its look-at chain's links pointed at stronger copies of their definitions (the pair)
    std::optional<double> homeYaw; // the facing the scene composed, while a turn of ours has the body away from it,
    bool away = false;
    double engagedS = 0.0;         // ... and when its body last had someone to turn for
    ue3::Object* lookOurs = nullptr;   // the look-at target we gave it (BioPawn.SetLookAtTarget); nullptr: none of ours
    ue3::Object* lookWanted = nullptr; // ... the one its part wants, and since when (the look begins a moment later)
    double lookWantedS = 0.0;
    ue3::Object* lookGame = nullptr;   // a target the game itself gave it, last seen (logged once per target)
    ue3::Object* heard = nullptr;      // the speaker a bystander did not look at, last logged
    double lookSinceS = 0.0;
    bool lookLogged = false;
    bool refaceHeldLogged = false;  // cw::MayReface held its body once (logged)
    double turnGoal = 0.0;         // a turn asked of the game (BioPawn.RequestTurnInPlace): where to,
    double turnFromYaw = 0.0;      // ... from where,
    double turnAskedS = 0.0;       // ... when,
    double turnUntilS = 0.0;       // ... and until when it is the game's (0: none on its way)
};
void EndWalk(Stay& st, char const* event, char const* why);
bool gTearingDown = false;  // End is ending the conversation's walks: its own teardown decides the gesture mode
std::vector<Stay> gStay;
std::uint64_t gStayMs = 0;
bool gInWorldForStay = false;  // set by Tick: the world view is up

std::string ShortName(ue3::Object const* o);
double Seconds();
cw::Vec3 WalkPoint(ik::Vec3 v);
bool CircleOn();
bool IsSquad(ue3::Object const* actor);

// The game's own placement function asks (engine/ConversationHooks; research/69 item 4): after the accepted opening a person of
// this conversation is not put on a stage mark; the call's facing still applies. Called on the game thread from inside the
// conversation's code: it reads the mod's own state and nothing of the engine. Each ask for another place is logged and, with
// walking to marks on (worldWalk), becomes the mark the person walks to (research/69 "Walking to marks").
bool KeepAtSource(void const* conversation, void const* actor, float const* location) {
    if (!gC.on || !gC.world || !gInWorldForStay || !gSettings.stay || !gSettings.staySource || !gC.openingDone ||
        conversation != gC.object) {
        return false;
    }
    bool const relocating = Seconds() < gC.relocateUntilS;  // (set by ScriptBlackScreen only)
    for (Stay& st : gStay) {
        if (st.actor == actor && relocating && actor == gC.playerPawn) {
            // Shepard is the player: never put anywhere. Where the scene wants him is walked to by the simulated stick.
            gC.sceneWants = ik::Vec3{location[0], location[1], location[2]};
            gC.steerPendingS = Seconds() + 0.4;
            return true;
        }
        if (st.actor == actor && relocating) {
            // The game's own cut to a new composition (its black screen is up): the stage's place is taken (no walk across the
            // scene in plain view after the black). The game's own call is let through; where it does not move the person
            // (Kaidan and Ashley on Virmire, 2026-11-12: nothing moved them), keep-in-place puts it there on the next tick.
            if ((actor == gC.talkTo[0] || actor == gC.talkTo[1]) && std::hypot(location[0] - st.place.x, location[1] - st.place.y) > 150.0) {
                gC.talkToMovedUnderBlack = true;  // the one the player talks to is somewhere else after the black: he goes too
            }
            st.acceptUntilS = Seconds() + 0.6;
            st.relocateMark = ik::Vec3{location[0], location[1], location[2]};
            return false;
        }
        if (st.actor == actor) {
            ++gC.sourceKept;
            double const away = std::hypot(location[0] - st.place.x, location[1] - st.place.y);
            gC.sourceFarUnits = std::max(gC.sourceFarUnits, away);
            ik::Vec3 const mark{location[0], location[1], location[2]};
            // (Continuity: the move its facing came with, for the camera's cheats; Shepard's asks for the walking rule's circle.)
            st.askMs = GetTickCount64();
            st.askUnits = away;
            if (actor == gC.playerPawn) {
                gC.shepardAsk = mark;
            }
            // Asked again for the mark it is already walking to or waiting for: nothing new.
            bool const same = st.walk.Phase() != cw::WalkPhase::Idle &&
                std::hypot(location[0] - st.walk.Wanted().x, location[1] - st.walk.Wanted().y) < 30.0;
            if (away > 30.0 && !same) {
                ++st.marksAsked;
                bool const refused = st.aiRefused && std::hypot(location[0] - st.aiRefused->x, location[1] - st.aiRefused->y) < 30.0;
                // A step back or aside isn't walked (a turn to walk it and back: a pivot); far marks and steps ahead are.
                double const toMark = std::atan2(location[1] - st.place.y, location[0] - st.place.x) * kRadToDeg;
                bool const step = gSettings.walk == 1 &&
                    !cw::WalkWorthIt(away, toMark - st.shownYaw, gSettings.walkLongM * kUnitsPerMeter, gSettings.walkStepDeg);
                // The squad keeps its relaxed formation in a conversation of the circle (the stage's marks for it are the camera's
                // composition); anyone else walks to a mark that is a real move (the owner: people stay put "unless something in
                // the scene requires dynamic movement").
                bool const circle = CircleOn() && IsSquad(st.actor);
                log::Info("convo: at {:.1f} s the stage asks {} onto a mark {:.2f} m away ({} ask{} for it so far; {} speaking): withheld{}",
                    Seconds(), st.name, away / kUnitsPerMeter, st.marksAsked, st.marksAsked == 1 ? "" : "s", ShortName(gC.speaker),
                    gSettings.walk == 0 ? std::string()
                    : circle           ? std::string(" (the squad keeps its place beside you)")
                    : refused          ? std::string(" (the game's AI couldn't walk it there before)")
                    : step ? std::format(" (a step {:.0f} deg off its facing: it keeps its place)", std::abs(std::remainder(toMark - st.shownYaw, 360.0)))
                           : std::string(", a mark to walk to"));
                if (gSettings.walk != 0 && !refused && !step && !circle) {
                    st.seatYaw.reset();  // the stage's own mark: its facing, not a seat's
                    // A walk under way to another mark ends first: its AI move terminated and the counters it raised put back
                    // (retargeted in place, the next start found them raised, recorded nothing to lower, and the AI stayed on;
                    // the Codex review, 2026-11-11).
                    EndWalk(st, "retarget", "the stage asks another mark");
                    st.walk.Jump(WalkPoint(mark), WalkPoint(st.place), static_cast<double>(GetTickCount64()) / 1000.0,
                        gSettings.walkMinM * kUnitsPerMeter);
                    st.walkKind = "stage";
                    st.walkFrom = st.place;
                }
            } else if (away <= 30.0 && st.walk.Phase() == cw::WalkPhase::Waiting) {
                // Asked back onto where it stands before its walk began: the earlier mark was the camera's, not a move.
                st.walk.End();
                log::Info("convo: at {:.1f} s the stage asks {} back onto where it stands: its pending walk dropped", Seconds(), st.name);
            }
            return true;
        }
    }
    return false;
}

constexpr double kJumpUnits = 30.0;      // in one frame: a run moves under 3 units a frame at 90 Hz, a placement metres
constexpr double kStayMaxUnits = 600.0;  // farther: a scripted entrance, let through

int ToUnits(double degrees) {
    return static_cast<int>(std::lround(degrees * 65536.0 / 360.0));
}

double Seconds();

cw::Vec3 WalkPoint(ik::Vec3 v) {
    return {v.x, v.y, v.z};
}
ik::Vec3 WalkPoint(cw::Vec3 v) {
    return {v.x, v.y, v.z};
}
ue3::Vector EnginePoint(ik::Vec3 v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

// ---- The walk and the level's triggers (research/69 item 5) -------------------------------------------------------------------
// Actor.SetLocation is UWorld::FarMoveActor (0x3FFCE0), which, for an actor that collides, finds the actors it now touches
// and tells both sides, as any move does: a step into a trigger volume would fire its Kismet touch (a scene that then can't
// start during this conversation and may never fire again), a step out of a streaming volume would stream its area out. So
// a step may not change which triggers Shepard's cylinder overlaps: the triggers near the conversation are gathered (every
// Engine.Trigger and TriggerVolume whose collision is within the leash) and each step asks the engine's own point check,
// Actor.PointCheckComponent with the cylinder as a box, at both ends. The walk's own check is the shared guard's since lane WALK2
// (game/ConversationWalk: the same rule for the three games); these remain for the walk-in's mark behind a trigger.
struct TriggerNear {
    ue3::Object* actor = nullptr;
    ue3::Object* component = nullptr;
    std::string name;
};
bool Overlaps(TriggerNear const& t, ik::Vec3 at, ik::Vec3 extent) {
    ue3::Params p(ue3::runtime::Get(), gPointCheck.Get());
    if (!p.Valid() || !p.Set("InComponent", t.component) ||
        !p.Set("PointLocation", ue3::Vector{static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z)}) ||
        !p.Set("PointExtent", ue3::Vector{static_cast<float>(extent.x), static_cast<float>(extent.y), static_cast<float>(extent.z)})) {
        return false;
    }
    ue3::runtime::Call(t.actor, gPointCheck.Get(), p);
    return p.ReturnBool().value_or(false);
}

// The triggers and trigger volumes whose collision is within `reach` of `at` (a box, 400 units up and down).
std::vector<TriggerNear> TriggersNear(ik::Vec3 at, double reach);

std::vector<TriggerNear> TriggersNear(ik::Vec3 anchor, double reach) {
    std::vector<TriggerNear> found;
    if (gPointCheck.Get() == nullptr || gCollisionComponent.Get() == nullptr) {
        return found;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ik::Vec3 const box{reach, reach, 400.0};
    std::int32_t const n = r.ObjectCount();
    for (std::int32_t i = 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !(ue3::IsA(o, gTriggerClass) || ue3::IsA(o, gTriggerVolumeClass)) ||
            r.NameText(o).rfind("Default__", 0) == 0) {
            continue;
        }
        ue3::Object* const component = gCollisionComponent.Read<ue3::Object*>(o).value_or(nullptr);
        if (component == nullptr) {
            continue;
        }
        TriggerNear t{o, component, ShortName(o)};
        if (Overlaps(t, anchor, box)) {  // a component not in the world (its level hidden) answers no
            found.push_back(std::move(t));
        }
    }
    return found;
}

// The pawn's collision cylinder as a point check's extent.
ik::Vec3 PawnExtent(ue3::Object* pawn) {
    ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
    double const radius = cylinder != nullptr ? gCylinderRadius.Read<float>(cylinder).value_or(34.0f) : 34.0f;
    double const half = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder).value_or(78.0f) : 78.0f;
    return {radius, radius, half};
}

// A stage mark where a pawn standing on it is (research/110): the stage's marks lie on the floor, half a pawn's height under where
// a pawn stands on them (Ashley's culmination, 2026-12-03: her mark 81 units under her pawn), and the AI and our own walks aim at a
// pawn's centre. (The lift alone did not make her AI set off: a static mesh stood within her width of the way and the AI had no path,
// so its move state still popped at once; AiFallBack and KeepForUnseen take that case.) A mark already at a pawn's height (the
// circle's) is as it is.
ik::Vec3 OnPawnHeight(ue3::Object* pawn, ik::Vec3 const& standing, ik::Vec3 mark) {
    double const half = PawnExtent(pawn).z;
    double const below = standing.z - mark.z;
    if (below > half * 0.5 && below < half * 1.6) mark.z += half;
    return mark;
}

// (A walk-in's way to Shepard's mark stops at a trigger's edge too (the shared guard), even of a trigger the mark stands in: the
// council's podium is 13 m past one. Letting those through was written and taken out again on 2026-11-10: a second touch of a
// volume in the conversation's first ticks ended the council's hearing, and what a touch sets off is the level's to say.)

bool PutAt(ue3::Object* actor, ik::Vec3 point) {
    ue3::Params p(ue3::runtime::Get(), gSetLocation.Get());
    return p.Valid() && p.Set("NewLocation", EnginePoint(point)) && ue3::runtime::Call(actor, gSetLocation.Get(), p) &&
           p.ReturnBool().value_or(false);
}

bool WalkVelocity(ue3::Object* actor, ik::Vec3 velocity) {
    ue3::Vector* const out = gWalkVelocity.In<ue3::Vector>(actor);
    if (out == nullptr) {
        return false;  // the handle logs a missing field; the caller stands the walk down
    }
    *out = EnginePoint(velocity);
    write_journal::Wrote("ConversationWorld.walkVelocity", out, sizeof(*out));
    return true;
}

// A counter of the AI's enables raised to 1 for a walk (journalled); returns by how much.
// The game's own switch for a part of a pawn's AI (BioActorBehavior.AbilityEnable(bEnable, DT_AI, subtype), 0x9E6730 and
// AbilityEnable_AI 0x9E6770: a counter that fires the enabled or disabled event on its way through 0, which a counter written
// by hand skips: C-Sec's people entered the move state and its code never ran), `times` times. False: the function or the
// name isn't there, or a call failed (the caller then writes the counter itself).
ue3::FunctionRef gAbilityEnable{"SFXGame.BioActorBehavior.AbilityEnable"};
bool gAbilityEnableNoted = false;
bool AbilityEnable(ue3::Object* behavior, bool enable, std::wstring_view subtype, int times) {
    ue3::Function* const f = gAbilityEnable.Get();
    std::optional<ue3::Name> const name = engine::name_lookup::Find(subtype);
    if (f == nullptr || !name) {
        if (!gAbilityEnableNoted) {
            gAbilityEnableNoted = true;
            log::Warn("convo: walk: the game's AbilityEnable or the name for the AI's subtype isn't there: its counters are written instead");
        }
        return false;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    for (int i = 0; i < times; ++i) {
        ue3::Params p(r, f);
        if (!p.Valid() || !p.SetBool("bEnable", enable) || !p.Set("eEnableType", std::uint8_t{0}) || !p.Set("nmSubType", *name) ||
            !ue3::runtime::Call(behavior, f, p)) {
            return false;
        }
    }
    return true;
}

// A counter of the AI's enables raised to 1 for a walk, through the game's AbilityEnable (else written, journalled); returns
// by how much.
int RaiseAiCounter(ue3::FieldRef& field, ue3::Object* behavior, std::wstring_view subtype) {
    std::int32_t* const value = field.In<std::int32_t>(behavior);
    int const by = value != nullptr ? cw::AiEnableDeficit(*value) : 0;
    if (by == 0) {
        return 0;
    }
    if (AbilityEnable(behavior, true, subtype, by) && field.Read<std::int32_t>(behavior).value_or(0) > 0) {
        return by;
    }
    *value = 1;
    write_journal::Wrote("ConversationWorld.aiEnabled", value, sizeof(*value));
    return by;
}

void LowerAiCounter(ue3::FieldRef& field, ue3::Object* behavior, std::wstring_view subtype, int by) {
    std::int32_t* const value = by > 0 ? field.In<std::int32_t>(behavior) : nullptr;
    if (value == nullptr) {
        return;
    }
    if (AbilityEnable(behavior, false, subtype, by)) {
        return;  // by what the walk added: any change the game made meanwhile stands
    }
    *value -= by;
    write_journal::Wrote("ConversationWorld.aiEnabled", value, sizeof(*value));
}

// BioPawn.SetDesiredSpeed(speed, bForce) on a walker (game thread).
bool SetWalkerSpeed(ue3::Object* pawn, float speed, bool force) {
    ue3::Function* const f = gSetDesiredSpeed.Get();
    if (f == nullptr || pawn == nullptr || !ue3::runtime::IsAlive(pawn) || gTurnPawnClass.Get() == nullptr || !ue3::IsA(pawn, gTurnPawnClass)) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), f);
    return p.Valid() && p.Set("fDesiredSpeed", speed) && p.SetBool("bForce", force) && ue3::runtime::Call(pawn, f, p);
}

// The walk's hold on the AI let go: its counters as the level had them, its controller no longer answered for.
void ReleaseAi(Stay& st) {
    if (st.walkController != nullptr) {
        SetWalkerSpeed(st.actor, 0.0f, false);  // as the move state's own Cleanup
    }
    if (st.walkBehavior != nullptr && ue3::runtime::IsAlive(st.walkBehavior) && ue3::IsA(st.walkBehavior, gEpicBehaviorClass)) {
        LowerAiCounter(gAiAllEnabled, st.walkBehavior, L"ALL", st.allRaised);
        LowerAiCounter(gAiStackEnabled, st.walkBehavior, L"Stack", st.stackRaised);
        if (st.allRaised + st.stackRaised > 0) {
            log::Info("convo: walk: {}'s AI switched off again as the level had it", st.name);
        }
    }
    if (st.walkController != nullptr) {
        std::erase(gWalkingControllers, st.walkController);
        log::Info("convo: walk: the game mode's ban on AI movement answered {} times for {}", gAllowAnswers - st.answersAtStart, st.name);
    }
    st.walkBehavior = nullptr;
    st.walkController = nullptr;
    st.allRaised = st.stackRaised = 0;
}

void EndWalk(Stay& st, char const* event, char const* why) {
    if (st.walk.Phase() == cw::WalkPhase::Idle) {
        // Nothing under way, but whatever a walk still holds is let go (its AI counters, its move): ownership, not the phase.
        if (st.walkController != nullptr || st.walkBehavior != nullptr || st.moveAction != nullptr) {
            ReleaseAi(st);
            if (st.moveAction != nullptr && ue3::runtime::IsAlive(st.moveAction) && ue3::IsA(st.moveAction, gMoveDataClass)) {
                gMoveTerminate.WriteBool(st.moveAction, true);  // FieldRef journals the bitfield write
            }
            st.moveAction = nullptr;
        }
        return;
    }
    ReleaseAi(st);
    if (st.aiFallback) {
        SetWalkerSpeed(st.actor, 0.0f, false);  // (as the AI's move state's own Cleanup would have)
        st.aiFallback = false;
    }
    // The gesture mode the walk took away comes back however the walk ends (arrival, a stall, a cancel): left to the scene's
    // next gesture, a person whose gesture went on stayed out of its gesture branch (the Codex review, 2026-11-11).
    // Not while the conversation itself ends: the game's teardown may have ended the gesture, and putting the flag back then
    // would leave the person in the gesture branch, with no locomotion, after the scene (the second Codex review, 2026-11-11).
    if (!gTearingDown && st.gesturesLeft > 0 && ue3::runtime::IsAlive(st.actor) && !gInGestures.ReadBool(st.actor).value_or(true)) {
        gInGestures.WriteBool(st.actor, true);  // journalled by FieldRef
        log::Info("convo: walk: {} back in the conversation's gesture mode", st.name);
    }
    st.gesturesLeft = 0;
    bool const running = st.walk.Phase() == cw::WalkPhase::Walking;
    if (st.moveAction != nullptr && ue3::runtime::IsAlive(st.moveAction) && ue3::IsA(st.moveAction, gMoveDataClass)) {
        if (!gMoveTerminate.WriteBool(st.moveAction, true)) {  // FieldRef journals the bitfield write
            log::Warn("convo: walk: could not terminate {}'s AI move", st.name);
        }
    }
    if (running && ue3::runtime::IsAlive(st.actor)) {
        WalkVelocity(st.actor, {});
        if (st.method == 3) {
            if (ue3::Vector* const accel = gWalkAcceleration.In<ue3::Vector>(st.actor)) {
                *accel = {};
                write_journal::Wrote("ConversationWorld.walkAcceleration", accel, sizeof(*accel));
            }
            if (st.wasWalking) {
                gWalkIsWalking.WriteBool(st.actor, *st.wasWalking);  // journalled by FieldRef
            }
        }
        st.wasWalking.reset();
        if (auto const at = player::Location(st.actor)) {
            st.place = V(*at);
        }
    }
    log::Info("convo: walk: {} {} at {} ({}, {})", event, st.name, F(st.place),
        running ? (st.method == 1 ? "ai" : st.method == 3 ? "the engine's walking" : "slide") : "pending", why);
    if (running && !gTearingDown && (std::string_view(event) == "arrival" || std::string_view(event) == "end")) {
        gC.stanceWanted = std::format("after-{}-walk", st.name);
    }
    st.moveAction = nullptr;
    st.walk.End();
}

void EndWalks(char const* why) {
    for (Stay& st : gStay) {
        EndWalk(st, "cancel", why);
    }
}

std::string StateNameOf(ue3::Object* object);

// Returns the reason to use slide, or nullptr for a successful AI request. Game thread (camera post-handler) only.
// Whether a person's animation tree can show a walk (2026-11-11, Noveria's scientists by Han Olar: two bystanders walked into
// seats in their reference pose, arms out, feet planted, gliding 1.3 m/s): the action node (BioAnimNodeBlendByAction) plays
// "Gestures" in the gesture mode and its first child, "Posture", otherwise, where locomotion lives. People animated by gestures
// only have nothing under "Posture": out of the gesture mode they stand in the reference pose. Such a person is not walked.
// nullopt: no action node in the tree (nothing to judge by: walked as before).
ue3::ClassRef gWalkTreeBlendBase{"Engine.AnimNodeBlendBase"};
ue3::ClassRef gWalkTreeActionNode{"SFXGame.BioAnimNodeBlendByAction"};
ue3::FieldRef gWalkTreeAnimations{"Engine.SkeletalMeshComponent", "Animations"};
ue3::FieldRef gWalkTreeChildren{"Engine.AnimNodeBlendBase", "Children"};
ue3::FieldRef gWalkTreeChildAnim{gWalkTreeChildren, "Anim"};
std::optional<bool> HasPosture(ue3::Object* pawn) {
    ue3::Object* const mesh = player::Mesh(pawn);
    ue3::Object* const root = mesh != nullptr ? gWalkTreeAnimations.Read<ue3::Object*>(mesh).value_or(nullptr) : nullptr;
    std::vector<std::pair<ue3::Object*, int>> todo{{root, 0}};
    std::vector<ue3::Object const*> seen;
    while (!todo.empty() && seen.size() < 256) {
        auto const [node, depth] = todo.back();
        todo.pop_back();
        if (node == nullptr || depth > 12 || std::find(seen.begin(), seen.end(), node) != seen.end() || !ue3::runtime::IsAlive(node)) {
            continue;
        }
        seen.push_back(node);
        if (!ue3::IsA(node, gWalkTreeBlendBase)) {
            continue;
        }
        std::optional<ue3::Elements> const children = gWalkTreeChildren.ElementsOf(node, 64);
        if (!children) {
            continue;
        }
        if (ue3::IsA(node, gWalkTreeActionNode)) {
            return children->count > 0 && gWalkTreeChildAnim.Read<ue3::Object*>(children->At(0)).value_or(nullptr) != nullptr;
        }
        for (std::int32_t i = 0; i < children->count; ++i) {
            todo.emplace_back(gWalkTreeChildAnim.Read<ue3::Object*>(children->At(i)).value_or(nullptr), depth + 1);
        }
    }
    return std::nullopt;
}

char const* StartAiWalk(Stay& st) {
    if (gWalkPawnClass.Get() == nullptr || !ue3::IsA(st.actor, gWalkPawnClass)) return "actor is not an Engine.Pawn";
    if (gWalkController.Get() == nullptr) return "Engine.Pawn.Controller missing";
    ue3::Object* const ai = gWalkController.Read<ue3::Object*>(st.actor).value_or(nullptr);
    if (ai == nullptr || !ue3::runtime::IsAlive(ai)) return "no live controller";
    if (gWalkAiClass.Get() == nullptr || !ue3::IsA(ai, gWalkAiClass)) return "controller is not a BioAiController";
    // The game's AI runs no state code for a hidden pawn (C-Sec's Wrex in a plot state where his scene isn't due: the move state
    // was pushed and never began, 2026-11-11), and nobody sees a hidden person walk.
    if (gActorHidden.ReadBool(st.actor).value_or(false)) return "it is hidden";
    if (HasPosture(st.actor) == false) return "its animation tree has no walk (nothing under Posture: animated by gestures only)";
    ue3::Function* const fn = gPushMove.Get();
    if (fn == nullptr) return "PushMoveToPoint missing";
    ue3::Reflection& r = ue3::runtime::Get();
    if (r.FindFunction(r.ClassOf(ai), "PushMoveToPoint") != fn) return "controller class has no matching PushMoveToPoint";
    if (gMoveDataClass.Get() == nullptr || gMoveTerminate.Get() == nullptr) return "AI move termination reflection missing";
    ue3::Params p(r, fn);
    ik::Vec3 const target = OnPawnHeight(st.actor, st.place, WalkPoint(st.walk.Wanted()));  // (on the floor it is unreachable)
    if (!p.Valid() || !p.Set("vLoc", EnginePoint(target)) || !p.Set("PointTolerance", 10.0f) ||
        !p.SetBool("bWalking", true) || !p.SetBool("bRequiresPrecisionMovement", true) || p.ReturnSpec() == nullptr ||
        p.ReturnSpec()->size != static_cast<std::int32_t>(sizeof(ue3::Object*))) return "PushMoveToPoint parameter lookup failed";
    ue3::Object* const behavior = gBioComponent.Read<ue3::Object*>(st.actor).value_or(nullptr);
    if (behavior == nullptr || !ue3::runtime::IsAlive(behavior) || gEpicBehaviorClass.Get() == nullptr ||
        !ue3::IsA(behavior, gEpicBehaviorClass) || gAiAllEnabled.Get() == nullptr || gAiStackEnabled.Get() == nullptr) {
        return "no BioEpicPawnBehavior with the AI's enable counters";
    }
    if (!gAllowAnswerable || !engine::call_function::Installed()) {
        return "the game mode's ban on AI movement can't be answered (no CallFunction hook)";
    }
    // The AI's hold for the walk, before the move is asked (its native checks the counters at once).
    st.walkBehavior = behavior;
    int const allWas = gAiAllEnabled.Read<std::int32_t>(behavior).value_or(0);
    int const stackWas = gAiStackEnabled.Read<std::int32_t>(behavior).value_or(0);
    st.allRaised = RaiseAiCounter(gAiAllEnabled, behavior, L"ALL");
    st.stackRaised = RaiseAiCounter(gAiStackEnabled, behavior, L"Stack");
    st.walkController = ai;
    st.answersAtStart = gAllowAnswers;
    gWalkingControllers.push_back(ai);
    if (st.allRaised + st.stackRaised > 0) {
        log::Info("convo: walk: {}'s AI switched on for the walk (the level had it off: ALL {}, Stack {})", st.name, allWas, stackWas);
    }
    char const* why = nullptr;
    if (gSettings.walkLog) {
        log::Info("convo: walk: {}'s controller is in state {} before its move", st.name, StateNameOf(ai));
    }
    if (double const lifted = target.z - WalkPoint(st.walk.Wanted()).z; lifted > 0.5) {
        log::Info("convo: walk: {}'s mark lies on the floor: the game's AI is given it {:.0f} units up, where a pawn stands on it", st.name,
            lifted);
    }
    if (!ue3::runtime::Call(ai, fn, p)) {
        why = "PushMoveToPoint call failed";
    } else {
        st.moveAction = p.Return<ue3::Object*>().value_or(nullptr);
        if (st.moveAction == nullptr || !ue3::runtime::IsAlive(st.moveAction)) {
            why = "PushMoveToPoint returned no live move action";
        } else if (!ue3::IsA(st.moveAction, gMoveDataClass)) {
            why = "PushMoveToPoint returned an unexpected action class";
        }
    }
    if (why != nullptr) {
        st.moveAction = nullptr;
        ReleaseAi(st);
    }
    return why;
}

// worldWalkLog: whether a walker's legs walk. Its ankles in its mesh's own space ten times a second for the walk's first
// 3 s: a walk cycle swings them forward and back in turn (tens of units), a glide in a standing pose keeps them still.
std::map<ue3::Object const*, std::pair<int, int>> gAnkleBones;  // skeletal mesh asset -> its left and right ankle (-1: none)
ue3::FunctionRef gForceSkelUpdate{"Engine.SkeletalMeshComponent.ForceSkelUpdate"};  // a mesh out of view isn't posed by itself
void TraceGait(Stay& st, double nowS, double startS) {
    ue3::Object* const mesh = player::Mesh(st.actor);
    ue3::Object* const asset = mesh != nullptr ? player::SkeletalMesh(mesh) : nullptr;
    if (asset == nullptr) {
        return;
    }
    auto it = gAnkleBones.find(asset);
    if (it == gAnkleBones.end()) {
        std::pair<int, int> bones{-1, -1};
        if (auto const skeleton = engine::skeleton::ReadRefSkeleton(mesh)) {
            for (std::size_t i = 0; i < skeleton->names.size(); ++i) {
                std::string const name = ini::Lower(skeleton->names[i]);
                if (name == "leftankle") bones.first = static_cast<int>(i);
                if (name == "rightankle") bones.second = static_cast<int>(i);
            }
        }
        it = gAnkleBones.emplace(asset, bones).first;
    }
    if (ue3::Function* const force = gForceSkelUpdate.Get()) {
        ue3::Params parms(ue3::runtime::Get(), force);
        ue3::runtime::Call(mesh, force, parms);  // the pose as of now, wherever the view points (game thread)
    }
    auto const bases = engine::skeleton::SpaceBases(mesh);
    auto at = [&](int bone) -> std::optional<ik::Vec3> {
        if (bone < 0 || static_cast<std::size_t>(bone) >= bases.size()) return std::nullopt;
        return engine::skeleton::ToTransform(bases[static_cast<std::size_t>(bone)]).translation;
    };
    auto const left = at(it->second.first);
    auto const right = at(it->second.second);
    auto const velocity = gWalkVelocity.Read<ue3::Vector>(st.actor);
    if (!left || !right) {
        return;
    }
    log::Info("convo: walk: gait {} +{:.1f} s: ankles L ({:.0f}, {:.0f}, {:.0f}) R ({:.0f}, {:.0f}, {:.0f}), apart {:.0f}; speed {:.0f} u/s",
        st.name, nowS - startS, left->x, left->y, left->z, right->x, right->y, right->z, ik::Length(*left - *right),
        velocity ? std::hypot(velocity->x, velocity->y) : -1.0);
}

// worldWalkLog: the walker's animation tree as it stands (each blend's children and weights, each sequence's animation, rate
// and time), as text: what the conversation has the body play while it is moved.
ue3::ClassRef gTreeBlendBase{"Engine.AnimNodeBlendBase"};
ue3::ClassRef gTreeSequence{"Engine.AnimNodeSequence"};
ue3::FieldRef gTreeAnimations{"Engine.SkeletalMeshComponent", "Animations"};
ue3::FieldRef gTreeNodeName{"Engine.AnimNode", "NodeName"};
ue3::FieldRef gTreeChildren{"Engine.AnimNodeBlendBase", "Children"};
ue3::FieldRef gTreeChildName{gTreeChildren, "Name"};
ue3::FieldRef gTreeChildAnim{gTreeChildren, "Anim"};
ue3::FieldRef gTreeChildWeight{gTreeChildren, "Weight"};
ue3::FieldRef gTreeSeqName{"Engine.AnimNodeSequence", "AnimSeqName"};
ue3::FieldRef gTreeSeqRate{"Engine.AnimNodeSequence", "Rate"};
ue3::FieldRef gTreeSeqTime{"Engine.AnimNodeSequence", "CurrentTime"};
ue3::FieldRef gTreeSeqPlaying{"Engine.AnimNodeSequence", "bPlaying"};
void DumpTree(ue3::Object* node, int depth, std::vector<ue3::Object const*>& seen, std::string& out) {
    if (node == nullptr || depth > 24 || seen.size() > 400 || std::find(seen.begin(), seen.end(), node) != seen.end()) {
        return;
    }
    seen.push_back(node);
    ue3::Reflection& r = ue3::runtime::Get();
    auto text = [&](std::optional<ue3::Name> n) { return n ? r.ToString(*n) : std::string("?"); };
    std::string const name = text(gTreeNodeName.Read<ue3::Name>(node));
    std::string const pad(static_cast<std::size_t>(depth) * 2, ' ');
    std::string const cls = r.ToString(r.NameOf(r.ClassOf(node)));
    if (ue3::IsA(node, gTreeSequence)) {
        out += std::format("{}{} [{}] seq {} rate {:.2f} t {:.2f} {}\n", pad, name, cls, text(gTreeSeqName.Read<ue3::Name>(node)),
            gTreeSeqRate.Read<float>(node).value_or(-1.0f), gTreeSeqTime.Read<float>(node).value_or(-1.0f),
            gTreeSeqPlaying.ReadBool(node).value_or(false) ? "playing" : "stopped");
        return;
    }
    out += std::format("{}{} [{}]\n", pad, name, cls);
    if (!ue3::IsA(node, gTreeBlendBase)) {
        return;
    }
    if (std::optional<ue3::Elements> const children = gTreeChildren.ElementsOf(node, 64)) {
        for (std::int32_t i = 0; i < children->count; ++i) {
            float const weight = gTreeChildWeight.Read<float>(children->At(i)).value_or(-1.0f);
            std::string const child = text(gTreeChildName.Read<ue3::Name>(children->At(i)));
            out += std::format("{}  - child {} '{}' weight {:.2f}\n", pad, i, child, weight);
            if (weight > 0.001f || i == 0) {  // what shows (an additive node's base input reads weight 0 and always shows)
                DumpTree(gTreeChildAnim.Read<ue3::Object*>(children->At(i)).value_or(nullptr), depth + 2, seen, out);
            }
        }
    }
}

// worldWalkLog: what holds an AI walk still, 1 s in: the controller's state and both objects' properties, to a file each.
ue3::FunctionRef gGetStateName{"Core.Object.GetStateName"};
std::string StateNameOf(ue3::Object* object) {
    ue3::Reflection& r = ue3::runtime::Get();
    if (ue3::Function* const f = gGetStateName.Get(); f != nullptr && object != nullptr && r.IsAlive(object)) {
        ue3::Params p(r, f);
        if (p.Valid() && ue3::runtime::Call(object, f, p)) {
            return r.ToString(p.Return<ue3::Name>().value_or(ue3::Name{}));
        }
    }
    return "?";
}

void ProbeWalk(Stay& st) {
    st.probeS = 0.0;
    ue3::Reflection& r = ue3::runtime::Get();
    std::string const state = StateNameOf(st.walkController);
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) {
        return;
    }
    std::filesystem::path const folder = std::filesystem::path(buffer) / L"MEVR" / L"walk-probe";
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    auto write = [&](ue3::Object* o, char const* what) {
        if (o == nullptr || !r.IsAlive(o)) {
            return;
        }
        std::filesystem::path const file = folder / std::format("{}-{}-{}.json", st.name, what, GetTickCount64());
        if (FILE* out = _wfopen(file.c_str(), L"wb")) {
            std::string const text = galaxy_dump::Props(o);
            std::fwrite(text.data(), 1, text.size(), out);
            std::fclose(out);
        }
    };
    write(st.actor, "pawn");
    write(st.walkController, "controller");
    write(st.walkBehavior, "behavior");
    if (ue3::Object* const mesh = player::Mesh(st.actor)) {
        std::string tree;
        std::vector<ue3::Object const*> seen;
        DumpTree(gTreeAnimations.Read<ue3::Object*>(mesh).value_or(nullptr), 0, seen, tree);
        std::filesystem::path const file = folder / std::format("{}-tree-{}.txt", st.name, GetTickCount64());
        if (FILE* out = _wfopen(file.c_str(), L"wb")) {
            std::fwrite(tree.data(), 1, tree.size(), out);
            std::fclose(out);
        }
    }
    log::Info("convo: walk: {} 1 s into its AI walk: the controller's state {}, the properties in {}", st.name, state, ini::Utf8(folder));
}

// BioAiController.DoesGameModeAllowMovement (and the henchman's): true for a controller walking one of ours, so the game's
// ShouldCancelMove keeps its move in the conversation mode. Game thread (the script VM).
bool OnAllowMovement(ue3::Object* context, ue3::Function* /*function*/, ue3::Function* /*caller*/, std::uint8_t* /*locals*/,
    void* result) {
    if (result == nullptr || gWalkingControllers.empty() ||
        std::find(gWalkingControllers.begin(), gWalkingControllers.end(), context) == gWalkingControllers.end()) {
        return false;
    }
    *static_cast<std::uint32_t*>(result) = 1;
    ++gAllowAnswers;
    return true;
}

// A stage's mark the person couldn't walk to (the game's AI refused, and the engine's walking couldn't make it or nothing a person's
// width gets through): taken once the person is out of the player's sight, as worldRestageMoves takes a stage's mark at a walk's
// start (never a move in view), the conversation's owner too (research/110: Ashley's culmination, 2026-12-03, left at the door of
// Shepard's quarters 6.98 m from her mark). Not the squad's places, a circle's or a seat's.
void KeepForUnseen(Stay& st, ik::Vec3 const& mark) {
    std::string_view const kind = st.walkKind != nullptr ? st.walkKind : "";
    if (!RestageOn() || IsSquad(st.actor) || (kind != "stage" && kind != "kept")) return;
    st.unseenMark = mark;
    log::Info("convo: walk: {}'s mark {:.2f} m away is taken once it is out of the player's sight (worldRestageMoves; research/110)",
        st.name, Dist(st.place, mark) / kUnitsPerMeter);
}

// Each tick while no walk runs: out of the player's sight now, it is put on that mark (its facing the stage's, applied with the ask).
void TakeUnseenMark(Stay& st) {
    if (!st.unseenMark || st.walk.Phase() != cw::WalkPhase::Idle) return;
    if (!RestageOn()) {
        st.unseenMark.reset();
        return;
    }
    if (!OutOfSight(st.actor, st.place).value_or(false)) return;
    ik::Vec3 const mark = *st.unseenMark;
    double const away = Dist(st.place, mark);
    st.unseenMark.reset();
    if (!PutAt(st.actor, OnPawnHeight(st.actor, st.place, mark))) {
        log::Info("convo: walk: {}'s mark {:.2f} m away could not be taken out of sight (SetLocation refused): it stays", st.name,
            away / kUnitsPerMeter);
        return;
    }
    if (auto const now = player::Location(st.actor)) st.place = V(*now);
    NotePlaceUnseen(st.actor);
    ++gUnseenTaken;
    if (st.walkFacing) st.facingGoal = *st.walkFacing;
    log::Info("convo: walk: {} put on its mark {:.2f} m away once out of the player's sight: its walk couldn't be made "
        "(worldRestageMoves; research/110)", st.name, away / kUnitsPerMeter);
}

// Advances a walk and returns whether its travel heading owns the turn this frame.
// The game's AI refused a walk (it never set off in its first second, or stood 2 s): the engine's walking takes the rest (method 3:
// the pawn on the ground with an acceleration toward the mark, its own legs walking as the AI's would) when a person's width gets
// through (else, and when the engine's walking stalls too, KeepForUnseen). research/110: Ashley's culmination (2026-12-03), left at
// the door when her AI popped its move at once. False: not taken over.
bool AiFallBack(Stay& st, ik::Vec3 const& mark, double nowS, std::string const& why) {
    auto const physics = gWalkPhysics.Read<std::uint8_t>(st.actor);
    if (!physics || *physics != 1 || gWalkAcceleration.In<ue3::Vector>(st.actor) == nullptr) {
        log::Info("convo: walk: {}: {}; not on the ground under the engine's walking (physics {}): it stays", st.name, why,
            physics ? static_cast<int>(*physics) : -1);
        return false;
    }
    ik::Vec3 const to = OnPawnHeight(st.actor, st.place, mark);
    // Could the person get through: a box nearly its width swept at its centre's height, its lower half off the floor (a step or a
    // threshold passes). A line at 30 units said clear for Ashley, and her walk stopped 1.3 m in, 5.7 m short (research/110).
    ik::Vec3 const size = PawnExtent(st.actor);
    ue3::Vector const box{static_cast<float>(size.x * 0.9), static_cast<float>(size.y * 0.9), static_cast<float>(size.z * 0.5)};
    conversation_walk::Blocker const wall = conversation_walk::BlockerBetween(st.actor, EnginePoint(st.place), EnginePoint(to), box);
    if (!wall.name.empty()) {
        log::Info("convo: walk: {}: {}; {} stands in a person's way ({:.2f} m on): not walked", st.name, why, wall.name,
            wall.units / kUnitsPerMeter);
        return false;
    }
    if (st.moveAction != nullptr && ue3::runtime::IsAlive(st.moveAction) && ue3::IsA(st.moveAction, gMoveDataClass)) {
        gMoveTerminate.WriteBool(st.moveAction, true);  // FieldRef journals the bitfield write
    }
    st.moveAction = nullptr;
    ReleaseAi(st);
    st.method = 3;
    st.aiFallback = true;
    st.wasWalking = gWalkIsWalking.ReadBool(st.actor);
    gWalkIsWalking.WriteBool(st.actor, true);  // the walking pace (GroundSpeed x WalkingPct)
    SetWalkerSpeed(st.actor, 1.0f, false);
    st.progressFrom = st.place;
    st.progressS = nowS;
    st.deadlineS = nowS + Dist(st.place, mark) / st.speedUnitsPerS + 3.0;
    ++gAiFellBack;
    log::Info("convo: walk: {}: {}; the engine's walking takes the rest, {:.2f} m (its legs walk; research/110)", st.name, why,
        Dist(st.place, mark) / kUnitsPerMeter);
    return true;
}

bool WalkToMark(Stay& st, ik::Vec3 previousKept, double nowS, double dt, double& heading) {
    if (st.walk.Phase() == cw::WalkPhase::Waiting) {
        // Both methods need to zero velocity on exit and face the travel direction. Missing reflection leaves normal stay on.
        if (gWalkVelocity.In<ue3::Vector>(st.actor) == nullptr || gSetRotation.Get() == nullptr) {
            EndWalk(st, "end", "walk reflection missing; keeping in place");
            return false;
        }
        // Continuity (lane ME1CONT; worldRestageMoves): a stage's mark the person would walk to (the stage's or a placement kept back,
        // not the circle's, the squad's, a seat's, nor the owner's) taken at once while out of the player's sight; seen, it waits for
        // the settle (worldWalkSettleS) and is walked to as before. Never a teleport in view.
        if (RestageOn() && (std::string_view(st.walkKind) == "stage" || std::string_view(st.walkKind) == "kept") &&
            st.actor != gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr) && !IsSquad(st.actor) &&
            Dist(st.place, WalkPoint(st.walk.Wanted())) >= gSettings.walkMinM * kUnitsPerMeter &&
            OutOfSight(st.actor, st.place).value_or(false)) {
            ik::Vec3 const mark = WalkPoint(st.walk.Wanted());
            double const away = Dist(st.place, mark);
            bool const put = PutAt(st.actor, mark);
            if (auto const now = player::Location(st.actor); put && now) {
                st.place = V(*now);  // (its facing: the stage's, applied with the ask; the facing rule's from here)
                NotePlaceUnseen(st.actor);
                log::Info("convo: walk: {} put on its mark {:.2f} m away at once, out of the player's sight (worldRestageMoves)", st.name,
                    away / kUnitsPerMeter);
            } else {
                log::Info("convo: walk: {}'s mark {:.2f} m away could not be taken out of sight (SetLocation refused): walked as before",
                    st.name, away / kUnitsPerMeter);
            }
            if (put) {
                st.walk.End();
                return false;
            }
        }
        if (st.walk.StartIfSettled(WalkPoint(st.place), nowS, gSettings.walkSettleS, gSettings.walkMinM * kUnitsPerMeter)) {
            previousKept = st.place;  // start from the actor's actual place when the wait finishes
            st.unseenMark.reset();    // (a new walk: an earlier mark it couldn't make is the stage's past)
            st.method = st.requestedMethod = gSettings.walk;
            st.speedUnitsPerS = gSettings.walkSpeedMS * kUnitsPerMeter;
            double const distance = Dist(st.place, WalkPoint(st.walk.Wanted()));
            st.deadlineS = nowS + distance / st.speedUnitsPerS + 3.0;
            if (gSettings.walk == 1) {
                st.deadlineS += distance / st.speedUnitsPerS + 2.0;  // the AI's path may go round things, and it starts and stops
            }
            if (st.method == 1) {
                st.progressFrom = st.place;  // a walk the AI doesn't move within a second slides the rest (below)
                st.progressS = nowS;
                if (char const* why = StartAiWalk(st)) {
                    // A glide with the feet planted looks worse than staying: the person keeps its place (worldWalk = 2 slides).
                    log::Info("convo: walk: {} ai unavailable: {}; it stays where it stands", st.name, why);
                    ++gAiStalled;
                    st.aiRefused = WalkPoint(st.walk.Wanted());
                    KeepForUnseen(st, *st.aiRefused);
                    st.walk.End();
                    return false;
                } else if (gSettings.walkLog) {
                    st.probeS = nowS + 1.0;  // (the slide too, below)
                    log::Info("convo: walk: {}", call_trace::Start(4.0, {"InitState", "PointReachable", "FindPathTo", "GetNextPathNode",
                        "PrecisionMoveTo", "ReachedDestination", "GetMoveTolerance", "NeedPrecisionMovement", "LeaderCanITeleport",
                        "HandleTeleport", "CanUseStack", "PopState", "MoveTo"}));
                }
            }
            if (st.method == 3) {
                // The engine walks it: a pawn on the ground (PHYS_Walking) with an acceleration field. Its facing as the stage
                // left it (the withheld placement applied it) is where it ends up.
                auto const physics = gWalkPhysics.Read<std::uint8_t>(st.actor);
                if (!physics || *physics != 1 || gWalkAcceleration.In<ue3::Vector>(st.actor) == nullptr) {
                    st.method = 2;
                    log::Info("convo: walk: {} not on the ground under the engine's walking (physics {}): sliding instead", st.name,
                        physics ? static_cast<int>(*physics) : -1);
                } else {
                    st.wasWalking = gWalkIsWalking.ReadBool(st.actor);
                    gWalkIsWalking.WriteBool(st.actor, true);  // the walking pace (GroundSpeed x WalkingPct)
                    st.progressFrom = st.place;
                    st.progressS = nowS;
                }
            }
            if (st.seatYaw) {
                st.walkFacing = *st.seatYaw;  // a seat in view: the group's middle
            } else if (auto const rot = player::Rotation(st.actor)) {
                st.walkFacing = YawDeg(*rot);
            }
            ++gC.walks;
            st.gesturesLeft = 0;
            st.gaitStartS = nowS;
            st.gaitS = gSettings.walkLog ? nowS : 0.0;
            if (gSettings.walkLog && st.probeS == 0.0) {
                st.probeS = nowS + 1.0;
            }
            log::Info("convo: walk: start {} from {} to {}, {:.2f} m, method {}", st.name, F(st.place),
                F(WalkPoint(st.walk.Wanted())), distance / kUnitsPerMeter, st.method == 1 ? "ai" : st.method == 3 ? "the engine's walking" : "slide");
        } else if (st.walk.Phase() == cw::WalkPhase::Idle) {
            log::Info("convo: walk: cancel {} pending mark: already within worldWalkMinM", st.name);
        }
    }
    if (st.walk.Phase() != cw::WalkPhase::Walking) return false;
    if (gSettings.walkGestures && gTurnPawnClass.Get() != nullptr && ue3::IsA(st.actor, gTurnPawnClass) &&
        gInGestures.ReadBool(st.actor).value_or(false)) {
        gInGestures.WriteBool(st.actor, false);  // journalled by FieldRef
        if (st.gesturesLeft++ == 0) {
            log::Info("convo: walk: {} leaves the conversation's gesture mode for its walk (its legs walk)", st.name);
        }
    }
    if (gSettings.walkLog && st.gaitS > 0.0 && nowS >= st.gaitS) {
        TraceGait(st, nowS, st.gaitStartS);
        st.gaitS = nowS - st.gaitStartS < 3.0 ? nowS + 0.1 : 0.0;
    }
    if (st.method == 1 && st.walkController != nullptr) {
        SetWalkerSpeed(st.actor, 1.0f, false);  // the paused controller's speed, each tick (the game may zero it again)
    }
    if (st.probeS > 0.0 && nowS >= st.probeS) {
        ProbeWalk(st);
    }
    ik::Vec3 const mark = WalkPoint(st.walk.Wanted());
    if (st.method == 1) {
        // The game's AI walks it (its own locomotion: start, walk cycle, stop). Its place is what the AI made; it arrives within
        // the move's own tolerance (20 units, the state's GetMoveTolerance), measured on the floor (the stage's mark lies lower).
        auto const actual = player::Location(st.actor);
        if (!actual) {
            EndWalk(st, "end", "actor location lookup failed");
            return false;
        }
        st.place = V(*actual);
        double const flat = std::hypot(mark.x - st.place.x, mark.y - st.place.y);
        if (flat <= kAiArriveUnits) {
            EndWalk(st, "arrival", std::format("reached the mark by the game's AI, {:.2f} m from it", flat / kUnitsPerMeter).c_str());
            if (st.walkFacing) {
                st.facingGoal = *st.walkFacing;  // the stage's facing for the mark, as a turn
            }
            return false;
        }
        // (Its first second: an AI that walks sets off within a third of one, BioPawn_7 2026-12-03; one that popped its move never
        // does.)
        bool const first = st.progressS == st.gaitStartS;
        if (nowS - st.progressS >= (first ? 1.0 : kAiStallS)) {
            if (std::hypot(st.place.x - st.progressFrom.x, st.place.y - st.progressFrom.y) < 8.0) {
                // The AI holds still (C-Sec's Wrex, 2026-11-11: its move timed out without its loop running; Ashley's culmination,
                // 2026-12-03: its move popped at once): the engine's walking takes the rest; else it stays where it got to, as a
                // glide with planted feet would look worse.
                if (AiFallBack(st, mark, nowS, first ? std::string("the game's AI didn't set off in its first second")
                                                     : std::format("the game's AI didn't move it 8 units in {:.1f} s", nowS - st.progressS))) {
                    return true;
                }
                ++gAiStalled;
                st.aiRefused = mark;
                KeepForUnseen(st, mark);
                EndWalk(st, "end", std::format("the game's AI didn't move it 8 units in {:.1f} s; it stays here", nowS - st.progressS).c_str());
                return false;
            }
            st.progressFrom = st.place;
            st.progressS = nowS;
        }
    }
    ik::Vec3 const travel = mark - st.place;
    if (st.method == 2 && Dist(st.place, mark) <= 0.01) {
        // The AI has a small point tolerance; settle its last centimetres onto the exact mark if collision permits it.
        if (PutAt(st.actor, mark)) {
            auto const actual = player::Location(st.actor);
            if (actual) st.place = V(*actual);
            if (Dist(st.place, mark) <= 0.01) {
                EndWalk(st, "arrival", "reached the mark");
                if (st.method == 1 && st.walkFacing) {
                    st.facingGoal = *st.walkFacing;  // the stage's facing for the mark, as a turn
                }
                return false;
            }
        }
    }
    if (nowS >= st.deadlineS) {
        EndWalk(st, "end", "distance / speed + 3 s elapsed; staying here");
        return false;
    }
    if (std::hypot(travel.x, travel.y) > 0.01) heading = std::atan2(travel.y, travel.x) * kRadToDeg;
    if (st.method == 3) {
        // The engine walks it: acceleration along the floor toward the mark each tick; its place is what the physics made.
        auto const actual = player::Location(st.actor);
        if (!actual) {
            EndWalk(st, "end", "actor location lookup failed");
            return false;
        }
        st.place = V(*actual);
        double const flat = std::hypot(mark.x - st.place.x, mark.y - st.place.y);
        if (flat <= 25.0) {
            EndWalk(st, "arrival", "reached the mark (the engine's walking)");
            if (st.walkFacing) {
                st.facingGoal = *st.walkFacing;  // the stage's facing for the mark, as a turn
            }
            return false;
        }
        if (st.aiFallback) {
            SetWalkerSpeed(st.actor, 1.0f, false);  // (the AI's move left its speed at 0: the walking pace, each tick)
        }
        if (nowS - st.progressS >= 0.75) {
            if (st.aiFallback && Dist(st.place, st.progressFrom) < 8.0) {
                // Taken over from the AI, and the engine's walking doesn't move it either: it stays (no glide with planted feet).
                ++gAiStalled;
                st.aiRefused = mark;
                KeepForUnseen(st, mark);
                EndWalk(st, "end", std::format("the engine's walking didn't move it 8 units in {:.2f} s either; it stays here",
                    nowS - st.progressS).c_str());
                return false;
            }
            if (Dist(st.place, st.progressFrom) < 8.0) {
                // Nothing moves it (blocked, or its own code holds it): the rest by sliding.
                log::Info("convo: walk: {} didn't move under the engine's walking in {:.2f} s ({:.0f} units): sliding the rest", st.name,
                    nowS - st.progressS, Dist(st.place, st.progressFrom));
                if (ue3::Vector* const accel = gWalkAcceleration.In<ue3::Vector>(st.actor)) {
                    *accel = {};
                    write_journal::Wrote("ConversationWorld.walkAcceleration", accel, sizeof(*accel));
                }
                if (st.wasWalking) {
                    gWalkIsWalking.WriteBool(st.actor, *st.wasWalking);
                    st.wasWalking.reset();
                }
                st.method = 2;
                return true;
            }
            st.progressFrom = st.place;
            st.progressS = nowS;
        }
        double const rate = static_cast<double>(gWalkAccelRate.Read<float>(st.actor).value_or(2048.0f));
        if (ue3::Vector* const accel = gWalkAcceleration.In<ue3::Vector>(st.actor)) {
            accel->x = static_cast<float>((mark.x - st.place.x) / flat * rate);
            accel->y = static_cast<float>((mark.y - st.place.y) / flat * rate);
            accel->z = 0.0f;
            write_journal::Wrote("ConversationWorld.walkAcceleration", accel, sizeof(*accel));
        }
        gWalkIsWalking.WriteBool(st.actor, true);
        return true;
    }
    if (st.method == 2 && dt > 0.0) {
        // Velocity can also be integrated by the engine between camera updates. Step from the previous DRAWN/kept place,
        // so that engine motion and our SetLocation together advance one speed * dt, rather than doubling the slide speed.
        ik::Vec3 const before = previousKept;
        cw::WalkStep const step = cw::StepTowardMark(WalkPoint(before), st.walk.Wanted(), st.speedUnitsPerS, dt);
        bool const moved = PutAt(st.actor, WalkPoint(step.place));
        auto const actual = player::Location(st.actor);
        if (!actual) {
            EndWalk(st, "end", "actor location lookup failed");
            return false;
        }
        st.place = V(*actual);  // collision can refuse or shorten SetLocation: never assume we reached the requested point
        if (!WalkVelocity(st.actor, (st.place - before) * (1.0 / dt))) {
            EndWalk(st, "end", "velocity lookup failed");
            return false;
        }
        if (moved && Dist(st.place, mark) <= 0.01) EndWalk(st, "arrival", "reached the mark");
    }
    return true;
}

// After the frame's draw (the mod's tick): anyone still away from where we keep them was moved after this tick's camera update,
// so the drawn frame showed the jump. Undone at the next camera update; counted to measure whether the camera update is early
// enough.
int gDrawnJumps = 0;
void CheckDrawn() {
    for (Stay const& st : gStay) {
        auto const at = st.actor != nullptr && ue3::runtime::IsAlive(st.actor) ? player::Location(st.actor) : std::nullopt;
        if (at && Dist(V(*at), st.place) > kJumpUnits && Dist(V(*at), st.place) < kStayMaxUnits) {
            ++gDrawnJumps;
            log::Info("convo: a jump of {:.2f} m reached a drawn frame (after the camera update)", Dist(V(*at), st.place) / kUnitsPerMeter);
        }
    }
}

// The game's own turn on the spot (BioPawn.RequestTurnInPlace, a native: the pawn turns to the rotation with its turn
// animation). False: not a BioPawn, the function not found, or the game refused.
int gGameTurnFails = 0;  // turns asked of the game that came to nothing, this session: after two, ours
// The pawn's desired rotation (its physics turns it there at its own rate; `force`: at once).
bool SetDesired(ue3::Object* actor, ue3::Rotator const& now, double yawDeg, bool force) {
    ue3::Function* const fn = gSetDesiredRotation.Get();
    if (fn == nullptr || gTurnPawnClass.Get() == nullptr || !ue3::IsA(actor, gTurnPawnClass)) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    ue3::Rotator r = now;
    r.yaw = ToUnits(yawDeg);
    if (!p.Valid() || !p.Set("rDesiredRotation", r) || !p.SetBool("bForce", force)) {
        return false;
    }
    ue3::runtime::Call(actor, fn, p);
    return true;
}

bool RequestTurn(ue3::Object* actor, ue3::Rotator const& now, double yawDeg) {
    if (gSettings.turnWay == 0) {
        return SetDesired(actor, now, yawDeg, false);
    }
    ue3::Function* const fn = gRequestTurn.Get();
    if (fn == nullptr || gTurnPawnClass.Get() == nullptr || !ue3::IsA(actor, gTurnPawnClass)) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    ue3::Rotator r = now;
    r.yaw = ToUnits(yawDeg);
    if (!p.Valid() || !p.Set("rDesDir", r)) {
        return false;
    }
    ue3::runtime::Call(actor, fn, p);
    return p.ReturnBool().value_or(false);
}

// ---- Heads that look past the player (research/69 "Heads that look past the player", 2026-11-12; the owner: "Are there
// conflicts with where their heads are pointed during conversation?") -------------------------------------------------------
// A head's look-at chain (BioPawnLookAtController) aims at its target's head bone. Where the player's view and Shepard's body are
// one (most scenes) that is the player's eyes; in a walk-in by the view (Khalisah's interview, Girard: his mark inside a trigger)
// Shepard's body stays on his mark, metres from the player, and every head the game or our own rules turn to "Shepard" looked
// at the empty mark: Khalisah's body re-faced the player while her head stayed 83 degrees off him (2026-11-12). While his body is
// away, a look-at target of the game's own kind (SFXGame.BioLookAtTarget, spawned once, kept at the player's eyes) takes his
// place: our looks at the player are given to it, the game's own looks at Shepard are moved to it at their own rank, and they go
// back to him when his body is with the player again or the conversation ends. GameLookTarget reports it as the player.
ue3::ClassRef gEyesClass{"SFXGame.BioLookAtTarget"};
ue3::FunctionRef gActorSpawn{"Engine.Actor.Spawn"};
ue3::FunctionRef gActorDestroy{"Engine.Actor.Destroy"};
ue3::FieldRef gActorStatic{"Engine.Actor", "bStatic"};
ue3::FieldRef gActorNoDelete{"Engine.Actor", "bNoDelete"};
ue3::Object* gEyes = nullptr;     // the target at the player's eyes (alive across conversations, made again after a level change)
bool gEyesOn = false;             // this tick: Shepard's body is away and the eyes stand in for him
bool gEyesFailed = false;         // could not be made (logged once)
std::map<ue3::Object*, bool> gEyesLogged;  // whose look was moved (logged once a conversation)
// Where the player's eyes are drawn this tick: the held place moved by the host's render-side view offset (Halcyon's camera
// offset, the "view back" framing and the lean: 0.43 m behind and 0.18 m below the held place with the shipped settings) and
// the head's tracking, as the tick's frame maps it (the frame arm IK and body follow put the body under). Not the held place:
// that is the game's camera, which the engine culls with (research/69 "Heads at the drawn eyes", 2026-11-12).
std::optional<ik::Vec3> gDrawnEyes;

ik::Vec3 PlayerEyes() {
    return gDrawnEyes.value_or(gC.hold);  // (before the host shows the world: the held place)
}

// ---- The player's head drives Shepard (the owner's "Your head drives him", 2026-11-20; research/69 item 45, research/
// le2-conversations-in-world.md section 13; core cw::StepHeadDrive, the sequels' rule): in a held moment or a conversation shown
// in the world with the view with him (not detached: his pawn under the view), not seated and not under a dip, arm IK drives his
// body by the player's head (BodyAway's headDrives: the view's frame whatever his animated head does, the torso's wider bend);
// his arms stay on the controllers as before. Where the body can't reach (his drawn head more than 0.6 m flat from the drawn eyes
// for 0.25 s) his pawn is hidden for the player, shown again within 0.4 m for 0.25 s; hidden, his mesh is posed each tick.
// Before, a moment's view with him left the body to the animation once his animated head was 0.75 m from the view (arm IK's
// third person), and only a pawn the view walked away from was hidden.
struct HeadDriveMe1 {
    cw::HeadDriveState state;
    bool drive = false;
    bool hid = false;          // his pawn hidden by this rule
    std::uint32_t scene = 0;
    char const* kind = "";
    std::uint64_t ms = 0;
    std::uint32_t cutSeen = 0;
    std::uint64_t cutMs = 0;
    double gapM = std::numeric_limits<double>::quiet_NaN();
    double maxGapM = 0.0;
    double drivenS = 0.0;
    double hiddenS = 0.0;
    unsigned hides = 0;
    bool driveLogged = false;
};
HeadDriveMe1 gHd;
std::optional<bool> gHeadDriveOverride;  // `mevr convo headdrive on|off` (a test's switch); none: the rule (on)

void ShowForHeadDrive(ue3::Object* pawn) {
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn) || gSetHidden.Get() == nullptr) return;
    ue3::Params p(ue3::runtime::Get(), gSetHidden.Get());
    if (p.Valid() && p.SetBool("bNewHidden", false)) ue3::runtime::Call(pawn, gSetHidden.Get(), p);
}

void ReleaseHeadDrive(ue3::Object* pawn, char const* why) {
    if (gHd.hid) {
        ShowForHeadDrive(pawn);
        log::Info("convo: {} {}: Shepard's body shown again ({})", gHd.kind, gHd.scene, why);
    }
    if (gHd.scene != 0 && gHd.drivenS > 0.0) {
        log::Info("convo: {} {}: the player's head drove Shepard's body for {:.1f} s (his drawn head at most {:.2f} m from the eyes), hidden "
                  "{} times for {:.1f} s", gHd.kind, gHd.scene, gHd.drivenS, gHd.maxGapM, gHd.hides, gHd.hiddenS);
    }
    gHd = {};
}

void StepHeadDrive(char const* kind, std::uint32_t serial, ue3::Object* pawn, bool withHim, bool seated, std::uint32_t cutNow) {
    std::uint64_t const now = GetTickCount64();
    if (gHd.scene != serial) {
        ReleaseHeadDrive(pawn, "another scene");
        gHd.scene = serial;
        gHd.kind = kind;
        gHd.cutSeen = cutNow;
    }
    double const dt = gHd.ms != 0 ? std::clamp(static_cast<double>(now - gHd.ms) / 1000.0, 0.0, 0.25) : 0.0;
    gHd.ms = now;
    if (cutNow != gHd.cutSeen) {
        gHd.cutSeen = cutNow;
        gHd.cutMs = now;
    }
    cw::HeadDriveFacts facts;
    facts.scene = gHeadDriveOverride.value_or(true) && pawn != nullptr && ue3::runtime::IsAlive(pawn);
    facts.withHim = withHim;
    facts.seated = seated;
    facts.dip = gHd.cutMs != 0 && now - gHd.cutMs < 400;  // the host's dip (TransitionFade, 0.35 s) after a cut
    std::optional<Head> const head = facts.scene ? HeadOf(pawn) : std::nullopt;
    facts.headFromEyesM = head && gDrawnEyes ? std::hypot(head->at.x - gDrawnEyes->x, head->at.y - gDrawnEyes->y) / kUnitsPerMeter
                                             : std::numeric_limits<double>::quiet_NaN();
    facts.dtS = dt;
    cw::HeadDriveStep const step = cw::StepHeadDrive(gHd.state, facts);
    gHd.gapM = facts.headFromEyesM;
    gHd.drive = step.drive;
    if (step.drive) {
        gHd.drivenS += dt;
        if (std::isfinite(facts.headFromEyesM)) gHd.maxGapM = std::max(gHd.maxGapM, facts.headFromEyesM);
        if (!gHd.driveLogged) {
            gHd.driveLogged = true;
            log::Info("convo: {} {}: the player's head drives Shepard's body (the view with him; his arms on the controllers){}", kind, serial,
                std::isfinite(facts.headFromEyesM) ? std::format(", his drawn head {:.2f} m from the eyes", facts.headFromEyesM) : std::string());
        }
    }
    if (gHd.hid) gHd.hiddenS += dt;
    if (step.change == cw::HeadDriveChange::Hid) {
        // Never over a hide of the scene's own (its bHidden).
        if (gSetHidden.Get() != nullptr && !gActorHidden.ReadBool(pawn).value_or(true)) {
            ue3::Params p(ue3::runtime::Get(), gSetHidden.Get());
            if (p.Valid() && p.SetBool("bNewHidden", true) && ue3::runtime::Call(pawn, gSetHidden.Get(), p)) {
                gHd.hid = true;
                ++gHd.hides;
                log::Info("convo: {} {}: Shepard's drawn head stays {:.2f} m from the player's eyes, past what his body can take: his body "
                          "hidden for the player (the head drive's fallback)", kind, serial, facts.headFromEyesM);
            }
        }
    } else if (step.change == cw::HeadDriveChange::Shown && gHd.hid) {
        gHd.hid = false;
        ShowForHeadDrive(pawn);
        log::Info("convo: {} {}: Shepard's body shown again ({})", kind, serial,
            !facts.scene ? "the scene ended" : seated ? "he sits: the seat keeps the view with his head"
            : !withHim ? "the view left him" : std::format("his drawn head back within 0.4 m of the eyes, {:.2f} m", facts.headFromEyesM));
    }
    if (gHd.hid) {
        // A hidden mesh isn't posed by itself: posed here, with the writer's drive, so his drawn head is measured where it is.
        if (ue3::Function* const force = gForceSkelUpdate.Get()) {
            if (ue3::Object* const mesh = player::Mesh(pawn)) {
                ue3::Params parms(ue3::runtime::Get(), force);
                ue3::runtime::Call(mesh, force, parms);
            }
        }
    }
}

// The host's view offset (forward, right, up along the camera's axes) the last time it showed the world from a first-person
// place: on foot, or a held conversation or moment. The view on screen as a scene opens can still be another's: at Benezia's
// (Noveria, a cut as the save loaded) it read 0.39 m forward instead of 0.44 back, and the eyes landed 0.74 m behind Shepard's
// head (2026-11-12).
std::optional<ik::Vec3> gViewOffsetSeen;

void NoteViewOffset(vr::host_view::State const& view) {
    if (view.valid) {
        gViewOffsetSeen = ik::Vec3{view.offsetForward, view.offsetRight, view.offsetUp};
    }
}

// The host's view offset from the held place to the drawn eyes, flat, along the held view's axes as they are now
// (engine::FromCameraView): 0.43 m back with the shipped settings; the last first-person view's (gViewOffsetSeen), else the
// view on screen; zero without either. A place meant for the eyes is held at that place minus this.
ik::Vec3 FlatViewOffset() {
    std::optional<ik::Vec3> o = gViewOffsetSeen;
    if (!o) {
        vr::host_view::State const view = vr::host_view::Latest();
        if (view.valid) {
            o = ik::Vec3{view.offsetForward, view.offsetRight, view.offsetUp};
        }
    }
    if (!o) {
        return {};
    }
    auto const b = engine::ToBasis(engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll});
    return {b.forward.x * o->x + b.right.x * o->y + b.up.x * o->z, b.forward.y * o->x + b.right.y * o->y + b.up.y * o->z, 0.0};
}

ue3::Object* ShepardPawn();
std::vector<ue3::Object*> EyesPeople();

ue3::Object* RawLookTarget(ue3::Object* actor) {
    ue3::Object* const data = gPawnLookData.Read<ue3::Object*>(actor).value_or(nullptr);
    if (data == nullptr || !ue3::runtime::IsAlive(data)) {
        return nullptr;
    }
    return gLookDataTarget.Read<ue3::Object*>(data).value_or(nullptr);
}

bool IsShepardPawn(ue3::Object const* o) {
    if (o == nullptr) {
        return false;
    }
    if (o == gC.playerPawn) {
        return true;
    }
    ue3::Object* const controller = player::Controller();
    return controller != nullptr && o == player::Pawn(controller);
}

// The game's own look-at target on a pawn (BioPawn.m_oLookAtData's target); nullptr: none. The player's eyes read as Shepard.
ue3::Object* GameLookTarget(ue3::Object* actor) {
    ue3::Object* const target = RawLookTarget(actor);
    if (target != nullptr && target == gEyes) {
        return gC.playerPawn;
    }
    return target;
}

// The game's own function gives `actor` a look-at target (nullptr: none): its look-at chain turns the eyes, head, neck and
// chest. On the game thread.
bool SetLookRanked(ue3::Object* actor, ue3::Object* target, std::int32_t rank) {
    ue3::Function* const fn = gSetLookAt.Get();
    if (fn == nullptr || actor == nullptr || !ue3::runtime::IsAlive(actor)) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid() || !p.Set("oTarget", target) || !p.Set("a_eTransition", std::uint8_t{0}) || !p.Set("nRank", rank)) {
        return false;
    }
    ue3::runtime::Call(actor, fn, p);
    return true;
}

bool SetLook(ue3::Object* actor, ue3::Object* target) {
    if (gEyesOn && gEyes != nullptr && IsShepardPawn(target)) {
        target = gEyes;  // Shepard's body is away from the player: his eyes are the player's
    }
    return SetLookRanked(actor, target, static_cast<std::int32_t>(gSettings.lookRank));
}

// The target at the player's eyes, made once (Actor.Spawn on the player controller; the class's bStatic/bNoDelete defaults
// cleared for the call, as game/ScopeCapture does). Null if it can't be made.
ue3::Object* EnsureEyes(ue3::Object*& target = gEyes, bool& failed = gEyesFailed,
    std::optional<ue3::Vector> position = std::nullopt) {
    if (target != nullptr && ue3::runtime::IsAlive(target) && ue3::IsA(target, gEyesClass)) {
        return target;
    }
    target = nullptr;
    if (failed) {
        return nullptr;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Class* const cls = gEyesClass.Get();
    if (controller == nullptr || cls == nullptr || gActorSpawn.Get() == nullptr) {
        failed = true;
        log::Warn("convo: eyes: no BioLookAtTarget class or Actor.Spawn: heads keep looking at Shepard's body");
        return nullptr;
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Object* defaults = nullptr;
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n && defaults == nullptr; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o != nullptr && r.ClassOf(o) == cls && (r.FlagsOf(o) & 0x200) != 0) {  // RF_ClassDefaultObject
            defaults = o;
        }
    }
    bool const wasStatic = defaults != nullptr && gActorStatic.ReadBool(defaults).value_or(false);
    bool const wasNoDelete = defaults != nullptr && gActorNoDelete.ReadBool(defaults).value_or(false);
    if (wasStatic) gActorStatic.WriteBool(defaults, false);      // journalled by FieldRef
    if (wasNoDelete) gActorNoDelete.WriteBool(defaults, false);
    ue3::Params p(r, gActorSpawn.Get());
    p.Set("SpawnClass", cls);
    p.Set("SpawnOwner", controller);
    p.Set("SpawnLocation", position.value_or(EnginePoint(gC.hold)));
    p.SetBool("bNoCollisionFail", true);
    ue3::runtime::Call(controller, gActorSpawn.Get(), p);
    if (wasStatic) gActorStatic.WriteBool(defaults, true);
    if (wasNoDelete) gActorNoDelete.WriteBool(defaults, true);
    ue3::Object* const made = p.Return<ue3::Object*>().value_or(nullptr);
    if (made == nullptr || !ue3::IsA(made, gEyesClass)) {
        failed = true;
        log::Warn("convo: eyes: Actor.Spawn made no BioLookAtTarget (defaults{}{}): heads keep looking at Shepard's body",
            wasStatic ? " bStatic" : "", wasNoDelete ? " bNoDelete" : "");
        return nullptr;
    }
    target = made;
    log::Info("convo: eyes: a look-at target made for the player's eyes ({})", ShortName(made));
    return target;
}

struct PortraitLook {
    ue3::Kept actor;
    ue3::Kept original;
    std::int32_t rank = 0;
};
PortraitLook gPortraitLook;
ue3::Object* gPortraitEyes = nullptr;
bool gPortraitEyesFailed = false;

std::string PortraitGaze(std::istringstream& words) {
    std::string path, extra;
    words >> path;
    if (path == "off" && !(words >> extra)) {
        auto* const actor = gPortraitLook.actor.Live();
        if (actor != nullptr && gPortraitEyes != nullptr && RawLookTarget(actor) == gPortraitEyes)
            SetLookRanked(actor, gPortraitLook.original.Live(), gPortraitLook.rank);
        gPortraitLook = {};
        return "portrait gaze: released";
    }
    ue3::Vector at{};
    if (path.empty() || !(words >> at.x >> at.y >> at.z) || (words >> extra) ||
        !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z))
        return "usage: mevr convo portrait-gaze <exact pawn path> X Y Z | off";
    auto& reflection = ue3::runtime::Get();
    ue3::Object* actor = nullptr;
    for (int i = 0, count = reflection.ObjectCount(); i < count; ++i) {
        auto* const candidate = reflection.ObjectAt(i);
        if (candidate == nullptr || !reflection.IsAlive(candidate) || !player::IsBioPawn(candidate)) continue;
        auto const full = reflection.FullName(candidate);
        auto const separator = full.find(' ');
        if (separator == std::string::npos || full.substr(separator + 1) != path) continue;
        if (actor != nullptr) return "portrait gaze: pawn path is ambiguous";
        actor = candidate;
    }
    if (actor == nullptr) return "portrait gaze: no matching pawn";
    auto const location = player::Location(actor);
    if (!location || std::hypot(at.x - location->x, at.y - location->y, at.z - location->z) > 500.0f)
        return "portrait gaze: target is outside the portrait area";
    if (auto* const previous = gPortraitLook.actor.Live(); previous != nullptr && previous != actor)
        return "portrait gaze: release the previous actor first";
    auto* const eyes = EnsureEyes(gPortraitEyes, gPortraitEyesFailed, at);
    if (eyes == nullptr || !PutAt(eyes, {at.x, at.y, at.z}))
        return "portrait gaze: could not place the look-at target";
    auto* const original = RawLookTarget(actor);
    auto* const data = gPawnLookData.Read<ue3::Object*>(actor).value_or(nullptr);
    auto const rank = data != nullptr && reflection.IsAlive(data) ? gLookDataRank.Read<std::int32_t>(data).value_or(100) : 100;
    if (!SetLookRanked(actor, eyes, rank) || RawLookTarget(actor) != eyes)
        return "portrait gaze: the actor did not acquire the look-at target";
    if (original != eyes) gPortraitLook = {ue3::Kept(actor), ue3::Kept(original), rank};
    return std::format("portrait gaze: {} target={} rank={}", reflection.FullName(actor), reflection.FullName(eyes), rank);
}

// Every look at the eyes back to Shepard, at its own rank (his body is with the player again, or the scene ends).
void GiveBackEyes(char const* why) {
    if (gEyes == nullptr) {
        return;
    }
    int given = 0;
    ue3::Object* const shep = ShepardPawn();
    for (ue3::Object* const actor : EyesPeople()) {
        if (actor == nullptr || !ue3::runtime::IsAlive(actor) || RawLookTarget(actor) != gEyes) {
            continue;
        }
        ue3::Object* const data = gPawnLookData.Read<ue3::Object*>(actor).value_or(nullptr);
        std::int32_t const rank = data != nullptr ? gLookDataRank.Read<std::int32_t>(data).value_or(gSettings.lookRank) : gSettings.lookRank;
        if (shep != nullptr && ue3::runtime::IsAlive(shep) && SetLookRanked(actor, shep, rank)) {
            ++given;
        }
    }
    if (given != 0) {
        log::Info("convo: eyes: {} look{} at the player's eyes given back to Shepard ({})", given, given == 1 ? "" : "s", why);
    }
}

// The game's strengths back on a look-at chain we gave a further reach (the controllers still alive and still on our copies).
void RestoreReach(Stay& st) {
    if (!st.reach) {
        return;
    }
    for (Reach::Link const& link : st.reach->links) {
        if (link.controller == nullptr || !ue3::runtime::IsAlive(link.controller)) {
            continue;
        }
        void** const slot = static_cast<void**>(gControllerDefinition.Address(link.controller));
        if (slot != nullptr && *slot == link.copy.get()) {
            *slot = link.original;
            write_journal::Wrote("ConversationWorld.lookDefinitionBack", slot, sizeof(void*));
        }
    }
    st.reach.reset();
}

// The pair's heads reach further (worldLookReach): the game turns each link of the chain by its definition's strength
// (the humanoid's: chest 0.125, neck 0.25, head 0.55 of what is left, which leaves the head a third of the way short of
// someone 80 degrees aside); the strength is read through the controller's pointer each frame, so the controllers of one
// of the pair point at copies with `lookReach` of the rest added. Once per look-at data (the game makes the controllers
// anew with each); a bystander keeps the game's glance.
void ApplyReach(Stay& st) {
    if (gSettings.lookReach <= 0.0f) {
        RestoreReach(st);
        return;
    }
    ue3::Object* const data = gPawnLookData.Read<ue3::Object*>(st.actor).value_or(nullptr);
    if (data == nullptr || !ue3::runtime::IsAlive(data)) {
        return;
    }
    if (st.reach && st.reach->data == data) {
        return;
    }
    RestoreReach(st);
    ue3::Object* const definition = gLookDefinition.Read<ue3::Object*>(data).value_or(nullptr);
    if (definition == nullptr || !ue3::runtime::IsAlive(definition)) {
        return;
    }
    auto const defs = gBoneDefinitions.ElementsOf(definition, 32);
    auto const controllers = gLookControllers.ElementsOf(data, 32);
    if (!defs || !controllers || defs->stride < 0x38 || defs->stride > 0x100 || controllers->stride != static_cast<std::int32_t>(sizeof(void*))) {
        return;
    }
    auto reach = std::make_shared<Reach>();
    reach->data = data;
    std::string strengths;
    for (std::int32_t i = 0; i < controllers->count; ++i) {
        ue3::Object* const controller = *static_cast<ue3::Object**>(controllers->At(i));
        if (controller == nullptr || !ue3::runtime::IsAlive(controller)) {
            continue;
        }
        void** const slot = static_cast<void**>(gControllerDefinition.Address(controller));
        if (slot == nullptr) {
            continue;
        }
        // Only a pointer into that definition's own array is taken for a definition.
        std::uint8_t* const original = static_cast<std::uint8_t*>(*slot);
        std::uint8_t* const end = defs->data + static_cast<std::ptrdiff_t>(defs->count) * defs->stride;
        if (original < defs->data || original >= end || (original - defs->data) % defs->stride != 0) {
            continue;
        }
        auto copy = std::make_unique<std::uint8_t[]>(static_cast<std::size_t>(defs->stride));
        std::memcpy(copy.get(), original, static_cast<std::size_t>(defs->stride));
        float* const strength = static_cast<float*>(gLinkStrength.Address(copy.get()));
        if (strength == nullptr || !std::isfinite(*strength) || *strength < 0.0f || *strength >= 0.999f) {
            continue;  // the eyes (1): nothing to add
        }
        float const before = *strength;
        *strength = static_cast<float>(cw::StrongerLink(before, gSettings.lookReach));
        strengths += std::format("{}{:.2f} -> {:.2f}", strengths.empty() ? "" : ", ", before, *strength);
        *slot = copy.get();
        write_journal::Wrote("ConversationWorld.lookDefinition", slot, sizeof(void*));
        reach->links.push_back({controller, original, std::move(copy)});
    }
    if (reach->links.empty()) {
        return;
    }
    st.reach = std::move(reach);
    if (gC.reaches++ == 0) {
        log::Info("convo: at {:.1f} s {}'s look-at chain reaches further (one of the pair; worldLookReach {:.2f}): its links' strengths {}",
            Seconds(), st.name, gSettings.lookReach, strengths);
    }
}

// The looks we gave are taken back (a conversation's end, the setting going off): only where the pawn still looks at ours.
void ReleaseLooks(char const* why) {
    int released = 0;
    for (Stay& st : gStay) {
        RestoreReach(st);
        if (st.lookOurs == nullptr) {
            continue;
        }
        if (st.actor != nullptr && ue3::runtime::IsAlive(st.actor) && GameLookTarget(st.actor) == st.lookOurs && SetLook(st.actor, nullptr)) {
            ++released;
        }
        st.lookOurs = nullptr;
        st.lookWanted = nullptr;
    }
    if (released != 0) {
        log::Info("convo: {} look-at target{} of ours taken back ({})", released, released == 1 ? "" : "s", why);
    }
}

// Whom `st` looks at by its part in the line (worldTurn = roles; research/69 "Who attends to whom"). `listed`: the
// conversation's own look-at list's target for it, if any. Returns whom it looks at now; `mayTurn`: whether its body may
// re-face toward that one (never a bystander's).
ue3::Object* RoleLook(Stay& st, ue3::Object* listed, ue3::Object* speaker, ue3::Object* listener, ue3::Object* player, double bodyYaw,
    double nowS, bool& mayTurn) {
    auto const id = [](ue3::Object const* o) { return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(o)); };
    cw::Role const role = cw::RoleOf(id(st.actor), id(speaker), id(listener));
    // Its body may re-face only as one of the pair, only toward the player, only while he stands near: everyone else was
    // placed and faced by the scene (the ceremony's first line turned Udina right round toward a player 8 m behind him).
    auto const bodyFor = [&](ue3::Object const* whom) {
        ik::Vec3 const to = PlayerEyes() - st.place;
        return role != cw::Role::Bystander && whom == player && std::hypot(to.x, to.y) <= gSettings.turnWithinM * kUnitsPerMeter;
    };
    mayTurn = false;
    // A target the game itself gives (the conversation's list, an authored look-at track) stands in place of the part's.
    ue3::Object* const game = GameLookTarget(st.actor);
    ue3::Object* const authored = listed != nullptr ? listed : game != nullptr && game != st.lookOurs ? game : nullptr;
    if (authored != nullptr) {
        if (authored != st.lookGame) {
            st.lookGame = authored;
            ++gC.looksGame;
            log::Info("convo: at {:.1f} s {} ({}) looks at {} by the game's own look-at: left to it", Seconds(), st.name, cw::Name(role),
                authored == player ? "the player" : ShortName(authored));
        }
        st.lookOurs = nullptr;
        st.lookWanted = nullptr;
        st.role = {};
        RestoreReach(st);
        mayTurn = bodyFor(authored);
        return authored;
    }
    st.lookGame = nullptr;
    ue3::Object* partner = reinterpret_cast<ue3::Object*>(static_cast<std::uintptr_t>(cw::PartnerOf(id(st.actor), id(speaker), id(listener))));
    if (partner != nullptr && !ue3::runtime::IsAlive(partner)) {
        partner = nullptr;
    }
    std::optional<double> off;
    if (partner != nullptr) {
        auto const theirs = partner == player ? std::optional<ik::Vec3>{gC.hold} : [&]() -> std::optional<ik::Vec3> {
            auto const at = player::Location(partner);
            return at ? std::optional<ik::Vec3>{V(*at)} : std::nullopt;
        }();
        if (theirs) {
            ik::Vec3 const to = *theirs - st.place;
            if (std::hypot(to.x, to.y) > 20.0) {
                off = YawDiffDeg(std::atan2(to.y, to.x) * kRadToDeg, bodyYaw);
            }
        }
    }
    if (partner != st.rolePartner) {
        st.rolePartner = partner;
        st.role = {};  // a glance kept past its reach was for the one before
    }
    cw::RoleLimits limits;
    limits.glanceDeg = gSettings.glanceDeg;
    limits.glanceKeepDeg = gSettings.glanceKeepDeg;
    cw::RoleAttention const attend = cw::AttendAs(st.role, role, id(st.actor), off, bodyFor(partner), limits);
    ue3::Object* const wanted = attend.look ? partner : nullptr;
    if (role == cw::Role::Bystander && partner != nullptr && off && !attend.look && st.heard != partner) {
        st.heard = partner;
        ++gC.heardOnly;
        log::Info("convo: at {:.1f} s {} (bystander) hears {} {:.0f} deg off its facing, outside a glance ({:.0f} deg): no look, its body stays",
            Seconds(), st.name, partner == player ? "the player" : ShortName(partner), std::abs(*off), gSettings.glanceDeg);
    }
    if (wanted != st.lookWanted) {
        st.lookWanted = wanted;
        st.lookWantedS = nowS;
    }
    if (wanted != st.lookOurs && nowS - st.lookWantedS >= attend.delayS && nowS >= st.lookRetryS) {
        if (wanted == nullptr) {
            // Nothing of ours to take back where the game has since cleared or changed it (game is then null or its own).
            if (game == st.lookOurs) {
                SetLook(st.actor, nullptr);
            }
            st.lookOurs = nullptr;
        } else if (SetLook(st.actor, wanted) && GameLookTarget(st.actor) == wanted) {
            st.lookOurs = wanted;
            ++gC.looksSet;
            if (role == cw::Role::Bystander) {
                ++gC.glances;
            }
            st.heard = nullptr;
            log::Info("convo: at {:.1f} s {} ({}) looks at {}: {:.0f} deg off its body's facing{}", Seconds(), st.name, cw::Name(role),
                wanted == player ? "the player" : ShortName(wanted), off ? std::abs(*off) : 0.0,
                role == cw::Role::Bystander ? " (a glance; its body stays)" : "");
        } else {
            // Refused: a look-at of the game's own holds the pawn's at a higher rank (a cleared authored look easing out).
            st.lookOurs = nullptr;
            st.lookRetryS = nowS + 0.5;
            if (gC.looksRefused++ == 0) {
                log::Info("convo: at {:.1f} s {}'s look at {} was refused by the game (rank {} under a look-at of its own): asked again every "
                          "half second", Seconds(), st.name, wanted == player ? "the player" : ShortName(wanted), gSettings.lookRank);
            }
        }
    }
    // The pair's heads reach further than a bystander's glance.
    if (role != cw::Role::Bystander && st.lookOurs != nullptr) {
        ApplyReach(st);
    } else {
        RestoreReach(st);
    }
    mayTurn = bodyFor(st.lookOurs);
    return st.lookOurs;
}

// The speakers' voices from where they stand (engine/VoicePlace; cw::PlaceVoice): everyone of the conversation but the
// player, each tick of a conversation in the world.
struct VoiceOf {
    cw::VoiceState state;
    int logged = -1;  // -1 nothing yet, 0 far, 1 placed
};
std::map<ue3::Object*, VoiceOf> gVoices;
bool gVoicesSet = false;

void ClearVoices() {
    if (gVoicesSet) {
        engine::voice_place::Set(nullptr, 0);
        gVoicesSet = false;
    }
    gVoices.clear();
}

void PublishVoices(ue3::Object* pawn) {
    if (!gC.on || !gC.world || !gInWorldForStay || !gSettings.voices || !engine::voice_place::Installed()) {
        ClearVoices();
        return;
    }
    cw::VoiceLimits limits;
    limits.withinUnits = gSettings.voiceWithinM * kUnitsPerMeter;
    limits.keepUnits = gSettings.voiceKeepM * kUnitsPerMeter;
    limits.nearUnits = gSettings.voiceNearM * kUnitsPerMeter;
    limits.falloffDb = gSettings.voiceFalloffDb;
    limits.floorDb = gSettings.voiceFloorDb;
    cw::Vec3 const ear{gC.hold.x, gC.hold.y, gC.hold.z};
    engine::voice_place::Voice voices[engine::voice_place::kMaxVoices];
    int count = 0;
    for (Tracked const& t : gC.actors) {
        if (t.actor == nullptr || t.actor == pawn || t.actor == gC.playerPawn || !ue3::runtime::IsAlive(t.actor) || !player::IsBioPawn(t.actor)) {
            continue;
        }
        auto const head = HeadOf(t.actor);
        auto const place = player::Location(t.actor);
        if (!head && !place) {
            continue;
        }
        ik::Vec3 const mouth = head ? head->at : V(*place) + ik::Vec3{0.0, 0.0, 70.0};
        VoiceOf& voice = gVoices[t.actor];
        cw::VoiceAt const at = cw::PlaceVoice(voice.state, ear, {mouth.x, mouth.y, mouth.z}, limits);
        if (voice.logged != (at.placed ? 1 : 0)) {
            if (voice.logged == -1) {
                ++(at.placed ? gC.voicesPlaced : gC.voicesFar);
            }
            voice.logged = at.placed ? 1 : 0;
            if (at.placed) {
                log::Info("convo: at {:.1f} s {}'s voice comes from where it stands ({:.1f} m from the player, {:.1f} dB for the distance)",
                    Seconds(), t.name, at.distanceUnits / kUnitsPerMeter, 20.0 * std::log10(std::max(at.gain, 1e-6)));
            } else {
                log::Info("convo: at {:.1f} s {}'s voice is left to the game's mix ({:.1f} m from the player, past the {:.0f} m a voice is "
                          "placed within: the centre, an intercom)", Seconds(), t.name, at.distanceUnits / kUnitsPerMeter, gSettings.voiceWithinM);
            }
        }
        if (at.placed && count < engine::voice_place::kMaxVoices) {
            engine::voice_place::Voice& v = voices[count++];
            v.actor = t.actor;
            v.at[0] = static_cast<float>(at.at.x);
            v.at[1] = static_cast<float>(at.at.y);
            v.at[2] = static_cast<float>(at.at.z);
            v.gain = static_cast<float>(at.gain) * gSettings.voiceGain;
        }
    }
    engine::voice_place::Set(voices, count);
    gVoicesSet = true;
}

// The conversation the game plays now is the one we keep people for (not the next one, begun in this tick).
bool KeepsTheLiveConversation(ue3::Object* controller) {
    return gC.object != nullptr && ConversationNow(controller) == gC.object;
}

// ---- The conversational circle (worldCircle; research/69 "The conversational circle", the owner's design, 2026-11-11) ----------
// "I understand the squad being stationary if they aren't talking but if they ever engage then they should slowly walk up to form a
// conversational circle." A person of the conversation joins when it first speaks or is spoken to: it stands where it is when near
// its place, else walks there with the game's AI (WalkToMark, its walk animation; the conversation's gestures back on arrival);
// the circle forms around the player's place toward the first one engaged and gathers round the player again after the player
// has walked off and stood. Rules: cw::MakeCircle, cw::JoinCircle, cw::ShouldRegather (unit-tested).
std::optional<double> FloorZ(ue3::Object* tracer, ik::Vec3 const& at);
bool FaceYaw(ue3::Object* actor, double yawDeg);

bool CircleOn() {
    return gSettings.circle && gC.on && gC.world && !gC.staged && !gC.authoredKept && gC.openingDone && gSettings.walk == 1 &&
           gSettings.stay;
}

// `mevr convo stepup on|off|auto` over [Cinematics] worldSquadStepUp.
std::optional<bool> gStepUpForce;
bool StepUpWanted() {
    return gStepUpForce.value_or(gSettings.squadStepUp);
}
// The squad's step-up (cw::SquadStepsUp): where CircleOn is false only because an authored formation is kept.
bool StepUpOn() {
    return StepUpWanted() && gSettings.squadGather && gSettings.circle && gC.on && gC.world && !gC.staged && gC.authoredKept &&
           gC.openingDone && gSettings.walk == 1 && gSettings.stay;
}

int CircleId(ue3::Object* actor) {
    auto const it = std::find(gC.circleActors.begin(), gC.circleActors.end(), actor);
    if (it != gC.circleActors.end()) {
        return static_cast<int>(it - gC.circleActors.begin());
    }
    gC.circleActors.push_back(actor);
    return static_cast<int>(gC.circleActors.size()) - 1;
}

// The circle's places: the conversation's people who are in the scene (Shepard's is the player's place); squadmates tracked only
// for the squad's formation are not on it.
int CirclePeople() {
    int n = 0;
    for (Tracked const& t : gC.actors) {
        if (t.actor != nullptr && ue3::runtime::IsAlive(t.actor) && !gActorHidden.ReadBool(t.actor).value_or(false) &&
            std::find(gC.squadOnly.begin(), gC.squadOnly.end(), t.actor) == gC.squadOnly.end()) {
            ++n;
        }
    }
    return std::max(2, n);
}

bool IsSquad(ue3::Object const* actor) {
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (m.pawn != nullptr && m.pawn == actor) {
            return true;
        }
    }
    return false;
}

ue3::Object* PersonOfIndex(ue3::Object* conv, ue3::Object* pawn, int index);

// The conversation's lines as a graph (cw::DialogGraph): each entry's speaker, listener and replies; each reply's entries.
cw::DialogGraph ReadGraph(ue3::Object* conv) {
    cw::DialogGraph graph;
    if (auto const entries = gPairEntries.ElementsOf(conv, 4096)) {
        for (std::int32_t i = 0; i < entries->count; ++i) {
            void const* const node = entries->At(i);
            cw::DialogGraph::Entry e;
            e.speaker = gPairEntrySpeaker.Read<std::int32_t>(node).value_or(-1);
            e.listener = gPairEntryListener.Read<std::int32_t>(node).value_or(-1);
            if (auto const replies = gEntryReplies.ElementsOf(node, 64)) {
                for (std::int32_t r = 0; r < replies->count; ++r) {
                    if (auto const index = gEntryReplyIndex.Read<std::int32_t>(replies->At(r))) {
                        e.replies.push_back(*index);
                    }
                }
            }
            graph.entries.push_back(std::move(e));
        }
    }
    if (auto const replies = gPairReplies.ElementsOf(conv, 4096)) {
        for (std::int32_t i = 0; i < replies->count; ++i) {
            std::vector<int> next;
            if (auto const list = gReplyEntries.ElementsOf(replies->At(i), 64); list && list->stride == static_cast<std::int32_t>(sizeof(std::int32_t))) {
                for (std::int32_t k = 0; k < list->count; ++k) {
                    next.push_back(*static_cast<std::int32_t const*>(list->At(k)));
                }
            }
            graph.replyEntries.push_back(std::move(next));
        }
    }
    return graph;
}

// Whether the game's AI can walk this person into place: on the ground (PHYS_Walking) and standing (its head bone at least
// 0.62 m above its place, the seated rule of cw::MayReface). `why`: what it is instead.
bool CanWalk(Stay const& st, std::string& why) {
    if (auto const physics = gWalkPhysics.Read<std::uint8_t>(st.actor); physics && *physics != 1) {
        why = std::format("not on the ground (its physics {})", static_cast<int>(*physics));
        return false;
    }
    auto const head = HeadOf(st.actor);
    if (head && head->at.z - st.place.z < 62.0) {
        why = std::format("seated (its head {:.2f} m above its place)", (head->at.z - st.place.z) / kUnitsPerMeter);
        return false;
    }
    return true;
}

// The squadmates who are not people of the conversation, alive and shown (the formation counts them: the owner's "everyone").
int SquadOnlyShown() {
    int n = 0;
    for (ue3::Object* const a : gC.squadOnly) {
        if (a != nullptr && ue3::runtime::IsAlive(a) && !gActorHidden.ReadBool(a).value_or(false)) {
            ++n;
        }
    }
    return n;
}

std::vector<ue3::Object*> NearPawns(ik::Vec3 const& at, double units, std::size_t max);

// Seated now: its head bone under 0.62 m above its place (cw::MayReface's rule, CanWalk's).
bool Seated(ue3::Object* actor) {
    auto const at = player::Location(actor);
    auto const head = HeadOf(actor);
    return at && head && head->at.z - at->z < 62.0;
}

// The authored formations' rule (cw::AuthoredFormation; research/69 item 48; the owner, 2026-11-22: Kirrahe's speech "we would
// not want to change that at all in any capacity"): the conversation's people and the bystanders within 12 m of the owner, where
// they stand and face now (before anything of ours moved them). worldAuthored = keep: such a group keeps every place (the scene is
// left as composed, squad included); log (the default until the owner's yes): named only.
void JudgeAuthored(ue3::Object* pawn, ue3::Object* owner, ue3::Object* speakerNow) {
    std::vector<cw::AuthoredPerson> people;
    std::vector<ue3::Object*> who;
    ue3::Object* const shep = gC.playerPawn;
    auto const ownerAt = owner != nullptr ? player::Location(owner) : std::nullopt;
    for (Tracked const& t : gC.actors) {
        if (t.actor == nullptr || t.actor == pawn || t.actor == shep || !ue3::runtime::IsAlive(t.actor) || gActorHidden.ReadBool(t.actor).value_or(false)) {
            continue;
        }
        auto const at = player::Location(t.actor);
        auto const rot = player::Rotation(t.actor);
        if (!at || !rot) continue;
        people.push_back({{at->x, at->y, at->z}, YawDeg(*rot), IsSquad(t.actor), t.actor == owner || t.actor == speakerNow, true,
            Seated(t.actor), t.actor == owner});
        who.push_back(t.actor);
    }
    if (ownerAt) {
        for (ue3::Object* const o : NearPawns(V(*ownerAt), 1200.0, 24)) {
            if (o == pawn || o == shep || std::find(who.begin(), who.end(), o) != who.end() || gActorHidden.ReadBool(o).value_or(true)) {
                continue;
            }
            auto const at = player::Location(o);
            auto const rot = player::Rotation(o);
            if (!at || !rot) continue;
            people.push_back({{at->x, at->y, at->z}, YawDeg(*rot), IsSquad(o), false, false, Seated(o), false});
            who.push_back(o);
        }
    }
    cw::Vec3 const eyes{PlayerEyes().x, PlayerEyes().y, PlayerEyes().z};
    cw::AuthoredFormationResult const r = cw::AuthoredFormation(people, &eyes);
    if (!r.authored) {
        return;
    }
    gC.authoredKind = r.kind;
    gC.authoredWho.clear();
    for (int const m : r.members) {
        gC.authoredWho += (gC.authoredWho.empty() ? "" : ", ") + ShortName(who[static_cast<std::size_t>(m)]);
    }
    if (r.focus >= 0) {
        gC.authoredKind += " facing " + ShortName(who[static_cast<std::size_t>(r.focus)]);
    }
    if (r.facingYou) {
        // Its people keep their places and keep facing the player (the stage's facings meant for Shepard turn to the eyes:
        // StageFacingForPlayer); everyone else forms as usual.
        if (gSettings.authoredKeep) {
            for (int const m : r.members) {
                gC.facingYou.push_back(who[static_cast<std::size_t>(m)]);
                gC.circleOutIds.push_back(CircleId(who[static_cast<std::size_t>(m)]));  // never joins the clusters
            }
        }
        log::Info("convo: authored formation: {} ({}){}", gC.authoredKind, gC.authoredWho,
            gSettings.authoredKeep ? ": they keep their places, facing you; the rest forms as usual" : ": named only (worldAuthored = log)");
        return;
    }
    gC.authoredKept = gSettings.authoredKeep;
    log::Info("convo: authored formation: {} ({}){}", gC.authoredKind, gC.authoredWho,
        gC.authoredKept ? ": the scene's places are kept, nobody is moved into a circle (worldAuthored = keep)"
                        : ": named only (worldAuthored = log); the clusters form as usual");
}

// Makes the circle round the player's place toward the one the player talks to (the owner), who stays where it is (the player
// walked up to it): its first member. With the formation (the owner, 2026-11-22: "a type of triangle, octagon, square, where we
// can all see each other"; research/69 item 46) the ring goes through the player and the owner, with a place for everyone of the
// conversation and the squad, its centre on the side they stand. False: the owner not seen in a tick of ours yet.
bool FormCircle(ue3::Object* pawn, ue3::Object* speakerNow, ue3::Object* listener) {
    ue3::Object* const playerPawn = gC.playerPawn != nullptr ? gC.playerPawn : pawn;
    cw::Vec3 const player{PlayerEyes().x, PlayerEyes().y, PlayerEyes().z};  // the player: the drawn eyes, not the game's camera
    cw::CircleSettings const& cs = gSettings.circleSettings;
    auto const stayOf = [&](ue3::Object* a) {
        return std::find_if(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == a; });
    };
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
    ue3::Object* const anchor = owner != nullptr && owner != playerPawn && owner != pawn && ue3::runtime::IsAlive(owner) ? owner
        : speakerNow != playerPawn ? speakerNow : listener;
    auto const anchorSt = anchor != nullptr ? stayOf(anchor) : gStay.end();
    if (anchorSt == gStay.end()) {
        return false;  // not seen in a tick of ours yet
    }
    cw::Vec3 const anchorAt{anchorSt->place.x, anchorSt->place.y, anchorSt->place.z};
    if (!gC.authoredJudged) {
        gC.authoredJudged = true;
        JudgeAuthored(pawn, anchor, speakerNow);
        if (gC.authoredKept) {
            return false;  // the scene's own arrangement: nobody of ours moves anyone (CircleOn is false from now)
        }
    }
    if (cs.formation && cs.clusters) {
        // The clusters (research/69 item 48): who speaks how much in what is still ahead, the silent behind them.
        if (!gC.graphRead) {
            gC.graphRead = true;
            gC.graph = ReadGraph(gC.object);
        }
        int const entry = gCurrentEntry.Read<int>(gC.object).value_or(-1);
        std::vector<std::pair<ue3::Object*, int>> lines;
        for (auto const& [index, count] : cw::LinesAhead(gC.graph, entry, 40)) {
            if (ue3::Object* const who = index == -1 ? anchor : PersonOfIndex(gC.object, pawn, index)) {
                lines.push_back({who, count});
            }
        }
        auto const linesOf = [&](ue3::Object* a) {
            int n = 0;
            for (auto const& [who, count] : lines) {
                if (who == a) n += count;
            }
            return n;
        };
        std::vector<cw::FormationPerson> people;
        ue3::Object* primary = nullptr;
        int primaryLines = 0;
        for (Tracked const& t : gC.actors) {
            if (t.actor == nullptr || t.actor == anchor || t.actor == playerPawn || t.actor == pawn || !ue3::runtime::IsAlive(t.actor) ||
                gActorHidden.ReadBool(t.actor).value_or(false)) {
                continue;
            }
            auto const st = stayOf(t.actor);
            if (st == gStay.end() || std::hypot(st->place.x - player.x, st->place.y - player.y) > cs.maxWalkUnits) {
                continue;
            }
            int const n = linesOf(t.actor);
            bool const silent = n == 0;  // no lines ahead: a squadmate not of the conversation, a bystander of it
            // A silent one of the conversation (not the squad) far from the player and the owner is no part of the group.
            if (silent && !IsSquad(t.actor) && std::hypot(st->place.x - player.x, st->place.y - player.y) > cs.silentNearUnits &&
                std::hypot(st->place.x - anchorAt.x, st->place.y - anchorAt.y) > cs.silentNearUnits) {
                continue;
            }
            std::string why;
            bool const facing = std::find(gC.facingYou.begin(), gC.facingYou.end(), t.actor) != gC.facingYou.end();
            bool const walks = !facing && !st->tracked && !authored_moment::TrackMoves(t.actor) && CanWalk(*st, why);
            people.push_back({CircleId(t.actor), {st->place.x, st->place.y, st->place.z},
                silent ? cw::FormationRole::Silent : cw::FormationRole::Speaker, n, walks});
            if (!silent && n > primaryLines) {
                primary = t.actor;
                primaryLines = n;
            }
        }
        for (cw::FormationPerson& p : people) {
            if (primary != nullptr && p.id == CircleId(primary)) p.role = cw::FormationRole::Primary;
        }
        gC.circle = cw::PlanFormation(player, anchorAt, people, cs);
        std::string plan;
        for (cw::ConversationCircle::Planned const& q : gC.circle.plan) {
            ue3::Object* const who = q.id < static_cast<int>(gC.circleActors.size()) ? gC.circleActors[static_cast<std::size_t>(q.id)] : nullptr;
            plan += std::format("{}{} ({}, {} line{}, place {})", plan.empty() ? "" : "; ", ShortName(who),
                cw::Name(static_cast<cw::FormationRole>(q.role)), linesOf(who), linesOf(who) == 1 ? "" : "s", q.place);
        }
        log::Info("convo: circle: the clusters: {} round you and {} ({} line{} ahead), score {:.1f}: {}", gC.circle.shape, ShortName(anchor),
            linesOf(anchor), linesOf(anchor) == 1 ? "" : "s", gC.circle.score, plan.empty() ? std::string("nobody else") : plan);
    } else if (cs.formation) {
        // A place for everyone of the conversation and the squad within a walk of the player (one farther stays out: Nihlus 15 m
        // off at the drop left a gap in the ring).
        std::vector<cw::Vec3> others;
        for (Tracked const& t : gC.actors) {
            if (t.actor == nullptr || t.actor == anchor || t.actor == playerPawn || t.actor == pawn || !ue3::runtime::IsAlive(t.actor) ||
                gActorHidden.ReadBool(t.actor).value_or(false)) {
                continue;
            }
            if (auto const st = stayOf(t.actor); st != gStay.end() && std::hypot(st->place.x - player.x, st->place.y - player.y) <= cs.maxWalkUnits) {
                others.push_back({st->place.x, st->place.y, st->place.z});
            }
        }
        gC.circle = cw::MakeFormation(player, anchorAt, others, 2 + static_cast<int>(others.size()), cs);
    }
    if (!cs.formation) {
        gC.circle = cw::MakeCircle(player, anchorAt, CirclePeople(), cs);
    }
    gC.regather = {};
    cw::JoinCircle(gC.circle, CircleId(anchor), anchorAt, true, cs);
    ++gC.circleJoined;
    log::Info("convo: circle: formed round you toward {} ({:.1f} m away, who stays where it is) at {:.1f} s: {} places, {:.1f} m across{}",
        anchorSt->name, std::hypot(anchorSt->place.x - player.x, anchorSt->place.y - player.y) / kUnitsPerMeter, Seconds(),
        gC.circle.people, 2.0 * gC.circle.radius / kUnitsPerMeter,
        gC.circle.formation ? std::format(" (a formation through you and {}: {})", anchorSt->name,
                                  gC.circle.shape.empty() ? cw::FormationName(gC.circle.people) : gC.circle.shape)
                            : std::string());
    return true;
}

bool HoldSquadmate(ue3::Object* pawn, Stay const& st, ik::Vec3 const& at);

void WalkIntoCircle(Stay& st, ue3::Object* pawn, cw::CircleSpot const& spot, double nowS, int order, char const* why) {
    ik::Vec3 at{spot.at.x, spot.at.y, st.place.z};
    auto const floorHere = FloorZ(pawn, st.place);
    auto const floorThere = FloorZ(pawn, at);
    if (!floorThere) {
        log::Info("convo: circle: {} {}, but there is no floor at its place in the circle: it stays where it is", st.name, why);
        return;
    }
    at.z = *floorThere + (floorHere ? st.place.z - *floorHere : 0.0);
    EndWalk(st, "retarget", "it joins the conversational circle");
    bool const held = IsSquad(st.actor) && HoldSquadmate(pawn, st, at);
    st.seatYaw = spot.faceYawDeg;  // on arrival it faces the circle's middle
    double const delay = cw::StaggerSeconds(order, gSettings.circleSettings);
    st.walk.Jump(WalkPoint(at), WalkPoint(st.place), nowS - gSettings.walkSettleS - 0.1 + delay, gSettings.walkMinM * kUnitsPerMeter);
    st.walkKind = "circle";
    st.walkFrom = st.place;
    ++gC.circleWalked;
    log::Info("convo: circle: {} {} and walks {:.1f} m into the circle{} (its place at {:.0f} deg, facing {:.0f} deg){}", st.name, why,
        spot.walkUnits / kUnitsPerMeter, delay > 0.0 ? std::format(" after {:.1f} s", delay) : std::string(), spot.angleDeg, spot.faceYawDeg,
        held ? ", held there by the squad's HOLD formation" : "");
}

// ---- The squad's formation, held (research/69 "The squad's formation, held", 2026-11-12) -----------------------------------------
// The player's squad object (Shepard's behaviour's squad), or null.
ue3::Object* PlayerSquad(ue3::Object* pawn) {
    ue3::Object* const behavior = pawn != nullptr ? gSquadBehavior.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    ue3::Object* const squad = behavior != nullptr ? gBehaviorSquad.Read<ue3::Object*>(behavior).value_or(nullptr) : nullptr;
    return squad != nullptr && ue3::runtime::IsAlive(squad) ? squad : nullptr;
}

// The squad's member data for this squadmate (BioBaseSquad.Members[i], found by its pawn), or null.
void* SquadEntry(ue3::Object* squad, ue3::Object* member) {
    if (squad == nullptr || member == nullptr) {
        return nullptr;
    }
    if (auto const members = gSquadMembers.ElementsOf(squad, 16)) {
        for (std::int32_t i = 0; i < members->count; ++i) {
            void* const entry = const_cast<void*>(members->At(i));
            if (gSquadMemberPawn.Read<ue3::Object*>(entry).value_or(nullptr) == member) {
                return entry;
            }
        }
    }
    return nullptr;
}

// Holds a squadmate at a place by the squad's own HOLD formation, written quietly (above); what was there before is kept for the
// end of the conversation. False: no squad, or this squadmate isn't in its member data.
bool HoldSquadmate(ue3::Object* pawn, Stay const& st, ik::Vec3 const& at) {
    void* const entry = SquadEntry(PlayerSquad(pawn), st.actor);
    ue3::Vector* const hold = entry != nullptr ? gSquadMemberHold.In<ue3::Vector>(entry) : nullptr;
    std::uint8_t* const formation = entry != nullptr ? gSquadMemberFormation.In<std::uint8_t>(entry) : nullptr;
    if (hold == nullptr || formation == nullptr) {
        log::Info("convo: squad: {} isn't in the squad's member data: its own follow logic stays", st.name);
        return false;
    }
    if (std::none_of(gC.squadHolds.begin(), gC.squadHolds.end(), [&](Convo::SquadHold const& h) { return h.pawn == st.actor; })) {
        gC.squadHolds.push_back({st.actor, *formation, *hold});
        ++gC.squadHeld;
    }
    *hold = EnginePoint(at);
    write_journal::Wrote("ConversationWorld.squadHoldPosition", hold, sizeof(*hold));
    *formation = kFormationHold;
    write_journal::Wrote("ConversationWorld.squadFormation", formation, sizeof(*formation));
    return true;
}

// The squad's formations as they were before the conversation (FOLLOW, as a rule): their follow logic takes them on.
void ReleaseSquad(char const* why) {
    if (gC.squadHolds.empty()) {
        return;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const squad = PlayerSquad(controller != nullptr ? player::BioPawn(controller) : nullptr);
    int released = 0;
    for (Convo::SquadHold const& h : gC.squadHolds) {
        void* const entry = ue3::runtime::IsAlive(h.pawn) ? SquadEntry(squad, h.pawn) : nullptr;
        ue3::Vector* const hold = entry != nullptr ? gSquadMemberHold.In<ue3::Vector>(entry) : nullptr;
        std::uint8_t* const formation = entry != nullptr ? gSquadMemberFormation.In<std::uint8_t>(entry) : nullptr;
        if (hold == nullptr || formation == nullptr) {
            continue;
        }
        *hold = h.hold;
        write_journal::Wrote("ConversationWorld.squadHoldPosition (put back)", hold, sizeof(*hold));
        *formation = h.formation;
        write_journal::Wrote("ConversationWorld.squadFormation (put back)", formation, sizeof(*formation));
        ++released;
    }
    log::Info("convo: squad: {} of {} squadmates back on their own formation ({})", released, gC.squadHolds.size(), why);
    gC.squadHolds.clear();
}

// The conversation's start moves the squad onto the stage's marks beside Shepard's (Khalisah's interview, 2026-11-12: Garrus and
// Tali 6 m from where they stood next to the player, who stays where the conversation began): each squadmate the start moved
// more than a metre is put back where it stood on foot, before anything of the scene is drawn. It joins the formation from there.
// Only a squadmate that was with the player: within 10 m of Shepard on foot, at his height, on a floor (a test's streaming once
// dropped the squad 125 m under the Presidium, 2026-11-12: put back there, they would have stood in the void).
void PutBackSquad(ue3::Object* pawn, ue3::Object* owner) {
    bool const footFresh = gFoot.have && gC.startMs >= gFoot.ms && gC.startMs - gFoot.ms < 5000;
    if (!footFresh) {
        return;
    }
    for (Foot::Squadmate const& m : gFoot.squad) {
        if (m.pawn == nullptr || m.pawn == pawn || m.pawn == owner || !ue3::runtime::IsAlive(m.pawn) ||
            gActorHidden.ReadBool(m.pawn).value_or(false) || authored_moment::TrackMoves(m.pawn)) {
            continue;
        }
        auto const now = player::Location(m.pawn);
        if (!now) {
            continue;
        }
        double const moved = Dist(V(*now), V(m.at));
        if (moved < 100.0) {
            continue;
        }
        double const fromShepard = std::hypot(m.at.x - gFoot.pawn.x, m.at.y - gFoot.pawn.y);
        double const belowShepard = std::abs(m.at.z - gFoot.pawn.z);
        if (fromShepard > 1000.0 || belowShepard > 200.0 || !FloorZ(pawn, V(m.at))) {
            log::Info("convo: squad: the conversation's start moved {} {:.1f} m; it was not with the player ({:.1f} m from Shepard, "
                      "{:.1f} m above or below him{}): left where the start put it", ShortName(m.pawn), moved / kUnitsPerMeter,
                fromShepard / kUnitsPerMeter, belowShepard / kUnitsPerMeter, FloorZ(pawn, V(m.at)) ? "" : ", no floor there");
            continue;
        }
        bool const put = PutAt(m.pawn, V(m.at));
        if (put) {
            FaceYaw(m.pawn, YawDeg(m.rotation));
            if (auto const rot = player::Rotation(m.pawn)) {
                SetDesired(m.pawn, *rot, YawDeg(m.rotation), true);
            }
            ++gC.squadPutBack;
        }
        log::Info("convo: squad: the conversation's start moved {} {:.1f} m (to {}): {}", ShortName(m.pawn), moved / kUnitsPerMeter,
            F(V(*now)), put ? std::format("put back where it stood, {}", F(V(m.at))) : std::string("it could not be put back"));
    }
}

// The squad's relaxed formation (worldSquadGather; cw::SquadFormation): once a conversation, after its opening, each squadmate
// not already within a metre of its place walks there with the game's AI, one after another, and faces the conversation; the
// squad's HOLD formation at that place keeps its own follow logic from taking it elsewhere (Shepard's pawn, hidden at his mark
// in a view walk-in). After a cut (the opening's dip) they are put there at once. In every conversation in the world but the
// staged ones, the ones the player only watches too (the owner: "the squad should have a relaxed formation"). `stepUp` (StepUpOn: an
// authored formation kept): only a squadmate behind the player (cw::SquadStepsUp) walks, never into the ring nor under a dip.
void GatherSquad(ue3::Object* pawn, ue3::Object* speakerNow, ue3::Object* listener, double nowS, bool stepUp = false) {
    if (gC.squadGathered || !gSettings.squadGather) {
        return;
    }
    bool const formation = !stepUp && gSettings.circleSettings.formation;
    if (formation && !gC.circle.made && !FormCircle(pawn, speakerNow, listener)) {
        return;  // the owner's place with the next tick of ours
    }
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
    std::vector<Stay*> members;
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (m.pawn == nullptr || m.pawn == pawn || m.pawn == owner || !ue3::runtime::IsAlive(m.pawn) ||
            gActorHidden.ReadBool(m.pawn).value_or(false)) {
            continue;
        }
        auto const st = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& s) { return s.actor == m.pawn; });
        if (st == gStay.end()) {
            return;  // its state comes with the next tick of ours
        }
        members.push_back(&*st);
    }
    gC.squadGathered = true;
    if (members.empty()) {
        return;
    }
    cw::Vec3 const player{PlayerEyes().x, PlayerEyes().y, PlayerEyes().z};  // the player: the drawn eyes, not the game's camera
    auto const ownerAt = owner != nullptr && owner != pawn && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
    ik::Vec3 const look = ownerAt ? V(*ownerAt) : gC.hold + YawForward(YawDeg(gC.holdRotation)) * 300.0;
    std::vector<cw::FormationSpot> const spots = cw::SquadFormation(player, {look.x, look.y, look.z}, static_cast<int>(members.size()),
        gSettings.squadGatherSideM * kUnitsPerMeter, gSettings.squadGatherBackM * kUnitsPerMeter, gC.number);
    // The step-up: everyone takes a spot (each keeps its own side), only those behind the player walk to theirs.
    std::vector<bool> steps(members.size(), true);
    if (stepUp) {
        for (std::size_t i = 0; i < members.size(); ++i) {
            cw::Vec3 const here{members[i]->place.x, members[i]->place.y, members[i]->place.z};
            double const off = cw::OffFocusDeg(player, {look.x, look.y, look.z}, here);
            steps[i] = cw::SquadStepsUp(player, {look.x, look.y, look.z}, here, gSettings.squadStepUpDeg);
            if (steps[i]) ++gC.squadSteppedUp;
            log::Info("convo: squad: an authored formation is kept; {} stands {:.0f} deg off the owner's bearing{}", members[i]->name, off,
                steps[i] ? std::format(", behind you: it steps up to its side beside you (worldSquadStepUp, past {:.0f} deg)",
                               gSettings.squadStepUpDeg)
                         : std::string(": it stays where the scene has it"));
        }
        if (std::find(steps.begin(), steps.end(), true) == steps.end()) {
            return;
        }
    }
    bool const underDip = !stepUp && gC.opening == cw::Opening::Cut;  // the opening put the player at Shepard's mark under a dip, just now
    std::vector<cw::Vec3> from;
    for (Stay const* st : members) {
        from.push_back({st->place.x, st->place.y, st->place.z});
    }
    std::vector<int> assigned = cw::AssignSpots(from, spots);  // each on its own side, the least walking in all
    // The formation (research/69 item 46): beside the player, the squad stood in a row with him seen from the owner (Kaidan and
    // Jenkins behind the player at Ashley's, 2026-11-22); its places are the ring's, each the free one nearest its bearing.
    std::vector<cw::FormationSpot> ringSpots;
    if (formation && gC.circle.formation) {
        ringSpots.reserve(members.size());
        assigned.clear();
        // Which free place each takes: the least walking in all (cw::AssignSpots; Jenkins was sent round the player to the far
        // side at Ashley's, 2026-11-22, when each took the place nearest its bearing in turn).
        std::vector<int> const free = cw::FreePlaces(gC.circle);
        std::vector<cw::FormationSpot> freeSpots;
        for (int const place : free) {
            freeSpots.push_back({cw::PlacePoint(gC.circle, place, gC.circle.centre.z), 0.0, 0.0});
        }
        std::vector<int> const byWalk = freeSpots.empty() ? std::vector<int>{} : cw::AssignSpots(from, freeSpots);
        for (std::size_t i = 0; i < members.size(); ++i) {
            Stay const& st = *members[i];
            int const planned = cw::PlannedPlace(gC.circle, CircleId(st.actor));  // the clusters' plan (research/69 item 48)
            int const place = planned >= 0 ? planned : i < byWalk.size() && byWalk[i] >= 0 ? free[static_cast<std::size_t>(byWalk[i])] : -1;
            cw::ConversationCircle trial = gC.circle;
            cw::CircleSpot const preview = cw::JoinCirclePlace(trial, CircleId(st.actor), {st.place.x, st.place.y, st.place.z}, place,
                gSettings.circleSettings);
            if (preview.already || preview.tooFar) {
                assigned.push_back(-1);
                continue;
            }
            cw::CircleSpot const spot = cw::JoinCirclePlace(gC.circle, CircleId(st.actor), {st.place.x, st.place.y, st.place.z}, place,
                gSettings.circleSettings);
            ++gC.circleJoined;
            ringSpots.push_back({spot.at, spot.faceYawDeg, i < spots.size() ? spots[i].delaySeconds : 0.5 + 0.9 * static_cast<double>(i)});
            assigned.push_back(static_cast<int>(ringSpots.size()) - 1);
        }
    }
    std::vector<cw::FormationSpot> const& placesFor = ringSpots.empty() ? spots : ringSpots;
    for (std::size_t i = 0; i < members.size() && i < assigned.size(); ++i) {
        if (!steps[i]) {
            continue;  // the step-up: it keeps the place the scene gave it
        }
        Stay& st = *members[i];
        if (assigned[i] < 0) {
            log::Info("convo: squad: {} has no place in the formation (too far, or already in it): it stays where it is", st.name);
            continue;
        }
        cw::FormationSpot const& spot = placesFor[static_cast<std::size_t>(assigned[i])];
        double const away = std::hypot(spot.at.x - st.place.x, spot.at.y - st.place.y);
        std::string notWalker;
        if (away < 100.0) {
            log::Info("convo: squad: {} is already beside you ({:.1f} m from its place in the formation)", st.name, away / kUnitsPerMeter);
            continue;
        }
        if (away > 1500.0) {
            log::Info("convo: squad: {} is {:.1f} m from its place beside you: too far, it stays where it is", st.name, away / kUnitsPerMeter);
            continue;
        }
        if (st.tracked || authored_moment::TrackMoves(st.actor) || !CanWalk(st, notWalker)) {
            log::Info("convo: squad: {} stays where it is ({})", st.name, notWalker.empty() ? "an authored walk moves it" : notWalker);
            continue;
        }
        ik::Vec3 at{spot.at.x, spot.at.y, st.place.z};
        auto const floorHere = FloorZ(pawn, st.place);
        auto const floorThere = FloorZ(pawn, at);
        if (!floorThere) {
            log::Info("convo: squad: no floor at {}'s place beside you: it stays where it is", st.name);
            continue;
        }
        at.z = *floorThere + (floorHere ? st.place.z - *floorHere : 0.0);
        EndWalk(st, "retarget", "the squad gathers");
        bool const held = HoldSquadmate(pawn, st, at);
        if (underDip && PutAt(st.actor, at)) {
            // The opening's cut: nobody sees the squad arrive, they are simply there.
            FaceYaw(st.actor, spot.faceYawDeg);
            if (auto const rot = player::Rotation(st.actor)) {
                SetDesired(st.actor, *rot, spot.faceYawDeg, true);
            }
            if (auto const now = player::Location(st.actor)) {
                st.place = V(*now);
            }
            st.shownYaw = spot.faceYawDeg;
            ++gC.squadPlaced;
            log::Info("convo: squad: {} is put at its place beside you under the opening's dip ({:.1f} m; facing {:.0f} deg){}", st.name,
                away / kUnitsPerMeter, spot.faceYawDeg, held ? ", held there by the squad's HOLD formation" : "");
            continue;
        }
        st.seatYaw = spot.faceYawDeg;
        st.walk.Jump(WalkPoint(at), WalkPoint(st.place), nowS - gSettings.walkSettleS - 0.1 + spot.delaySeconds,
            gSettings.walkMinM * kUnitsPerMeter);
        st.walkKind = "squad";
        st.walkFrom = st.place;
        ++gC.squadWalked;
        log::Info("convo: squad: {} walks {:.1f} m to its place beside you after {:.1f} s (facing {:.0f} deg){}", st.name,
            away / kUnitsPerMeter, spot.delaySeconds, spot.faceYawDeg, held ? ", held there by the squad's HOLD formation" : "");
    }
}

// The simulated left stick (the owner, 2026-11-12): toward a place, through the player's own walk step (the conversation's pace,
// the boundary, floors, walls, people, triggers). The player's own stick, or `mevr convo walk`, takes over at once; it stops on
// the place, or when it has not come nearer for two seconds (blocked). Never turns the player.
// A facing the stage set at once that points at Shepard's body (within 20 degrees) while his body stands away from the player
// (the eyes stand in for him): the yaw toward the player's eyes instead, if that differs by 10 degrees or more.
std::optional<double> StageFacingForPlayer(Stay const& st, double yawDeg) {
    if (!gEyesOn || gC.playerPawn == nullptr || st.actor == gC.playerPawn || !ue3::runtime::IsAlive(gC.playerPawn)) {
        return std::nullopt;
    }
    auto const head = MarkHeadOf(gC.playerPawn);
    if (!head) {
        return std::nullopt;
    }
    ik::Vec3 const eyes = PlayerEyes();
    double const toBody = std::atan2(head->at.y - st.place.y, head->at.x - st.place.x) * kRadToDeg;
    double const toEyes = std::atan2(eyes.y - st.place.y, eyes.x - st.place.x) * kRadToDeg;
    if (std::abs(YawDiffDeg(yawDeg, toBody)) > 20.0 || std::abs(YawDiffDeg(toEyes, toBody)) < 10.0) {
        return std::nullopt;
    }
    return toEyes;
}

// The player goes with Shepard to the mark the scene put him on under its black screen (the owner, 2026-11-14: "if the black
// fade happens, and our target npc moves positions, we should likely follow them on teleport"; research/69 "The fade that
// moves you"): his pawn put there, the held view, the follower's and the boundary's places moved by as much, a dip from black
// (gC.cut). Since 2026-11-16 whenever the black moves Shepard (worldBlackMoves, BlackMovesPlayer), a view walking apart from
// him included (it joins him there). Conversations only: a moment has its own (TickMoment's move under black). False when it
// can't or needn't: a mark within "where he stands" (the opening's 1.5 m) is walked to, as before, since the game's black screen is
// often gone by then and a dip for a step would blink a second time (Virmire's, 0.66 m, 2026-11-14).
void HidePawn(ue3::Object* pawn, bool hide);
void ClearTrail();

bool TeleportPlayerTo(ue3::Object* pawn, ik::Vec3 const& mark) {
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn)) {
        return false;
    }
    auto const at = player::Location(pawn);
    // The player's feet: the pawn's, or the view's own where it walks apart from him (a walk-in by the view).
    std::optional<ik::Vec3> const feet = gC.detached ? std::optional<ik::Vec3>(gC.detachedAt) : at ? std::optional<ik::Vec3>(V(*at)) : std::nullopt;
    if (!feet || std::hypot(mark.x - feet->x, mark.y - feet->y) <= cw::OpeningLimits{}.stayUnits || !PutAt(pawn, mark)) {
        return false;
    }
    auto const actual = player::Location(pawn);
    ik::Vec3 const delta = (actual ? V(*actual) : mark) - *feet;
    if (gC.detached) {
        // The view and the body are one again at the mark (as on arrival: MovePlayer's join).
        gC.detached = false;
        gC.wantedMark.reset();
        ClearTrail();
        HidePawn(pawn, false);
        gC.settleUntilMs = GetTickCount64() + 1500;
    }
    gC.hold = gC.hold + delta;
    if (gC.anchorHead) {
        *gC.anchorHead = *gC.anchorHead + delta;
    }
    gC.follow.place = {gC.follow.place.x + delta.x, gC.follow.place.y + delta.y, gC.follow.place.z + delta.z};
    gC.follow.anchor = {gC.follow.anchor.x + delta.x, gC.follow.anchor.y + delta.y, gC.follow.anchor.z + delta.z};
    for (Stay& st : gStay) {
        if (st.actor == pawn) {
            st.place = actual ? V(*actual) : mark;
        }
    }
    if (gC.boundaryAt) {
        *gC.boundaryAt = *gC.boundaryAt + delta;
    }
    ++gC.cut;  // the host dips from black
    log::Info("convo: at {:.1f} s under the game's black screen the player goes with Shepard to his new mark ({:.2f} m) under a dip{}",
        Seconds(), std::hypot(delta.x, delta.y) / kUnitsPerMeter, gC.talkToMovedUnderBlack ? " (the one the player talks to was moved too)" : "");
    return true;
}

void StartSteer(char const* why, std::optional<ik::Vec3> to = std::nullopt) {
    if (!to) {
        to = gC.sceneWants;
    }
    ue3::Object* const shep = ShepardPawn();
    // From the player's feet: a view that walks apart from the body (a moment, a walk-in by the view) has its own.
    std::optional<ik::Vec3> at;
    if (gC.detached) {
        at = gC.detachedAt;
    } else if (shep != nullptr && ue3::runtime::IsAlive(shep)) {
        if (auto const p = player::Location(shep)) {
            at = V(*p);
        }
    }
    if (!to || !at) {
        return;
    }
    double const left = std::hypot(to->x - at->x, to->y - at->y);
    if (left <= 30.0) {
        log::Info("convo: steer: {} ({:.2f} m away): the player already stands there", why, left / kUnitsPerMeter);
        return;
    }
    gC.steerTo = *to;
    gC.steerBest = left;
    gC.steerProgressS = Seconds();
    gC.steerWalkedUnits = 0.0;
    log::Info("convo: steer: {} {:.2f} m away at {}: the simulated stick walks the player there (his own stick takes over)", why,
        left / kUnitsPerMeter, F(*to));
}

// Shepard's pawn: the conversation's, else the player's (a moment keeps no conversation).
ue3::Object* ShepardPawn() {
    if (gC.playerPawn != nullptr) {
        return gC.playerPawn;
    }
    ue3::Object* const controller = player::Controller();
    return controller != nullptr ? player::Pawn(controller) : nullptr;
}

// The world's pawn list (WorldInfo.PawnList, then each Pawn.NextPawn), live pawns only. A level torn down under a scene (a
// save's load) leaves freed pawns in it whose NextPawn is garbage, so the walk stops at the first entry that is not a live
// object: a conversation's last record from above listed its bystanders that way and read 0xFFFFFFFFFFFFFFFF, which ended the
// game (the regression set's second pass, 2026-11-12 22:36, Liara's scene loading after the Council's).
std::vector<ue3::Object*> LivePawns(ue3::Object* world) {
    std::vector<ue3::Object*> out;
    if (world == nullptr || !ue3::runtime::IsAlive(world)) {
        return out;
    }
    ue3::Object* o = gWorldPawns.Read<ue3::Object*>(world).value_or(nullptr);
    for (int guard = 0; o != nullptr && guard < 512 && ue3::runtime::IsAlive(o); ++guard) {
        out.push_back(o);
        o = gNextPawnOf.Read<ue3::Object*>(o).value_or(nullptr);
    }
    return out;
}

ue3::Object* WorldOf(ue3::Object* actor) {
    return actor != nullptr && ue3::runtime::IsAlive(actor) ? gWorldOfActor.Read<ue3::Object*>(actor).value_or(nullptr) : nullptr;
}

// Every person shown within `units` of `at` (not Shepard), at most `max`: a moment's people (it tracks nobody).
std::vector<ue3::Object*> NearPawns(ik::Vec3 const& at, double units, std::size_t max) {
    std::vector<ue3::Object*> out;
    for (ue3::Object* const o : LivePawns(WorldOf(ShepardPawn()))) {
        if (out.size() >= max) {
            break;
        }
        if (IsShepardPawn(o) || !player::IsBioPawn(o) || gActorHidden.ReadBool(o).value_or(true)) {
            continue;
        }
        if (auto const p = player::Location(o); p && Dist(V(*p), at) <= units) {
            out.push_back(o);
        }
    }
    return out;
}

bool MomentHeld();
std::optional<bool> gEyesOverride;  // `mevr convo eyes on|off`: the stand-in switched for an A/B (tests); unset: worldLookEyes

// Whose looks the eyes stand-in takes: the conversation's people, else (a moment: the track walks Shepard's hidden pawn while
// the view stays the player's) everyone shown within 20 m of the player.
std::vector<ue3::Object*> EyesPeople() {
    std::vector<ue3::Object*> out;
    if (gC.on) {
        for (Stay const& st : gStay) {
            out.push_back(st.actor);
        }
    } else if (MomentHeld()) {
        out = NearPawns(PlayerEyes(), 2000.0, 24);
    }
    return out;
}

// Each tick before the looks: whether Shepard's body stands away from the player's eyes (his head bone half a metre from where
// they are drawn, flat; with him again under 0.35 m), and if so the eyes at the player's, the game's own looks at Shepard moved
// to them at their rank. Measured from the drawn eyes, not the held place (the game's camera, 0.43 m ahead of them): with his
// body under the player his head bone is 0.07-0.17 m from the eyes (research/69 "Heads at the drawn eyes"). In a conversation
// and in a moment.
void StepEyes() {
    bool away = false;
    ue3::Object* const shep = ShepardPawn();
    if (gEyesOverride.value_or(gSettings.lookEyes) && gC.world && shep != nullptr && ue3::runtime::IsAlive(shep)) {
        // (The stage's head, not the drawn one: the body follower draws his body under the player in every scene in the world
        // since 2026-11-13, and whether the game's looks at "Shepard" read his drawn or his animated head is [verify]; deciding
        // by the stage's head, the stand-in covers either.)
        auto const head = MarkHeadOf(shep);
        auto const at = head ? std::optional<ik::Vec3>{head->at} : [&]() -> std::optional<ik::Vec3> {
            auto const p = player::Location(shep);
            return p ? std::optional<ik::Vec3>{V(*p)} : std::nullopt;
        }();
        ik::Vec3 const eyes = PlayerEyes();
        away = at && std::hypot(at->x - eyes.x, at->y - eyes.y) > (gEyesOn ? 35.0 : 50.0);
    }
    if (!away) {
        if (gEyesOn) {
            gEyesOn = false;
            GiveBackEyes("Shepard's body is with the player again");
        }
        return;
    }
    ue3::Object* const eyes = EnsureEyes();
    if (eyes == nullptr) {
        gEyesOn = false;
        return;
    }
    PutAt(eyes, PlayerEyes());  // where the player's eyes are drawn (with the head's tracking), not the game's camera
    if (!gEyesOn) {
        gEyesOn = true;
        log::Info("convo: eyes: Shepard's body stands away from the player's view: heads that look at him look at the player's eyes");
    }
    for (ue3::Object* const actor : EyesPeople()) {
        if (actor == nullptr || IsShepardPawn(actor) || !ue3::runtime::IsAlive(actor) || !IsShepardPawn(RawLookTarget(actor))) {
            continue;
        }
        ue3::Object* const data = gPawnLookData.Read<ue3::Object*>(actor).value_or(nullptr);
        std::int32_t const rank = data != nullptr ? gLookDataRank.Read<std::int32_t>(data).value_or(gSettings.lookRank) : gSettings.lookRank;
        bool const moved = SetLookRanked(actor, eyes, rank) && RawLookTarget(actor) == eyes;
        moved ? ++gC.eyesSwapped : ++gC.eyesRefused;
        if (!gEyesLogged.contains(actor)) {
            gEyesLogged[actor] = moved;
            log::Info("convo: eyes: at {:.1f} s {}'s look at Shepard (rank {}) {}", Seconds(), ShortName(actor), rank,
                moved ? "moved to the player's eyes" : "could not be moved (the game kept its own)");
        }
    }
}

void StepCircle(ue3::Object* pawn, ue3::Object* speakerNow, ue3::Object* listener, double nowS, double dt) {
    if (!CircleOn()) {
        if (StepUpOn()) {
            GatherSquad(pawn, speakerNow, listener, nowS, true);  // an authored formation kept: only the squad behind the player
        }
        return;
    }
    GatherSquad(pawn, speakerNow, listener, nowS);
    ue3::Object* const playerPawn = gC.playerPawn != nullptr ? gC.playerPawn : pawn;
    cw::Vec3 const player{PlayerEyes().x, PlayerEyes().y, PlayerEyes().z};  // the player: the drawn eyes, not the game's camera
    cw::CircleSettings const& cs = gSettings.circleSettings;
    auto const stayOf = [&](ue3::Object* a) {
        return std::find_if(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == a; });
    };
    ue3::Object* const conv = gC.object;
    if (!gC.graphRead) {
        gC.graphRead = true;
        gC.graph = ReadGraph(conv);
        log::Info("convo: circle: the dialogue read for the look ahead: {} lines of others', {} of the player's ({} lines ahead)",
            gC.graph.entries.size(), gC.graph.replyEntries.size(), gSettings.lookahead);
    }
    int const entry = gCurrentEntry.Read<int>(conv).value_or(-1);
    // People talking among themselves move for nobody (Wrex and Fist's bouncer, with the player watching): the circle forms only
    // once the player speaks or is spoken to, now or within the lines read ahead.
    bool const involved = speakerNow == playerPawn || listener == playerPawn || cw::PlayerSoon(gC.graph, entry, gSettings.lookahead);
    if (!gC.circle.made) {
        if (!involved || !FormCircle(pawn, speakerNow, listener)) {
            return;
        }
    }
    // Who joins now: whoever speaks or is spoken to, and whoever will within the lines read ahead (they set off early, so they
    // are near by their line).
    struct Wanted {
        ue3::Object* actor;
        std::string why;
        bool early;
    };
    std::vector<Wanted> wanted;
    if (!gC.silentJoined) {
        // The clusters' silent of the conversation (not the squad, which GatherSquad gives its places): to the second ring if they
        // stand in someone's way or in a line, else where they are.
        gC.silentJoined = true;
        for (cw::ConversationCircle::Planned const& q : gC.circle.plan) {
            ue3::Object* const a = q.id < static_cast<int>(gC.circleActors.size()) ? gC.circleActors[static_cast<std::size_t>(q.id)] : nullptr;
            if (a != nullptr && static_cast<cw::FormationRole>(q.role) == cw::FormationRole::Silent && !IsSquad(a)) {
                wanted.push_back({a, "stands with the group, silent", false});
            }
        }
    }
    wanted.push_back({speakerNow, "speaks", false});
    wanted.push_back({listener, "is spoken to", false});
    for (cw::Upcoming const& u : cw::UpcomingPeople(gC.graph, entry, gSettings.lookahead)) {
        wanted.push_back({PersonOfIndex(conv, pawn, u.index), std::format("takes part {} line{} from now", u.linesAway,
                                                                        u.linesAway == 1 ? "" : "s"), true});
    }
    int order = 0;
    for (Wanted const& w : wanted) {
        ue3::Object* const a = w.actor;
        if (a == nullptr || a == playerPawn || a == pawn || !ue3::runtime::IsAlive(a) || gActorHidden.ReadBool(a).value_or(false)) {
            continue;
        }
        auto const st = stayOf(a);
        if (st == gStay.end()) {
            continue;  // not seen in a tick of ours yet: next tick
        }
        int const id = CircleId(a);
        if (std::find(gC.circleOutIds.begin(), gC.circleOutIds.end(), id) != gC.circleOutIds.end()) {
            continue;
        }
        cw::ConversationCircle trial = gC.circle;
        cw::CircleSpot const preview = cw::JoinCircle(trial, id, {st->place.x, st->place.y, st->place.z}, false, cs);
        if (preview.already) {
            continue;
        }
        std::string notWalker;
        if (preview.walk && !CanWalk(*st, notWalker)) {
            // A hologram on its kiosk (Avina), someone seated: it takes part where it is (2026-11-11: the circle walked Avina off
            // her pedestal and she bobbed up and down, 86 placements in drawn frames).
            gC.circleOutIds.push_back(id);
            ++gC.circleStill;
            log::Info("convo: circle: {} {}, but it is {}: it takes part where it is", st->name, w.why, notWalker);
            continue;
        }
        cw::CircleSpot const spot = cw::JoinCircle(gC.circle, id, {st->place.x, st->place.y, st->place.z}, false, cs);
        if (spot.tooFar) {
            gC.circleOutIds.push_back(id);
            ++gC.circleOut;
            log::Info("convo: circle: {} {} {}: it stays where it is", st->name, w.why, spot.walkUnits > 0.0
                ? std::format("{:.1f} m from its place in the circle: too far to walk in", spot.walkUnits / kUnitsPerMeter)
                : std::string("with no place left in the formation (more than a walk away when it formed), and in a line where it stands"));
            continue;
        }
        ++gC.circleJoined;
        if (!spot.walk || st->tracked || authored_moment::TrackMoves(a)) {
            log::Info("convo: circle: {} {} and joins where it stands ({:.1f} m from you{})", st->name, w.why,
                std::hypot(st->place.x - player.x, st->place.y - player.y) / kUnitsPerMeter,
                st->tracked || authored_moment::TrackMoves(a) ? ", an authored walk moves it"
                : gC.circle.formation ? ", in view of everyone" : "");
            continue;
        }
        if (gC.circle.formation && std::hypot(st->place.x - player.x, st->place.y - player.y) <= cs.inRangeUnits) {
            ++gC.circleUnlined;
            log::Info("convo: circle: {} stands within talking range but in a line with others seen from someone: it takes its place "
                      "in the formation", st->name);
        }
        if (w.early) {
            ++gC.circleEarly;
        }
        WalkIntoCircle(*st, pawn, spot, nowS, order++, w.why.c_str());
    }
    // The player walked off and stood: the circle gathers round the player again, nearest first.
    if (gC.circle.made && !gC.circle.members.empty() && cw::ShouldRegather(gC.regather, gC.circle, player, dt, cs)) {
        cw::ConversationCircle const old = gC.circle;
        ue3::Object* const anchor = gC.circleActors[static_cast<std::size_t>(old.members.front().id)];
        auto const anchorSt = stayOf(anchor);
        cw::Vec3 const toward = anchorSt != gStay.end() ? cw::Vec3{anchorSt->place.x, anchorSt->place.y, anchorSt->place.z} : old.centre;
        log::Info("convo: circle: you stood {:.1f} m from where it formed: it gathers round you again", std::hypot(player.x - old.player.x,
            player.y - old.player.y) / kUnitsPerMeter);
        gC.circle = cw::MakeCircle(player, toward, old.people, cs);
        gC.regather = {};
        ++gC.circleRegathers;
        std::vector<std::pair<double, int>> byDistance;
        for (cw::ConversationCircle::Member const& m : old.members) {
            auto const st = stayOf(gC.circleActors[static_cast<std::size_t>(m.id)]);
            if (st != gStay.end()) {
                byDistance.push_back({std::hypot(st->place.x - player.x, st->place.y - player.y), m.id});
            }
        }
        std::sort(byDistance.begin(), byDistance.end());
        int k = 0;
        for (auto const& [distance, id] : byDistance) {
            auto const st = stayOf(gC.circleActors[static_cast<std::size_t>(id)]);
            bool const first = gC.circleActors[static_cast<std::size_t>(id)] == gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
            cw::CircleSpot const spot = cw::JoinCircle(gC.circle, id, {st->place.x, st->place.y, st->place.z}, first, cs);
            if (spot.walk && !st->tracked) {
                WalkIntoCircle(*st, pawn, spot, nowS, k++, "gathers round you");
            }
        }
    }
}

// The world's clock (WorldInfo.TimeSeconds, what LastRenderTime is written in), or nullopt.
std::optional<double> WorldNowS() {
    ue3::Object* const pawn = player::Pawn(player::Controller());
    ue3::Object* const world = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? gWorldOfActor.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const t = world != nullptr ? gWorldSeconds.Read<float>(world) : std::nullopt;
    return t ? std::optional<double>(*t) : std::nullopt;
}

// Seconds since a view last drew a mesh (PrimitiveComponent.LastRenderTime: frustum, occlusion and hide flags all leave it
// behind), or nullopt.
std::optional<double> DrawnAgoS(ue3::Object* mesh) {
    if (mesh == nullptr || !ue3::runtime::IsAlive(mesh)) {
        return std::nullopt;
    }
    auto const now = WorldNowS();
    auto const last = gCompLastRender.Read<float>(mesh);
    if (!now || !last) {
        return std::nullopt;
    }
    return *now - *last;
}

// Whether a world point stands inside the head's view: 35 degrees each way (tan 35 = 0.70), as arm_ik::MeasureHands' wrists, clear
// of the picture's edge. Nullopt without a view frame.
std::optional<bool> InHeadView(ik::Vec3 const& p) {
    auto const frame = view_anchor::Current();
    if (!frame) {
        return std::nullopt;
    }
    XrVector3f const t = engine::ToTracking(*frame, engine::UnrealVector{p.x, p.y, p.z});
    XrPosef const& head = frame->head;
    ik::Quat const toHead = ik::Conjugate({head.orientation.x, head.orientation.y, head.orientation.z, head.orientation.w});
    ik::Vec3 const v = ik::Rotate(toHead, {t.x - head.position.x, t.y - head.position.y, t.z - head.position.z});
    return v.z < -0.05 && std::abs(v.x) <= -0.70 * v.z && std::abs(v.y) <= -0.70 * v.z;
}

// The broken runs' hides (mevr convo hide): the player's body mesh (slot 0) or the conversation owner's (slot 1) hidden while
// the switch is on and a scene plays in the world; shown again when it goes off and at the scene's end (ShowTestHidden).
void SetTestHidden(int slot, ue3::Object* mesh, bool hide) {
    if (mesh == nullptr || !ue3::runtime::IsAlive(mesh) || gPrimitiveSetHidden.Get() == nullptr) {
        gHiddenForTest[slot] = nullptr;
        return;
    }
    ue3::Params p(ue3::runtime::Get(), gPrimitiveSetHidden.Get());
    p.SetBool("NewHidden", hide);
    ue3::runtime::Call(mesh, gPrimitiveSetHidden.Get(), p);
    gHiddenForTest[slot] = hide ? mesh : nullptr;
    log::Info("convo: {} {}'s mesh for a broken run", hide ? "hid" : "showed again", slot == 0 ? "the player's body" : "a person");
}

void ShowTestHidden() {
    for (int slot : {0, 1}) {
        if (gHiddenForTest[slot] != nullptr) {
            SetTestHidden(slot, gHiddenForTest[slot], false);
        }
    }
}

void ApplyTestHides() {
    if (gHideBodyTest && gHiddenForTest[0] == nullptr) {
        SetTestHidden(0, player::Mesh(player::BioPawn(player::Controller())), true);
    } else if (!gHideBodyTest && gHiddenForTest[0] != nullptr) {
        SetTestHidden(0, gHiddenForTest[0], false);
    }
    if (gHidePersonTest && gHiddenForTest[1] == nullptr && gC.object != nullptr && ue3::runtime::IsAlive(gC.object)) {
        ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
        if (owner != nullptr && ue3::runtime::IsAlive(owner) && !IsShepardPawn(owner)) {
            SetTestHidden(1, player::Mesh(owner), true);
        }
    } else if (!gHidePersonTest && gHiddenForTest[1] != nullptr) {
        SetTestHidden(1, gHiddenForTest[1], false);
    }
}

// The live audit, each tenth of a second of a scene in the world (KeepInPlace). Each rule that trips is logged once
// (`convo: audit: <rule>`) and, with the stances on, recorded from above (`finding-<rule>`).
void StepAudit(ue3::Object* speaker, ue3::Object* listener) {
    Convo::Audit& a = gC.audit;
    double const now = Seconds();
    if (gC.cut != a.cutSeen) {
        a.cutSeen = gC.cut;
        a.settleUntilS = now + 1.5;
    }
    auto trip = [&](char const* rule, std::string const& detail) {
        std::string const tag = std::string("|") + rule + "|";
        if (a.tripped.find(tag) != std::string::npos) {
            return;
        }
        a.tripped += tag;
        log::Info("convo: audit: {}: {} (at {:.1f} s)", rule, detail, now);
        if (gSettings.stances || gStancesOverride.value_or(false)) {
            log::Info("convo: {}", WriteStance(std::string("finding-") + rule));
        }
    };
    // The stick as a player holds it (research/69 "Obvious bugs, measured"), each tick, the scene settling or not: the walk a
    // reply's stick makes comes in the cut that follows the pick. The lurch after every reply (2026-11-10): the stick that picked
    // walked the player half a metre as the wheel closed. The right stick in a conversation turned nobody (2026-11-11).
    if (gC.openingDone && gDrawnEyes) {
        vr::controllers::State const sticks = SticksNow();
        double const pushed = sticks.active ? std::hypot(sticks.left.stickX, sticks.left.stickY) : 0.0;
        double const step = a.lastInputS == 0.0 ? 0.0 : std::clamp(now - a.lastInputS, 0.0, 0.5);
        a.lastInputS = now;
        ik::Vec3 const eyesNow = PlayerEyes();
        if (a.wheelWas && !gC.wheel && pushed >= 0.3) {
            a.pickWatch = true;
            a.pickEyes = eyesNow;
            a.pickAtS = now;
            ++a.picksHeld;
        }
        a.wheelWas = gC.wheel;
        if (a.pickWatch) {
            double const moved = std::hypot(eyesNow.x - a.pickEyes.x, eyesNow.y - a.pickEyes.y) / kUnitsPerMeter;
            a.movedByPickM = std::max(a.movedByPickM, moved);
            if (moved >= 0.2) {
                trip("moved-by-pick", std::format("the stick that picked the reply walked the player {:.2f} m {:.1f} s after the wheel closed, "
                                                  "before it was let go", moved, now - a.pickAtS));
                a.pickWatch = false;
            } else if (pushed < 0.25 || now - a.pickAtS > 3.0 || gC.wheel) {
                a.pickWatch = false;
            }
        }
        if (sticks.active && std::abs(sticks.right.stickX) >= 0.7 && !gC.wheel) {
            if (a.turnHeldS == 0.0) {
                a.turnFromDeg = gC.turnedDeg;
                ++a.turnsTested;
            }
            a.turnHeldS += std::max(step, 1e-3);
            double const turned = std::abs(gC.turnedDeg - a.turnFromDeg);
            a.turnMaxDeg = std::max(a.turnMaxDeg, turned);
            if (a.turnHeldS >= 1.0 && turned < 10.0) {
                trip("turn-ignored", std::format("the right stick held ({:.2f}) for {:.1f} s turned the view {:.0f} deg", sticks.right.stickX,
                    a.turnHeldS, turned));
            }
        } else {
            a.turnHeldS = 0.0;
        }
    }
    if (now < a.nextS || now < a.settleUntilS || !gC.openingDone || !gDrawnEyes) {
        return;
    }
    double const dt = a.nextS == 0.0 ? 0.1 : std::clamp(now - (a.nextS - 0.1), 0.0, 0.5);
    a.nextS = now + 0.1;
    ApplyTestHides();
    ik::Vec3 const eyes = PlayerEyes();
    ue3::Object* const shep = ShepardPawn();
    auto const shepHead = shep != nullptr && ue3::runtime::IsAlive(shep) ? HeadOf(shep) : std::nullopt;
    double const gap = shepHead ? std::hypot(shepHead->at.x - eyes.x, shepHead->at.y - eyes.y) : 0.0;
    a.sampledS += dt;
    if (shepHead && !gC.detached && !gHd.hid) {  // (a body the head drive hid is not seen: research/69 item 45)
        a.gapMaxM = std::max(a.gapMaxM, gap / kUnitsPerMeter);
        if (gap >= 30.0) {
            a.gapOverS += dt;
            if (a.gapOverS >= 1.0) {
                trip("eyes-off-body", std::format("Shepard's head bone {:.2f} m from the player's eyes for {:.1f} s", gap / kUnitsPerMeter, a.gapOverS));
            }
        }
    }
    // The body tracking's frame (research/69 "The body that stayed at the mark"): driven by tracked controllers in a scene in the
    // world, arm IK places the body in the player's view; a second of it placing the body by Shepard's head instead (its third
    // person) is a finding. The council hearing spent 4.5 minutes so in the owner's session, which no unattended run could see:
    // the fake headset has no controllers (an audit run replays a recording's hands now).
    bool const driving = arm_ik::Status().starts_with("driving");
    if (driving && !arm_ik::FirstPerson()) {
        a.thirdPersonS += dt;
        if (a.thirdPersonS >= 1.0) {
            trip("body-third-person", std::format("arm IK placed the body by Shepard's head, not in the player's view, for {:.1f} s", a.thirdPersonS));
        }
    }
    // The body where the player can see it (research/69 "Seeing the body in the audit", 2026-11-13): each drawn wrist against
    // its controller in the player's own frame. In first person it sits 7 units behind the grip; a body left at the mark puts
    // it metres away whatever arm IK says of itself (its own verdict is the rule above).
    if (driving) {
        a.armDrivenS += dt;
        if (auto const hands = arm_ik::MeasureHands(); hands && hands->valid[0] && hands->valid[1]) {
            a.handsSampledS += dt;
            // A hand hand contact held off its goal stands at a wall or a person by design: only the rest of its gap counts.
            std::array<double, 2> const held = hand_contact::HeldOffM();
            double const off = std::max(std::max(0.0, hands->fromGripM[0] - held[0]), std::max(0.0, hands->fromGripM[1] - held[1]));
            a.handsOffMaxM = std::max(a.handsOffMaxM, off);
            if (off >= 0.3) {
                a.handsOffS += dt;
                if (a.handsOffS >= 1.0) {
                    trip("hands-off-controllers", std::format("Shepard's drawn hands {:.2f} and {:.2f} m from the controllers for {:.1f} s",
                        hands->fromGripM[0], hands->fromGripM[1], a.handsOffS));
                }
            }
            if (hands->inView[0] && hands->inView[1]) {
                a.handsInViewS += dt;
            }
            // ... and drawn: a wrist inside the view puts the body's mesh in the picture, so a view must have drawn it.
            if ((hands->inView[0] || hands->inView[1]) && !gC.detached && !gHd.hid) {
                if (auto const ago = DrawnAgoS(player::Mesh(player::BioPawn(player::Controller())))) {
                    a.bodyCheckedS += dt;
                    a.bodyUndrawnMaxS = std::max(a.bodyUndrawnMaxS, std::min(*ago, 600.0));
                    if (*ago >= 0.3) {
                        a.bodyUndrawnS += dt;
                        if (a.bodyUndrawnS >= 1.0) {
                            trip("body-not-drawn", std::format("the player's body in view (a drawn wrist inside the head's view) but not drawn for "
                                                               "{:.1f} s ({:.1f} s so in all)", *ago, a.bodyUndrawnS));
                        }
                    }
                }
            }
        }
    }
    // The eyes' height (research/69 "The view that floated", 2026-11-13): the drawn eyes above the floor under them against the
    // player's own eyes above the real floor (the headset's), else Shepard's standing eyes at the drawn body's size (the fake
    // headset has no height). 0.3 m off for a second: floating, or sunk into the floor.
    // The rule is the three games' (cw::EyeHeightAuditStep; the sequels' AuditStep in game/SequelConversationWorld).
    if (!gC.detached) {
        std::optional<double> const expected = cw::AuditEyeM(
            gFloorNow && gFloorNow->valid ? std::optional<double>(gFloorNow->eyeHeight) : std::nullopt,
            mevr::game::body_scale::ShepardStandingEyeM(), arm_ik::BodyScaleNow());
        if (expected) {
            if (auto const floor = FloorZ(gC.playerPawn, eyes - ik::Vec3{0.0, 0.0, 100.0})) {
                cw::EyeHeightAudit eye{a.eyeCheckedS, a.eyeOffS, a.eyeOffMaxM};
                if (auto const v = cw::EyeHeightAuditStep(eye, eyes.z, *floor, expected, kUnitsPerMeter, dt); v && v->trip) {
                    trip("eye-height", std::format("the eyes drawn {:.2f} m above the floor under them, the player's {:.2f} m: {:+.2f} m ({})",
                        (eyes.z - *floor) / kUnitsPerMeter, *expected, v->offM, v->offM > 0 ? "floating" : "sunk"));
                }
                a.eyeCheckedS = eye.checkedS;
                a.eyeOffS = eye.offS;
                a.eyeOffMaxM = eye.offMaxM;
            }
        }
    }
    // The near plane the frame was drawn with (the director's cut everything within it away from the eyes: 2026-11-10).
    if (gDrawnNear > 0.0f) {
        a.nearMax = std::max(a.nearMax, static_cast<double>(gDrawnNear));
        if (gDrawnNear > 15.0f) {
            a.nearOverS += dt;
            if (a.nearOverS >= 0.5) {
                trip("near-plane", std::format("the frame drawn with a near plane of {:.0f} units ({:.2f} m): everything nearer the eyes cut away",
                    gDrawnNear, gDrawnNear / kUnitsPerMeter));
            }
        }
    }
    // The facing the scene gave the player: the held yaw without his own turns (the right stick's; a speaker behind a player who
    // turned away is his choice, not the composition's).
    double const holdYaw = YawDeg(gC.holdRotation) - gC.turnedDeg;
    // Whom a staged scene composed someone to address when that is another of its people (cw::AddressesAnother; the owner, 2026-12-04:
    // Udina before the Council "is supposed to talk to the council instead of me"): a staged scene's bodies keep its facings (no re-face
    // for the player there), so the body's facing is the scene's. Its look is then not owed to the player.
    auto const addressesAnother = [&](ue3::Object* actor, ue3::Vector const& place) {
        if (!gC.staged) return false;
        auto const rot = player::Rotation(actor);
        if (!rot) return false;
        std::vector<cw::Vec3> playerAt{cw::Vec3{eyes.x, eyes.y, eyes.z}};
        if (gC.composedAt) playerAt.push_back(cw::Vec3{gC.composedAt->x, gC.composedAt->y, gC.composedAt->z});
        std::vector<cw::Vec3> others;
        for (Stay const& o : gStay) {
            if (o.actor == actor || o.actor == nullptr || IsShepardPawn(o.actor) || !ue3::runtime::IsAlive(o.actor)) continue;
            if (auto const there = player::Location(o.actor)) others.push_back(cw::Vec3{there->x, there->y, there->z});
        }
        return cw::AddressesAnother(cw::Vec3{place.x, place.y, place.z}, YawDeg(*rot), playerAt, others);
    };
    std::vector<cw::LookSample> looks;
    for (Stay const& st : gStay) {
        ue3::Object* const actor = st.actor;
        if (actor == nullptr || IsShepardPawn(actor) || !ue3::runtime::IsAlive(actor) || gActorHidden.ReadBool(actor).value_or(false)) {
            continue;
        }
        if (auto const at = player::Location(actor)) {
            double const d = std::hypot(at->x - eyes.x, at->y - eyes.y) / kUnitsPerMeter;
            a.closeMinM = std::min(a.closeMinM, d);
            if (d < 0.5) {
                trip("too-close", std::format("{} {:.2f} m from the player's eyes", st.name, d));
            }
            // Someone of the scene the player can see (in view, a clear line from the eyes to the head, within 12 m) must be drawn:
            // a person the culling camera left out stood on its place undrawn (the comm room, 2026-11-06).
            if (auto const head = HeadOf(actor); head && Dist(head->at, eyes) <= 1200.0 && InHeadView(head->at).value_or(false) &&
                                                 LineOfSight(gC.playerPawn, eyes, head->at)) {
                if (auto const ago = DrawnAgoS(player::Mesh(actor))) {
                    a.sightCheckedS += dt;
                    if (*ago >= 0.3) {
                        a.personUndrawnS += dt;
                        if (a.personUndrawn.empty()) {
                            a.personUndrawn = st.name;
                        }
                        if (a.personUndrawnS >= 1.0) {
                            trip("person-not-drawn", std::format("{} in view and in sight {:.1f} m from the eyes, not drawn for {:.1f} s",
                                st.name, Dist(head->at, eyes) / kUnitsPerMeter, *ago));
                        }
                    }
                }
            }
            if (actor == speaker && (listener == shep || listener == gC.playerPawn) && !addressesAnother(actor, *at)) {
                double const bearing = std::atan2(at->y - eyes.y, at->x - eyes.x) * kRadToDeg;
                if (cw::SpeakerBehind({eyes.x, eyes.y, eyes.z}, holdYaw, {at->x, at->y, at->z})) {  // (research/117: not within 1.5 m)
                    a.speakerBehindS += dt;
                    if (a.speakerBehindS >= 1.0) {
                        trip("speaker-behind", std::format("{} speaks to the player {:.0f} deg from where his body faces", st.name,
                            std::abs(YawDiffDeg(bearing, holdYaw))));
                    }
                }
            }
        }
        ue3::Object* const target = RawLookTarget(actor);
        bool const atShepard = IsShepardPawn(target);
        bool const atPlayer = atShepard || (target != nullptr && target == gEyes);
        // Owed to the player (cw::LookOwedToPlayer, the owner's 2026-12-04 caution): the speaker's or the one spoken to, a bystander's
        // only within a glance of its body's facing, never one a staged scene faces to another of its people.
        bool meant = false;
        if (atPlayer) {
            auto const at = player::Location(actor);
            auto const rot = player::Rotation(actor);
            bool const pair = actor == speaker || actor == listener;
            double const offBody = at && rot ? std::abs(YawDiffDeg(std::atan2(eyes.y - at->y, eyes.x - at->x) * kRadToDeg, YawDeg(*rot))) : 0.0;
            meant = cw::LookOwedToPlayer(!pair, offBody, pair && at ? addressesAnother(actor, *at) : false,
                at ? std::hypot(eyes.x - at->x, eyes.y - at->y) : 0.0);
        }
        auto const head = HeadOf(actor);
        looks.push_back({reinterpret_cast<std::uintptr_t>(actor), st.name, meant,
            head ? std::optional<double>(AngleDeg(head->axis[0], eyes - head->at)) : std::nullopt});
        if (!atPlayer) {
            continue;
        }
        if (atShepard && gap >= 50.0) {
            a.lookAtBodyS += dt;
            if (a.lookAtBodyS >= 0.3) {
                trip("look-at-body", std::format("{}'s look target is Shepard with his head {:.2f} m from the player's eyes", st.name,
                    gap / kUnitsPerMeter));
            }
        }
        if (head && meant) {
            double const off = *looks.back().offDeg;
            Convo::Audit::Face& f = a.faces[actor];
            f.sum += off;
            ++f.n;
            f.maxDeg = std::max(f.maxDeg, off);
            f.over35 += off > 35.0 ? 1 : 0;
            f.band += off >= 80.0 && off <= 100.0 ? 1 : 0;
        }
    }
    cw::LookAuditSample(a.looks, now, looks);
}

// Continuity: no visible body pops (lane ME1CONT; the shared core through ME1's adapter).
#include "game/ConversationContinuityLe1.inc"

void KeepInPlace(ue3::Object* pawn) {
    if (!gC.on || !gInWorldForStay || !gSettings.stay || gSetLocation.Get() == nullptr || gC.object == nullptr ||
        !ue3::runtime::IsAlive(gC.object)) {
        EndWalks("keeping in place is unavailable");
        gStayMs = 0;
        return;
    }
    std::uint64_t const now = GetTickCount64();
    double const elapsed = gStayMs == 0 ? 0.0 : static_cast<double>(now - gStayMs) / 1000.0;
    double const dt = std::clamp(elapsed, 0.0, 0.1); // cap our own slide/turn step, not the engine's elapsed movement
    gStayMs = now;
    double const nowS = static_cast<double>(now) / 1000.0;
    // Whom each one looks at (the game's own look-at list), else the speaker.
    std::map<ue3::Object*, ue3::Object*> lookAt;
    if (auto const list = gLookAtList.ElementsOf(gC.object, 64)) {
        for (std::int32_t i = 0; i < list->count; ++i) {
            ue3::Object* const a = gLookActor.Read<ue3::Object*>(list->At(i)).value_or(nullptr);
            ue3::Object* const b = gLookTarget.Read<ue3::Object*>(list->At(i)).value_or(nullptr);
            if (a != nullptr && b != nullptr) {
                lookAt[a] = b;
            }
        }
    }
    ue3::Object* const speaker = gSpeaker.Read<ue3::Object*>(gC.object).value_or(nullptr);
    // Whom the line is spoken to: the game's listener; a line of someone else's with none is spoken to the player.
    ue3::Object* listener = gListener.Read<ue3::Object*>(gC.object).value_or(nullptr);
    ue3::Object* const playerPawn = gC.playerPawn != nullptr ? gC.playerPawn : pawn;
    if (listener == gC.playerPawn || listener == pawn) {
        listener = playerPawn;
    } else if (listener == nullptr && speaker != nullptr && speaker != pawn && speaker != gC.playerPawn) {
        listener = playerPawn;
    }
    ue3::Object* const speakerNow = speaker == pawn || speaker == gC.playerPawn ? playerPawn : speaker;
    gC.talkTo[0] = gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
    gC.talkTo[1] = speakerNow != playerPawn ? speakerNow : nullptr;
    if (gC.steerPendingS >= 0.0 && Seconds() >= gC.steerPendingS) {
        gC.steerPendingS = -1.0;
        // The owner's rule (2026-11-16, over 2026-11-14's "when the one the player talks to was moved"): under the game's fade
        // to black the player goes with Shepard to his new mark at once (a dip) when it is more than a step away
        // (worldBlackMoves; not in a curated walk); else he walks there by the simulated stick (item 31).
        bool const goes = BlackMovesPlayer() || gC.talkToMovedUnderBlack;
        if (!(goes && gC.sceneWants && TeleportPlayerTo(pawn, *gC.sceneWants))) {
            StartSteer("the scene's new composition wants Shepard there");
        }
        gC.talkToMovedUnderBlack = false;
    }
    StepEyes();
    StepCircle(pawn, speakerNow, listener, nowS, dt);
    StanceTick(pawn);
    StepAudit(speakerNow, listener);
    for (Tracked const& t : gC.actors) {
        auto it = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == t.actor; });
        if (t.actor == nullptr || !ue3::runtime::IsAlive(t.actor)) {
            if (it != gStay.end()) EndWalk(*it, "end", "actor no longer alive");
            continue;
        }
        auto const at = player::Location(t.actor);
        auto const rot = player::Rotation(t.actor);
        if (!at || !rot) {
            if (it != gStay.end()) EndWalk(*it, "end", "actor transform lookup failed");
            continue;
        }
        if (it == gStay.end()) {
            Stay st;
            st.actor = t.actor;
            st.name = t.name;
            st.place = V(*at);
            st.shownYaw = YawDeg(*rot);
            gStay.push_back(st);
            continue;
        }
        Stay& st = *it;
        if (!gC.seatWalks.empty() && gSettings.walk == 1 && st.walk.Phase() == cw::WalkPhase::Idle) {
            auto const seat = std::find_if(gC.seatWalks.begin(), gC.seatWalks.end(), [&](Convo::SeatWalk const& w) { return w.actor == st.actor; });
            if (seat != gC.seatWalks.end()) {
                // Walk into its seat at once (the settle time is for the stage's marks, which may bounce).
                st.seatYaw = seat->yawDeg;
                st.walk.Jump(WalkPoint(seat->seat), WalkPoint(st.place), nowS - gSettings.walkSettleS - 0.1, gSettings.walkMinM * kUnitsPerMeter);
                st.walkKind = "seat";
                st.walkFrom = st.place;
                ++gC.seatWalked;
                log::Info("convo: {} walks into a seat in view, {:.1f} m away (the opening had no cut)", st.name, Dist(st.place, seat->seat) / kUnitsPerMeter);
                gC.seatWalks.erase(seat);
            }
        }
        ik::Vec3 const previousKept = st.place;
        double const d = Dist(V(*at), st.place);
        double const unexplained = st.walk.Phase() == cw::WalkPhase::Walking
            ? cw::BeyondWalk(WalkPoint(st.place), WalkPoint(V(*at)), st.walk.Wanted(), st.speedUnitsPerS, elapsed) : d;
        bool const isShepard = t.actor == pawn || t.actor == gC.playerPawn;
        if (!gC.openingDone && (gSettings.openingAccept || gC.staged)) {
            // The opening: the stage's placements stand (Part A); the kept place follows them.
            if (d >= kJumpUnits) {
                ++gC.openingMoves;
                log::Info("convo: at {:.1f} s the opening put {} {:.2f} m away: accepted", Seconds(), isShepard ? "Shepard" : t.name, d / kUnitsPerMeter);
            }
            st.place = V(*at);
            st.shownYaw = YawDeg(*rot);
            continue;
        }
        if (isShepard && gC.settleUntilMs != 0) {
            // Just put back where he stood after an opening without a cut: the engine settles him onto the floor there (the
            // recorded height was 0.52 m low in Benezia's scene, and holding him to it was a fight with the floor every tick:
            // 465 undone steps, each a drawn jump, 2026-11-10). His kept place is where he comes to rest.
            st.place = V(*at);
            st.shownYaw = YawDeg(*rot);
            continue;
        }
        if (!isShepard && authored_moment::TrackMoves(t.actor)) {
            // An authored walk (a matinee's move track holds this actor): his own move, played as the scene has it. Undone, the
            // track put him back the next tick and the mod undid it again: 240 times for Wrex on Virmire (2026-11-10).
            if (!st.tracked) {
                st.tracked = true;
                ++gC.trackWalks;
                log::Info("convo: at {:.1f} s {} is moved by a matinee's track ({:.2f} m from where it stood): an authored walk, left to it",
                    Seconds(), t.name, d / kUnitsPerMeter);
            }
            EndWalk(st, "cancel", "an authored walk took over");
            st.relocateMark.reset();
            st.place = V(*at);
            st.shownYaw = YawDeg(*rot);
            continue;
        }
        if (st.relocateMark && (Seconds() > st.acceptUntilS + 0.5 || authored_moment::TrackMoves(t.actor))) {
            st.relocateMark.reset();  // its moment has passed, or a matinee's track moves it: not a placement of ours
        }
        if (st.relocateMark && !isShepard) {
            // Placed under the script's black screen (a staged scene's new composition): taken where the game's call put it, or
            // put on the mark by us where it did not move.
            ik::Vec3 const mark = *st.relocateMark;
            st.relocateMark.reset();
            EndWalk(st, "cancel", "placed under the script's black screen");
            bool const there = std::hypot(at->x - mark.x, at->y - mark.y) <= kJumpUnits;
            bool const put = there || PutAt(t.actor, mark);
            auto const placed = player::Location(t.actor);
            ++gC.relocated;
            log::Info("convo: at {:.1f} s {} {} {:.2f} m from where it stood, under the script's black screen (the scene's new composition)",
                Seconds(), t.name, there ? "placed by the game's call" : put ? "put on its mark by us" : "could not be put on its mark",
                Dist(placed ? V(*placed) : V(*at), st.place) / kUnitsPerMeter);
            st.place = placed ? V(*placed) : V(*at);
            st.shownYaw = YawDeg(*rot);
            continue;
        }
        if (unexplained >= kJumpUnits && d < kStayMaxUnits) {
            ik::Vec3 const wanted = V(*at);  // capture BEFORE undoing the game's native placement
            bool const insists = cw::Insists(st.insist, cw::Vec3{wanted.x, wanted.y, wanted.z}, d);
            if (insists && !isShepard && GlideOn()) {
                // Continuity (lane ME1CONT): the game's own small move, taken as before, but drawn at a walking pace while the
                // player can see it and at once out of his sight (cw::StepPlaceGlide): accepted at once it was a pop of up to 1 m.
                // (The insistence is left counting: the game asks again each tick until the glide is there.)
                if (!st.glide.on) {
                    ++gC.yielded;
                    EndWalk(st, "cancel", "the game insisted on its placement");
                }
                GlidePlace(st, t.actor, wanted, dt, "asked again and again: its own small move");
            } else if (insists) {
                // The game asks for the same small placement tick after tick (a walk's last step onto its goal, a floor): its
                // own move, and undoing it only repeats the fight (512 times for Lieutenant Durand, 2026-11-10).
                cw::Calm(st.insist);
                ++gC.yielded;
                log::Info("convo: at {:.1f} s the game put {} {:.2f} m away again: its own small move, accepted", Seconds(),
                    isShepard ? "Shepard" : t.name, d / kUnitsPerMeter);
                EndWalk(st, "cancel", "the game insisted on its placement");
                st.place = wanted;
                st.shownYaw = YawDeg(*rot);
                continue;
            } else {
                st.glide = {};  // (a newer placement far off: kept in place and walked to, as before)
                bool const moved = PutAt(t.actor, st.place);
                EndWalk(st, "cancel", "a newer placement restarts the wait");
                ++st.kept;
                ++gC.kept;
                log::Info("convo: at {:.1f} s {} kept in place: the game put {} {:.2f} m away{}", Seconds(), isShepard ? "Shepard" : t.name,
                    isShepard ? "him" : "it", d / kUnitsPerMeter, moved ? "" : " (SetLocation refused: it stays there)");
                if (!moved) {
                    st.place = V(*at);
                }
                st.walk.Jump(WalkPoint(wanted), WalkPoint(st.place), nowS, gSettings.walkMinM * kUnitsPerMeter);
                st.walkKind = "kept";
                st.walkFrom = st.place;
                if (!moved) EndWalk(st, "cancel", "SetLocation refused the undo");
                if (isShepard || gSettings.walk == 0) st.walk.End();  // remember the mark/time, but never walk Shepard
            }
        } else {
            if (d >= kStayMaxUnits) {
                EndWalk(st, "cancel", "a scripted entrance was let through");
                ++gC.letGo;
                st.glide = {};
                log::Info("convo: at {:.1f} s {} moved {:.1f} m at once: a scripted entrance, let through", Seconds(), t.name,
                    d / kUnitsPerMeter);
            }
            // Continuity (lane ME1CONT): a placement under the 30-unit jump that moves someone faster than a body could (the property's
            // measure: past max(8 units, 3 m/s); not the engine's own movement, which its velocity explains), and the rest of a glide
            // under way, drawn at a walking pace in the player's sight (cw::StepPlaceGlide); before, each was taken in one tick.
            bool glided = false;
            if (!isShepard && GlideOn() && d < kStayMaxUnits && st.walk.Phase() != cw::WalkPhase::Walking) {
                auto const velocity = gWalkVelocity.Read<ue3::Vector>(t.actor);
                double const engineUnits = velocity ? std::hypot(velocity->x, velocity->y) * elapsed : 0.0;
                bool const pop = elapsed > 0.0 && elapsed <= 0.12 && d > std::max(8.0, 300.0 * elapsed) && engineUnits < 0.5 * d;
                if (st.glide.on || pop) {
                    GlidePlace(st, t.actor, d > 2.0 ? std::optional<ik::Vec3>(V(*at)) : std::nullopt, dt,
                        st.glide.on ? "the rest of a glide" : "under ME1's jump threshold, faster than a body");
                    glided = true;
                }
            }
            if (!glided) {
                st.place = V(*at);  // its own walking, or a jump let through
            }
            cw::Calm(st.insist);
        }
        if (isShepard || gSettings.walk == 0 ||
            (st.walk.Phase() == cw::WalkPhase::Walking && st.requestedMethod != gSettings.walk)) {
            EndWalk(st, "cancel", isShepard ? "the player's pawn stays kept" : "worldWalk changed or disabled");
        }
        if (isShepard || gSetRotation.Get() == nullptr) {
            EndWalk(st, "end", "turn reflection unavailable or player's pawn");
            continue;  // Shepard's body turns under the player's view (body follow)
        }
        // The body's facing (research/69 "Who turns, and how"; cw::StepAttention). The game's look-at chain turns the eyes, head,
        // neck and chest toward whom this one looks at (else the speaker), so the body keeps the facing the scene composed: a
        // facing the stage sets at once mid-conversation is put back (it was for its mark), a turn of the game's own (gradual)
        // is followed, and the body re-faces only when the one it looks at stays outside what the chain covers: by the game's
        // own turn in place (its animation), or, where the game refuses or nothing comes of it, by an eased turn of ours.
        double const actualYaw = YawDeg(*rot);
        double target = actualYaw;
        bool const walking = gSettings.walk != 0 && WalkToMark(st, previousKept, nowS, dt, target);
        if (!walking) TakeUnseenMark(st);  // a mark its walk couldn't make, once out of the player's sight (research/110)
        // Whom it looks at: the game's own look-at list. (Until 2026-11-10 "else the speaker": the councillors, who look at
        // nobody by that list, swung 90 to 170 degrees toward whichever of them spoke, and so did the dais, a BioInert.)
        auto const look = lookAt.find(t.actor);
        bool const always = gSettings.turnRule == cw::TurnRule::Always;
        ue3::Object* other = look != lookAt.end() ? look->second : always && speaker != t.actor ? speaker : nullptr;
        // By their part in the line (worldTurn = roles): the speaker and the one spoken to look at each other and may turn,
        // a bystander glances at the speaker where a glance reaches and its body stays as the scene composed it.
        bool mayTurn = true;
        if (gSettings.turnRule == cw::TurnRule::Roles && player::IsBioPawn(t.actor)) {
            other = RoleLook(st, look != lookAt.end() ? look->second : nullptr, speakerNow, listener, playerPawn, actualYaw, nowS, mayTurn);
        } else if (st.lookOurs != nullptr) {
            ReleaseLooks("worldTurn is no longer roles");
        }
        std::optional<double> lookBearing;
        if (!walking && other != nullptr && ue3::runtime::IsAlive(other)) {
            bool const atPlayer = other == playerPawn;
            if (auto const o = player::Location(other); o || atPlayer) {
                ik::Vec3 const to = (atPlayer ? PlayerEyes() : V(*o)) - st.place;  // the player's eyes, not the game's camera
                if (std::hypot(to.x, to.y) > 20.0) {
                    lookBearing = std::atan2(to.y, to.x) * kRadToDeg;
                }
            }
        }
        // A staged scene's facings are authored (the Council on its platforms, Kirrahe before his men): no body turns for the
        // player there (the validation of 2026-11-12: four turns of Udina and Anderson at the hearing, 115-124 degrees).
        if (mayTurn && other == playerPawn && gC.staged) {
            mayTurn = false;
            if (!st.refaceHeldLogged) {
                st.refaceHeldLogged = true;
                log::Info("convo: {}'s body keeps the scene's facing for the player: a staged scene", t.name);
            }
        }
        // Not while the player stands where the stage composed Shepard, and never for someone seated (cw::MayReface).
        if (mayTurn && other == playerPawn && gC.composedAt) {
            auto const feet = gC.detached ? std::optional<ik::Vec3>(gC.detachedAt) : [&]() -> std::optional<ik::Vec3> {
                auto const at = player::Location(playerPawn);
                return at ? std::optional<ik::Vec3>(V(*at)) : std::nullopt;
            }();
            auto const head = HeadOf(t.actor);
            double const fromMark = feet ? std::hypot(feet->x - gC.composedAt->x, feet->y - gC.composedAt->y) : 1e9;
            double const headAbove = head ? head->at.z - st.place.z : 1e9;
            if (!cw::MayReface(fromMark, headAbove)) {
                mayTurn = false;
                if (!st.refaceHeldLogged) {
                    st.refaceHeldLogged = true;
                    log::Info("convo: {}'s body keeps the scene's facing for the player: {}", t.name,
                        headAbove < 62.0 ? std::format("seated (its head {:.2f} m above its place)", headAbove / kUnitsPerMeter)
                                         : std::format("the player stands where the stage composed Shepard ({:.2f} m from his mark)",
                                               fromMark / kUnitsPerMeter));
                }
            }
        }
        // The body's business only for those whose part lets it turn; a bystander's facing is the scene's.
        std::optional<double> const bearing = mayTurn ? lookBearing : std::nullopt;
        // How far the game's look-at chain really brings the head (research/69 "Who turns, and how"): once per look-at
        // target, a second and a half after it was taken: the target's angle off the body, and off the head's facing.
        if (other != st.lookAt) {
            st.lookAt = other;
            st.lookSinceS = nowS;
            st.lookLogged = false;
        }
        if (other != nullptr && lookBearing && !st.lookLogged && nowS - st.lookSinceS >= 1.5) {
            st.lookLogged = true;
            if (auto const head = HeadOf(t.actor)) {
                bool const atPlayer = other == pawn || other == gC.playerPawn;
                auto const theirs = atPlayer ? std::nullopt : HeadOf(other);
                auto const theirPlace = player::Location(other);
                ik::Vec3 const to = (atPlayer ? PlayerEyes() : theirs ? theirs->at : theirPlace ? V(*theirPlace) + ik::Vec3{0.0, 0.0, 70.0} : PlayerEyes()) - head->at;
                double const bodyOff = std::abs(YawDiffDeg(*lookBearing, actualYaw));
                double const headOff = AngleDeg(head->axis[0], to);
                gC.reachMaxBody = std::max(gC.reachMaxBody, bodyOff);
                if (bodyOff >= 30.0) {
                    ++gC.reachSamples;
                    gC.reachWorstHead = std::max(gC.reachWorstHead, headOff);
                }
                log::Info("convo: at {:.1f} s {} looks at {}: {:.0f} deg off its body's facing, its head {:.0f} deg off after 1.5 s", Seconds(),
                    t.name, atPlayer ? "the player" : ShortName(other), bodyOff, headOff);
            }
        }
        bool eased = false;
        if (walking) {
            st.attention = {};
            st.turnUntilS = 0.0;
            st.facing = {};  // (the walk turns it: the core's facing starts over from where the walk leaves it)
        } else if (gSettings.turnRule == cw::TurnRule::Off || (!always && !player::IsBioPawn(t.actor))) {
            st.attention = {};
            st.turnUntilS = 0.0;
            st.facing = {};
            st.shownYaw = actualYaw;
            continue;
        } else if (gSettings.turnRule == cw::TurnRule::Always) {
            if (bearing) {
                target = *bearing;
            }
        } else if (ContinuityFacingOn()) {
            // Continuity (lane ME1CONT): the stage's at-once facings through the core (cw::StepSceneFacing: kept, dropped as the
            // camera's cheat, held, carried out of the player's sight or turned to at worldTurnDegPerS; ME1's re-face for the player
            // and its way home on top), the facing drawn written there.
            st.attention = {};
            ContinuityFacing(st, t.actor, *rot, actualYaw, bearing, lookBearing, nowS, dt);
            continue;
        } else {
            st.facing = {};
            double const moved = std::abs(YawDiffDeg(actualYaw, st.shownYaw));
            bool const gradual = moved <= std::max(2.0, 360.0 * dt);  // the game turning it, not a facing set at once
            if (st.turnUntilS != 0.0) {
                bool const arrived = std::abs(YawDiffDeg(st.turnGoal, actualYaw)) <= 3.0;
                bool const still = nowS - st.turnAskedS > 0.75 && std::abs(YawDiffDeg(actualYaw, st.turnFromYaw)) < 1.0;
                if (!arrived && !still && nowS < st.turnUntilS) {
                    st.shownYaw = actualYaw;  // the game's turn is on its way: the body is its own
                    continue;
                }
                if (!arrived) {
                    ++gC.turnsSlid;
                    --gC.gameTurns;
                    ++gGameTurnFails;
                    log::Info("convo: at {:.1f} s {}'s turn by the game {} ({:.0f} deg of {:.0f} turned in {:.1f} s): the rest by an eased turn",
                        Seconds(), t.name, still ? "did not start" : "did not arrive", std::abs(YawDiffDeg(actualYaw, st.turnFromYaw)),
                        std::abs(YawDiffDeg(st.turnGoal, st.turnFromYaw)), nowS - st.turnAskedS);
                }
                st.turnUntilS = 0.0;
                st.shownYaw = actualYaw;
            } else if (gradual) {
                st.shownYaw = actualYaw;
            } else if (auto const forPlayer = StageFacingForPlayer(st, actualYaw)) {
                // The stage turned it to Shepard while his body stands away from the player (the eyes stand in for him): the
                // facing was meant for the player (Girard turned to Shepard's mark 2 m from him, with the player 3.9 m away and
                // 69 degrees off it, his head 11-34 degrees short of the player; research/69 "Heads at the drawn eyes").
                st.facingGoal = *forPlayer;
                st.away = false;
                ++gC.facingsToEyes;
                log::Info("convo: at {:.1f} s the stage turns {} to Shepard's body, away from the player: to the player's eyes instead "
                          "({:.0f} deg, not {:.0f})", Seconds(), t.name, *forPlayer, actualYaw);
            } else if (!bearing || std::abs(YawDiffDeg(*bearing, actualYaw)) <= gSettings.turnComfortDeg) {
                // The stage's facing for someone whose body is not ours to turn (nobody to look at, a bystander), or one that
                // leaves the one it looks at within the look-at chain's reach: the scene's own (Udina turning to the council),
                // but set at once for a camera cut: taken as a turn (180 degrees in a frame, seen in first person).
                st.facingGoal = actualYaw;
                st.away = false;  // the scene's own new facing: there is nothing of ours to go back from
                ++gC.facingsEased;
            } else {
                ++gC.facingsHeld;
            }
            if (bearing && st.attention.turning) {
                st.facingGoal.reset();
            }
            cw::AttentionLimits const limits{gSettings.turnComfortDeg, gSettings.turnSettleDeg, gSettings.turnDwellS};
            cw::AttentionStep const a = cw::StepAttention(st.attention, st.shownYaw, bearing, dt, limits);
            if (bearing) {
                st.engagedS = nowS;
            } else if (st.away && st.homeYaw && st.turnUntilS == 0.0 && gSettings.turnHomeS >= 0.0f && nowS - st.engagedS >= gSettings.turnHomeS) {
                // Its lines with the player are over: back to the facing the scene composed.
                st.away = false;
                st.facingGoal = *st.homeYaw;
                ++gC.turnsHome;
                log::Info("convo: at {:.1f} s {} goes back to the facing the scene composed ({:.0f} deg, {:.0f} deg of turn): its last line with "
                          "the player ended {:.1f} s ago", Seconds(), t.name, *st.homeYaw, std::abs(YawDiffDeg(*st.homeYaw, st.shownYaw)),
                    nowS - st.engagedS);
            }
            if (a.began) {
                if (!st.away) {
                    st.homeYaw = st.shownYaw;
                    st.away = true;
                }
                ++gC.bodyTurns;
                bool const asked = gSettings.turnWay != 2 && gGameTurnFails < 2 && RequestTurn(t.actor, *rot, a.goalYawDeg);
                log::Info("convo: at {:.1f} s {} turns its body: {} has been {:.0f} deg off its facing for {:.1f} s, past the {:.0f} its look-at "
                          "covers; to {:.0f} deg ({:.0f} deg of turn), {}", Seconds(), t.name, ShortName(other), std::abs(a.offDeg),
                    gSettings.turnDwellS, gSettings.turnComfortDeg, a.goalYawDeg, std::abs(YawDiffDeg(a.goalYawDeg, st.shownYaw)),
                    asked ? gSettings.turnWay == 0 ? "by its own desired rotation" : "by the game's turn in place"
                          : gSettings.turnWay == 2 ? "by an eased turn (worldTurnWay = slide)"
                          : gGameTurnFails >= 2 ? "by an eased turn (the game's turn came to nothing twice)"
                          : "by an eased turn (the game's turn refused)");
                if (asked) {
                    ++gC.gameTurns;
                    st.turnGoal = a.goalYawDeg;
                    st.turnFromYaw = actualYaw;
                    st.turnAskedS = nowS;
                    st.turnUntilS = nowS + 3.0;
                    continue;
                }
                ++gC.turnsSlid;
            }
            target = a.turning ? a.goalYawDeg : st.facingGoal ? *st.facingGoal : st.shownYaw;
            if (st.facingGoal && std::abs(YawDiffDeg(*st.facingGoal, st.shownYaw)) < 1.0) {
                st.facingGoal.reset();
            }
            eased = true;
        }
        if (gSettings.turnLog && nowS >= st.traceS && (other != nullptr || st.attention.turning || st.facingGoal)) {
            st.traceS = nowS + 0.5;
            log::Info("convo: turn trace: at {:.1f} s {} yaw {:.0f} (kept {:.0f}), looks at {} {:.0f} deg off, {}{}{}", Seconds(), t.name, actualYaw,
                st.shownYaw, other == nullptr ? "nobody" : other == playerPawn ? "the player" : ShortName(other),
                lookBearing ? std::abs(YawDiffDeg(*lookBearing, actualYaw)) : 0.0, mayTurn ? "may turn" : "body stays",
                st.attention.turning ? ", turning" : "", st.facingGoal ? ", easing to the stage's facing" : "");
        }
        double const diff = YawDiffDeg(target, st.shownYaw);
        double const step = gSettings.turnDegPerS * dt;
        st.shownYaw += eased ? cw::TurnStepDeg(diff, dt, gSettings.turnDegPerS) : std::clamp(diff, -step, step);
        // (A threshold of a degree here stopped an eased turn half way at 90 frames a second: its steps near the end are
        // smaller, were not applied, and the kept facing started over from the body's every tick. 2026-11-10.)
        if (std::abs(YawDiffDeg(st.shownYaw, actualYaw)) > 0.05) {
            ue3::Params p(ue3::runtime::Get(), gSetRotation.Get());
            ue3::Rotator r = *rot;
            r.yaw = ToUnits(st.shownYaw);
            if (p.Valid() && p.Set("NewRotation", r)) {
                ue3::runtime::Call(t.actor, gSetRotation.Get(), p);
            }
            SetDesired(t.actor, *rot, st.shownYaw, false);  // else the pawn's physics turns it back within the tick
        }
    }
}
std::uint32_t gConversations = static_cast<std::uint32_t>(GetTickCount64() & 0xFFFF);
bool gHeld = false;          // view_anchor::Hold set by us
bool gPublished = false;
bool gInWorld = false;
std::uint64_t gNextSampleMs = 0;
std::uint64_t gWorldTicks = 0;

std::mutex gStatusMutex;
std::string gStatusJson = "{\"on\": false}";

double Seconds() {
    return gC.startMs == 0 ? 0.0 : static_cast<double>(GetTickCount64() - gC.startMs) / 1000.0;
}

void Track(ue3::Object* actor) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor)) {
        return;
    }
    for (Tracked const& t : gC.actors) {
        if (t.actor == actor) {
            return;
        }
    }
    auto const at = player::Location(actor);
    auto const rot = player::Rotation(actor);
    if (!at || !rot) {
        return;
    }
    Tracked t;
    t.actor = actor;
    t.name = ShortName(actor);
    t.start = t.logged = V(*at);
    t.startYaw = t.loggedYaw = YawDeg(*rot);
    if (auto const head = HeadOf(actor)) {
        t.headStart = head->at;
    }
    gC.actors.push_back(t);
    log::Info("convo: actor {} at {} facing {:.0f} deg{}", t.name, F(t.start), t.startYaw,
        t.headStart ? std::format(", head bone at {} ({:.2f} m above its location)", F(*t.headStart), (t.headStart->z - t.start.z) / kUnitsPerMeter)
                    : std::string(", no head bone"));
}

ue3::Object* ConversationNow(ue3::Object* controller) {
    ue3::Object* const info = gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr);
    ue3::Object* const conv = info != nullptr ? gCurrentConversation.Read<ue3::Object*>(info).value_or(nullptr) : nullptr;
    return conv != nullptr && ue3::runtime::IsAlive(conv) ? conv : nullptr;
}

std::string Utf8(ue3::FString const* s) {
    std::string out;
    if (s == nullptr) {
        return out;
    }
    for (wchar_t const* p = s->Chars(); *p != L'\0' && out.size() < 120; ++p) {
        out.push_back(*p < 128 && *p >= 32 ? static_cast<char>(*p) : '?');
    }
    return out;
}

// The conversation movie's handler, from the GUI manager's panels.
ue3::Object* WheelHandler(ue3::Object* controller) {
    ue3::Object* const manager = gCachedManager.Read<ue3::Object*>(controller).value_or(nullptr);
    auto const* const panels = manager != nullptr ? gPanels.In<ue3::TArray<ue3::Object*>>(manager) : nullptr;
    if (panels == nullptr || panels->data == nullptr || panels->count <= 0 || panels->count > 64) {
        return nullptr;
    }
    for (std::int32_t i = 0; i < panels->count; ++i) {
        ue3::Object* const panel = panels->data[i];
        if (panel == nullptr || !ue3::runtime::IsAlive(panel)) {
            continue;
        }
        ue3::Object* const handler = gPanelHandler.Read<ue3::Object*>(panel).value_or(nullptr);
        if (handler != nullptr && ue3::IsA(handler, gConvHandlerClass) && ue3::runtime::IsAlive(handler)) {
            return handler;
        }
    }
    return nullptr;
}

// The camera cut to a new shot: what it shows against Shepard's place. Every actor of the conversation whose face is inside the
// frame (the lens's horizontal angle, 16:9) is listed; the nearest of them is the shot's subject.
void LogShot(ue3::Object* pawn, ik::Vec3 eyes) {
    ik::Vec3 const cam = V(gPov.lastLocation);
    ik::Vec3 const fwd = Forward(gPov.lastRotation);
    ik::Vec3 const right = YawRight(YawDeg(gPov.lastRotation));
    ik::Vec3 const up = ik::Normalize(ik::Cross(right, fwd), {0.0, 0.0, 1.0});
    double const halfH = std::clamp(static_cast<double>(gPov.lastFov), 1.0, 170.0) * 0.5 / kRadToDeg;
    double const halfV = std::atan(std::tan(halfH) * 9.0 / 16.0);
    Tracked const* subject = nullptr;
    double nearest = 1e9;
    ik::Vec3 subjectFace{};
    bool shepardInFrame = false;
    double shepardFromCamera = 0.0;
    std::string inFrame;
    for (Tracked const& t : gC.actors) {
        auto const face = FacePoint(t.actor);
        if (!face) {
            continue;
        }
        ik::Vec3 const d = *face - cam;
        double const along = ik::Dot(d, fwd);
        if (along <= 10.0 || std::abs(std::atan2(ik::Dot(d, right), along)) > halfH || std::abs(std::atan2(ik::Dot(d, up), along)) > halfV) {
            continue;
        }
        double const distance = ik::Length(d);
        inFrame += std::format("{}{} {:.1f} m", inFrame.empty() ? "" : ", ", t.actor == pawn ? "Shepard" : t.name, distance / kUnitsPerMeter);
        if (t.actor == pawn) {
            shepardInFrame = true;
            shepardFromCamera = distance;
        }
        if (distance < nearest) {
            nearest = distance;
            subject = &t;
            subjectFace = *face;
        }
    }
    double const camToEyes = Dist(cam, eyes) / kUnitsPerMeter;
    // A director's camera far from Shepard (a boss's entrance, a wide shot of the room) frames what his eyes can't: the survey's
    // "framed" scenes, which first person shows from a place the scene wasn't composed for.
    // (During a walk-in the scene is composed for Shepard's mark, where the player is on his way to: measured from there, or
    // every shot of a scene he has not walked into yet counts as far.)
    constexpr double kFarCameraM = 8.0;
    double const camToPlace = gC.wantedMark ? Dist(cam, *gC.wantedMark + ik::Vec3{0.0, 0.0, 60.0}) / kUnitsPerMeter : camToEyes;
    if (camToPlace > kFarCameraM) {
        ++gC.shotsFar;
    }
    gC.cameraFarM = std::max(gC.cameraFarM, camToPlace);
    bool const subjectIsShepard = subject != nullptr && subject->actor == pawn;
    std::string kind;
    std::string key;
    std::string seen;
    if (subject == nullptr) {
        kind = "a cutaway (no actor of the conversation in the frame)";
        key = "cutaway";
        ++gC.shotsHidden;
    } else if (camToEyes < 0.4) {
        kind = "from Shepard's eyes";
        key = "from Shepard's eyes";
    } else if (subjectIsShepard) {
        kind = "on Shepard (a reverse shot: his own face, not seen from his eyes)";
        key = "on Shepard";
        ++gC.shotsHidden;
    } else {
        bool const visible = LineOfSight(pawn, eyes, subjectFace);
        double const offAxis = AngleDeg(subjectFace - cam, subjectFace - eyes);
        bool const shoulder = shepardInFrame && shepardFromCamera < 150.0;
        kind = shoulder ? "over Shepard's shoulder onto " + subject->name : "on " + subject->name;
        key = shoulder ? "over Shepard's shoulder" : "on an NPC";
        seen = std::format(", {} from Shepard's eyes ({:.1f} m away, the camera {:.0f} deg off his line to it)",
            visible ? "visible" : "BLOCKED", Dist(eyes, subjectFace) / kUnitsPerMeter, offAxis);
        if (!visible) {
            ++gC.shotsHidden;
        }
    }
    ++gC.shotKinds[key];
    log::Info("convo: shot {} at {:.1f} s: {}{}; in frame: {}; the camera at {} ({:.2f} m from Shepard's eyes), {:.0f} deg lens; speaker {}",
        gC.shots, Seconds(), kind, seen, inFrame.empty() ? "nobody" : inFrame, F(cam), camToEyes, gPov.lastFov, ShortName(gC.speaker));
}

// The floor under a point: a trace straight down from 1 m above to 3 m below it (level geometry only). The seat's z is the floor
// plus the actor's own height above its floor.
std::optional<double> FloorZ(ue3::Object* tracer, ik::Vec3 const& at) {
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
    p.SetBool("bTraceActors", false);
    if (!ue3::runtime::Call(tracer, fn, p) || p.Return<ue3::Object*>().value_or(nullptr) == nullptr) {
        return std::nullopt;
    }
    auto const hit = p.Get<ue3::Vector>("HitLocation");
    return hit ? std::optional<double>(hit->z) : std::nullopt;
}

bool FaceYaw(ue3::Object* actor, double yawDeg) {
    ue3::Function* const fn = gSetRotation.Get();
    if (fn == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    return p.Valid() && p.Set("NewRotation", ue3::Rotator{0, ToUnits(yawDeg), 0}) && ue3::runtime::Call(actor, fn, p);
}

// The end of the opening (research/59 "Part A" and "Part B"): the player's place is taken from Shepard's mark (his head bone, the
// first-person eye offset), facing the owner; then everyone of the conversation and the squad is checked from there (within
// worldViewDeg of the facing, 1.2 m to 6 m away, a clear line of sight) and whoever fails is put on a seat of an arc around the
// player, centred on the owner, facing the player. The host dips from black on `cut`, so both moves read as a cut, not a teleport.
// The opening without a cut (worldOpening = auto, research/69 "Authored scenes"): where the stage put Shepard against where
// the player stood on foot. Near, or within a walk in the same space: Shepard is put back where he stood, the player's view
// stays the one he had, nobody is arranged and nothing dips; his mark is where he is wanted and he walks there himself.
// Returns false for another composition (the cut below).
// Shepard's pawn hidden while the view walks to him (the player would see his own body standing at the mark, and arm IK
// would draw its arms from there to the hands), shown again on arrival and at the conversation's end. Only if the game had
// him shown: a pawn the scene hides stays the scene's.
void HidePawn(ue3::Object* pawn, bool hide) {
    if (gSettings.bodyWithPlayer && !gC.hidPawn) {
        return;  // not hidden: his body goes with the player instead (BodyAway, the body follower)
    }
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn) || gSetHidden.Get() == nullptr) {
        return;
    }
    bool const hidden = gActorHidden.ReadBool(pawn).value_or(false);
    if (hide ? hidden : !gC.hidPawn) {
        return;
    }
    ue3::Params p(ue3::runtime::Get(), gSetHidden.Get());
    if (p.Valid() && p.SetBool("bNewHidden", hide) && ue3::runtime::Call(pawn, gSetHidden.Get(), p)) {
        gC.hidPawn = hide;
    }
}

// When a moment's first-person view last ended, and whether the script still wanted Shepard somewhere he had not reached.
struct MomentEnded {
    std::uint64_t ms = 0;
    bool pending = false;
};
MomentEnded gMomentEnded;

// The places Shepard's pawn passed through while the player's view was elsewhere (a moment's track, the script's moves, the
// stage's mark): the guided walk follows them (cw::TrailTarget). From a moment's start to the view's arrival.
std::vector<cw::Vec3> gTrail;

// The floor Shepard stood on last tick and where it was (RideBase, below).
struct Ride {
    ue3::Object* base = nullptr;
    ik::Vec3 at{};
    std::uint64_t ms = 0;
    double units = 0.0;  // ridden in this scene (logged at its end)
    bool logged = false;
    std::uint64_t movedMs = 0;  // when it last moved him (the walking rule's ride hold: cw::WalkFacts::riding)
};
Ride gRide;

// Shepard sitting down in a conversation (StepSeat, below).
struct Seat {
    bool on = false;
    bool haveStand = false;
    double standH = 0.0;      // his head above his place, standing (smoothed)
    ik::Vec3 headAtStand{};   // his head the last tick he stood
    bool following = false;   // the view still on its way to his head (sitting, or after he got up)
    ik::Vec3 ref{};           // the head place the view stands for
    double followedUnits = 0.0;
};
Seat gSeat;
// A seat is a place (research/76 Q2 (a), section 11; core cw::StepSeatPlace): the rule. `mevr convo seat follow` brings back the view
// that follows his sit-down (gSeat, StepSeatFollow) for one session: the broken run.
cw::SeatPlaceState gSeatPlace;
// The seat's eye as the Mako's (StepSeat; research/76 section 12.4): the view's whole move at the cut down (the player's eye to the
// seat's eye, wherever the real head was), taken back exactly when he gets up. `mevr convo seat upright off` (the broken run): the
// sit's own move, his head scaled.
ik::Vec3 gSeatUpright{};
bool gSeatUprightOn = true;
bool gSeatFollow = false;
// The seat holds the stick (the old rule: once he sits; the place rule: from the sit-down's start to the cut up).
bool SeatHoldsStick() {
    return gSeatFollow ? gSeat.on : cw::SeatHolds(gSeatPlace);
}
// The seat holds the view's height and the head drive (the old rule: while the view follows him).
bool SeatHolding() {
    return gSeatFollow ? gSeat.on || gSeat.following : cw::SeatHolds(gSeatPlace);
}

// The eyes' height kept at the player's over the floor under Shepard (StepHeldHeight, below; the old rule's StepEyeHeight only in
// the broken run `mevr convo eyeheight old`).
double gEyeFixUnits = 0.0;  // how far it moved the view in this scene (logged at its end)
bool gEyeFixLogged = false;
double gOpenedAtS = -1.0;   // when it first acted in this scene (the old rule's faster rate under the opening)
bool gEyeHeightOld = false; // `mevr convo eyeheight old`: the broken run (the old easing, no held lock)
bool gHeldWordSet = false;  // this tick said the held view's word (else Tick's end says None)
vr::floor_lock::HeldStand gHeldStandLogged = vr::floor_lock::HeldStand::None;

void ClearTrail() {
    gTrail.clear();
}
void TrailAdd(ik::Vec3 const& at) {
    if (gTrail.empty() || std::hypot(gTrail.back().x - at.x, gTrail.back().y - at.y) >= 40.0) {
        gTrail.push_back({at.x, at.y, at.z});
    }
}

bool OpeningWithoutCut(ue3::Object* conv, ue3::Object* pawn) {
    cw::OpeningFacts facts;
    auto const markAt = player::Location(pawn);
    bool const footFresh = gFoot.have && gC.startMs >= gFoot.ms && gC.startMs - gFoot.ms < 5000;
    facts.known = footFresh && markAt.has_value();
    ik::Vec3 const stood = V(gFoot.pawn);
    ik::Vec3 const eyes = V(gFoot.location);
    if (facts.known) {
        ik::Vec3 const mark = V(*markAt);
        facts.markUnits = std::hypot(mark.x - stood.x, mark.y - stood.y);
        facts.riseUnits = mark.z - stood.z;
        auto const head = MarkHeadOf(pawn);
        facts.sightToMark = InSight(pawn, eyes, head ? head->at : mark + ik::Vec3{0.0, 0.0, 60.0});
        facts.floorAtMark = FloorZ(pawn, mark).has_value();
        if (auto const hidden = gActorHidden.ReadBool(pawn)) {
            facts.shepardHidden = *hidden;
        }
        // The people the player was looking at: how far the stage moved them (the conversation saved their places first).
        if (auto const saved = gSavedPositions.ElementsOf(conv, 64)) {
            double const facing = YawDeg(gFoot.rotation);
            for (std::int32_t i = 0; i < saved->count; ++i) {
                ue3::Object* const a = gSavedActor.Read<ue3::Object*>(saved->At(i)).value_or(nullptr);
                auto const was = gSavedPos.Read<ue3::Vector>(saved->At(i));
                auto const now = a != nullptr && a != pawn && ue3::runtime::IsAlive(a) ? player::Location(a) : std::nullopt;
                if (was && now && cw::InView({eyes.x, eyes.y, eyes.z}, facing, {was->x, was->y, was->z}, gSettings.viewDeg, 0.0, 3000.0)) {
                    facts.peopleMovedUnits = std::max(facts.peopleMovedUnits, Dist(V(*now), V(*was)));
                }
            }
        }
    }
    // A conversation that begins while a moment's walk is still on its way to where the script wanted Shepard must not
    // have him put back. The council's hearing begins the moment he crosses into the chamber's streaming volume, 2.3 m
    // into the walk the script had done by a teleport; putting him back from the podium then ended the hearing in its
    // first tick in 9 of 16 runs (whenever the conversation came three ticks or more after that touch: where he was put
    // made no difference), and in none of the 4 that left him where the stage had him (2026-11-10, research/69 "The
    // hearing that ended at once"). So such an opening is walked by the view (below); with worldWalkInWay = body it is
    // the stage's placement (a cut).
    // ... or while a matinee's track still moves him (Chellik's bump on the Citadel, 2026-11-11: the conversation began half
    // a second before the track let him go, the stay opening put the view at his last place on foot, and the track carried
    // his body 1.7 m on).
    // The game's own fade to black (a script's black screen, or a matinee's camera fade we kept off the view) turned black within
    // the last 1.5 s: it covered the move, so the player goes with Shepard to his mark under the mod's dip (the owner,
    // 2026-11-13; the hearing's end had left the player on the podium, 12.5 m from Anderson and Udina).
    facts.coveredByBlack = UnderGameBlack();
    bool const trackMoving = authored_moment::TrackMoves(pawn);
    bool const midMoment = (gMomentEnded.pending && GetTickCount64() - gMomentEnded.ms < 1000) || trackMoving;
    if (trackMoving) {
        log::Info("convo: the opening: a matinee's track still moves Shepard: taken as a moment on its way");
    }
    cw::Opening opening = cw::DecideOpening(facts, gSettings.opening);
    if (midMoment && gSettings.walkInWay == cw::WalkInRule::Body && opening != cw::Opening::Cut) {
        opening = cw::Opening::Cut;
        log::Info("convo: the opening: a moment's walk was still on its way to where the script wanted Shepard and the walk-in moves "
                  "his body ([Cinematics] worldWalkInWay = body): the stage's placement stands (a cut), he is not put back");
    }
    gC.opening = opening;
    gC.markM = facts.markUnits / kUnitsPerMeter;
    log::Info("convo: the opening ({}): Shepard's mark is {:.2f} m from where the player stood ({:+.2f} m up), {}, {}, people in view moved "
              "at most {:.2f} m{}{}: {}", cw::Name(gSettings.opening), facts.markUnits / kUnitsPerMeter, facts.riseUnits / kUnitsPerMeter,
        facts.sightToMark ? "in sight" : "out of sight", facts.floorAtMark ? "a floor there" : "no floor there",
        facts.peopleMovedUnits / kUnitsPerMeter, facts.known ? "" : " (no fresh place on foot)",
        facts.coveredByBlack ? ", under the game's fade to black" : "", cw::Name(opening));
    if (opening == cw::Opening::Cut || !facts.known) {
        return false;
    }
    // Shepard back where he stood, facing as the player did; the view the one on foot. (His head bone's place is read
    // before the move: read after it, it already has the move in it, and the follower below took the difference for a jump
    // of his and moved the view to the mark after all, 2026-11-09.)
    ik::Vec3 const mark = V(*markAt);
    auto const headAtMark = MarkHeadOf(pawn);
    // He goes back at the height he stands at on that floor (as high above it as he is above the mark's floor), not at
    // the recorded height: a record taken while he hung in the air or sank (a test's placement) put him half a metre into
    // the floor, and the engine lifting him out was a jump in a drawn frame. The view goes with that correction.
    ik::Vec3 back = stood;
    auto const floorMark = FloorZ(pawn, mark);
    if (auto const floorHere = FloorZ(pawn, stood); floorHere && floorMark) {
        back.z = *floorHere + (mark.z - *floorMark);
    }
    // Who walks: the two together (he is put back under the player), or the view alone (cw::DecideWalkIn).
    cw::WalkInFacts way;
    way.midMoment = midMoment;
    std::string behind;
    if (opening == cw::Opening::WalkIn && !midMoment && gSettings.walkInWay == cw::WalkInRule::Auto) {
        ik::Vec3 const extent = PawnExtent(pawn);
        for (TriggerNear const& t : TriggersNear(mark, 150.0)) {
            if (Overlaps(t, mark, extent) && !Overlaps(t, back, extent)) {
                way.markBehindTrigger = true;
                behind = t.name;
                break;
            }
        }
    }
    // The view walks: nothing of Shepard's is moved, he stands where the stage has him, hidden, and the player's view stays
    // where it was; the walk (MovePlayer) moves the view to him and makes the two one again there. Taken by the rule below,
    // or when putting him back was refused (the walk-in by the body's fallback, no cut within one space).
    auto const viewWalks = [&](std::string const& why) {
        for (Stay& st : gStay) {
            if (st.actor == pawn) {
                st.place = mark;
            }
        }
        gC.hold = eyes + (back - stood);
        gC.holdRotation = gFoot.rotation;
        gC.holdFov = gFoot.fov;
        gC.holdFrom = "the view on foot";
        if (headAtMark) {
            gC.anchorHead = headAtMark->at;
        }
        gC.settleUntilMs = 0;
        gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, gC.anchorHead ? cw::Vec3{gC.anchorHead->x, gC.anchorHead->y, gC.anchorHead->z} : cw::Vec3{}, 0};
        gC.detached = true;
        gC.detachedAt = back;
        gC.wantedMark = mark;
        TrailAdd(mark);  // the guided walk follows the way he went, then to the mark
        gC.walkInWay = "view";
        HidePawn(pawn, true);
        log::Info("convo: the opening: no cut and nothing moved; the player stays at {} facing {:.0f} deg and his view walks to Shepard's mark {} "
                  "({:.2f} m); Shepard stands there{} ({})", F(gC.hold), YawDeg(gC.holdRotation), F(mark),
            std::hypot(mark.x - back.x, mark.y - back.y) / kUnitsPerMeter, gC.hidPawn ? ", hidden until the player arrives" : "", why);
        return true;
    };
    if (cw::DecideWalkIn(way, gSettings.walkInWay) == cw::WalkInWay::View) {
        return viewWalks(midMoment ? "a moment's walk was still on its way: putting him back ended the council's hearing"
                                   : way.markBehindTrigger ? std::format("his mark stands inside {}, which a walk of his body would stop at", behind)
                                                           : std::string("[Cinematics] worldWalkInWay = view"));
    }
    gC.walkInWay = opening == cw::Opening::WalkIn ? "body" : "-";
    ik::Vec3 const lift = back - stood;
    bool const put = PutAt(pawn, back);
    FaceYaw(pawn, YawDeg(gFoot.rotation));
    for (Stay& st : gStay) {
        if (st.actor == pawn) {
            st.place = put ? back : mark;
            st.shownYaw = YawDeg(gFoot.rotation);
        }
    }
    if (!put) {
        way.putRefused = true;
        if (cw::DecideWalkIn(way, gSettings.walkInWay) == cw::WalkInWay::View) {
            gC.opening = cw::Opening::WalkIn;
            return viewWalks("putting him back where the player stood was refused (SetLocation): the view walks instead of a cut");
        }
        log::Info("convo: the opening: Shepard could not be put back where he stood (SetLocation refused): the cut after all");
        gC.opening = cw::Opening::Cut;
        return false;
    }
    gC.hold = eyes + lift;
    gC.holdRotation = gFoot.rotation;
    gC.holdFov = gFoot.fov;
    gC.holdFrom = "the view on foot";
    if (headAtMark) {
        gC.anchorHead = headAtMark->at + (back - mark);
    }
    // His head bone is no measure for a moment: the mesh was up to 1.3 m from the pawn when the stage had just placed him
    // (body follow, a pose not yet updated), and the follower read its catching up as a jump of his and moved the view
    // 0.8 m (2026-11-09). For a second and a half the anchor just takes the bone's place.
    gC.settleUntilMs = GetTickCount64() + 1500;
    gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, gC.anchorHead ? cw::Vec3{gC.anchorHead->x, gC.anchorHead->y, gC.anchorHead->z} : cw::Vec3{}, 0};
    if (opening == cw::Opening::WalkIn) {
        gC.wantedMark = mark;
    }
    log::Info("convo: the opening: no cut; the player stays at {} facing {:.0f} deg{}", F(gC.hold), YawDeg(gC.holdRotation),
        opening == cw::Opening::WalkIn ? std::format("; he is wanted at Shepard's mark {} and walks there himself", F(mark)) : std::string());
    return true;
}

// The person a conversation's index names: -2 the player, -1 the owner, 0.. its speaker list's actor (null if not resolved).
ue3::Object* PersonOfIndex(ue3::Object* conv, ue3::Object* pawn, int index) {
    if (index == -2) {
        return pawn;
    }
    if (index == -1) {
        return gOwner.Read<ue3::Object*>(conv).value_or(nullptr);
    }
    auto const list = gSpeakerList.ElementsOf(conv, 64);
    if (index < 0 || !list || index >= list->count) {
        return nullptr;
    }
    return gSpeakerActor.Read<ue3::Object*>(list->At(index)).value_or(nullptr);
}

// Seats for the pairs (item 7, research/69 "Seats for the pairs"): the arc's seats, already facing the group's middle, given to
// the people brought into view in the order that lets those who talk to each other (every line of the conversation, its speaker
// and listener) look at each other within the look's reach (worldGlanceDeg) most easily; the seat order on a tie.
// `numbers`: each person's seat in the arc's own numbering (1 the first seat ArcSeats made), for the log.
std::vector<cw::ArcSeat> SeatsByPairs(ue3::Object* conv, ue3::Object* pawn, std::vector<std::pair<ue3::Object*, std::string>> const& out,
    std::vector<cw::ArcSeat> const& seats, std::vector<int>& numbers) {
    numbers.clear();
    for (std::size_t k = 0; k < out.size() && k < seats.size(); ++k) {
        numbers.push_back(static_cast<int>(k) + 1);
    }
    if (out.size() < 2 || seats.size() < out.size()) {
        return seats;
    }
    std::vector<cw::LineEnds> lines;
    if (auto const entries = gPairEntries.ElementsOf(conv, 4096)) {
        for (std::int32_t i = 0; i < entries->count; ++i) {
            auto const s = gPairEntrySpeaker.Read<std::int32_t>(entries->At(i));
            auto const l = gPairEntryListener.Read<std::int32_t>(entries->At(i));
            if (s && l) {
                lines.push_back({*s, *l});
            }
        }
    }
    if (auto const replies = gPairReplies.ElementsOf(conv, 4096)) {
        for (std::int32_t i = 0; i < replies->count; ++i) {
            if (auto const l = gPairReplyListener.Read<std::int32_t>(replies->At(i))) {
                lines.push_back({-2, *l});
            }
        }
    }
    std::vector<cw::TalkPair> const byIndex = cw::CountPairs(lines);
    // The members: the player (its look is the player's own), everyone else of the conversation where they stand, the people to seat.
    std::vector<ue3::Object*> actors;
    std::vector<cw::GroupMember> members;
    auto const add = [&](ue3::Object* a, cw::GroupMember const& m) {
        actors.push_back(a);
        members.push_back(m);
    };
    add(pawn, {{gC.hold.x, gC.hold.y, gC.hold.z}, YawDeg(gC.holdRotation), false});
    auto const seatedOne = [&](ue3::Object* a) {
        return std::any_of(out.begin(), out.end(), [&](auto const& pr) { return pr.first == a; });
    };
    for (Tracked const& t : gC.actors) {
        if (t.actor == nullptr || t.actor == pawn || seatedOne(t.actor) || !ue3::runtime::IsAlive(t.actor)) {
            continue;
        }
        auto const at = player::Location(t.actor);
        auto const rot = player::Rotation(t.actor);
        if (at && rot) {
            add(t.actor, {{at->x, at->y, at->z}, YawDeg(*rot), true});
        }
    }
    std::vector<int> seated;
    for (auto const& [actor, name] : out) {
        seated.push_back(static_cast<int>(members.size()));
        add(actor, {});
    }
    auto const memberOf = [&](ue3::Object* a) -> int {
        auto const it = a != nullptr ? std::find(actors.begin(), actors.end(), a) : actors.end();
        return it == actors.end() ? -1 : static_cast<int>(it - actors.begin());
    };
    std::vector<cw::TalkPair> pairs;
    std::string said;
    for (cw::TalkPair const& p : byIndex) {
        int const a = memberOf(PersonOfIndex(conv, pawn, p.a));
        int const b = memberOf(PersonOfIndex(conv, pawn, p.b));
        bool const involvesSeated = std::find(seated.begin(), seated.end(), a) != seated.end() ||
                                    std::find(seated.begin(), seated.end(), b) != seated.end();
        if (a < 0 || b < 0 || a == b || !involvesSeated) {
            continue;  // someone not in the scene, or a pair the seats can't change
        }
        // Two of the conversation's indices can name one person (the owner is also on its speaker list: Joker): one pair.
        auto const same = std::find_if(pairs.begin(), pairs.end(), [&](cw::TalkPair const& q) { return q.a == std::min(a, b) && q.b == std::max(a, b); });
        if (same != pairs.end()) {
            same->lines += p.lines;
        } else {
            pairs.push_back({std::min(a, b), std::max(a, b), p.lines});
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](cw::TalkPair const& l, cw::TalkPair const& r) { return l.lines > r.lines; });
    for (cw::TalkPair const& p : pairs) {
        if (said.size() < 200) {
            auto const named = [&](int m) { return m == 0 ? std::string("you") : ShortName(actors[static_cast<std::size_t>(m)]); };
            said += std::format("{}{}~{} {}", said.empty() ? "" : ", ", named(p.a), named(p.b), p.lines);
        }
    }
    double const reach = gSettings.glanceDeg;
    std::vector<int> const seatOf = cw::SeatsForPairs(members, seated, seats, pairs, reach);
    std::vector<int> inOrder(seated.size());
    for (std::size_t k = 0; k < inOrder.size(); ++k) {
        inOrder[k] = static_cast<int>(k);
    }
    if (seatOf == inOrder) {
        if (!pairs.empty()) {
            log::Info("convo: seats for the pairs ({} lines): the seat order already suits them", said);
        }
        return seats;
    }
    double const before = cw::PairLookCost(members, seated, seats, inOrder, pairs, reach);
    double const after = cw::PairLookCost(members, seated, seats, seatOf, pairs, reach);
    std::vector<cw::ArcSeat> chosen;
    for (std::size_t k = 0; k < out.size(); ++k) {
        chosen.push_back(seats[static_cast<std::size_t>(seatOf[k])]);
        numbers[k] = seatOf[k] + 1;
    }
    std::string moved;
    for (std::size_t k = 0; k < out.size(); ++k) {
        moved += std::format("{}{} seat {}", k == 0 ? "" : ", ", out[k].second, seatOf[k] + 1);
    }
    log::Info("convo: seats for the pairs ({} lines): {} (the look's cost {:.0f} -> {:.0f})", said, moved, before, after);
    return chosen;
}

// An opening without a cut (item 7): the conversation's people out of the player's view are given seats in view (the arc, facing
// the group's middle), which they walk to with the game's AI when their walk state exists (the tick's loop). Nobody jumps.
void PlanSeatWalks(ue3::Object* conv, ue3::Object* pawn) {
    gC.seatWalks.clear();
    if (!gSettings.arrange || gSettings.walk != 1) {
        return;
    }
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(conv).value_or(nullptr);
    auto const ownerAt = owner != nullptr && owner != pawn ? FacePoint(owner) : std::nullopt;
    double const facing = YawDeg(gC.holdRotation);
    std::vector<std::pair<ue3::Object*, std::string>> out;
    for (Tracked const& t : gC.actors) {
        if (t.actor == nullptr || t.actor == pawn || t.actor == owner || !ue3::runtime::IsAlive(t.actor) ||
            gActorHidden.ReadBool(t.actor).value_or(false)) {
            continue;  // a hidden person isn't in the scene to be seen (nor does the game's AI walk it)
        }
        auto const at = player::Location(t.actor);
        auto const face = FacePoint(t.actor);
        if (!at || !face) {
            continue;
        }
        bool const inView = cw::InView({gC.hold.x, gC.hold.y, gC.hold.z}, facing, {at->x, at->y, at->z}, gSettings.viewDeg, 120.0, 600.0);
        if (!(inView && LineOfSight(pawn, gC.hold, *face))) {
            out.emplace_back(t.actor, t.name);
        }
    }
    if (out.empty()) {
        return;
    }
    ik::Vec3 const centre = ownerAt ? *ownerAt : gC.hold + YawForward(facing) * 250.0;
    cw::Vec3 const player{PlayerEyes().x, PlayerEyes().y, PlayerEyes().z};  // the player: the drawn eyes, not the game's camera
    std::vector<cw::ArcSeat> seats = cw::ArcSeats(player, {centre.x, centre.y, centre.z}, static_cast<int>(out.size()),
        gSettings.arcM * kUnitsPerMeter, 25.0, gSettings.viewDeg);
    cw::Vec3 const middle = cw::GroupMiddle(player, {centre.x, centre.y, centre.z}, seats);
    if (gSettings.faceMiddle) {
        cw::FaceToward(seats, middle);
    }
    std::vector<int> numbers;
    seats = SeatsByPairs(conv, pawn, out, seats, numbers);
    for (std::size_t i = 0; i < out.size() && i < seats.size(); ++i) {
        auto const at = player::Location(out[i].first);
        ik::Vec3 seat{seats[i].at.x, seats[i].at.y, at ? at->z : gC.hold.z};
        auto const floorHere = at ? FloorZ(pawn, V(*at)) : std::nullopt;
        auto const floorThere = FloorZ(pawn, seat);
        if (!floorThere) {
            log::Info("convo: no floor under a seat for {}: it stays out of view", out[i].second);
            continue;
        }
        seat.z = *floorThere + (floorHere && at ? at->z - *floorHere : 0.0);
        if (at && Dist(V(*at), seat) > gSettings.seatWalkMaxM * kUnitsPerMeter) {
            log::Info("convo: {} is out of view, {:.1f} m from a seat: too far to walk in (worldSeatWalkMaxM {:.0f}); it stays", out[i].second,
                Dist(V(*at), seat) / kUnitsPerMeter, gSettings.seatWalkMaxM);
            continue;
        }
        gC.seatWalks.push_back({out[i].first, seat, seats[i].yawDeg});
        log::Info("convo: {} is out of view; seat {} at {} ({:.1f} m from you) to walk to", out[i].second, numbers[i], F(seat),
            Dist(seat, gC.hold) / kUnitsPerMeter);
    }
}

void FinishOpening(ue3::Object* conv, ue3::Object* pawn) {
    gC.openingDone = true;
    gOpenedAtS = Seconds();  // StepEyeHeight's faster rate under the opening's dip
    if (auto const mark = player::Location(pawn)) {
        gC.composedAt = V(*mark);  // the stage's place for Shepard, before anyone walks
    }
    if (gC.staged) {
        gC.opening = cw::Opening::Cut;  // its authored places: everyone where the stage put them, the player at Shepard's mark, under a dip
        log::Info("convo: the opening: a staged scene: the stage's placements stand, the player at Shepard's mark under a dip");
    } else if (gSettings.opening == cw::OpeningRule::Auto && OpeningWithoutCut(conv, pawn)) {
        PlanSeatWalks(conv, pawn);
        return;
    }
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(conv).value_or(nullptr);
    auto const ownerAt = owner != nullptr && owner != pawn ? FacePoint(owner) : std::nullopt;
    // Part A: the player at Shepard's mark.
    auto const head = MarkHeadOf(pawn);
    auto const rot = player::Rotation(pawn);
    ik::Vec3 const before = gC.hold;
    if (head) {
        double const yaw = ownerAt ? std::atan2(ownerAt->y - head->at.y, ownerAt->x - head->at.x) * kRadToDeg : rot ? YawDeg(*rot) : 0.0;
        ik::Vec3 const& e = gFoot.eyeFromHead;
        gC.holdRotation = {0, ToUnits(yaw), 0};
        // `e` is where the eyes are drawn from his head bone; the held place is the game's camera, which the host draws the
        // eyes 0.43 m behind: held there, the eyes stood 0.37 m behind his head at the council's hearing (2026-11-12).
        gC.hold = head->at + YawForward(yaw) * e.x + YawRight(yaw) * e.y + ik::Vec3{0.0, 0.0, e.z} - FlatViewOffset();
        gC.holdFrom = "Shepard's mark (the opening accepted)";
        gC.eyesMeant = head->at + YawForward(yaw) * e.x + YawRight(yaw) * e.y + ik::Vec3{0.0, 0.0, e.z};
        gC.eyesMeantFromMs = GetTickCount64() + 300;
        gC.eyesMeantUntilMs = GetTickCount64() + 1300;
        gC.anchorHead = head->at;
        auto const view = vr::host_view::Latest();
        if (view.valid && view.floorLocked) {
            auto const basis = engine::ToBasis(engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll});
            gC.hold.z = view.centreZ - (basis.forward.z * view.offsetForward + basis.right.z * view.offsetRight + basis.up.z * view.offsetUp);
        }
        gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, {head->at.x, head->at.y, head->at.z}, 0};
    }
    double const moved = Dist(before, gC.hold) / kUnitsPerMeter;
    log::Info("convo: the opening ended after {:.1f} s: {} placements accepted; the player's place {} at {} facing {:.0f} deg{} ({:.2f} m from where it was)",
        Seconds(), gC.openingMoves, head ? "re-placed" : "kept (no head bone)", F(gC.hold), YawDeg(gC.holdRotation),
        ownerAt ? std::format(", toward {}", ShortName(owner)) : std::string(), moved);
    // Part B: everyone in view.
    if (!gSettings.arrange) {
        if (moved > 0.05) ++gC.cut;
        return;
    }
    double const facing = YawDeg(gC.holdRotation);
    double const halfAngle = gSettings.viewDeg;
    double const minUnits = 120.0, maxUnits = 600.0;
    std::vector<std::pair<ue3::Object*, std::string>> people;
    for (Tracked const& t : gC.actors) {
        if (t.actor != nullptr && t.actor != pawn && ue3::runtime::IsAlive(t.actor)) {
            people.emplace_back(t.actor, t.name);
        }
    }
    std::vector<ue3::Object*> squadOnly;  // squadmates who aren't people of the conversation: beside the player (item 7)
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (m.pawn != nullptr && ue3::runtime::IsAlive(m.pawn) &&
            std::none_of(people.begin(), people.end(), [&](auto const& pr) { return pr.first == m.pawn; })) {
            people.emplace_back(m.pawn, m.name.empty() ? ShortName(m.pawn) : m.name);
            squadOnly.push_back(m.pawn);
        }
    }
    std::vector<std::pair<ue3::Object*, std::string>> out;
    std::vector<std::pair<ue3::Object*, std::string>> outSquad;
    for (auto const& [actor, name] : people) {
        if (actor == owner) {
            continue;  // the owner keeps its mark: the arc is centred on it
        }
        auto const at = player::Location(actor);
        auto const face = FacePoint(actor);
        if (!at || !face) {
            continue;
        }
        cw::Vec3 const p{at->x, at->y, at->z};
        bool const inView = cw::InView({gC.hold.x, gC.hold.y, gC.hold.z}, facing, p, halfAngle, minUnits, maxUnits);
        bool const seen = inView && LineOfSight(pawn, gC.hold, *face);
        if (!seen) {
            double const bearing = std::atan2(at->y - gC.hold.y, at->x - gC.hold.x) * kRadToDeg;
            double off = bearing - facing;
            while (off > 180.0) off -= 360.0;
            while (off < -180.0) off += 360.0;
            log::Info("convo: {} is {} ({:.1f} m away, {:.0f} deg off your facing)", name, !inView ? (std::abs(off) > halfAngle ? "out of view" : "too near or too far") : "blocked",
                Dist(V(*at), gC.hold) / kUnitsPerMeter, off);
            bool const squad = gSettings.squadBeside && std::find(squadOnly.begin(), squadOnly.end(), actor) != squadOnly.end();
            (squad ? outSquad : out).emplace_back(actor, name);
        }
    }
    if (!out.empty() || !outSquad.empty()) {
        ik::Vec3 const centre = ownerAt ? *ownerAt : gC.hold + YawForward(facing) * 250.0;
        cw::Vec3 const player{PlayerEyes().x, PlayerEyes().y, PlayerEyes().z};  // the player: the drawn eyes, not the game's camera
        std::vector<cw::ArcSeat> seats = cw::ArcSeats(player, {centre.x, centre.y, centre.z}, static_cast<int>(out.size()),
            gSettings.arcM * kUnitsPerMeter, 25.0, halfAngle);
        // The group's middle (the player, the owner and the arc's seats): the seated face it, as people standing together do.
        cw::Vec3 const middle = cw::GroupMiddle(player, {centre.x, centre.y, centre.z}, seats);
        if (gSettings.faceMiddle) {
            cw::FaceToward(seats, middle);
        }
        std::vector<int> numbers;
        seats = SeatsByPairs(conv, pawn, out, seats, numbers);
        std::vector<cw::ArcSeat> const beside = cw::SquadSeats(player, facing, middle, static_cast<int>(outSquad.size()),
            gSettings.squadSideM * kUnitsPerMeter, gSettings.squadBackM * kUnitsPerMeter);
        std::vector<std::string> kinds(out.size(), "brought into view");
        for (std::size_t i = 0; i < outSquad.size() && i < beside.size(); ++i) {
            out.push_back(outSquad[i]);
            seats.push_back(beside[i]);
            numbers.push_back(static_cast<int>(i) + 1);
            kinds.push_back("beside you");
        }
        // Where person i stands at a seat: the seat's floor, at the person's own height above the floor where it stands now.
        auto const placeAt = [&](std::size_t i, cw::ArcSeat const& s) -> std::optional<ik::Vec3> {
            auto const at = player::Location(out[i].first);
            if (!at) {
                return std::nullopt;
            }
            ik::Vec3 seat{s.at.x, s.at.y, at->z};
            auto const floorHere = FloorZ(pawn, V(*at));
            auto const floorThere = FloorZ(pawn, seat);
            if (!floorThere) {
                return std::nullopt;
            }
            seat.z = *floorThere + (floorHere ? at->z - *floorHere : 0.0);
            return seat;
        };
        std::size_t const count = std::min(out.size(), seats.size());
        std::vector<std::optional<ik::Vec3>> where(count);
        std::vector<bool> put(count, false);
        for (std::size_t i = 0; i < count; ++i) {
            where[i] = placeAt(i, seats[i]);
            if (!where[i]) {
                log::Info("convo: no floor under the seat for {} at ({:.0f}, {:.0f}): left where it is", out[i].second, seats[i].at.x, seats[i].at.y);
                continue;
            }
            put[i] = PutAt(out[i].first, *where[i]);
        }
        // A place the engine refuses (SetLocation's encroachment check; 10 of 159 placements in the sweeps before 2026-11-11):
        // the seat is swapped with someone of the same kind already placed, when both moves are taken (item 7, the pairs'
        // seats changed whose spot that was).
        for (std::size_t i = 0; i < count; ++i) {
            if (put[i] || !where[i]) {
                continue;
            }
            for (std::size_t j = 0; j < count && !put[i]; ++j) {
                if (j == i || !put[j] || kinds[j] != kinds[i]) {
                    continue;
                }
                auto const jThere = placeAt(j, seats[i]);
                auto const back = player::Location(out[j].first);
                if (!jThere || !back || !PutAt(out[j].first, *jThere)) {
                    continue;
                }
                auto const iThere = placeAt(i, seats[j]);
                if (iThere && PutAt(out[i].first, *iThere)) {
                    log::Info("convo: {}'s seat {} was refused: it takes {}'s seat {}, {} takes its", out[i].second, numbers[i], out[j].second,
                        numbers[j], out[j].second);
                    std::swap(seats[i], seats[j]);
                    std::swap(numbers[i], numbers[j]);
                    where[i] = iThere;
                    where[j] = jThere;
                    put[i] = true;
                } else if (!PutAt(out[j].first, V(*back))) {
                    std::swap(seats[i], seats[j]);  // j couldn't go back: it keeps i's seat, i stays refused at j's
                    std::swap(numbers[i], numbers[j]);
                    where[j] = jThere;
                    where[i] = iThere;
                }
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (!where[i]) {
                continue;
            }
            ue3::Object* const actor = out[i].first;
            FaceYaw(actor, seats[i].yawDeg);
            auto it = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == actor; });
            if (it != gStay.end()) {
                if (auto const now = player::Location(actor)) {
                    it->place = V(*now);
                }
                it->shownYaw = seats[i].yawDeg;
            }
            if (put[i]) ++gC.arranged;
            log::Info("convo: {} {}: seat {} at {} ({:.1f} m from you), facing {:.0f} deg{}{}", out[i].second, kinds[i], numbers[i], F(*where[i]),
                Dist(*where[i], gC.hold) / kUnitsPerMeter, seats[i].yawDeg, gSettings.faceMiddle ? " (the group's middle)" : " (you)",
                put[i] ? "" : " (SetLocation refused)");
        }
    }
    if (moved > 0.05 || gC.arranged > 0) {
        ++gC.cut;
    }
}

// The player's walk during the conversation (research/59 "Walking during conversations"): the left stick moves Shepard's pawn
// along the head's facing at worldMoveSpeedMS, inside worldMoveLeashM of the conversation's owner (cw::StepPlayer), never
// within worldMoveClearM of a person of the conversation or the squad (cw::KeepClear: pushed out, so he walks around them), on the
// floor (a trace; a drop or rise past 60 units is a ledge or a step: refused), not through walls (the shots' line of sight at
// waist height), while the wheel is down (its stick is the wheel's) and after the opening. The held view, its anchors and the
// kept place move with the pawn, so keep-in-place never undoes the walk and the head bone's jump detector never fires on it.
// The dips asked for before the current conversation or moment: the host dips whenever the published count changes, so
// the count must not fall back to zero when the next one begins (a moment's dip, then the hearing: a second dip).
std::uint32_t gCutBase = 0;
std::uint32_t gStickCutSeen = 0;  // the published cut (gCutBase + gC.cut) the walk's stick last saw (MovePlayer)
bool gMomentWalk = false;  // a moment's view is up (set by TickMoment): the walk's trigger guard stands down
// ... and where the track has Shepard (TickMoment, before the player's step): the walk's boundary goes with him there. Around
// where the moment began it was a wall 4 m into Anderson's walk to the Council (the walk along's first run, 2026-11-12).
std::optional<ik::Vec3> gMomentShepardAt;

// The right stick turns the player in a conversation in the world (the owner, 2026-11-11: "Right stick should function"), as
// [Comfort] turn says on foot: snap by its flicks, else smooth at its turn speed. The held view's yaw turns; the body follows
// under it (body follow), the stage is the game's.
// About the player's eyes, as on foot: the host draws them at the held place moved by its view offset along the held view's
// axes (0.43 m behind it with the shipped settings), so turning the held place alone swung the eyes round it, 0.86 m for a half
// turn, away from Shepard's body and from every look at him (research/69 "Heads at the drawn eyes").
void TurnBy(double degrees) {
    ik::Vec3 const before = FlatViewOffset();
    int const units = gC.turnUnits.Take(degrees);
    gC.turnedDeg += degrees;
    gC.holdRotation.yaw += units;
    // The eyes stay, and with them the feet under them (the pawn, or a view's own that walks alone): the held place goes round
    // them.
    ik::Vec3 const shift = before - FlatViewOffset();
    gC.hold = gC.hold + shift;
    gC.follow.place = {gC.follow.place.x + shift.x, gC.follow.place.y + shift.y, gC.follow.place.z};
}

void TurnPlayer(double dt) {
    if (!gSettings.stickTurns || !gC.on || !gC.world || !gC.openingDone || gStickTurnOff) {
        return;
    }
    vr::controllers::State const controllers = SticksNow();
    if (!controllers.active) {
        return;
    }
    vr::comfort::Settings const comfort = hand_calibration::GetComfort();
    float const x = controllers.right.stickX;
    double degrees = 0.0;
    bool const snap = comfort.turn == vr::comfort::TurnStyle::Snap;
    if (snap) {
        degrees = vr::comfort::StepSnap(gC.snap, x, static_cast<double>(GetTickCount64()) / 1000.0, comfort);
    } else {
        degrees = vr::comfort::SmoothTurnDegrees(x, std::clamp(dt, 0.0, 0.1), comfort);
    }
    if (degrees == 0.0) {
        return;
    }
    if (gC.turnedDeg == 0.0) {
        log::Info("convo: at {:.1f} s the right stick turns you ({}{})", Seconds(), snap ? "snap, " : "smooth, ",
            snap ? std::format("{:.0f} deg a flick", comfort.snapDegrees) : std::format("{:.0f} deg/s", comfort.turnSpeed));
    }
    TurnBy(degrees);
}

// A seated scene for the player (the owner, 2026-11-16: "freedom of movement except for seated scenes"): Shepard's animated head
// bone under 0.62 m above his pawn's place (the seated rule of cw::MayReface and CanWalk) for half a second, not crouched. The
// stick doesn't walk him out of his seat; head tracking stays. (Never while the view walks apart from him: his hidden mesh is not
// posed.)
std::uint64_t gSeatedSinceMs = 0;
bool gSeatedLogged = false;
bool PlayerSeated(ue3::Object* pawn) {
    if (gC.detached || pawn == nullptr || gPawnCrouched.ReadBool(pawn).value_or(false)) {
        gSeatedSinceMs = 0;
        return false;
    }
    auto const at = player::Location(pawn);
    auto const head = MarkHeadOf(pawn);
    if (!at || !head || head->at.z - at->z >= 62.0) {
        if (gSeatedSinceMs != 0 && gSeatedLogged) {
            log::Info("convo: at {:.1f} s Shepard stands again: the stick walks", Seconds());
        }
        gSeatedSinceMs = 0;
        gSeatedLogged = false;
        return false;
    }
    std::uint64_t const now = GetTickCount64();
    if (gSeatedSinceMs == 0) {
        gSeatedSinceMs = now;
    }
    if (now - gSeatedSinceMs < 500) {
        return false;
    }
    if (!gSeatedLogged) {
        gSeatedLogged = true;
        log::Info("convo: at {:.1f} s Shepard is seated (his head {:.2f} m above his place): the stick doesn't walk him, head tracking stays",
            Seconds(), (head->at.z - at->z) / kUnitsPerMeter);
    }
    return true;
}

// The walking rule (lane ME1CONT; the shared core through ME1's adapter).
#include "game/ConversationWalkLe1.inc"

void MovePlayer(ue3::Object* pawn, engine::TrackingFrame& frame, vr::host_view::State const& view, double dt) {
    TurnPlayer(dt);
    auto stop = [&] {
        gC.guideProgressed = false;
        if (gC.moving) {
            WalkVelocity(pawn, {});
            gC.moving = false;
        }
    };
    // The walk's measures (the walking rule's WalkStats): a conversation's, not a moment's.
    bool const measured = gC.on && gC.world && !gMomentWalk;
    double const dtS = std::clamp(dt, 0.0, 0.1);
    vr::controllers::State const controllers = SticksNow();
    double const pushed = controllers.active ? std::hypot(controllers.left.stickX, controllers.left.stickY) : 0.0;
    bool const testStick = gWalkOverride.untilMs > GetTickCount64();
    bool const pushedNow = pushed > 0.3 || testStick;  // a push the player means
    if (measured && gC.openingDone) {
        WalkStats& w = WalkNow();
        w.heldS += dtS;
        w.wheelUpS += gC.wheel ? dtS : 0.0;
        w.stickS += pushedNow ? dtS : 0.0;
        w.triggers = WalkTriggerMode();
    }
    if (!gSettings.move || !gC.openingDone || pawn == nullptr || !ue3::runtime::IsAlive(pawn) || gSetLocation.Get() == nullptr ||
        SeatHoldsStick() || PlayerSeated(pawn)) {
        if (measured && pushedNow && gC.openingDone && (SeatHoldsStick() || PlayerSeated(pawn))) {
            NoteWalkHeld(cw::WalkHold::Seat, dtS);
        }
        stop();
        return;
    }
    // The stick: `mevr convo walk` while it lasts, else the left controller's; the wheel's while the wheel is up.
    float stickX = 0.0f, stickY = 0.0f;
    // After a cut or a dip the view stands somewhere new: a stick still out from before walks again only once it has been let
    // go, as after a reply's pick (the owner's council hearing, 2026-11-13: pushed through the cut from the walk with
    // Anderson, it walked the player 4 m off Shepard's mark in the hearing's first seconds).
    if (std::uint32_t const cutNow = gCutBase + gC.cut; cutNow != gStickCutSeen) {
        gStickCutSeen = cutNow;
        if (pushed >= 0.25 && !gC.wheelStick.held && !gBodyAwayOldRule) {
            gC.wheelStick.held = true;
            gC.wheelStickNoted = true;  // (not a reply's stick: no "picked the reply" line, not counted as one)
            log::Info("convo: at {:.1f} s the stick is still out ({:.2f}) through a cut: not a walk until it is let go", Seconds(), pushed);
        }
    }
    // When the stick walks: the walking rule (cw::DecideWalk; lane ME1CONT): the wheel up keeps it, the stick that picked (or crossed
    // the cut above) walks only once let go, and the game's black, a ride and a scene action hold it; `mevr convo walkrule old`: ME1's
    // before (the wheel and the latch). `mevr convo sticklatch off`, a broken run: no latch (walks as soon as the wheel is down).
    cw::WalkDecision const decision = DecideWalkNow(pushed);
    bool const stickWalks = decision.walks;
    bool testWalks = false;  // the test stick walks this tick (its world-aimed push is turned into a stick below, once the head's yaw is known)
    if (gC.wheel) {
        // (the stick steers the wheel)
    } else if (testStick) {
        // (`mevr convo walk` goes round the latch, as before; the rule's other holds stand)
        if (!HoldsTestStick(decision)) {
            testWalks = true;
            stickX = gWalkOverride.x;
            stickY = gWalkOverride.y;
        }
    } else if (controllers.active && stickWalks) {
        stickX = controllers.left.stickX;
        stickY = controllers.left.stickY;
        gC.wheelStickNoted = false;
    } else if (controllers.active && pushed > 0.3 && !gC.wheelStickNoted) {
        gC.wheelStickNoted = true;
        ++gC.wheelSticks;
        log::Info("convo: at {:.1f} s the stick that picked the reply is still out ({:.2f}): not a walk until it is let go", Seconds(), pushed);
    }
    if (measured && pushedNow && (gC.wheel || !(testStick ? testWalks : stickWalks))) {
        NoteWalkHeld(gC.wheel ? cw::WalkHold::Wheel : decision.hold, dtS);  // (the wheel, the latch, the black, a ride, a scene action)
    }
    auto at = player::Location(pawn);
    if (!at) {
        stop();
        return;
    }
    // The view walks (cw::WalkInWay::View): `at` is where the player's feet would be, not the pawn's place; within a metre
    // of Shepard the rest is walked for him, and there the view takes its place over the pawn and the two are one again.
    bool glide = false;
    if (gC.detached) {
        if (gC.hidPawn && !gActorHidden.ReadBool(pawn).value_or(true)) {
            gC.hidPawn = false;
            HidePawn(pawn, true);  // the scene showed him again: hidden once more while the view is elsewhere
        }
        double const left = gC.wantedMark ? std::hypot(gC.detachedAt.x - at->x, gC.detachedAt.y - at->y) : 0.0;
        if (!gC.noJoin && (!gC.wantedMark || left <= 15.0)) {
            ik::Vec3 const delta = V(*at) - gC.detachedAt;
            gC.hold = gC.hold + delta;
            frame.headWorld.x += delta.x;
            frame.headWorld.y += delta.y;
            frame.headWorld.z += delta.z;
            gC.follow.place = {gC.hold.x, gC.hold.y, gC.hold.z};
            gC.detached = false;
            gC.arrived = gC.wantedMark.has_value();
            gC.wantedMark.reset();
            gTrail.clear();
            HidePawn(pawn, false);
            // Shown again, his mesh is posed from the next tick: its catching up is no jump of his (cw::HeadFollowFor).
            gC.settleUntilMs = GetTickCount64() + 1500;
            log::Info("convo: at {:.1f} s the player's view {} Shepard ({:.2f} m walked, {:.2f} m of it guided): the two are one again, his body "
                      "under the player", Seconds(), gC.arrived ? "reached" : "was put on", gC.movedUnits / kUnitsPerMeter,
                gC.guidedUnits / kUnitsPerMeter);
            stop();
            return;
        }
        glide = left <= 100.0 && !gC.noJoin;
        at = EnginePoint(gC.detachedAt);
    }
    // A walk-in nobody walks: after worldWalkInS without the stick the player is walked to Shepard's mark by this same step
    // (cw::StepGuide), wheel up or down. Not in a moment: its own patience and carry are TickMoment's.
    bool const stickUsed = std::hypot(stickX, stickY) > 0.3;
    cw::Guide const guide = gMomentWalk && !gC.detached ? cw::Guide::Wait
        : cw::StepGuide(gC.guide, gC.wantedMark.has_value(), stickUsed, gC.guideProgressed, std::clamp(dt, 0.0, 0.1), gSettings.walkInS);
    bool const guided = (guide == cw::Guide::Walk || glide) && gC.wantedMark.has_value();
    if (guide == cw::Guide::GaveUp && gC.guideLogged) {
        gC.guideLogged = false;
        log::Info("convo: at {:.1f} s the guided walk stops {:.2f} m from Shepard's mark: the way is blocked (a wall, a ledge, a person or a "
                  "trigger's edge); he hears the scene from here, the stick still walks",
            Seconds(), gC.wantedMark ? std::hypot(at->x - gC.wantedMark->x, at->y - gC.wantedMark->y) / kUnitsPerMeter : 0.0);
    }
    if (guided) {
        stickX = 0.0f;
        stickY = 1.0f;
        if (!gC.guideLogged) {
            gC.guideLogged = true;
            log::Info("convo: at {:.1f} s nobody walks: the player is guided to Shepard's mark, {:.2f} m, at {:.1f} m/s ([Cinematics] worldWalkInS = {:.0f})",
                Seconds(), std::hypot(at->x - gC.wantedMark->x, at->y - gC.wantedMark->y) / kUnitsPerMeter, gSettings.moveSpeedMS, gSettings.walkInS);
        }
    }
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr);
    auto const ownerAt = owner != nullptr && ue3::runtime::IsAlive(owner) ? player::Location(owner) : std::nullopt;
    // The leash is around the owner; after a walk-in opening, around Shepard's mark (where the stage wanted him) until he is there.
    if (!gC.detached && gC.wantedMark &&
        std::hypot(at->x - gC.wantedMark->x, at->y - gC.wantedMark->y) <= gSettings.moveLeashM * kUnitsPerMeter * 0.5) {
        log::Info("convo: at {:.1f} s the player reached Shepard's mark ({:.2f} m walked so far)", Seconds(), gC.movedUnits / kUnitsPerMeter);
        gC.wantedMark.reset();
    }
    // A guided walk by the view follows the way Shepard went (stairs, a walkway between railings), where there is one. The
    // leash is then around the next place on that way: around the mark itself it lets a step through only if it brings the
    // player nearer, and the way there often starts off sideways (the guide stood still for its two seconds and gave up).
    std::optional<cw::Vec3> const along = guided && gC.detached ? cw::TrailTarget(gTrail, cw::Vec3{at->x, at->y, at->z}) : std::nullopt;
    // The boundary (worldMoveLeashM) is around where the conversation began for the player (the owner: "a max boundary to make
    // sure we can't just wander off"); a guided walk-in (worldWalkInS, off by default) keeps its way to Shepard's mark.
    if (!gC.boundaryAt) {
        gC.boundaryAt = V(*at);
    }
    (void)ownerAt;
    // A walk-in on its way (guided or by the player's own stick) has the boundary around the mark it is wanted at: around where the
    // conversation began it stopped the player 4 m out and slid him along its edge (2026-11-13, Anderson and Udina 12.5 m on
    // after the hearing: "I physically can't move, but I'm being slightly teleported").
    // (The walking rule: the boundary's circle follows a walk-and-talk, WalkCentre: cw::FollowSceneWalk.)
    ik::Vec3 const anchor = along                             ? ik::Vec3{along->x, along->y, along->z}
                            : gC.wantedMark                   ? *gC.wantedMark
                            : gMomentWalk && gMomentShepardAt ? *gMomentShepardAt
                                                              : WalkCentre(*gC.boundaryAt);
    bool const movesPawn = !gC.detached && !gMomentWalk;  // (the guard's and the walk audit's triggers: a step of his pawn touches them)
    // The step's facts for the shared guard and audit (game/ConversationWalk): the pawn, the circle, the drawn eyes from here.
    conversation_walk::Step const walkFacts = WalkStepFacts(pawn, anchor, V(*at), movesPawn);
    if (measured) {
        WalkAuditStop(walkFacts);  // (the rest of a stretch where the walk stopped)
    }
    // Where the player faces: the head in the world through the held frame; without a VR view (a flat game), the held view's yaw.
    double headYaw = YawDeg(gC.holdRotation);
    if (guided) {
        ik::Vec3 const to = along ? ik::Vec3{along->x, along->y, along->z} : *gC.wantedMark;
        headYaw = std::atan2(to.y - at->y, to.x - at->x) * kRadToDeg;
        // Never past the mark: the last step ends on it, and there the view waits while the track still holds Shepard (noJoin).
        // Benezia's intro, 2026-11-11: the guide reached him in 2.4 s, then stepped at full speed round its target for 12 s
        // (17 m "walked"), a step's jitter every frame.
        double const left = std::hypot(gC.wantedMark->x - at->x, gC.wantedMark->y - at->y);
        double const stepUnits = gSettings.moveSpeedMS * kUnitsPerMeter * std::clamp(dt, 0.0, 0.1);
        if (gC.detached && gC.noJoin && left <= 15.0) {
            stop();
            gC.guideProgressed = true;  // where it should be: waiting, not blocked (after stop(), which clears it: else the
                                        // guide gave up after two seconds of waiting and never followed on; the Codex review, 2026-11-11)
            return;
        }
        if (stepUnits > 0.0 && left < stepUnits) {
            stickY = static_cast<float>(left / stepUnits);
        }
    } else if (view.valid) {
        engine::Basis const head = engine::OrientationToWorld(frame, view.head.orientation);
        headYaw = std::atan2(head.forward.y, head.forward.x) * kRadToDeg;
    }
    if (testWalks && !guided && (gWalkOverride.worldYawDeg || gWalkOverride.worldTo)) {
        // `mevr convo walk toward <yaw>` / `walk to <x> <y>`: the stick that walks that world way from the head's facing (cw::StepPlayer:
        // forward (cos, sin) of the head's yaw, right (-sin, cos)).
        std::optional<double> world = gWalkOverride.worldYawDeg;
        if (gWalkOverride.worldTo) {
            double const dx = gWalkOverride.worldTo->first - at->x, dy = gWalkOverride.worldTo->second - at->y;
            world = std::hypot(dx, dy) < 10.0 ? std::nullopt : std::optional<double>(std::atan2(dy, dx) * kRadToDeg);  // (there: no push)
        }
        auto const [tx, ty] = world ? cw::StickToward(*world, headYaw) : std::pair<double, double>{0.0, 0.0};
        stickX = static_cast<float>(tx);
        stickY = static_cast<float>(ty);
    }
    if (gC.steerTo) {
        // The simulated stick: the direction to the place in the head's frame (forward is +Y, right +X), full until the last
        // step, which ends on it.
        double const own = controllers.active ? std::hypot(controllers.left.stickX, controllers.left.stickY) : 0.0;
        ik::Vec3 const to = *gC.steerTo - V(*at);
        double const left = std::hypot(to.x, to.y);
        double const stepUnits = gSettings.moveSpeedMS * kUnitsPerMeter * std::clamp(dt, 0.0, 0.1);
        char const* ended = nullptr;
        if (own > 0.3 || gWalkOverride.untilMs > GetTickCount64()) {
            ended = "the player's own stick takes over";
        } else if (left <= 15.0) {
            ended = "arrived";
        } else if (left < gC.steerBest - 5.0) {
            gC.steerBest = left;
            gC.steerProgressS = Seconds();
        } else if (!gC.wheel && Seconds() - gC.steerProgressS > 2.0) {
            ended = "blocked (no nearer for two seconds: a wall, a person, the boundary or a trigger's edge)";
        }
        if (ended != nullptr) {
            log::Info("convo: steer: {} ({:.2f} m from the place, {:.2f} m walked)", ended, left / kUnitsPerMeter,
                gC.steerWalkedUnits / kUnitsPerMeter);
            gC.steerTo.reset();
        } else if (!gC.wheel) {
            double const a = (std::atan2(to.y, to.x) * kRadToDeg - headYaw) / kRadToDeg;
            double const mag = stepUnits > 0.0 && left < stepUnits ? 0.15 + 0.85 * left / stepUnits : 1.0;  // past the dead zone
            stickX = static_cast<float>(std::sin(a) * mag);
            stickY = static_cast<float>(std::cos(a) * mag);
        }
    }
    // The boundary reaches the conversation's people (cw::LeashReaching): someone the stage's placement left out of reach (Ashley
    // at the door, 6.9 m off, her walk refused by the game's AI, 2026-12-02) can still be walked up to.
    std::vector<cw::Vec3> speakers;
    for (Tracked const& t : gC.actors) {
        if (t.actor != nullptr && t.actor != pawn && ue3::runtime::IsAlive(t.actor)) {
            if (auto const where = player::Location(t.actor)) speakers.push_back(WalkPoint(V(*where)));
        }
    }
    double const leashUnits = cw::LeashReaching(gSettings.moveLeashM * kUnitsPerMeter, WalkPoint(anchor), speakers,
        1.2 * kUnitsPerMeter, 12.0 * kUnitsPerMeter);
    if (leashUnits > gSettings.moveLeashM * kUnitsPerMeter + 1.0 && !gC.leashReachLogged) {
        gC.leashReachLogged = true;
        log::Info("convo: at {:.1f} s the boundary reaches the conversation's people: {:.1f} m (worldMoveLeashM {:.1f})", Seconds(),
            leashUnits / kUnitsPerMeter, gSettings.moveLeashM);
    }
    cw::PlayerStep const step = cw::StepPlayer(WalkPoint(V(*at)), WalkPoint(anchor), leashUnits,
        stickX, stickY, headYaw, gSettings.moveSpeedMS * kUnitsPerMeter, std::clamp(dt, 0.0, 0.1));
    if (gC.steerTo && step.moved) {
        gC.steerWalkedUnits += std::hypot(step.place.x - at->x, step.place.y - at->y);
    }
    if (step.atLeash) {
        ++gC.leashHits;
    }
    if (!step.moved) {
        // (on the edge, StepPlayer's slide can leave him a hair outside it: a step outward is then refused without atLeash)
        if (measured && pushedNow && (step.atLeash || std::hypot(at->x - anchor.x, at->y - anchor.y) >= leashUnits - 1.0)) {
            WalkNow().leashS += dtS;
        }
        stop();
        return;
    }
    // Not through people: the conversation's actors, the squad and the owner, at their live places.
    std::vector<cw::Vec3> people;
    auto addPerson = [&](ue3::Object* actor) {
        if (actor == nullptr || actor == pawn || !ue3::runtime::IsAlive(actor)) return;
        if (auto const where = player::Location(actor)) {
            people.push_back(WalkPoint(V(*where)));
        }
    };
    for (Stay const& st : gStay) addPerson(st.actor);
    for (Tracked const& t : gC.actors) {
        if (std::none_of(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == t.actor; })) addPerson(t.actor);
    }
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) addPerson(m.pawn);
    if (ownerAt && std::none_of(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == owner; })) addPerson(owner);
    if (gMomentWalk) {
        // A moment has no conversation: its walkers are whoever is shown near the player (research/69 item 38: the list was empty,
        // and the stick walked the view into Anderson from behind in both Council walks, 0.18-0.28 m from the eyes). His head
        // leads his place by up to 1.2 m mid-stride, so it counts too.
        for (ue3::Object* const o : NearPawns(V(*at), 400.0, 8)) {
            addPerson(o);
            if (auto const head = o != pawn ? HeadOf(o) : std::nullopt) {
                people.push_back(WalkPoint(head->at));
            }
        }
    }
    // The walking rule: the clearance is the drawn eyes' (they stand a little apart from his pawn), not the pawn's (past 0.8 m, a view
    // walking apart: the feet's own clearance).
    bool const atEyes = WalkRuleOn() && conversation_walk::Test().guard && walkFacts.eyeOffset && !gMomentWalk;
    cw::ClearStep const clear = cw::KeepClearAtEyes(WalkPoint(V(*at)), step.place, atEyes ? walkFacts.eyeOffset : std::nullopt, people,
        gSettings.moveClearM * kUnitsPerMeter);
    if (clear.held) {
        ++gC.clearHits;
    }
    if (!clear.moved) {
        if (measured && pushedNow) {
            WalkNow().peopleS += dtS;
        }
        stop();
        return;
    }
    ik::Vec3 target = WalkPoint(clear.place);
    target.z = at->z;
    {
        // The walk's guard, one for the three games (game/ConversationWalk; the rules core/vr/WalkGuard): the floor (actors too; none
        // here either keeps the height), the walls' line (a closed door too), the triggers by worldMoveTriggers (2: the script's), never
        // while a moment's track or the view alone walks him (the script wants him through the triggers on the way, the council's
        // streaming volume among them; the view alone touches nothing), and a drop just ahead of the step and of the drawn eyes
        // (lane WALK2). `walkrule old`: ME1's walk before the rule through the same guard (level geometry, no floor refused).
        cw::Vec3 to = WalkPoint(target);
        cw::GuardVerdict const verdict = conversation_walk::GuardStep(walkFacts, WalkPoint(V(*at)), to);
        if (verdict.refused) {
            if (*verdict.refused == cw::WalkRefusal::Trigger) {
                ++gC.triggerHits;
                if (gC.triggerName != verdict.which) {
                    gC.triggerName = verdict.which;
                    log::Info("convo: at {:.1f} s the walk stops at {}: the step would {} it (a trigger's touch belongs to the level's script)",
                        Seconds(), verdict.which, verdict.enters ? "enter" : "leave");
                }
            } else {
                ++gC.moveRefused;
            }
            if (measured && pushedNow) {
                NoteWalkRefused(verdict, dtS);
            }
            stop();
            return;
        }
        target = WalkPoint(to);
    }
    if (!gC.detached && !PutAt(pawn, target)) {
        ++gC.moveRefused;
        stop();
        return;
    }
    auto const actual = gC.detached ? std::optional<ue3::Vector>(EnginePoint(target)) : player::Location(pawn);
    ik::Vec3 const delta = (actual ? V(*actual) : target) - V(*at);
    if (gC.detached) {
        gC.detachedAt = target;
    }
    gC.hold = gC.hold + delta;
    frame.headWorld.x += delta.x;
    frame.headWorld.y += delta.y;
    frame.headWorld.z += delta.z;
    if (gC.anchorHead && !gC.detached) {
        *gC.anchorHead = *gC.anchorHead + delta;  // (while the view walks alone his head bone stays where it is)
    }
    gC.follow.place = {gC.follow.place.x + delta.x, gC.follow.place.y + delta.y, gC.follow.place.z + delta.z};
    if (!gC.detached) {
        gC.follow.anchor = {gC.follow.anchor.x + delta.x, gC.follow.anchor.y + delta.y, gC.follow.anchor.z + delta.z};
    }
    for (Stay& st : gStay) {
        if (st.actor == pawn && !gC.detached) {
            st.place = actual ? V(*actual) : target;  // the kept place walks along: keep-in-place puts him back here, not at the start
        }
    }
    double const stepLen = std::hypot(delta.x, delta.y);
    gC.movedUnits += stepLen;
    ++gC.moveSteps;
    if (measured) {
        // The walking rule's measures and the walk's own audit (the path traced apart from the guard's verdict).
        WalkStats& w = WalkNow();
        w.walkedUnits += stepLen;
        w.wheelUpWalkedUnits += gC.wheel ? stepLen : 0.0;
        w.walkedS += pushedNow ? dtS : 0.0;
        AuditWalkStep(walkFacts, V(*at), actual ? V(*actual) : target);
    }
    if (guided) {
        gC.guidedUnits += stepLen;
        gC.guideProgressed = stepLen > 0.01;
    }
    if (dt > 0.0 && !gC.detached) {
        ik::Vec3 const velocity{delta.x / dt, delta.y / dt, 0.0};
        gC.moving = WalkVelocity(pawn, velocity);  // the legs' animation reads the pawn's velocity (body follow's legs)
    }
    if (!gC.moveLogged) {
        gC.moveLogged = true;
        log::Info("convo: at {:.1f} s the player walks: the stick ({:.2f}, {:.2f}){} along the facing {:.0f} deg, {:.2f} m from {} (leash {:.1f} m, "
                  "{:.2f} m clear of {} people)",
            Seconds(), stickX, stickY, gWalkOverride.untilMs > GetTickCount64() ? " (mevr convo walk)" : "", headYaw,
            Dist(target, anchor) / kUnitsPerMeter, ShortName(owner), gSettings.moveLeashM, gSettings.moveClearM, people.size());
    }
}

void Begin(ue3::Object* conv, ue3::Object* controller) {
    gCutBase += gC.cut;
    gC = {};
    gSeatedSinceMs = 0;
    gSeatedLogged = false;
    gRide.units = 0.0;
    gRide.logged = false;
    gSeat = {};
    gSeatPlace = {};
    gSeatUpright = {};
    gEyeFixUnits = 0.0;
    gEyeFixLogged = false;
    gOpenedAtS = -1.0;
    gStay.clear();
    gStayMs = 0;
    gDrawnJumps = 0;
    gC.on = true;
    gC.object = conv;
    gC.name = ue3::runtime::FullName(conv);
    gC.startMs = GetTickCount64();
    gC.number = ++gConversations;
    gC.setPiece = CurrentMode() == cw::Mode::World && gSettings.setPiecesOnScreen && cw::IsSetPiece(gC.name);
    // Someone acts on Shepard in one of its lines (the acted-on table, the census's other-actor kind; the owner's Q4 (a), research/76
    // section 9.1): in the world until that line, then the rest on the 3D screen (ActedOnToScreen; the owner, 2026-12-02); the whole
    // conversation on the screen, as a set piece, only when a line's node is not known.
    if (CurrentMode() == cw::Mode::World && !gC.setPiece && acted_on::On() && cw::OthersActOnPlayer(gC.name, 1)) {
        if (cw::ActedOnWhole(gC.name, 1)) {
            gC.setPiece = true;
            ++gActedOnConversations;
            log::Info("convo: someone acts on Shepard in one of its lines (the acted-on table: a kiss, a hug, a blow, a grab, a fall), "
                      "one whose node is not known: on the 3D screen, the whole conversation");
        } else {
            gC.actedOnLines = true;
            log::Info("convo: someone acts on Shepard in some of its lines (the acted-on table: a kiss, a hug, a blow, a grab, a fall): "
                      "in the world until one of them, then the 3D screen for the rest");
        }
    }
    gC.world = CurrentMode() == cw::Mode::World && !gC.setPiece;
    ue3::Object* const pawn = player::Pawn(controller);
    gC.playerPawn = pawn;
    // Shepard not in the scene (research/69 item 3; the owner: "some which don't have Shepard at all should be the typical cut
    // scene"), read from the live scene whatever the name list says: his pawn hidden, or farther than worldAbsentM from the
    // conversation's owner and out of its sight (the stage has placed everyone by now). Logged; shown on the screen only with
    // worldAutoScreen = on, until the sweep has shown which scenes the rules name.
    if (gC.world && gSettings.autoScreen != 0 && pawn != nullptr) {
        ue3::Object* const owner = gOwner.Read<ue3::Object*>(conv).value_or(nullptr);
        auto const pawnAt = player::Location(pawn);
        auto const ownerAt = owner != nullptr && owner != pawn ? player::Location(owner) : std::nullopt;
        if (gActorHidden.ReadBool(pawn).value_or(false) && !gC.hidPawn) {
            gC.absentWhy = "Shepard's pawn is hidden";
        } else if (gSettings.absentM > 0.0f && pawnAt && ownerAt && Dist(V(*pawnAt), V(*ownerAt)) > gSettings.absentM * kUnitsPerMeter &&
                   !LineOfSight(pawn, V(*pawnAt) + ik::Vec3{0.0, 0.0, 60.0}, V(*ownerAt) + ik::Vec3{0.0, 0.0, 60.0})) {
            gC.absentWhy = std::format("Shepard is {:.0f} m from {} and out of its sight", Dist(V(*pawnAt), V(*ownerAt)) / kUnitsPerMeter,
                ShortName(owner));
        }
        if (!gC.absentWhy.empty()) {
            gC.autoScreened = gSettings.autoScreen >= 2;
            log::Info("convo: {}: no place for the player in this scene; {}", gC.absentWhy,
                gC.autoScreened ? "shown on the 3D screen (worldAutoScreen = on)" : "logged only (worldAutoScreen = log), shown in the world");
            if (gC.autoScreened) {
                gC.setPiece = true;
                gC.world = false;
            }
        }
    }
    gC.seated = gC.world && cw::IsSeatedScene(gC.name);
    gC.staged = gC.world && (gC.seated || cw::IsStagedScene(gC.name, gSettings.staged));
    if (gC.seated) {
        log::Info("convo: a seated scene (cw::IsSeatedScene): staged, and the player's view sits down and gets up with Shepard's head");
    }
    if (gC.staged) {
        log::Info("convo: a staged scene (its authored places matter: cw::IsStagedScene{}): the stage's opening stands under a dip, "
                  "people walk to its marks, no conversational circle", gSettings.staged.empty() ? "" : ", worldStaged");
    }
    ue3::Object* const stage = gStage.Read<ue3::Object*>(conv).value_or(nullptr);
    gC.stage = stage != nullptr;
    log::Info("convo: conversation {} began: {} (owner {}, player {}, stage {}{}{}); shown {}", gC.number, gC.name,
        ShortName(gOwner.Read<ue3::Object*>(conv).value_or(nullptr)), ShortName(gConvPlayer.Read<ue3::Object*>(conv).value_or(nullptr)),
        ShortName(stage), stage != nullptr && player::Location(stage) ? " at " + F(V(*player::Location(stage))) : std::string(),
        gUseFixedCameras.ReadBool(conv).value_or(false) ? ", fixed cameras" : "", gC.world ? "in the world (first person)" : gC.setPiece ? "on the 3D screen (a set piece: research/59 \"The scan\")" : cw::Name(CurrentMode()));
    if (gFoot.have) {
        auto const nowPawn = player::Location(pawn);
        log::Info("convo: Shepard's last view on foot at {} yaw {:.0f}, his pawn then at {}{}", F(V(gFoot.location)), YawDeg(gFoot.rotation),
            F(V(gFoot.pawn)), nowPawn ? std::format(", now at {} ({:.2f} m from there)", F(V(*nowPawn)), Dist(V(*nowPawn), V(gFoot.pawn)) / kUnitsPerMeter)
                                      : std::string());
    }
    // The player's place: the view on foot if it was Shepard's a moment ago and his pawn is still there, else his eyes from his head
    // bone facing where his pawn faces (a conversation straight after a level load or a cutscene: the view on foot is elsewhere).
    {
        auto const nowPawn = player::Location(pawn);
        auto const head = MarkHeadOf(pawn);
        bool const footFresh = gFoot.have && GetTickCount64() - gFoot.ms < 5000 && nowPawn && Dist(V(*nowPawn), V(gFoot.pawn)) < 300.0;
        if (footFresh) {
            gC.hold = V(gFoot.location) + (V(*nowPawn) - V(gFoot.pawn));
            gC.holdRotation = gFoot.rotation;
            gC.holdFov = gFoot.fov;
            gC.holdFrom = "the view on foot";
        } else if (head) {
            auto const rot = player::Rotation(pawn);
            double const yaw = rot ? YawDeg(*rot) : 0.0;
            ik::Vec3 const& e = gFoot.eyeFromHead;
            gC.holdRotation = {0, rot ? rot->yaw : 0, 0};
            // The eyes there (`e` is the drawn eyes' place from his head bone): the held place is the game's camera, ahead of them.
            gC.hold = head->at + YawForward(yaw) * e.x + YawRight(yaw) * e.y + ik::Vec3{0.0, 0.0, e.z} - FlatViewOffset();
            gC.holdFov = gFoot.have ? gFoot.fov : 90.0f;
            gC.holdFrom = "Shepard's head bone";
            // No recent on-foot POV: use the same cylinder-floor eye reference if it is available, retaining XY staging.
            auto const view = vr::host_view::Latest();
            if (view.valid && view.floorLocked) {
                auto const basis = engine::ToBasis(engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll});
                double const commonZ = basis.forward.z * view.offsetForward + basis.right.z * view.offsetRight + basis.up.z * view.offsetUp;
                gC.hold.z = view.centreZ - commonZ;
            }
        } else {
            gC.hold = V(gFoot.location);
            gC.holdRotation = gFoot.rotation;
            gC.holdFov = gFoot.fov;
            gC.holdFrom = "the last view on foot (no head bone)";
        }
        if (head) {
            gC.anchorHead = head->at;
        }
        gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, gC.anchorHead ? cw::Vec3{gC.anchorHead->x, gC.anchorHead->y, gC.anchorHead->z} : cw::Vec3{}, 0};
        gC.openingUntilMs = gC.startMs + 500;
        gC.openingDone = !(gC.world && (gSettings.openingAccept || gC.staged));
        log::Info("convo: the player's place: {} at {} facing {:.0f} deg{}", gC.holdFrom, F(gC.hold), YawDeg(gC.holdRotation),
            head ? std::format(" ({:.2f} m from Shepard's head bone)", Dist(gC.hold, head->at) / kUnitsPerMeter) : std::string());
    }
    if (gC.world && !gC.staged && gSettings.squadGather) {
        PutBackSquad(pawn, gOwner.Read<ue3::Object*>(conv).value_or(nullptr));
    }
    Track(pawn);
    Track(gOwner.Read<ue3::Object*>(conv).value_or(nullptr));
    if (auto const list = gSpeakerList.ElementsOf(conv, 64)) {
        for (std::int32_t i = 0; i < list->count; ++i) {
            Track(gSpeakerActor.Read<ue3::Object*>(list->At(i)).value_or(nullptr));
        }
    }
    // The squad, for its relaxed formation (GatherSquad): squadmates who aren't people of the conversation are tracked too.
    if (gC.world && !gC.staged && gSettings.squadGather) {
        for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
            if (m.pawn == nullptr || std::any_of(gC.actors.begin(), gC.actors.end(), [&](Tracked const& t) { return t.actor == m.pawn; })) {
                continue;
            }
            Track(m.pawn);
            gC.squadOnly.push_back(m.pawn);
        }
    }
    // Where the stage put actors from (the conversation saved their places before it moved them).
    if (auto const saved = gSavedPositions.ElementsOf(conv, 64)) {
        for (std::int32_t i = 0; i < saved->count; ++i) {
            ue3::Object* const a = gSavedActor.Read<ue3::Object*>(saved->At(i)).value_or(nullptr);
            auto const p = gSavedPos.Read<ue3::Vector>(saved->At(i));
            auto const now = a != nullptr ? player::Location(a) : std::nullopt;
            if (p) {
                log::Info("convo: saved place of {}: {}{}", ShortName(a), F(V(*p)),
                    now ? std::format(" (now {:.2f} m from it)", Dist(V(*now), V(*p)) / kUnitsPerMeter) : std::string());
            }
        }
    }
}

// The live audit's totals as JSON: the summary's `audit`, and `mevr convo audit` while a scene still plays (a pass that stops
// before its conversation ends, Kirrahe's camp at 175 s, wrote no summary: its body "not measured", 2026-11-13).
std::string AuditJson() {
    int unknown = 0;
    Convo::Audit::Face const faces = gC.audit.FaceTotals(&unknown);
    return std::format("{{\"gapMaxM\": {:.2f}, \"gapOverS\": {:.1f}, \"lookAtBodyS\": {:.1f}, \"faceOffMeanDeg\": {:.0f}, "
                       "\"faceOffMaxDeg\": {:.0f}, \"faceOver35\": {}, \"faceSamples\": {}, \"faceAxisUnknown\": {}, "
                       "\"speakerBehindS\": {:.1f}, \"closeMinM\": {:.2f}, \"sampledS\": {:.1f}, \"thirdPersonS\": {:.1f}, "
                       "\"armDrivenS\": {:.1f}, \"handsSampledS\": {:.1f}, \"handsOffS\": {:.1f}, \"handsOffMaxM\": {:.2f}, "
                       "\"handsInViewS\": {:.1f}, \"bodyCheckedS\": {:.1f}, \"bodyUndrawnS\": {:.1f}, \"bodyUndrawnMaxS\": {:.1f}, "
                       "\"sightCheckedS\": {:.1f}, \"personUndrawnS\": {:.1f}, \"personUndrawn\": \"{}\", \"nearOverS\": {:.1f}, "
                       "\"nearMax\": {:.0f}, \"picksHeld\": {}, \"movedByPickM\": {:.2f}, \"turnsTested\": {}, \"turnMaxDeg\": {:.0f}, "
                       "\"eyeCheckedS\": {:.1f}, \"eyeOffS\": {:.1f}, \"eyeOffMaxM\": {:.2f}, {}, \"walk\": {}, \"looks\": {}, "
                       "\"tripped\": \"{}\"}}",
        gC.audit.gapMaxM, gC.audit.gapOverS, gC.audit.lookAtBodyS, faces.n != 0 ? faces.sum / faces.n : 0.0, faces.maxDeg,
        faces.over35, faces.n, unknown, gC.audit.speakerBehindS, gC.audit.closeMinM, gC.audit.sampledS, gC.audit.thirdPersonS,
        gC.audit.armDrivenS, gC.audit.handsSampledS, gC.audit.handsOffS, gC.audit.handsOffMaxM, gC.audit.handsInViewS,
        gC.audit.bodyCheckedS, gC.audit.bodyUndrawnS, gC.audit.bodyUndrawnMaxS, gC.audit.sightCheckedS, gC.audit.personUndrawnS,
        JsonText(gC.audit.personUndrawn), gC.audit.nearOverS, gC.audit.nearMax, gC.audit.picksHeld, gC.audit.movedByPickM,
        gC.audit.turnsTested, gC.audit.turnMaxDeg, gC.audit.eyeCheckedS, gC.audit.eyeOffS, gC.audit.eyeOffMaxM,
        ContinuityAuditFields(), WalkJson(), cw::LookAuditJson(gC.audit.looks), gC.audit.tripped);
}

void End(char const* why) {
    if (!gC.on) {
        return;
    }
    ReleaseHeadDrive(ShepardPawn(), "the conversation ended");
    if ((gSettings.stances || gStancesOverride.value_or(false)) && gC.world && Seconds() - gC.stanceAtS > 2.0) {
        log::Info("convo: {}", WriteStance("end"));
    }
    ShowTestHidden();
    if (gRide.units > 0.0) {
        log::Info("convo: the player rode {:.2f} m with what Shepard stood on", gRide.units / kUnitsPerMeter);
        gRide.units = 0.0;
    }
    if (gEyeFixUnits > 0.0) {
        log::Info("convo: the eyes' height was brought to the player's {:.2f} m in all over the scene", gEyeFixUnits / kUnitsPerMeter);
        gEyeFixUnits = 0.0;
    }
    if (gEyesOn) {
        gEyesOn = false;
        GiveBackEyes(why);
    }
    gEyesLogged.clear();
    gDrawnEyes.reset();
    ReleaseLooks(why);
    ClearVoices();
    gTrail.clear();
    gTearingDown = true;  // the walks end with the conversation: no gesture mode put back (EndWalk)
    EndWalks(why);
    gTearingDown = false;
    ReleaseSquad(why);
    bool broughtToView = false;               // below: Shepard put where the player's view is
    bool const viewAway = gC.detached;        // the view had walked off from him
    ik::Vec3 const viewFeet = gC.detachedAt;  // the feet under the held view then
    if (gC.detached && gC.playerPawn != nullptr && ue3::runtime::IsAlive(gC.playerPawn)) {
        // The view never reached him and the game now takes its camera back to his pawn: rather than the player's view
        // jumping to the mark, Shepard comes to where the player is (the conversation is over: an ordinary move of his).
        bool const put = PutAt(gC.playerPawn, gC.detachedAt);
        broughtToView = put;
        log::Info("convo: the conversation ended with the player's view {:.2f} m from Shepard: {}", [&] {
                auto const at = player::Location(gC.playerPawn);
                return at ? Dist(V(*at), gC.detachedAt) / kUnitsPerMeter : 0.0;
            }(), put ? "he is brought to where the player stands, the view stays" : "he could not be moved there: the view goes to him");
        gC.detached = false;
    }
    if (gC.hidPawn) {
        HidePawn(gC.playerPawn, false);
    }
    // The player's place on foot is where the held view leaves it: a matinee the script starts at once (Benezia's intro, a
    // cinematic mode straight after her conversation, 2026-11-11) opens its moment from there. The record on foot was half a
    // minute old, so no moment began and the walk played on the 3D screen.
    if (gC.world && gInWorld && gC.playerPawn != nullptr && ue3::runtime::IsAlive(gC.playerPawn)) {
        if (auto const at = player::Location(gC.playerPawn)) {
            // The feet that go with the held view: where this conversation kept Shepard (or where the player stands, if the
            // view had walked off and he was just brought there). At a handover the next stage may already have put him on its
            // mark this tick; paired with that place, the next scene measured no move at all and left the view where it was
            // with Shepard elsewhere (the Codex review, 2026-11-11).
            ue3::Vector feet = *at;
            if (viewAway && !broughtToView) {
                // He could not be brought to the view: the view's own feet go with it, so the next scene measures how far he
                // is (the second Codex review, 2026-11-11: paired with his place, the handover fault came back).
                feet = EnginePoint(viewFeet);
            } else if (!broughtToView) {
                auto const kept = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& st) { return st.actor == gC.playerPawn; });
                if (kept != gStay.end() && Dist(kept->place, V(*at)) > kJumpUnits) {
                    feet = EnginePoint(kept->place);
                    log::Info("convo: Shepard was moved {:.2f} m as the conversation ended (a next stage's mark): the view's place on foot "
                              "keeps the feet this conversation had him at", Dist(kept->place, V(*at)) / kUnitsPerMeter);
                }
            }
            gFoot.location = EnginePoint(gC.hold);
            gFoot.rotation = gC.holdRotation;
            gFoot.fov = gC.holdFov;
            gFoot.pawn = feet;
            gFoot.have = true;
            gFoot.ms = GetTickCount64();
        }
        // The view goes on from the held facing (cw::FacingOnFoot; lane FPC5): on foot the game's camera takes the controller's
        // yaw, which a cut's facing toward the owner and the right stick's turns left behind, so the first frame on foot turned
        // the view in one frame. The controller and the pawn are turned to the held yaw as the hold lets go.
        ue3::Object* const controller = player::Controller();
        auto const controllerRot = controller != nullptr ? player::Rotation(controller) : std::nullopt;
        auto const pawnRot = ue3::runtime::IsAlive(gC.playerPawn) ? player::Rotation(gC.playerPawn) : std::nullopt;
        double const held = YawDeg(gC.holdRotation);
        log::Info("convo: conversation {} ends: the held facing {:.1f} deg, the controller's {}, the pawn's {}{}", gC.number,
            std::remainder(held, 360.0), controllerRot ? std::format("{:.1f}", std::remainder(YawDeg(*controllerRot), 360.0)) : std::string("?"),
            pawnRot ? std::format("{:.1f}", std::remainder(YawDeg(*pawnRot), 360.0)) : std::string("?"),
            gEndFacingOff ? " (left as the game has them: endfacing off)" : "");
        if (!gEndFacingOff && gSetRotation.Get() != nullptr) {
            for (auto const& [actor, rot] : {std::pair{controller, controllerRot}, std::pair{gC.playerPawn, pawnRot}}) {
                auto const turn = rot ? cw::FacingOnFoot(held, YawDeg(*rot)) : std::nullopt;
                if (actor == nullptr || !turn || !ue3::runtime::IsAlive(actor)) continue;
                ue3::Rotator turned = *rot;
                turned.yaw = ToUnits(*turn);
                ue3::Params p(ue3::runtime::Get(), gSetRotation.Get());
                if (p.Valid() && p.Set("NewRotation", turned)) ue3::runtime::Call(actor, gSetRotation.Get(), p);
            }
        }
    }
    std::string moves;
    for (Tracked const& t : gC.actors) {
        auto const at = ue3::runtime::IsAlive(t.actor) ? player::Location(t.actor) : std::nullopt;
        auto const rot = ue3::runtime::IsAlive(t.actor) ? player::Rotation(t.actor) : std::nullopt;
        moves += std::format("{}{}: moved at most {:.2f} m, turned at most {:.0f} deg{}{}", moves.empty() ? "" : "; ", t.name,
            t.maxMove / kUnitsPerMeter, t.maxTurn,
            at ? std::format(", ends {:.2f} m from its start", Dist(V(*at), t.start) / kUnitsPerMeter) : std::string(),
            t.headStart ? std::format(", head bone moved at most {:.2f} m", t.headMax / kUnitsPerMeter) : std::string());
        (void)rot;
    }
    std::string kinds;
    for (auto const& [k, n] : gC.shotKinds) {
        kinds += std::format("{}{} {}", kinds.empty() ? "" : ", ", n, k);
    }
    log::Info("convo: conversation {} ended ({}) after {:.1f} s: {} shots ({}), {} not seeable from Shepard's eyes; the wheel opened {} times; {}",
        gC.number, why, Seconds(), gC.shots, kinds.empty() ? "none" : kinds, gC.shotsHidden, gC.wheelOpenings, moves);
    if (gC.world) {
        log::Info("convo: in the world: Shepard's head bone was at most {:.2f} m from the player's held eyes; {} jumps onto marks undone "
                  "(people kept in place, {} of them seen in a drawn frame), {} long moves let through", gC.eyeToViewMax / kUnitsPerMeter, gC.kept,
            gDrawnJumps, gC.letGo);
        if (gC.sourceKept > 0) {
            log::Info("convo: {} placements onto marks withheld at their source (the farthest mark {:.2f} m away)", gC.sourceKept,
                gC.sourceFarUnits / kUnitsPerMeter);
        }
        if (gC.moveSteps > 0 || gC.moveRefused > 0 || gC.leashHits > 0 || gC.clearHits > 0 || gC.triggerHits > 0) {
            log::Info("convo: the player walked {:.2f} m in {} steps; the leash held {} steps back, people in the way {}, a trigger's edge {}{}, "
                      "{} refused (no floor, a ledge, a wall, SetLocation)",
                gC.movedUnits / kUnitsPerMeter, gC.moveSteps, gC.leashHits, gC.clearHits, gC.triggerHits,
                gC.triggerName.empty() ? std::string() : " (" + gC.triggerName + ")", gC.moveRefused);
        }
    }
    if (gC.moving && ue3::runtime::IsAlive(gC.playerPawn)) {
        WalkVelocity(gC.playerPawn, {});
    }
    // Continuity and the walking rule (lane ME1CONT): the scene's account, the pose stage cleared.
    ContinuityEnd();
    if (gC.world) {
        log::Info("convo: {}", WalkSummary());
    }
    // One line for the survey (tools/conversation-survey.ps1) and the sweep's judge: everything above as numbers.
    std::string entryPath;
    for (int const e : gC.entryPath) {
        entryPath += std::format("{}{}", entryPath.empty() ? "" : ", ", e);
    }
    double maxMove = 0.0;
    for (Tracked const& t : gC.actors) {
        maxMove = std::max(maxMove, t.maxMove);
    }
    // How long the body findings lasted (a rule's own line comes once, at its first second: the hearing's said 1.1 s of what
    // were 225 of 227, 2026-11-13).
    if (gC.world && (gC.audit.gapOverS >= 2.0 || gC.audit.thirdPersonS >= 2.0 || gC.audit.handsOffS >= 2.0)) {
        log::Info("convo: audit totals: Shepard's head bone 0.3 m or more from the player's eyes for {:.1f} of {:.1f} s sampled (at most "
                  "{:.2f} m); the body placed by his head, not in the player's view, for {:.1f} s; the drawn hands 0.3 m or more "
                  "from the controllers for {:.1f} s (at most {:.2f} m)",
            gC.audit.gapOverS, gC.audit.sampledS, gC.audit.gapMaxM, gC.audit.thirdPersonS, gC.audit.handsOffS, gC.audit.handsOffMaxM);
    }
    if (gC.world && (gC.audit.bodyUndrawnS >= 1.0 || gC.audit.personUndrawnS >= 1.0 || gC.audit.nearOverS >= 0.5)) {
        log::Info("convo: audit totals: the body in view but not drawn for {:.1f} of {:.1f} s checked; someone in sight not drawn for "
                  "{:.1f} of {:.1f} s ({}); a near plane over 15 units for {:.1f} s (at most {:.0f})",
            gC.audit.bodyUndrawnS, gC.audit.bodyCheckedS, gC.audit.personUndrawnS, gC.audit.sightCheckedS,
            gC.audit.personUndrawn.empty() ? std::string("-") : gC.audit.personUndrawn, gC.audit.nearOverS, gC.audit.nearMax);
    }
    log::Info("convo: summary {{\"name\": \"{}\", \"why\": \"{}\", \"seconds\": {:.1f}, \"stage\": {}, \"actors\": {}, \"lines\": {}, "
              "\"speakers\": {}, \"wheel\": {}, \"shots\": {}, \"onShepard\": {}, \"onNpc\": {}, \"shoulder\": {}, \"cutaway\": {}, "
              "\"notSeeable\": {}, \"world\": {}, \"kept\": {}, \"drawn\": {}, \"letGo\": {}, \"reanchors\": {}, \"maxMoveM\": {:.2f}, "
              "\"eyeToViewM\": {:.2f}, \"farShots\": {}, \"cameraFarM\": {:.1f}, \"walks\": {}, \"openingMoves\": {}, \"arranged\": {}, "
              "\"playerWalkedM\": {:.2f}, \"leashHits\": {}, \"clearHits\": {}, \"moveRefused\": {}, \"triggerHits\": {}, "
              "\"sourceKept\": {}, \"noPlace\": \"{}\", \"autoScreened\": {}, \"opening\": \"{}\", \"markM\": {:.2f}, \"cuts\": {}, "
              "\"trackWalks\": {}, \"trackHeld\": {}, \"yielded\": {}, \"guidedM\": {:.2f}, \"walkInWay\": \"{}\", \"arrived\": {}, "
              "\"bodyTurns\": {}, \"gameTurns\": {}, \"turnsSlid\": {}, \"facingsHeld\": {}, \"wheelSticks\": {}, \"lookWide\": {}, "
              "\"lookMaxDeg\": {:.0f}, \"headShortDeg\": {:.0f}, \"facingsEased\": {}, \"looksSet\": {}, \"glances\": {}, \"heardOnly\": {}, "
              "\"looksGame\": {}, \"turnsHome\": {}, \"reaches\": {}, \"looksRefused\": {}, \"voicesPlaced\": {}, \"voicesFar\": {}, "
              "\"staged\": {}, \"circleJoined\": {}, \"circleWalked\": {}, \"circleOut\": {}, \"circleRegathers\": {}, "
              "\"circleEarly\": {}, \"circleStill\": {}, \"circleUnlined\": {}, \"squadWalked\": {}, \"squadPutBack\": {}, \"squadPlaced\": {}, "
              "\"squadHeld\": {}, \"eyesSwapped\": {}, \"eyesRefused\": {}, \"facingsToEyes\": {}, \"relocated\": {}, \"turnedDeg\": {:.0f}, "
              "\"audit\": {}, "
              "\"entries\": [{}]}}",
        gC.name, why, Seconds(), gC.stage ? "true" : "false", gC.actors.size(), gC.lines, gC.speakers.size(), gC.wheelOpenings, gC.shots,
        gC.shotKinds.count("on Shepard") != 0 ? gC.shotKinds.at("on Shepard") : 0, gC.shotKinds.count("on an NPC") != 0 ? gC.shotKinds.at("on an NPC") : 0,
        gC.shotKinds.count("over Shepard's shoulder") != 0 ? gC.shotKinds.at("over Shepard's shoulder") : 0,
        gC.shotKinds.count("cutaway") != 0 ? gC.shotKinds.at("cutaway") : 0, gC.shotsHidden, gC.world ? "true" : "false", gC.kept, gDrawnJumps,
        gC.letGo, gC.reanchors, maxMove / kUnitsPerMeter, gC.eyeToViewMax / kUnitsPerMeter, gC.shotsFar, gC.cameraFarM, gC.walks, gC.openingMoves, gC.arranged,
        gC.movedUnits / kUnitsPerMeter, gC.leashHits, gC.clearHits, gC.moveRefused, gC.triggerHits, gC.sourceKept, gC.absentWhy,
        gC.autoScreened ? "true" : "false", gC.world ? cw::Name(gC.opening) : "-", gC.markM, gC.cut, gC.trackWalks, gC.trackHeld, gC.yielded, gC.guidedUnits / kUnitsPerMeter, gC.walkInWay, gC.arrived ? "true" : "false",
        gC.bodyTurns, gC.gameTurns, gC.turnsSlid, gC.facingsHeld, gC.wheelSticks, gC.reachSamples, gC.reachMaxBody, gC.reachWorstHead, gC.facingsEased, gC.looksSet, gC.glances, gC.heardOnly, gC.looksGame, gC.turnsHome, gC.reaches, gC.looksRefused, gC.voicesPlaced, gC.voicesFar,
        gC.staged ? "true" : "false", gC.circleJoined, gC.circleWalked, gC.circleOut, gC.circleRegathers,
        gC.circleEarly, gC.circleStill, gC.circleUnlined, gC.squadWalked, gC.squadPutBack, gC.squadPlaced, gC.squadHeld, gC.eyesSwapped, gC.eyesRefused, gC.facingsToEyes, gC.relocated, gC.turnedDeg,
        gC.world ? AuditJson() : std::string("null"),
        entryPath);
    gCutBase += gC.cut;
    gC = {};
}

void Sample(ue3::Object* conv, ue3::Object* controller, ue3::Object* pawn, ik::Vec3 eyes) {
    // Who speaks, the line, who looks at whom.
    ue3::Object* const speaker = gSpeaker.Read<ue3::Object*>(conv).value_or(nullptr);
    if (speaker != gC.speaker) {
        gC.speaker = speaker;
        ++gC.speakerSerial;
        Track(speaker);
        ue3::Object* const listener = gListener.Read<ue3::Object*>(conv).value_or(nullptr);
        Track(listener);
        std::string facing;
        if (auto const head = HeadOf(speaker); head && speaker != pawn) {
            ik::Vec3 const toEyes = eyes - head->at;
            facing = std::format("; its head bone's axes are {:.0f}/{:.0f}/{:.0f} deg off its line to Shepard's eyes",
                AngleDeg(head->axis[0], toEyes), AngleDeg(head->axis[1], toEyes), AngleDeg(head->axis[2], toEyes));
            if (auto const rot = player::Rotation(speaker)) {
                facing += std::format(", its body {:.0f} deg", std::abs(YawDiffDeg(YawDeg(*rot), std::atan2(toEyes.y, toEyes.x) * kRadToDeg)));
            }
        }
        log::Info("convo: at {:.1f} s {} speaks to {}{}", Seconds(), ShortName(speaker), ShortName(listener), facing);
    }
    std::string const subtitle = Utf8(gSubtitle.In<ue3::FString>(conv));
    if (subtitle != gC.subtitle) {
        gC.subtitle = subtitle;
        if (std::size_t const colon = subtitle.find(": "); speaker != nullptr && colon != std::string::npos && colon > 0 && colon < 48) {
            gC.names[speaker] = subtitle.substr(0, colon);
        }
        if (!subtitle.empty()) {
            ++gC.lines;
            ++gC.speakers[ShortName(speaker)];
            log::Info("convo: at {:.1f} s the line: \"{}\"", Seconds(), subtitle);
        }
    }
    std::string looks;
    if (auto const list = gLookAtList.ElementsOf(conv, 64)) {
        for (std::int32_t i = 0; i < list->count; ++i) {
            looks += std::format("{}{} -> {}", looks.empty() ? "" : ", ", ShortName(gLookActor.Read<ue3::Object*>(list->At(i)).value_or(nullptr)),
                ShortName(gLookTarget.Read<ue3::Object*>(list->At(i)).value_or(nullptr)));
        }
    }
    if (looks != gC.lookAts) {
        gC.lookAts = looks;
        log::Info("convo: at {:.1f} s who looks at whom: {}", Seconds(), looks.empty() ? "nobody listed" : looks);
    }
    int const entry = gCurrentEntry.Read<int>(conv).value_or(-1);
    if (entry != gC.entry) {
        gC.entry = entry;
        if (entry >= 0 && gC.entryPath.size() < 400) {
            gC.entryPath.push_back(entry);
        }
    }
    // The wheel.
    ue3::Object* const handler = WheelHandler(controller);
    bool const wheel = handler != nullptr && gDisplayingWheel.ReadBool(handler).value_or(false);
    if (wheel != gC.wheel) {
        gC.wheel = wheel;
        if (wheel) {
            ++gC.wheelOpenings;
        }
        log::Info("convo: at {:.1f} s the dialogue wheel {}", Seconds(), wheel ? "is up" : "is gone");
    }
    // The actors' moves and turns.
    for (Tracked& t : gC.actors) {
        if (!ue3::runtime::IsAlive(t.actor)) {
            continue;
        }
        auto const at = player::Location(t.actor);
        auto const rot = player::Rotation(t.actor);
        if (!at || !rot) {
            continue;
        }
        ik::Vec3 const p = V(*at);
        double const yaw = YawDeg(*rot);
        t.maxMove = std::max(t.maxMove, Dist(p, t.start));
        t.maxTurn = std::max(t.maxTurn, std::abs(YawDiffDeg(yaw, t.startYaw)));
        if (t.headStart) {
            if (auto const head = HeadOf(t.actor)) {
                t.headMax = std::max(t.headMax, Dist(head->at, *t.headStart));
            }
        }
        double const moved = Dist(p, t.logged);
        double const turned = std::abs(YawDiffDeg(yaw, t.loggedYaw));
        if (moved > 5.0 || turned > 5.0) {
            log::Info("convo: at {:.1f} s {} {} to {} facing {:.0f} deg ({:.2f} m and {:.0f} deg from its start)", Seconds(), t.name,
                moved > 30.0 ? "JUMPED" : "moved", F(p), yaw, Dist(p, t.start) / kUnitsPerMeter, YawDiffDeg(yaw, t.startYaw));
            t.logged = p;
            t.loggedYaw = yaw;
        }
    }
    // A cut: the director's camera jumped.
    if (GetTickCount64() - gPov.ms < 500) {
        bool const cut = !gC.haveShot || Dist(V(gPov.lastLocation), V(gC.shotLocation)) > 30.0 ||
                         AngleDeg(Forward(gPov.lastRotation), Forward(gC.shotRotation)) > 12.0;
        if (cut) {
            ++gC.shots;
            gC.haveShot = true;
            LogShot(pawn, eyes);
        }
        gC.shotLocation = gPov.lastLocation;
        gC.shotRotation = gPov.lastRotation;
    }
}

void SetStatus(std::string json) {
    std::lock_guard lock(gStatusMutex);
    gStatusJson = std::move(json);
}

// The depth of field: the conversation camera's is focused for the director's shot (the door behind Chakwas blurred, then the
// whole room when the focus moved on, 2026-11-06), whatever its behaviour's m_bDOFSettingDisabled says (tried: no effect). The
// engine's own switch through the local player's console while the world view lasts (`scale set`, a boolean through its opposite
// first, research/35), and back to what the game's BIOEngine.ini said before (read first: the game writes the live value there
// during play, 2026-11-06, so a read afterwards finds our False).
bool gDofOff = false;
bool gDofWas = true;  // BIOEngine.ini's value read before we switched it (the game writes its live value there during play)

bool DofInIni() {
    // <exe dir>\..\..\BioGame\Config\BIOEngine.ini's [SystemSettings] (it wins over GamerSettings.ini, research/35).
    std::filesystem::path const ini = engine::AsiDir().parent_path().parent_path().parent_path() / L"BioGame" /
        L"Config" / L"BIOEngine.ini";
    ini::Loaded const loaded = ini::Read(ini);
    auto const v = ini::Get(loaded.file, "SystemSettings", "DepthOfField");
    return !v || ini::Lower(ini::Trim(*v)) != "false";
}

void DofOff() {
    if (gDofOff) {
        return;
    }
    gDofOff = true;
    gDofWas = DofInIni();
    std::string ignored;
    bool const ok = console_request::RunCommand("scale set DepthOfField True", &ignored) &&
                    console_request::RunCommand("scale set DepthOfField False", &ignored);
    log::Info("convo: depth of field off for the world view{}", ok ? "" : " (the console wasn't there: it stays as it is)");
}

void DofBack() {
    if (!gDofOff) {
        return;
    }
    if (gDofWas) {
        // Kept owed until both commands ran: StopWorld comes every tick outside a conversation, so a restore that
        // found no console (no local controller in a transition) is tried again, instead of DOF staying off for good
        // (the game writes the live value back into BIOEngine.ini; Codex review 2026-11-06, gameA#7).
        std::string ignored;
        bool const ok = console_request::RunCommand("scale set DepthOfField False", &ignored) &&
                        console_request::RunCommand("scale set DepthOfField True", &ignored);
        if (!ok) {
            return;
        }
        log::Info("convo: depth of field on again (BIOEngine.ini's [SystemSettings])");
    }
    gDofOff = false;
}

void StopWorld(Link const& link, char const* why) {
    EndWalks(why);
    gStayMs = 0;
    gCameraHold.on = false;
    gNearHold = false;
    DofBack();
    if (gPublished && link.publish != nullptr) {
        link.publish(nullptr);
    }
    if (gHeld) {
        view_anchor::Hold(std::nullopt);
        gHeld = false;
    }
    if (gInWorld) {
        log::Info("convo: the world view ends ({})", why);
    }
    gPublished = false;
    gInWorld = false;
    gInWorldForStay = false;
}

// ---- A moment in the world (research/69 "Authored scenes: a treatment per kind of track") --------------------------------------
// A level-script matinee that walks Shepard (the walk to the council with Anderson) runs in the cinematic game mode, with
// the director's camera. With worldMoments = walk the mod holds the view where the player stood on foot, as in a
// conversation; the track's move of his pawn is withheld (engine/ConversationHooks, asked through game/AuthoredMoment) and
// the stick walks him. What the script then does to his pawn (its teleport, the matinee putting him back at its end) is
// judged by the opening's rule: in the same space he is put back where his own walk has him, nothing is cut; to another
// composition the view goes with him under a dip. The on-foot record is kept fresh, so the conversation that follows
// opens from where he stands.
struct MomentView {
    bool on = false;
    std::uint64_t startMs = 0;
    std::uint64_t cinematicMs = 0;  // the last tick in the cinematic mode
    ik::Vec3 pawnAt{};              // where the player's own walk has Shepard
    std::optional<ik::Vec3> wanted; // where the script wants him (its teleport's destination in the same space): he walks there
    int dips = 0;                    // dips from black in place of the script's black screens
    bool provisional = false;        // begun at the cinematic switch (MomentMayStart): no track has moved Shepard yet
    bool waitLogged = false;         // the provisional wait went past a quarter of a second (logged once)
    std::uint64_t actedOnMs = 0;     // the last look for a playing matinee where someone acts on him (each second while held)
    bool onFoot = false;             // begun in game mode 0 under a matinee's own camera (gDirected), not the cinematic mode
    bool viewWalk = false;           // the script moved Shepard within the same space: he stays there, the view walks to him
    std::optional<ik::Vec3> trackAt; // where the withheld track has him
    bool trackEnded = false;
    std::uint64_t wantedMs = 0;     // ... since when
    int arrivals = 0;               // times he got there (walked, or carried after the wait)
    double carriedUnits = 0.0;
    double lastStepUnits = 0.0;      // the script's step of Shepard the tick before (0: none): a ride's (cw::IsRideStep)
    double rideUnits = 0.0;          // how far a ride carried the view
    bool rideLogged = false;
    int putBack = 0;                // the script's moves of him undone (the same space)
    int cuts = 0;                   // ... accepted under a dip (another composition)
    std::uint32_t number = 0;
    std::string matinee;             // its matinee once named (authored_moment forgets it when the track ends)
    std::string trackPath;           // its move track's whole path once named (cw::IsCuratedWalk)
    int blackFollowed = 0;           // the script's moves of him under the game's fade to black the view went with (worldBlackMoves)
    // The game's own camera (the director's) against Shepard and the player (research/69 item 46): the farthest it filmed from
    // both, and how long it has stood farther than worldRemoteShotM from both (a shot of somewhere else: the comm room's
    // transmission, its footage filmed elsewhere while the scene's people are parked at the level's origin).
    double cameraFarM = 0.0;
    double remoteS = 0.0;
    int remoteShots = 0;
    bool parked = false;             // Shepard parked at the level's origin by the cutscene (not followed)
    // His authored body standing apart from the player (research/76's rule, research/85 section 2): an imported cutscene draws his
    // mesh where its animation puts it (the comm room's transmission: 3-4 m in front of the player, played by the cutscene),
    // farther than the body follower may slide it; hidden while it stands apart, shown again when the moment ends.
    bool awayHidden = false;
    double awayS = 0.0;              // how long it has stood apart (hidden after 0.2 s), or back (shown after 0.5 s)
    int awayHides = 0;
    // Where the player stood before the view went with a jump of his to another composition (the decline puts it back).
    std::optional<ik::Vec3> beforeJumpHold;
    ue3::Rotator beforeJumpRotation{};
    ik::Vec3 beforeJumpFeet{};
    std::uint64_t beforeJumpMs = 0;
};
MomentView gMoment;

// A curated walk (cw::IsCuratedWalk): the moment's matinee, once its track has been named.
bool MomentCurated() {
    if (gMoment.trackPath.empty()) {
        gMoment.trackPath = authored_moment::PlayerTrackPath();
    }
    return cw::IsCuratedWalk(gMoment.trackPath, gSettings.curated);
}

// ---- Walking along (research/69 "Walking along", 2026-11-12; the owner: "ideally we would know that Shepard should be walking
// alongside some of the other characters. If we fall too behind the conversation should likely pause") ---------------------------
// A scripted walk moves Shepard's hidden pawn while the view stays the player's. When someone the matinee also moves walks within
// 5 m of where it has him (Anderson up the Council's stairs, the squad), and the player's eyes fall worldWalkAlongPauseM behind,
// the matinee pauses (its own bPaused: its tracks, camera and events wait) at the end of the line if one is playing (a sound
// track's audio playing, or someone's FaceFX), and goes on once the player is back within worldWalkAlongResumeM.
ue3::ClassRef gSeqInterpClass{"Engine.SeqAct_Interp"};
ue3::FieldRef gInterpPaused{"Engine.SeqAct_Interp", "bPaused"};
ue3::FieldRef gInterpIsPlaying{"Engine.SeqAct_Interp", "bIsPlaying"};
ue3::FieldRef gInterpGroupInst{"Engine.SeqAct_Interp", "GroupInst"};
ue3::FieldRef gGroupInstActor{"Engine.InterpGroupInst", "GroupActor"};
ue3::FieldRef gGroupInstTracks{"Engine.InterpGroupInst", "TrackInst"};
ue3::ClassRef gTrackInstMoveClass{"Engine.InterpTrackInstMove"};
ue3::ClassRef gTrackInstSoundClass{"Engine.InterpTrackInstSound"};
ue3::FieldRef gSoundTrackAudio{"Engine.InterpTrackInstSound", "PlayAudioComp"};
ue3::FunctionRef gAudioIsPlaying{"Engine.AudioComponent.BioIsPlaying"};
ue3::FunctionRef gFaceFxPlaying{"Engine.SkeletalMeshComponent.IsPlayingFaceFXAnim"};

struct WalkAlong {
    ue3::Object* matinee = nullptr;  // the SeqAct_Interp walking Shepard (the moment's first)
    bool pausedByUs = false;
    cw::WalkAlongState state;
    int companions = 0;              // last tick
    bool line = false;
    double gapUnits = 0.0;
    std::vector<std::string> beside; // who walked beside him (logged once)
};
WalkAlong gWalkAlong;
bool gFollowShepard = false;          // `mevr convo follow on`: in a moment the simulated stick follows Shepard's pawn (tests)
std::uint64_t gFollowMs = 0;

bool CallBool(ue3::Object* object, ue3::FunctionRef& fn) {
    ue3::Function* const f = fn.Get();
    if (f == nullptr || object == nullptr || !ue3::runtime::IsAlive(object)) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), f);
    if (!p.Valid()) {
        return false;
    }
    ue3::runtime::Call(object, f, p);
    return p.Return<bool>().value_or(false);
}

void PauseWalk(bool paused, std::string const& why) {
    ue3::Object* const seq = gWalkAlong.matinee;
    if (seq == nullptr || !ue3::runtime::IsAlive(seq)) {
        gWalkAlong.pausedByUs = false;
        return;
    }
    if (gInterpPaused.WriteBool(seq, paused)) {
        gWalkAlong.pausedByUs = paused;
        log::Info("moment: walk along: {} ({})", paused ? "the walk pauses" : "the walk goes on", why);
    } else {
        log::Warn("moment: walk along: could not {} the matinee (bPaused not written)", paused ? "pause" : "resume");
    }
}

// The moment ends, the setting goes off, the mod unloads: a walk we paused goes on.
void ReleaseWalkAlong(char const* why) {
    if (gWalkAlong.pausedByUs) {
        PauseWalk(false, why);
    }
    if (gWalkAlong.state.pauses != 0) {
        log::Info("moment: walk along: {} pause{} of {:.1f} s in all{}", gWalkAlong.state.pauses, gWalkAlong.state.pauses == 1 ? "" : "s",
            gWalkAlong.state.pausedTotalS, gWalkAlong.state.gaveUp ? "; one ran out (worldWalkAlongMaxS): no more this walk" : "");
    }
    gWalkAlong = {};
}

// Each tick of a moment's view.
void StepWalkAlongTick(double dt) {
    // Shepard parked at the level's origin (an imported cutscene: its people stand there too, their meshes where the animation
    // puts them) is no walk to wait for: the comm room's transmission sat paused 120 s, "the player 115 m behind Shepard", with
    // Anderson and Nihlus parked beside him (lane CUT1, 2026-11-22; research/85 section 2).
    if (!gSettings.walkAlong || !gMoment.on || gMoment.provisional || gMoment.parked) {
        if (gWalkAlong.pausedByUs) {
            ReleaseWalkAlong(!gSettings.walkAlong ? "worldWalkAlong is off" : gMoment.parked ? "Shepard is parked at the level's origin" : "no moment");
        }
        return;
    }
    if (gWalkAlong.matinee == nullptr) {
        auto* const inst = static_cast<ue3::Object*>(authored_moment::PlayerTrackInstance());
        ue3::Class* const cls = gSeqInterpClass.Get();
        if (inst == nullptr || cls == nullptr || !ue3::runtime::IsAlive(inst)) {
            return;
        }
        gWalkAlong.matinee = ue3::runtime::Get().OuterOfA(inst, cls);
        if (gWalkAlong.matinee == nullptr) {
            return;
        }
    }
    ue3::Object* const seq = gWalkAlong.matinee;
    if (!ue3::runtime::IsAlive(seq)) {
        gWalkAlong.matinee = nullptr;
        gWalkAlong.pausedByUs = false;
        return;
    }
    ue3::Object* const shep = ShepardPawn();
    int companions = 0;
    bool line = false;
    std::vector<std::string> beside;
    if (auto const groups = gInterpGroupInst.ElementsOf(seq, 64); groups && groups->stride == static_cast<std::int32_t>(sizeof(void*))) {
        for (std::int32_t i = 0; i < groups->count; ++i) {
            ue3::Object* const group = *static_cast<ue3::Object**>(groups->At(i));
            if (group == nullptr || !ue3::runtime::IsAlive(group)) {
                continue;
            }
            bool moves = false;
            if (auto const tracks = gGroupInstTracks.ElementsOf(group, 64); tracks && tracks->stride == static_cast<std::int32_t>(sizeof(void*))) {
                for (std::int32_t k = 0; k < tracks->count; ++k) {
                    ue3::Object* const track = *static_cast<ue3::Object**>(tracks->At(k));
                    if (track == nullptr || !ue3::runtime::IsAlive(track)) {
                        continue;
                    }
                    if (ue3::IsA(track, gTrackInstMoveClass)) {
                        moves = true;
                    } else if (!line && ue3::IsA(track, gTrackInstSoundClass)) {
                        ue3::Object* const audio = gSoundTrackAudio.Read<ue3::Object*>(track).value_or(nullptr);
                        line = audio != nullptr && CallBool(audio, gAudioIsPlaying);
                    }
                }
            }
            ue3::Object* const actor = gGroupInstActor.Read<ue3::Object*>(group).value_or(nullptr);
            if (actor == nullptr || IsShepardPawn(actor) || actor == shep || !ue3::runtime::IsAlive(actor) || !player::IsBioPawn(actor)) {
                continue;
            }
            if (!line) {
                line = CallBool(player::Mesh(actor), gFaceFxPlaying);
            }
            auto const at = player::Location(actor);
            if (moves && at && std::hypot(at->x - gMoment.pawnAt.x, at->y - gMoment.pawnAt.y) <= 500.0) {
                ++companions;
                beside.push_back(ShortName(actor));
            }
        }
    }
    if (!gInterpIsPlaying.ReadBool(seq).value_or(false) && !gWalkAlong.pausedByUs) {
        companions = 0;  // the matinee is over
    }
    if (companions != 0 && gWalkAlong.beside.empty()) {
        gWalkAlong.beside = beside;
        std::string names;
        for (std::string const& n : beside) {
            names += (names.empty() ? "" : ", ") + n;
        }
        log::Info("moment: walk along: {} walk{} beside Shepard: the walk waits for a player {:.1f} m behind", names, companions == 1 ? "s" : "",
            gSettings.walkAlongSettings.pauseUnits / kUnitsPerMeter);
    }
    ik::Vec3 const eyes = PlayerEyes();
    double const gap = std::hypot(eyes.x - gMoment.pawnAt.x, eyes.y - gMoment.pawnAt.y);
    gWalkAlong.companions = companions;
    gWalkAlong.line = line;
    gWalkAlong.gapUnits = gap;
    switch (cw::StepWalkAlong(gWalkAlong.state, gap, companions, line, std::clamp(dt, 0.0, 0.25), gSettings.walkAlongSettings)) {
    case cw::WalkAlongStep::Pause:
        PauseWalk(true, std::format("the player is {:.1f} m behind Shepard, {} beside him", gap / kUnitsPerMeter, companions));
        break;
    case cw::WalkAlongStep::Resume:
        PauseWalk(false, gWalkAlong.state.gaveUp ? std::format("{:.0f} s paused: worldWalkAlongMaxS", gWalkAlong.state.pausedS)
                         : companions == 0 ? std::string("nobody walks beside Shepard any more")
                                           : std::format("the player caught up, {:.1f} m from Shepard", gap / kUnitsPerMeter));
        break;
    case cw::WalkAlongStep::WaitLine:
        log::Info("moment: walk along: the player is {:.1f} m behind; a line is playing: the walk pauses at its end", gap / kUnitsPerMeter);
        break;
    case cw::WalkAlongStep::Nothing:
        break;
    }
}
std::uint32_t gMoments = 0;

bool MomentHeld() {
    return gMoment.on;
}

bool FootFresh(std::uint64_t now) {
    return gFoot.have && now >= gFoot.ms && now - gFoot.ms < 3000;
}

// ---- A scene shown as the walk to it begins (research/69 item 36, "The council during the walk") ------------------------------
// The script shows the hearing's level and its people only under the walk's black screen; in first person the player walks up to
// an empty chamber. While a moment in cw::ShownEarlyFor's table is held, its level is shown (LevelStreaming.bShouldBeVisible, as
// the chamber's streaming volume would, without the volume's events: the hearing still begins at the volume's touch, measured) and
// the listed people unhidden (Actor.SetHidden). The hearing's script shows them itself; if the walk ends without a conversation,
// what this did is put back.
struct Early {
    bool checked = false;                 // the moment's track was looked up in the table
    cw::ShownEarly const* entry = nullptr;
    ue3::Object* level = nullptr;         // the LevelStreaming whose bShouldBeVisible we wrote (null: none)
    bool peopleDone = false;
    std::vector<ue3::Object*> people;     // pawns we unhid
    std::uint64_t startMs = 0;
} gEarly;

ue3::Object* StreamingLevelNamed(std::string_view package) {
    ue3::Object* const controller = player::Controller();
    ue3::Object* const info = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    auto const levels = info != nullptr ? gWorldStreamingLevels.ElementsOf(info, 1024) : std::nullopt;
    if (!levels) {
        return nullptr;
    }
    for (std::int32_t i = 0; i < levels->count; ++i) {
        ue3::Object* const level = *static_cast<ue3::Object* const*>(levels->At(i));
        auto const name = level != nullptr ? gStreamingPackage.Read<ue3::Name>(level) : std::nullopt;
        if (name && ini::Lower(ue3::runtime::NameText(*name)) == ini::Lower(std::string(package))) {
            return level;
        }
    }
    return nullptr;
}

bool SetActorHidden(ue3::Object* actor, bool hide) {
    if (actor == nullptr || !ue3::runtime::IsAlive(actor) || gSetHidden.Get() == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), gSetHidden.Get());
    return p.Valid() && p.SetBool("bNewHidden", hide) && ue3::runtime::Call(actor, gSetHidden.Get(), p);
}

void StepShownEarly() {
    if (!gSettings.showEarly || gShowEarlyOff || (gEarly.checked && gEarly.entry == nullptr) || gEarly.peopleDone) {
        return;
    }
    if (!gEarly.checked) {
        std::string const path = authored_moment::PlayerTrackPath();
        if (path.empty()) {
            return;  // (the track is named a tick or two into the moment)
        }
        gEarly.checked = true;
        gEarly.entry = cw::ShownEarlyFor(path);
        gEarly.startMs = GetTickCount64();
        if (gEarly.entry == nullptr) {
            return;
        }
    }
    cw::ShownEarly const& e = *gEarly.entry;
    ue3::Object* const level = StreamingLevelNamed(e.level);
    if (level == nullptr || gStreamingLoaded.Read<ue3::Object*>(level).value_or(nullptr) == nullptr) {
        if (GetTickCount64() - gEarly.startMs > 15000) {
            gEarly.peopleDone = true;
            log::Info("moment: {} is not loaded 15 s into the walk: the scene is left to the script", e.level);
        }
        return;  // not loaded yet: the script's streaming state loads it as the walk begins
    }
    if (!gStreamingShouldShow.ReadBool(level).value_or(true)) {
        if (gStreamingShouldShow.WriteBool(level, true)) {
            write_journal::Wrote("ConversationWorld.showEarly.level", static_cast<std::uint8_t*>(static_cast<void*>(level)) + gStreamingShouldShow.Get()->offset, 4);
            gEarly.level = level;
            log::Info("moment: {} shown as the walk begins {:.1f} s in (the script shows it under its black screen)", e.level,
                static_cast<double>(GetTickCount64() - gEarly.startMs) / 1000.0);
        }
        return;
    }
    if (!gStreamingVisible.ReadBool(level).value_or(false)) {
        return;  // (the engine adds it to the world on its next streaming update)
    }
    // Its people: found once by their tags among the level's pawns.
    gEarly.peopleDone = true;
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const pawnClass = r.FindClass("SFXGame.BioPawn");
    std::string const prefix = ini::Lower(std::string(e.level) + ".");
    std::string names;
    int found = 0;
    for (std::int32_t i = 0, n = pawnClass != nullptr ? r.ObjectCount() : 0; i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsAlive(o) || !r.IsA(o, pawnClass)) {
            continue;
        }
        auto const tag = gActorTagName.Read<ue3::Name>(o);
        if (!tag || !cw::ShownEarlyTag(e, ue3::runtime::NameText(*tag))) {
            continue;
        }
        std::string const full = ini::Lower(r.FullName(o));
        std::size_t const space = full.find(' ');
        if (full.compare(space == std::string::npos ? 0 : space + 1, prefix.size(), prefix) != 0) {
            continue;
        }
        ++found;
        if (gActorHidden.ReadBool(o).value_or(false) && SetActorHidden(o, false)) {
            gEarly.people.push_back(o);
            names += std::format("{}{} ({})", names.empty() ? "" : ", ", ShortName(o), ue3::runtime::NameText(*tag));
        }
    }
    log::Info("moment: {} of {} of the scene's people in {} shown as the walk begins: {}", gEarly.people.size(), found, e.level,
        names.empty() ? std::string("none (already shown)") : names);
}

// The moment's view ends: a conversation that began is the scene's (its script shows its people and level itself); else what
// StepShownEarly did is put back.
void EndShownEarly(bool conversationBegan) {
    if (gEarly.entry != nullptr && (gEarly.level != nullptr || !gEarly.people.empty())) {
        if (conversationBegan) {
            int shown = 0;
            for (ue3::Object* const o : gEarly.people) {
                shown += o != nullptr && ue3::runtime::IsAlive(o) && !gActorHidden.ReadBool(o).value_or(true) ? 1 : 0;
            }
            log::Info("moment: the scene shown early hands over to its conversation ({} of {} people we showed still shown)", shown, gEarly.people.size());
        } else {
            int hidden = 0;
            for (ue3::Object* const o : gEarly.people) {
                hidden += SetActorHidden(o, true) ? 1 : 0;
            }
            bool levelBack = false;
            if (gEarly.level != nullptr && ue3::runtime::IsAlive(gEarly.level) && gStreamingShouldShow.WriteBool(gEarly.level, false)) {
                write_journal::Wrote("ConversationWorld.showEarly.level", static_cast<std::uint8_t*>(static_cast<void*>(gEarly.level)) + gStreamingShouldShow.Get()->offset, 4);
                levelBack = true;
            }
            log::Info("moment: the walk ended without its conversation: {} people hidden again{}", hidden, levelBack ? ", the level hidden again" : "");
        }
    }
    gEarly = {};
}

void ForgetMomentMarker();  // the floor marker's (below, with MomentState)

void ShowAwayBody(ue3::Object* pawn, char const* why);
void EndMomentView(Link const& link, char const* why, bool stopWorld) {
    ShowAwayBody(ShepardPawn(), "the moment ended");  // his authored body hidden while it stood apart (research/76)
    ForgetMomentMarker();
    ReleaseHeadDrive(ShepardPawn(), "the moment ended");
    if (gMoment.provisional) {
        // Never a moment: the cinematic mode began and no track moved Shepard. No summary (nothing was shown as one).
        log::Info("moment: the cinematic mode began on foot but no track moved Shepard ({}): not a moment; the view was held {:.2f} s",
            why, static_cast<double>(GetTickCount64() - gMoment.startMs) / 1000.0);
        gMoment = {};
        gMomentWalk = false;
        gMomentShepardAt.reset();
        gCutBase += gC.cut;
        gC = {};
        if (stopWorld) {
            StopWorld(link, why);
        }
        return;
    }
    // Whether the script still had Shepard somewhere the player is not: a place he was wanted at and had not reached, or a
    // move of this very tick (the ceremony's teleport and its conversation's start come together): the conversation that
    // begins then walks in by the view, never by putting Shepard back (cw::DecideWalkIn).
    bool pending = gMoment.wanted.has_value() || gC.detached;
    if (ue3::Object* const controller = player::Controller()) {
        if (ue3::Object* const pawn = player::Pawn(controller); pawn != nullptr && ue3::runtime::IsAlive(pawn)) {
            if (auto const at = player::Location(pawn)) {
                pending = pending || Dist(V(*at), gMoment.pawnAt) > kJumpUnits;
            }
        }
    }
    gMomentEnded = {GetTickCount64(), pending};
    EndShownEarly(std::string_view(why) == "a conversation began");
    log::Info("moment: the first-person view of the moment ends ({}) after {:.1f} s: the player walked {:.2f} m and was carried {:.2f} m; "
              "the script's moves of Shepard: {} within the same space (he got there {} times), {} accepted under a dip",
        why, static_cast<double>(GetTickCount64() - gMoment.startMs) / 1000.0, gC.movedUnits / kUnitsPerMeter,
        gMoment.carriedUnits / kUnitsPerMeter, gMoment.putBack, gMoment.arrivals, gMoment.cuts);
    log::Info("moment: view summary {{\"seconds\": {:.1f}, \"walkedM\": {:.2f}, \"carriedM\": {:.2f}, \"sameSpace\": {}, \"arrivals\": {}, \"dips\": {}, "
              "\"rideM\": {:.2f}, \"blackFollowed\": {}, \"cameraFarM\": {:.1f}, \"remoteShots\": {}, \"why\": \"{}\"}}",
        static_cast<double>(GetTickCount64() - gMoment.startMs) / 1000.0, gC.movedUnits / kUnitsPerMeter,
        gMoment.carriedUnits / kUnitsPerMeter, gMoment.putBack, gMoment.arrivals, gMoment.cuts, gMoment.rideUnits / kUnitsPerMeter, gMoment.blackFollowed,
        gMoment.cameraFarM, gMoment.remoteShots, why);
    if ((gSettings.stances || gStancesOverride.value_or(false)) && gC.stanceBegin) {
        log::Info("moment: {}", WriteStance("moment-end"));
    }
    if (gEyesOn) {
        gEyesOn = false;
        GiveBackEyes("the moment ended");
    }
    if (gC.eyesSwapped + gC.eyesRefused != 0) {
        log::Info("moment: eyes: {} looks at Shepard moved to the player's eyes, {} refused", gC.eyesSwapped, gC.eyesRefused);
    }
    gEyesLogged.clear();
    gDrawnEyes.reset();
    ReleaseWalkAlong("the moment ended");
    if (ue3::Object* const controller = player::Controller()) {
        if (ue3::Object* const pawn = player::Pawn(controller); pawn != nullptr && gC.moving && ue3::runtime::IsAlive(pawn)) {
            WalkVelocity(pawn, {});
        }
        // The view was still on its way to Shepard: shown again; a conversation that begins takes it from here (its own
        // walk-in by the view hides him again), and where the cinematic mode just ends he is brought to where the player
        // stands (on foot the game's camera is his: the view would jump to him).
        if (ue3::Object* const pawn = player::Pawn(controller); pawn != nullptr && gC.detached && ue3::runtime::IsAlive(pawn)) {
            HidePawn(pawn, false);
            if (stopWorld) {
                bool const moved = PutAt(pawn, gC.detachedAt);
                log::Info("moment: the cinematic mode ended with the player's view {:.2f} m from Shepard: he is brought to where the player "
                          "stands{}", Dist(gC.detachedAt, gMoment.pawnAt) / kUnitsPerMeter, moved ? "" : " (refused: the view goes to him)");
            }
        }
    }
    gMoment = {};
    gMomentWalk = false;
    gMomentShepardAt.reset();
    gCutBase += gC.cut;
    gC = {};
    if (stopWorld) {
        StopWorld(link, why);
    }
}

// A moment's view begins: the place on foot, carried to where the pawn is now.
void BeginMomentView(ik::Vec3 const& pawnAt, std::uint64_t now, bool provisional) {
    gCutBase += gC.cut;
    gC = {};
    gMoment = {};
    gEarly = {};
    gMoment.on = true;
    gMoment.provisional = provisional;
    gMomentWalk = true;
    gMoment.startMs = now;
    gMoment.cinematicMs = now;
    gMoment.number = 900000 + ++gMoments;
    gMoment.pawnAt = pawnAt;
    gC.world = true;
    gC.openingDone = true;
    gC.startMs = now;
    gC.number = gMoment.number;
    gC.hold = V(gFoot.location) + (pawnAt - V(gFoot.pawn));
    gC.holdRotation = gFoot.rotation;
    gC.holdFov = gFoot.fov;
    gC.holdFrom = "the view on foot";
    gTrail.clear();
    if (gSettings.momentView && !gSettings.momentCarry) {
        // The pawn is the script's from the first tick; the view stays the player's, where the player stood (a moment seen on
        // foot begins a tick after its track's first move, which had already taken Shepard 2 m on at Chellik's bump: the view
        // went with him, 2026-11-11).
        gC.hold = V(gFoot.location);
        gC.detached = true;
        gC.detachedAt = V(gFoot.pawn);
        gC.noJoin = true;
        TrailAdd(V(gFoot.pawn));
        TrailAdd(pawnAt);
        // His place before that first move: the tick's own step logic then judges the move like any other (the same space: the
        // view walks to him; another composition: the view goes with him under a dip). Taken as already made, Eden Prime's
        // tram arrival (its first key 1,141 m from where the test stood him) left the view behind, guided toward a mark a
        // kilometre away (2026-11-11).
        gMoment.pawnAt = V(gFoot.pawn);
    }
}

// The floor marker (cw::StepMarker; the owner's yes, 2026-11-19, their wish of 2026-11-11 in research/69 item 8): in a moment,
// where the script's walk of Shepard ends (its move track's last key, engine/ConversationHooks' MoveTrackEnd) while the player
// follows it: a quiet ring on the floor there, gone once the player stands in it. Drawn by the host in squad placement's layer.
cw::MarkerState gMomentMarker;
void const* gMomentEndTrack = nullptr;
std::optional<ik::Vec3> gMomentWalkEnd;  // on the floor
unsigned gMomentMarkers = 0;
// The marker's black-move source in a moment (need (c); lane FPC5): the script moved Shepard under the game's fade to black in a
// curated walk (the Council's), where the player walks on to him instead of going with him: his place, until the player stands
// in it or joins him.
std::optional<ik::Vec3> gMomentBlackMove;

void StepMomentMarker(cw::State& state, ue3::Object* pawn, std::optional<engine::TrackingFrame> const& frame, double dtS) {
    if (gMoment.provisional) {
        return;
    }
    vr::floor_lock::PawnSample const sample = player::FloorLockSample();
    auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    double const half = at && sample.floorValid && sample.floorZ < at->z ? at->z - sample.floorZ : 90.0;
    void const* const track = authored_moment::PlayerTrack();
    if (track != nullptr && track != gMomentEndTrack && authored_moment::TrackMoves(pawn, 500)) {
        gMomentEndTrack = track;
        float end[3];
        if (engine::conversation_hooks::MoveTrackEnd(track, authored_moment::PlayerTrackInstance(), end)) {
            gMomentWalkEnd = ik::Vec3{end[0], end[1], end[2] - half};
        }
    }
    ik::Vec3 const feet = gC.detached ? gC.detachedAt : gMoment.pawnAt;
    cw::MarkerFacts facts;
    facts.scene = true;
    if (gMomentWalkEnd) {
        facts.walkEnd = cw::Vec3{gMomentWalkEnd->x, gMomentWalkEnd->y, gMomentWalkEnd->z};
    }
    if (gMomentBlackMove && !gMoment.wanted && !gC.detached) {
        gMomentBlackMove.reset();  // the view joined him: the need passed
    }
    if (gMomentBlackMove) {
        facts.blackMove = cw::Vec3{gMomentBlackMove->x, gMomentBlackMove->y, gMomentBlackMove->z - half};
    }
    // A level trigger the script waits on around where it wants Shepard (need (a); game/SceneWaits, every game): his pawn stands
    // there in a moment (the script's Shepard), so on ME1 this is found only where nobody touches it.
    if (gMoment.wanted && pawn != nullptr) {
        if (auto const waits = scene_waits::Find(EnginePoint(*gMoment.wanted), pawn, EnginePoint(feet))) {
            facts.waits = cw::Vec3{waits->at.x, waits->at.y, waits->at.z - half};
        }
    }
    facts.player = cw::Vec3{feet.x, feet.y, feet.z - half};
    cw::Marker const m = cw::StepMarker(gMomentMarker, facts, dtS);
    if (m.changed) {
        ++gMomentMarkers;
        log::Info("convo: marker: moment: {} ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the player", cw::Name(m.need), m.at.x, m.at.y, m.at.z,
            std::hypot(m.at.x - facts.player.x, m.at.y - facts.player.y) / kUnitsPerMeter);
    }
    if (m.alpha > 0.0 && frame) {
        XrVector3f const p = engine::ToTracking(*frame, engine::UnrealVector{m.at.x, m.at.y, m.at.z});
        state.marker = 1;
        state.markerNeed = static_cast<std::uint8_t>(m.need);
        state.markerAt[0] = p.x;
        state.markerAt[1] = p.y;
        state.markerAt[2] = p.z;
        state.markerAlpha = static_cast<float>(m.alpha);
        state.markerRadiusM = 0.30f;
    }
}

void ForgetMomentMarker() {
    if (gMomentMarkers > 0) {
        log::Info("convo: marker: the moment showed {} floor marker{}", gMomentMarkers, gMomentMarkers == 1 ? "" : "s");
        gMomentMarkers = 0;
    }
    gMomentMarker = {};
    gMomentEndTrack = nullptr;
    gMomentWalkEnd.reset();
    gMomentBlackMove.reset();
    scene_waits::Forget();
}

// What the host is told of a moment's view: held at gC.hold, the game's camera too.
cw::State MomentState(std::uint64_t now) {
    cw::State state;
    state.active = 1;
    state.conversation = gMoment.number;
    state.cut = gCutBase + gC.cut;
    if (gPov.location != nullptr && now - gPov.pointerMs < 500) {
        state.holdRender = 1;
        state.holdLocation[0] = static_cast<float>(gC.hold.x);
        state.holdLocation[1] = static_cast<float>(gC.hold.y);
        state.holdLocation[2] = static_cast<float>(gC.hold.z);
        state.holdRotation[0] = gC.holdRotation.pitch;
        state.holdRotation[1] = gC.holdRotation.yaw;
        state.holdRotation[2] = gC.holdRotation.roll;
        state.holdFov = gC.holdFov;
        state.povLocationAddress = reinterpret_cast<std::uint64_t>(gPov.location);
        state.povRotationAddress = reinterpret_cast<std::uint64_t>(gPov.rotation);
        state.povFovAddress = reinterpret_cast<std::uint64_t>(gPov.fov);
    }
    gCameraHold.on = gSettings.camera && state.holdRender != 0;
    gNearHold = gSettings.nearPlane && !gNearPlaneOff && state.holdRender != 0;
    gCameraHold.location = {static_cast<float>(gC.hold.x), static_cast<float>(gC.hold.y), static_cast<float>(gC.hold.z)};
    gCameraHold.rotation = gC.holdRotation;
    gCameraHold.fov = gC.holdFov;
    return state;
}

Link gLink;  // the host's publish function, as the last tick had it (MomentMayStart publishes from a handler)

// Armed (research/69 "The flash at every scene's start"): on foot with the first-person mode on, the host is told every tick
// that a scene beginning now would be shown in the world, so it keeps the on-foot presentation over the tick in which the
// game's mode has changed and the mod's state has not; said to be off the moment a mode begins that the mod does not take.
std::uint64_t gArmedMs = 0;
std::uint64_t gLeftWorldMs = 0;  // when a conversation shown in the world ended into the cinematic mode (a moment may follow)
std::uint64_t gEndedInWorldMs = 0;  // when a conversation shown in the world last ended (any mode next: a GUI screen may follow)
bool gHandoverPublished = false;
// The footage at half rate (research/85): StepFootage below; published with every word on foot (State::holdPad[2]).
struct Footage {
    bool on = false;
    double farS = 0.0;
    std::uint64_t sinceMs = 0;
    std::uint64_t shots = 0;
    double farthestM = 0.0;
};
Footage gFootage;
bool gFootagePublished = false;
std::optional<bool> gFootageForce;  // `mevr convo footage on|off|auto` (a test of the host's hold)

// `handover` (State::holdPad[1]): a conversation shown in the world ended under 300 ms ago (research/69 item 38).
void Arm(Link const& link, bool armed, bool handover = false) {
    if (link.publish == nullptr || (!armed && !handover && gArmedMs == 0 && !gHandoverPublished && !gFootage.on && !gFootagePublished)) {
        return;
    }
    cw::State state;
    state.active = 0;
    state.holdPad[0] = armed ? 1 : 0;
    state.holdPad[1] = handover ? 1 : 0;
    state.holdPad[2] = gFootage.on ? 1 : 0;  // a remote shot: the 3D screen at half the game's rate (research/85)
    gFootagePublished = gFootage.on;
    state.cut = gCutBase + gC.cut;  // the scenes' counter on foot too: a dip there (DipFromBlack)
    link.publish(&state);
    gArmedMs = armed ? GetTickCount64() : 0;
    gArmedSince = gArmedMs;
    gHandoverPublished = handover;
}

// What Shepard stands on carries the player (the owner, 2026-11-16: Therum's lift up from Liara's cell,
// lav70_trig04_elevator_ride, a conversation played while the lift rises). Nothing held a moving floor: the held view stayed where
// the conversation began while his pawn rode up, and a view walking apart from him put him back under it at the end, at the
// bottom of the shaft. Each tick the pawn's Engine.Actor.Base (the lift's InterpActor; the world's own floor never moves) is read;
// how far it moved since the last tick moves every place a scene keeps in the world: the held view, the view's own feet, the
// walk's boundary and marks, the head follower's anchors, the kept places of Shepard and of those standing on the same floor, and
// a moment's own (its step logic then sees no move of his to carry twice). Rotation of the floor is not followed. (gRide: above.)
void Shift(std::optional<ik::Vec3>& p, ik::Vec3 const& d) {
    if (p) {
        *p = *p + d;
    }
}

void RideBase(ue3::Object* pawn) {
    std::uint64_t const now = GetTickCount64();
    ue3::Object* const base = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? gActorBase.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const baseAt = base != nullptr && ue3::runtime::IsAlive(base) ? player::Location(base) : std::nullopt;
    bool const same = base != nullptr && base == gRide.base && baseAt && gRide.ms != 0 && now - gRide.ms < 250;
    ik::Vec3 const was = gRide.at;
    gRide.base = baseAt ? base : nullptr;
    gRide.at = baseAt ? V(*baseAt) : ik::Vec3{};
    gRide.ms = now;
    if (!same) {
        return;
    }
    ik::Vec3 const d = gRide.at - was;
    double const len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len < 0.01 || len > 500.0) {
        return;  // still, or a jump of the floor itself (not a ride: the scene's own rules)
    }
    gRide.units += len;
    gRide.movedMs = now;
    if (!gRide.logged) {
        gRide.logged = true;
        log::Info("convo: at {:.1f} s what Shepard stands on moves ({}, {:.2f} m this tick): the player rides with it",
            Seconds(), ShortName(base), len / kUnitsPerMeter);
    }
    gC.hold = gC.hold + d;
    if (gC.detached) {
        gC.detachedAt = gC.detachedAt + d;
    }
    Shift(gC.boundaryAt, d);
    Shift(gC.wantedMark, d);
    Shift(gC.steerTo, d);
    Shift(gC.sceneWants, d);
    Shift(gC.anchorHead, d);
    Shift(gC.composedAt, d);
    gC.follow.place = {gC.follow.place.x + d.x, gC.follow.place.y + d.y, gC.follow.place.z + d.z};
    gC.follow.anchor = {gC.follow.anchor.x + d.x, gC.follow.anchor.y + d.y, gC.follow.anchor.z + d.z};
    for (cw::Vec3& p : gTrail) {
        p = {p.x + d.x, p.y + d.y, p.z + d.z};
    }
    for (Stay& st : gStay) {
        // Shepard, and whoever stands on the same floor: their kept places ride too (else keep-in-place reads the ride as a move).
        ue3::Object* const on = st.actor != nullptr && ue3::runtime::IsAlive(st.actor) ? gActorBase.Read<ue3::Object*>(st.actor).value_or(nullptr) : nullptr;
        if (st.actor == pawn || on == base) {
            st.place = st.place + d;
        }
    }
    if (gMoment.on) {
        gMoment.pawnAt = gMoment.pawnAt + d;
        Shift(gMoment.wanted, d);
        Shift(gMoment.trackAt, d);
        Shift(gMomentShepardAt, d);
    }
}

// The old rule (research/69 item 44, 2026-11-17), kept only as the broken run `mevr convo eyeheight old` (the before of item 50):
// while the view stands at his pawn, the drawn centre the host reports was eased to the floor under his cylinder plus the live
// STAGE eye, 1 m/s for the opening's first 1.5 s, 0.3 m/s after, through the shared cw::EyeHeightStep (the sequels' too).
void StepEyeHeight(ue3::Object* pawn, vr::host_view::State const& view, double dt) {
    if (!gEyeHeightOld || pawn == nullptr || gC.detached || SeatHolding() || !view.valid || !view.centreValid || !gInWorld) {
        return;
    }
    auto const height = player::CollisionHalfHeight(pawn);
    auto const at = player::Location(pawn);
    if (!height || !at) {
        return;
    }
    cw::EyeHeightFacts facts;
    facts.floorZ = at->z - *height;
    facts.eyeM = view.stageEyeM > 0.5 && view.stageEyeM < 2.6 ? view.stageEyeM
                 : gFloorNow && gFloorNow->valid ? static_cast<double>(gFloorNow->eyeHeight) : 0.0;
    facts.drawnZ = view.centreZ;
    facts.unitsPerMeter = kUnitsPerMeter;
    facts.dtS = dt;
    facts.opening = gOpenedAtS >= 0.0 && Seconds() - gOpenedAtS < 1.5;
    double const step = cw::EyeHeightStep(facts);
    gC.hold.z += step;
    gC.follow.place.z += step;
    gEyeFixUnits += std::abs(step);
    double const err = facts.floorZ + facts.eyeM * kUnitsPerMeter - view.centreZ;
    if (!gEyeFixLogged && std::abs(err) > 3.0 && step != 0.0) {
        gEyeFixLogged = true;
        log::Info("convo: at {:.1f} s the drawn eyes are {:.2f} m over the floor under Shepard, the player's {:.2f} m: the view goes {} by {:.2f} m "
                  "(the old rule: mevr convo eyeheight old)", Seconds(), (view.centreZ - facts.floorZ) / kUnitsPerMeter, facts.eyeM,
            err > 0 ? "up" : "down", std::abs(err) / kUnitsPerMeter);
    }
}

// The held view's height is the player's on foot (the owner, 2026-11-30, after the council hearing: "I'd rather have a robust fix
// to ensure that my height matches whatever my actual height is would be in game if I was just controlling my regular body";
// research/69 item 50). Each tick that holds the view in the world says to the host what it stands on (core
// vr::floor_lock::StandFor): at Shepard (the floor under his cylinder), apart from him while the view walks alone (the floor under
// the player's own place, gC.detachedAt: HeldFloorView's), or nothing while he is seated (the seat sets the eye: StepSeat). The
// host's floor lock then draws the eyes at that floor plus the live STAGE eye every frame (core Correct, as on foot: a crouch, a
// ride and a cut's re-hold all come out right), and the held place's own height is set to where that puts it
// (vr::floor_lock::HeldBaseZ), so the host's correction stays the head's move since this tick and a stand-down starts level.
// Nothing eases, nothing is captured: the opening's head bone, a cut's re-hold and a ride decide only the place on the floor.
void StepHeldHeight(ue3::Object* pawn, bool shown, vr::host_view::State const& view) {
    namespace fl = vr::floor_lock;
    gHeldWordSet = true;
    auto const half = pawn != nullptr ? player::CollisionHalfHeight(pawn) : std::nullopt;
    auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt;
    fl::HeldStand const stand = half && at ? fl::StandFor({shown, SeatHolding(), gC.detached}) : fl::HeldStand::None;
    double const floor = stand == fl::HeldStand::Apart ? gC.detachedAt.z - *half : at ? at->z - half.value_or(0.0) : 0.0;
    player::SetHeldView(stand, floor, !gEyeHeightOld);
    if (stand != gHeldStandLogged) {
        log::Info("convo: at {:.1f} s the held view stands {}{}", Seconds(), fl::Name(stand),
            stand == fl::HeldStand::None ? (shown ? " (seated: the seat sets the eye)" : "")
            : gEyeHeightOld ? ": its height the old rule's (mevr convo eyeheight old)" : ": its height the floor lock's on foot, every frame");
        gHeldStandLogged = stand;
    }
    if (stand == fl::HeldStand::None || gEyeHeightOld || !view.valid) {
        return;
    }
    double const eyeM = view.stageEyeM > 0.2 && view.stageEyeM < 2.7 ? view.stageEyeM
                        : gFloorNow && gFloorNow->valid ? static_cast<double>(gFloorNow->eyeHeight) : 0.0;
    auto const basis = engine::ToBasis(engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll});
    double const commonZ = basis.right.z * view.offsetRight + basis.up.z * view.offsetUp + basis.forward.z * view.offsetForward;
    if (auto const z = fl::HeldBaseZ(floor, eyeM, view.unitsPerMeter, commonZ)) {
        double const step = *z - gC.hold.z;
        gC.hold.z = *z;
        gC.follow.place.z += step;
    }
}

// The floor the body is drawn on, for its size (research/58's scale pivot; the owner, 2026-11-18, on the council chamber's bridge:
// "it looks like I'm floating ... my knees are kind of hanging"; research/29 "The eyes inside the body", "The floor of a held
// scene"). view_anchor kept the floor on foot from when the hold began, so after a scripted ride (the moment up to the council
// chamber rose 2.33 m) arm IK scaled the body about a floor 2.3 m under it, and at body scale 1.10-1.12 the whole body stood
// 0.25-0.28 m in the air (before crouchBody the eyes sat in its chest; with it the knees bent to bring the head down to the eyes,
// the feet still in the air). The floor under the drawn body is the pawn's (Location.z - CollisionHeight), at the player's place
// while the view is detached (BodyAway's riseUnits): passed with every hold, so it follows rides, teleports and walks.
bool gHeldFloorLogged = false;
decltype(gC.number) gHeldFloorLoggedFor{};
vr::host_view::State HeldFloorView(ue3::Object* pawn) {
    vr::host_view::State v = gFoot.floorView;
    if (!v.valid || pawn == nullptr || !ue3::runtime::IsAlive(pawn)) {
        return v;
    }
    ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
    auto const height = cylinder != nullptr ? gCylinderHeight.Read<float>(cylinder) : std::nullopt;
    auto const at = player::Location(pawn);
    if (!height || *height <= 0.0f || *height >= 300.0f || !at) {
        return v;
    }
    double const floor = (gC.detached ? gC.detachedAt.z : static_cast<double>(at->z)) - *height;
    if ((!gHeldFloorLogged || gHeldFloorLoggedFor != gC.number) && std::abs(floor - v.pawnFloorZ) > 10.0) {
        gHeldFloorLogged = true;
        gHeldFloorLoggedFor = gC.number;
        log::Info("convo: at {:.1f} s the body's size is taken about the floor under it, {:.2f} m {} the floor on foot when the "
                  "scene began", Seconds(), std::abs(floor - v.pawnFloorZ) / kUnitsPerMeter, floor > v.pawnFloorZ ? "above" : "below");
    }
    v.pawnFloorZ = floor;
    return v;
}

// The view sits with Shepard (StepSeat; the owner, 2026-11-16: the dancer's seat at Chora's Den, "any of the types of sit down
// based interactions that happen across all three games"; research/69 item 43). In a conversation in the world, when his
// animated head (MarkHeadOf) drops well under where it stands (15 cm under its standing height above his place, or under 0.62 m
// above it when he hasn't been seen standing in this scene), the held view follows it down into the seat, and back up as he gets
// up: toward his head at up to 1 m/s, outside a 4 cm deadband (his breathing and idle sway are left to the player's real head).
// The opening that cut to him already seated is at his head: only what moves after is followed. While he sits the stick doesn't
// walk (MovePlayer), the legs keep the seat's animation (BodyAway), and his head follower sees no jump. (gSeat: above.)
// A seat is a place (research/76 Q2 (a), the owner's answer of 2026-11-21; section 11; core cw::StepSeatPlace): while he sits
// down nothing moves (his body is the player's base pose under the standing view); once his animated head has held still the view
// goes to his seat in one move under a dip (the player's size: his head's move scaled by the player's standing eye over his standing
// height above the floor), and his body takes the seat's frame there (game/BodyBase: the hips and legs where the game sat him, held
// still, the player's upper body over them). Getting up the same way back.
void StepSeatFollow(ue3::Object* pawn, double dt);
void StepSeat(ue3::Object* pawn, double dt) {
    if (gSeatFollow) {
        StepSeatFollow(pawn, dt);
        return;
    }
    if (pawn == nullptr || gC.detached || !gC.world || !gC.openingDone) {
        return;
    }
    auto const at = player::Location(pawn);
    auto const head = MarkHeadOf(pawn);
    if (!at || !head) {
        return;
    }
    double const h = head->at.z - at->z;
    bool const crouched = gPawnCrouched.ReadBool(pawn).value_or(false);
    ue3::Object* const cylinder = gPawnCylinder.Read<ue3::Object*>(pawn).value_or(nullptr);
    double const half = cylinder != nullptr ? static_cast<double>(gCylinderHeight.Read<float>(cylinder).value_or(0.0f)) : 0.0;
    vr::host_view::State const view = vr::host_view::Latest();
    double const scale = gSeatPlace.haveStand
        ? cw::SeatScale(view.valid ? view.stageEyeM : 0.0, kUnitsPerMeter, gSeatPlace.standUnits + half) : 1.0;
    cw::SeatPhase const was = gSeatPlace.phase;
    cw::SeatPlaceStep const step = cw::StepSeatPlace(gSeatPlace, {head->at.x - at->x, head->at.y - at->y, head->at.z - at->z}, h, crouched, dt, scale);
    if (step.began) {
        bool const down = gSeatPlace.phase == cw::SeatPhase::SittingDown;
        log::Info("convo: at {:.1f} s Shepard {} (his head {:.2f} m above his place{}): the view stays until he is {}", Seconds(),
            down ? "sits down" : "gets up", h / kUnitsPerMeter,
            gSeatPlace.haveStand ? std::format(", {:.2f} m standing", gSeatPlace.standUnits / kUnitsPerMeter) : std::string(),
            down ? "in his seat" : "up");
    }
    if (step.undone) {
        log::Info("convo: at {:.1f} s Shepard {} before it settled: nothing moved", Seconds(),
            was == cw::SeatPhase::SittingDown ? "stood up again" : "sat back");
    }
    if (step.cut == cw::SeatCut::None) {
        return;
    }
    bool const down = step.cut == cw::SeatCut::Down;
    ik::Vec3 move{step.move.x, step.move.y, step.move.z};
    // The seat sets the eye, as the Mako's cockpit does (research/76 section 12.4; the owner, 2026-11-25: Chora's Den still showed
    // his shoulder): the view goes to his head as an upright spine holds it over the seat's hips, not to the sit's own head (the
    // dancer's seat leans him 0.5 m forward and down; the body then bent 62 degrees to reach the view). The same amount back up.
    // 2026-11-29 (the owner's second run: the sit's head was already upright, 0.03 m off, yet the eye sat 0.54 m over the hips and
    // 0.5 m off them, the audit's eye 0.74 m under the standing eye): the eye is set outright, wherever the player's real head is.
    // The player's eye (this tick's view) goes to the seat's eye, the upright head straight over the seat's bottom spine joint at
    // the body's size, 0.10 m ahead of the head bone along the head's flat forward; getting up undoes exactly that move.
    if (down) {
        gSeatUpright = {};
        auto const seat = gSeatUprightOn ? arm_ik::SeatUprightHeadComponent() : std::nullopt;
        auto const frame = view_anchor::Current();
        if (seat && frame) {
            ik::Affine const toWorld = engine::skeleton::LocalToWorld(player::Mesh(pawn));
            ik::Vec3 const bottom = ik::TransformPoint(toWorld, seat->bottom);
            ik::Vec3 const top = ik::TransformPoint(toWorld, seat->upright);
            double const s = std::isfinite(scale) && scale > 0.0 ? scale : 1.0;
            double const floor = at->z - half;
            ik::Vec3 eye{bottom.x, bottom.y, floor + (top.z - floor) * s};
            double const fx = frame->rotation.forward.x;
            double const fy = frame->rotation.forward.y;
            if (double const flat = std::hypot(fx, fy); flat > 1e-3) {
                double const ahead = ik::seated_body::kHeadBoneBehindEyeM * kUnitsPerMeter * s;
                eye.x += fx / flat * ahead;
                eye.y += fy / flat * ahead;
            }
            ik::Vec3 const from{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z};
            ik::Vec3 const to = eye - from;
            if (ik::Length(to) < 2.0 * kUnitsPerMeter) {
                log::Info("convo: seat: the seat sets the eye (the Mako's rule): the view {:.2f} m to it ({:.2f} m flat, {:.2f} m up), "
                          "the sit's own move {:.2f} m; the eye {:.2f} m over the seat's spine joint",
                    ik::Length(to) / kUnitsPerMeter, std::hypot(to.x, to.y) / kUnitsPerMeter, to.z / kUnitsPerMeter,
                    ik::Length(move) / kUnitsPerMeter, (eye.z - bottom.z) / kUnitsPerMeter);
                move = to;
                gSeatUpright = to;
            } else {
                log::Info("convo: seat: the seat's eye {:.2f} m from the view: too far, the sit's own move", ik::Length(to) / kUnitsPerMeter);
            }
        }
    } else if (ik::Length(gSeatUpright) > 0.0) {
        move = ik::Vec3{0.0, 0.0, 0.0} - gSeatUpright;  // back where the view stood
        gSeatUpright = {};
    }
    gC.hold = gC.hold + move;
    ++gC.cut;  // the host dips from black: the one move
    // His head follower: the seat is ours, not a jump of his.
    gC.anchorHead = head->at;
    gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, {head->at.x, head->at.y, head->at.z}, 0};
    log::Info("convo: at {:.1f} s Shepard is {} (his head {:.2f} m above his place): the view goes {} in one move under a dip "
              "({:.2f} m, {:.2f} m {}, scale {:.2f}){}", Seconds(), down ? "in his seat" : "up", h / kUnitsPerMeter, down ? "down" : "up",
        std::sqrt(move.x * move.x + move.y * move.y + move.z * move.z) / kUnitsPerMeter, std::abs(move.z) / kUnitsPerMeter,
        move.z < 0 ? "down" : "up", scale,
        down ? std::format("; his body takes the seat's frame (seat {})", gSeatPlace.seats) : std::string("; his body stands again"));
}

void StepSeatFollow(ue3::Object* pawn, double dt) {
    if (pawn == nullptr || gC.detached || !gC.world || !gC.openingDone) {
        return;
    }
    auto const at = player::Location(pawn);
    auto const head = MarkHeadOf(pawn);
    if (!at || !head) {
        return;
    }
    double const h = head->at.z - at->z;
    bool const crouched = gPawnCrouched.ReadBool(pawn).value_or(false);
    if (!gSeat.on) {
        if (h >= 70.0 && !crouched) {
            gSeat.standH = gSeat.haveStand ? gSeat.standH + (h - gSeat.standH) * 0.1 : h;
            gSeat.haveStand = true;
            gSeat.headAtStand = head->at;
        }
        bool const sits = !crouched && (gSeat.haveStand ? h < gSeat.standH - 15.0 : h < 62.0);
        if (sits) {
            gSeat.on = true;
            gSeat.following = true;
            gSeat.ref = gSeat.haveStand ? gSeat.headAtStand : head->at;
            log::Info("convo: at {:.1f} s Shepard sits down (his head {:.2f} m above his place{}): the view goes with his head", Seconds(),
                h / kUnitsPerMeter, gSeat.haveStand ? std::format(", {:.2f} m standing", gSeat.standH / kUnitsPerMeter) : std::string());
        }
    } else if (gSeat.haveStand ? h > gSeat.standH - 8.0 : h >= 70.0) {
        gSeat.on = false;
        log::Info("convo: at {:.1f} s Shepard gets up (his head {:.2f} m above his place): the view comes up with him, {:.2f} m followed",
            Seconds(), h / kUnitsPerMeter, gSeat.followedUnits / kUnitsPerMeter);
    }
    if (!gSeat.following) {
        return;
    }
    ik::Vec3 const diff = head->at - gSeat.ref;
    double const len = std::sqrt(diff.x * diff.x + diff.y * diff.y + diff.z * diff.z);
    if (len <= 4.0) {
        gSeat.following = gSeat.on;  // up again and there: done
    } else {
        double const most = kUnitsPerMeter * 1.0 * std::clamp(dt, 0.0, 0.1);
        ik::Vec3 const step = len <= most ? diff : diff * (most / len);
        gSeat.ref = gSeat.ref + step;
        gC.hold = gC.hold + step;
        gSeat.followedUnits += std::sqrt(step.x * step.x + step.y * step.y + step.z * step.z);
    }
    // His head follower: the sit is ours, not a jump of his.
    gC.anchorHead = head->at;
    gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, {head->at.x, head->at.y, head->at.z}, 0};
}

// True while the moment's view is up this tick (the caller returns).
// The game's own camera in a held moment, measured (research/69 item 46): its distance from Shepard's pawn and from the player's
// drawn eyes; past worldRemoteShotM from both for 0.3 s it films somewhere the player is not (a remote shot), logged once a shot.
bool StepRemoteShot(ue3::Object* pawn, std::uint64_t now, double deltaSeconds) {
    if (gPov.ms == 0 || now - gPov.ms > 250) {
        return false;
    }
    ik::Vec3 const camera = V(gPov.lastLocation);
    auto const at = player::Location(pawn);
    // (Shepard parked at the level's origin is no measure: only the player's place.)
    double const toShepard = at && !gMoment.parked ? Dist(camera, V(*at)) / kUnitsPerMeter : 1e9;
    double const toPlayer = Dist(camera, PlayerEyes()) / kUnitsPerMeter;
    double const closest = std::min(toShepard, toPlayer);
    gMoment.cameraFarM = std::max(gMoment.cameraFarM, closest);
    if (closest <= gSettings.remoteShotM) {
        gMoment.remoteS = 0.0;
        return false;
    }
    bool const was = gMoment.remoteS >= 0.3;
    gMoment.remoteS += std::max(0.0, deltaSeconds);
    if (!was && gMoment.remoteS >= 0.3) {
        ++gMoment.remoteShots;
        log::Info("moment: the game's camera films a place {:.1f} m from Shepard and {:.1f} m from the player (past {:.0f} m from both "
                  "for 0.3 s; -1: parked): a remote shot ({})", gMoment.parked ? -1.0 : toShepard, toPlayer, gSettings.remoteShotM,
            gMoment.matinee.empty() ? authored_moment::PlayerTrackPath() : gMoment.matinee);
    }
    return gMoment.remoteS >= 0.3;
}

// A remote shot goes on the 3D screen, the player's place kept (the owner's choice, research/69 item 46): a cutscene filmed somewhere
// the player is not (the comm room's transmission, Ashley's introduction: Shepard and the scene's people parked at the level's
// origin while the camera films elsewhere) is no first-person moment. The view's last place before a jump it went with is put
// back for the scene that follows (it opens from where the player stood), the moment's view ends, and the cinematic plays on the
// 3D screen until it ends (gRemoteDeclined: no moment begins again in it).
void DeclineRemote(Link const& link, ue3::Object* pawn, std::uint64_t now, std::string const& why) {
    if (gMoment.beforeJumpHold && now - gMoment.beforeJumpMs < 2000) {
        gC.hold = *gMoment.beforeJumpHold;
        gC.holdRotation = gMoment.beforeJumpRotation;
        gMoment.pawnAt = gMoment.beforeJumpFeet;
        gFoot.location = EnginePoint(gC.hold);
        gFoot.rotation = gC.holdRotation;
        gFoot.pawn = EnginePoint(gMoment.beforeJumpFeet);
        gFoot.ms = now;
    }
    if (gC.detached) {
        gC.detached = false;  // (never put back: the cutscene has him where it films nothing of him)
        gC.wantedMark.reset();
        if (pawn != nullptr && ue3::runtime::IsAlive(pawn)) {
            HidePawn(pawn, false);
        }
    }
    ++gRemoteMoments;
    gRemoteDeclined = true;
    log::Info("moment: {}: a remote shot, on the 3D screen until the cutscene ends; the player's place kept at {}", why, F(gC.hold));
    EndMomentView(link, "a remote shot: the 3D screen", true);
}

// The footage at half rate (research/85; the owner, 2026-11-22): in the cinematic mode, whatever [Cinematics] conversations says,
// the game's camera measured against Shepard's pawn (not while it is parked at the level's origin) and the player's last place on
// foot; past worldRemoteShotM from both for 0.3 s it films somewhere the player is not, and the host is told (State::holdPad[2],
// "footage": the 3D screen shows it at half the game's rate with [Cinematics] remoteRate = half). Per shot: a cut back near
// Shepard or the player ends it at once.
void StepFootage(ue3::Object* pawn, std::optional<std::uint8_t> mode, double deltaSeconds) {
    std::uint64_t const now = GetTickCount64();
    bool const cinematic = mode && *mode == 6;
    double closest = 0.0;
    bool measured = false;
    if (cinematic && gPov.ms != 0 && now - gPov.ms <= 250 && gFoot.have) {
        ik::Vec3 const camera = V(gPov.lastLocation);
        double toShepard = 1e9;
        if (pawn != nullptr && ue3::runtime::IsAlive(pawn)) {
            if (auto const at = player::Location(pawn); at && std::abs(at->x) + std::abs(at->y) + std::abs(at->z) >= 1.0) {
                toShepard = Dist(camera, V(*at)) / kUnitsPerMeter;
            }
        }
        double const toPlayer = Dist(camera, V(gFoot.pawn)) / kUnitsPerMeter;
        closest = std::min(toShepard, toPlayer);
        measured = true;
    }
    bool const distant = gFootageForce ? (*gFootageForce && cinematic) : measured && closest > gSettings.remoteShotM;
    gFootage.farS = distant ? gFootage.farS + std::max(0.0, deltaSeconds) : 0.0;
    bool const on = gFootage.farS >= 0.3;
    if (on && !gFootage.on) {
        ++gFootage.shots;
        gFootage.sinceMs = now;
        gFootage.farthestM = closest;
        log::Info("footage: the game's camera films a place {:.0f} m from Shepard and from the player's place on foot (past {:.0f} m for "
                  "0.3 s): a remote shot; the host shows it at half the game's rate on the 3D screen ([Cinematics] remoteRate)",
            closest, gSettings.remoteShotM);
    } else if (!on && gFootage.on) {
        log::Info("footage: the remote shot ends after {:.1f} s (the farthest {:.0f} m){}", (now - gFootage.sinceMs) / 1000.0,
            gFootage.farthestM, cinematic ? ": the camera is back near Shepard or the player" : ": the cinematic mode ended");
    }
    if (on) {
        gFootage.farthestM = std::max(gFootage.farthestM, closest);
    }
    gFootage.on = on;
}

// Shepard's authored body is never shown apart from the player in a moment held in first person (research/76's rule; the
// coordinator's instruction for lane CUT1, 2026-11-22; research/85 section 2): his drawn head bone (HeadOf: after the body
// follower) more than 1 m (flat) from the player's drawn eyes for 0.2 s hides his pawn; back within 0.6 m for 0.5 s, or the
// moment's end (ShowAwayBody), shows it again. Seen in the comm room's transmission: the cutscene played him 3-4 m in front of
// the player, his head the first-person hidden head's wireframe.
bool SetPawnHidden(ue3::Object* pawn, bool hide) {
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn) || gSetHidden.Get() == nullptr) {
        return false;
    }
    ue3::Params p(ue3::runtime::Get(), gSetHidden.Get());
    return p.Valid() && p.SetBool("bNewHidden", hide) && ue3::runtime::Call(pawn, gSetHidden.Get(), p);
}

void ShowAwayBody(ue3::Object* pawn, char const* why) {
    if (!gMoment.awayHidden) {
        return;
    }
    gMoment.awayHidden = false;
    gMoment.awayS = 0.0;
    if (!gC.hidPawn) {  // (hidden by the moment's own rule too: that one shows him)
        SetPawnHidden(pawn, false);
    }
    log::Info("moment: Shepard's authored body shown again ({})", why);
}

void StepAwayBody(ue3::Object* pawn, double deltaSeconds) {
    if (!gMoment.on || gMoment.provisional || pawn == nullptr || !ue3::runtime::IsAlive(pawn)) {
        return;
    }
    auto const head = HeadOf(pawn);
    if (!head) {
        return;
    }
    ik::Vec3 const eyes = PlayerEyes();
    double const apartM = std::hypot(head->at.x - eyes.x, head->at.y - eyes.y) / kUnitsPerMeter;
    cw::AwayBody rule{gMoment.awayHidden, gMoment.awayS};  // the rule's hysteresis (core, unit-tested)
    bool const changed = cw::StepAwayBody(rule, apartM, deltaSeconds);
    gMoment.awayS = rule.s;
    if (changed && rule.hidden) {
        if (SetPawnHidden(pawn, true)) {
            gMoment.awayHidden = true;
            ++gMoment.awayHides;
            log::Info("moment: Shepard's authored body stands {:.1f} m from the player's eyes (the cutscene plays him there): hidden while "
                      "it stands apart (research/76)", apartM);
        }
    } else if (changed) {
        ShowAwayBody(pawn, std::format("his body is back with the player, {:.2f} m", apartM).c_str());
    }
}

bool TickMoment(Link const& link, ue3::Object* pawn, std::optional<std::uint8_t> mode, double deltaSeconds) {
    std::uint64_t const now = GetTickCount64();
    bool const cinematic = mode && *mode == 6;
    // A matinee's own camera on foot is the cinematic mode's equal: its track walks Shepard while the game's camera shows him
    // from behind, letterboxed, in the player's eyes (Chellik's bump, 2026-11-11; research/69 "A moment on foot").
    bool const directed = mode && *mode == 0 && gDirected.on && now - gDirected.ms < 500;
    if (!gSettings.moments || CurrentMode() != cw::Mode::World || link.publish == nullptr || pawn == nullptr || !ue3::runtime::IsAlive(pawn)) {
        return false;
    }
    // A cutscene where someone acts on Shepard (the acted-on table) stays on the 3D screen until it ends.
    if (gActedOnDeclined) {
        if (cinematic || directed) return false;
        gActedOnDeclined = false;
    }
    if (gRemoteDeclined) {
        if (cinematic || directed) return false;
        gRemoteDeclined = false;
        log::Info("moment: the remote shot's cutscene ended: first person again");
    }
    if (!gMoment.on) {
        std::uint64_t const track = authored_moment::LastPlayerTrackMs();
        auto const at = player::Location(pawn);
        if (!(cinematic || directed) || track == 0 || now - track > 500 || !FootFresh(now) || !at) {
            return false;
        }
        if (std::string const acted = acted_on::PlayingMatinee(1); !acted.empty()) {
            ++gActedOnMoments;
            gActedOnDeclined = true;
            log::Info("moment: a matinee walks Shepard, but someone acts on him in this cutscene ({}: the acted-on table, the census's "
                      "other-actor kind): the 3D screen", acted);
            return false;
        }
        BeginMomentView(V(*at), now, false);
        gMoment.actedOnMs = now;
        gMoment.onFoot = directed;
        log::Info("moment: a matinee walks Shepard{}: held in first person at {} facing {:.0f} deg; {}",
            directed ? " with its own camera on foot (no cinematic mode)" : "", F(gC.hold), YawDeg(gC.holdRotation),
            gSettings.momentCarry ? "the track carries him, the view goes with him"
            : gSettings.momentView ? "the track moves his pawn, hidden; the view is the player's and walks to him"
            : "its move of him is withheld, the stick walks him");
    } else if (gMoment.provisional) {
        // Begun at the cinematic switch: a moment once a track moves Shepard; over after a quarter of a second if a camera of the
        // scene's own has the view, else after six (the script's delays, black screens and moves before its matinee).
        std::uint64_t const track = authored_moment::LastPlayerTrackMs();
        bool const trackMoved = track != 0 && track + 100 >= gMoment.startMs && now - track <= 500;
        double const since = static_cast<double>(now - gMoment.startMs) / 1000.0;
        cw::Provisional const step = cw::StepProvisional(trackMoved, gOwnCamera, since);
        if (step == cw::Provisional::Wait && since > 0.25 && !gMoment.waitLogged) {
            gMoment.waitLogged = true;
            log::Info("moment: no track yet {:.2f} s after the cinematic switch, and no camera of the scene's own has the view: the view "
                      "stays held (the script's delays and black screens before its matinee; 6 s at most)", since);
        }
        if (step == cw::Provisional::Moment) {
            if (std::string const acted = acted_on::PlayingMatinee(1); !acted.empty()) {
                ++gActedOnMoments;
                gActedOnDeclined = true;
                log::Info("moment: a matinee walks Shepard, but someone acts on him in this cutscene ({}: the acted-on table, the census's "
                          "other-actor kind): the 3D screen", acted);
                EndMomentView(link, "someone acts on Shepard", true);
                return false;
            }
            gMoment.provisional = false;
            gMoment.actedOnMs = now;
            log::Info("moment: a matinee walks Shepard: held in first person at {} facing {:.0f} deg since the cinematic mode began {:.0f} ms "
                      "ago (no flash of the screen); {}", F(gC.hold), YawDeg(gC.holdRotation), static_cast<double>(now - gMoment.startMs),
                gSettings.momentCarry ? "the track carries him, the view goes with him"
                : gSettings.momentView ? "the track moves his pawn, hidden; the view is the player's and walks to him"
                : "its move of him is withheld, the stick walks him");
        } else if (step == cw::Provisional::NotOne) {
            std::string const acted = acted_on::PlayingMatinee(1);
            bool const hidden = gActorHidden.ReadBool(pawn).value_or(false);
            if (!cw::WatchCutscene(gSettings.watch, hidden, !acted.empty())) {
                if (gSettings.watch) {
                    log::Info("moment: no track walks Shepard, and the cutscene is not watched in first person ({}): the 3D screen",
                        hidden ? "Shepard's pawn is hidden" : "someone acts on him: " + acted);
                }
                EndMomentView(link, gOwnCamera ? "a camera of the scene's own took the view" : "6 s without one", true);
                return false;
            }
            gMoment.provisional = false;
            gMoment.actedOnMs = now;
            ++gMomentsWatched;
            log::Info("moment: no track walks Shepard ({}): watched in first person where the player stands (worldWatch = 1; the scene's "
                      "camera ignored, the stick walks)", gOwnCamera ? "a camera of the scene's own has the view" : "6 s");
        }
    }
    // Held: a matinee where someone acts on him that starts later in the cutscene ends the hold for the 3D screen.
    if (!gMoment.provisional && now - gMoment.actedOnMs >= 1000) {
        gMoment.actedOnMs = now;
        if (std::string const acted = acted_on::PlayingMatinee(1); !acted.empty()) {
            ++gActedOnMoments;
            gActedOnDeclined = true;
            log::Info("moment: someone acts on Shepard in a matinee that began during the held cutscene ({}: the acted-on table): the "
                      "rest on the 3D screen", acted);
            EndMomentView(link, "someone acts on Shepard", true);
            return false;
        }
    }
    RideBase(pawn);  // a lift under him carries the view and every place the moment keeps
    if (cinematic || directed) {
        gMoment.cinematicMs = now;
    } else if (!(mode && *mode == 0 && now - gMoment.cinematicMs < 1000)) {
        return false;  // the cinematic mode is over (the caller ends the view)
    }
    if (!gMoment.provisional) {
        StepShownEarly();  // the scene ahead shown as the walk begins (cw::ShownEarlyFor's table)
    }
    // The script moved Shepard: the track carrying him (small steps: the view goes with him), a teleport, or the matinee
    // putting him back at its end (a jump).
    if (auto const at = player::Location(pawn)) {
        ik::Vec3 const here = V(*at);
        double const step = Dist(here, gMoment.pawnAt);
        // A ride (Eden Prime's tram: 0.3-0.45 m a tick): steps past a jump, one after another, carry the view with him, detached
        // or not (the player can't walk after a train); a lone step past a jump is a teleport (below).
        bool const ride = cw::IsRideStep(step, gMoment.lastStepUnits, kJumpUnits);
        gMoment.lastStepUnits = step > 0.01 ? step : 0.0;
        if (step > 0.01 && (step <= kJumpUnits || ride)) {
            if (!gC.detached || ride) {  // (detached on foot: the view is the player's own, wherever the pawn is moved)
                gC.hold = gC.hold + (here - gMoment.pawnAt);
                if (gC.detached) {
                    gC.detachedAt = gC.detachedAt + (here - gMoment.pawnAt);
                }
                gMoment.carriedUnits += step;
            }
            if (ride) {
                gMoment.rideUnits += step;
                if (!gMoment.rideLogged) {
                    gMoment.rideLogged = true;
                    log::Info("moment: the track carries Shepard {:.2f} m a tick, tick after tick: a ride, the view rides with him{}", step / kUnitsPerMeter,
                        gC.detached ? " (kept where it is beside him)" : "");
                }
            }
            gMoment.pawnAt = here;
        }
        // Parked at the level's origin (both of ME1's remote cutscenes, the comm room's transmission and Ashley's introduction,
        // as ME2's cutscenes do: research/le2-conversations-in-world.md 6.2): a parking place while the camera films the scene
        // elsewhere, never a place to go. The view stays where the player stands (it went there: the clouds over Eden Prime,
        // 2026-11-22); what the camera films decides the rest (StepRemoteShot).
        bool const parked = std::abs(here.x) + std::abs(here.y) + std::abs(here.z) < 1.0;
        if (parked != gMoment.parked) {
            gMoment.parked = parked;
            log::Info("moment: the script {} Shepard at the level's origin{}", parked ? "parked" : "took back",
                parked ? std::format(" ({:.0f} m from the player): a parking place, the view stays where the player stands",
                             Dist(here, gC.hold) / kUnitsPerMeter)
                       : std::string(": his moves count again"));
        }
        if (!parked && Dist(here, gMoment.pawnAt) > kJumpUnits) {
            cw::OpeningFacts facts;
            facts.known = true;
            facts.markUnits = std::hypot(here.x - gMoment.pawnAt.x, here.y - gMoment.pawnAt.y);
            facts.riseUnits = here.z - gMoment.pawnAt.z;
            facts.sightToMark = InSight(pawn, gC.hold, here + ik::Vec3{0.0, 0.0, 60.0});
            facts.floorAtMark = FloorZ(pawn, here).has_value();
            // Under the game's fade to black the view goes with him, whatever the distance (worldBlackMoves; the owner,
            // 2026-11-16: a walk to him left the player outside the elevator the script had put Shepard in), but in a
            // curated walk (the Council's), built for the player to walk on to him.
            bool const black = gSettings.blackMoves && UnderGameBlack();
            bool const curated = black && MomentCurated();
            facts.coveredByBlack = black && !curated;
            cw::Opening rule = cw::DecideOpening(facts, cw::OpeningRule::Auto);
            if (facts.coveredByBlack && rule == cw::Opening::Stay) {
                rule = cw::Opening::Cut;  // (a step under black is still the script's move: the view goes with him)
            }
            if (facts.coveredByBlack) {
                ++gMoment.blackFollowed;
            } else if (curated) {
                log::Info("moment: the script moved Shepard under the game's fade to black in a curated walk ({}): the player walks on to him",
                    gMoment.trackPath);
                gMomentBlackMove = here;  // the floor marker's black-move source there (StepMomentMarker)
                log::Info("convo: marker: moment: under the game's fade to black the script put Shepard {:.2f} m from the player in a curated "
                          "walk: a marker there", std::hypot(here.x - (gC.detached ? gC.detachedAt : gMoment.pawnAt).x,
                              here.y - (gC.detached ? gC.detachedAt : gMoment.pawnAt).y) / kUnitsPerMeter);
            }
            if (rule != cw::Opening::Cut) {
                // The same space: nothing is cut, and Shepard stays where the script put him. What follows may count on it in
                // this very tick: at the council the place streams the chamber's chunk in and the event that starts the
                // ceremony is fired once (put back to walk there himself, a player who had not walked far enough during the
                // walk got no ceremony at all: found on the fake headset, 2026-11-10; the owner had walked the whole way). His
                // pawn is hidden there and the player's view stays where it is and walks to him: the stick, or guided after
                // worldWalkInS, as in a walk-in by the view (cw::WalkInWay::View); on arrival the two are one again.
                ++gMoment.putBack;
                gMoment.wanted = here;
                gMoment.wantedMs = now;
                gMoment.viewWalk = true;
                gC.wantedMark = here;
                if (!gC.detached) {
                    gC.detached = true;
                    gC.detachedAt = gMoment.pawnAt;
                    HidePawn(pawn, true);
                }
                gMoment.pawnAt = here;
                log::Info("moment: the script moved Shepard {:.2f} m ({:+.2f} m up, {}): the same space, no cut; he stays there, hidden, and "
                          "the player's view walks to him from {} (the stick, or guided after {:.0f} s)",
                    facts.markUnits / kUnitsPerMeter, facts.riseUnits / kUnitsPerMeter, facts.sightToMark ? "in sight" : "out of sight",
                    F(gC.detachedAt), gSettings.walkInS);
            } else {
                // The view goes with him, at the same place relative to him and facing his way there (2026-11-11, Noveria's
                // double homicide: the view kept the facing it had at Anoleis's desk and came out of the dip a hand's breadth
                // from a wall; turned, but not its offset, it stood half a metre behind his back): the offset turns with the facing.
                ik::Vec3 const base = gC.detached ? gC.detachedAt : gMoment.pawnAt;
                gMoment.beforeJumpHold = gC.hold;
                gMoment.beforeJumpRotation = gC.holdRotation;
                gMoment.beforeJumpFeet = base;
                gMoment.beforeJumpMs = now;
                ik::Vec3 offset = gC.hold - base;
                double const before = YawDeg(gC.holdRotation);
                if (auto const rot = player::Rotation(pawn)) {
                    gC.holdRotation = {0, ToUnits(YawDeg(*rot)), 0};
                }
                double const turn = (YawDeg(gC.holdRotation) - before) / kRadToDeg;
                offset = {offset.x * std::cos(turn) - offset.y * std::sin(turn), offset.x * std::sin(turn) + offset.y * std::cos(turn), offset.z};
                gC.hold = here + offset;
                if (gC.detached) {
                    gC.detached = false;
                    gC.wantedMark.reset();
                    gMoment.wanted.reset();
                    gMoment.viewWalk = false;
                    HidePawn(pawn, false);
                }
                gMoment.pawnAt = here;
                ++gMoment.cuts;
                ++gC.cut;
                log::Info("moment: the script moved Shepard {:.2f} m ({:+.2f} m up, {}): {}, the view goes with him under a dip, "
                          "facing his way there ({:.0f} deg, was {:.0f})",
                    facts.markUnits / kUnitsPerMeter, facts.riseUnits / kUnitsPerMeter, facts.sightToMark ? "in sight" : "out of sight",
                    facts.coveredByBlack ? "under the game's fade to black" : "another composition", YawDeg(gC.holdRotation), before);
            }
        }
    }
    StepAwayBody(pawn, deltaSeconds);  // his authored body never apart from the player (research/76)
    if (StepRemoteShot(pawn, now, deltaSeconds) && gSettings.remoteScreen && !gMoment.provisional) {
        DeclineRemote(link, pawn, now, std::format("the game's camera films a place more than {:.0f} m from Shepard and from the player",
            gSettings.remoteShotM));
        return false;
    }
    // A withheld track: where it has him is where the script has him. While it runs he walks as he likes; when it lets him
    // go (the matinee is over) and the script has not said otherwise, that place is where he is wanted, as after a teleport:
    // what follows may count on him being there (a door closed behind him, a trigger he was carried through).
    if (gC.detached && gSettings.momentView && !gMoment.provisional) {
        // The view's own walk: Shepard is where the script has him, hidden; where he is is where the player is wanted, and
        // the view joins him only once the track has let him rest.
        HidePawn(pawn, true);
        gC.wantedMark = gMoment.pawnAt;
        TrailAdd(gMoment.pawnAt);
        std::uint64_t const track = authored_moment::LastPlayerTrackMs();
        // (a walk we paused rests too, but goes on: the view never joins it there, or the track would carry the player)
        gC.noJoin = (track != 0 && now >= track && now - track <= 500) || gWalkAlong.pausedByUs;
        if (!gMoment.viewWalk) {
            gMoment.viewWalk = true;
            gMoment.wanted = gMoment.pawnAt;
            gMoment.wantedMs = now;
        } else if (gMoment.wanted) {
            gMoment.wanted = gMoment.pawnAt;
        }
    }
    if (!gSettings.momentCarry && !gSettings.momentView) {
        float place[3];
        std::uint64_t ms = 0;
        if (authored_moment::PlayerTrackPlace(place, &ms) && ms >= gMoment.startMs) {
            if (now - ms <= 500) {
                gMoment.trackAt = ik::Vec3{place[0], place[1], place[2]};
                gMoment.trackEnded = false;
            } else if (gMoment.trackAt && !gMoment.trackEnded) {
                gMoment.trackEnded = true;
                if (!gMoment.wanted && Dist(*gMoment.trackAt, gMoment.pawnAt) > 150.0) {
                    gMoment.wanted = *gMoment.trackAt;
                    gMoment.wantedMs = now;
                    gC.wantedMark = *gMoment.trackAt;
                    log::Info("moment: the track let Shepard go {:.2f} m from where it had him ({}): he is wanted there and walks (carried after {:.0f} s)",
                        Dist(*gMoment.trackAt, gMoment.pawnAt) / kUnitsPerMeter, F(*gMoment.trackAt), gSettings.momentPatienceS);
                }
            }
        }
    }
    // Where the script wants him: there when he has walked within a step of it, or carried once the wait is over (or at
    // once with worldMoments = carry), in a straight line at worldMomentCarryMS; then he stands exactly there, as its
    // teleport would have put him.
    if (gMoment.wanted && gMoment.viewWalk) {
        if (!gC.detached) {  // MovePlayer brought the view to him
            ++gMoment.arrivals;
            log::Info("moment: the player's view reached Shepard where the script has him ({})", F(*gMoment.wanted));
            gMoment.wanted.reset();
            gMoment.viewWalk = false;
        }
    } else if (gMoment.wanted) {
        ik::Vec3 const to = *gMoment.wanted - gMoment.pawnAt;
        double const left = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
        double const flat = std::hypot(to.x, to.y);
        bool const close = flat <= 150.0;
        bool const waited = static_cast<double>(now - gMoment.wantedMs) / 1000.0 >= gSettings.momentPatienceS;
        if (close || waited || gSettings.momentCarry) {
            double const step = gSettings.momentCarryMS * kUnitsPerMeter * std::clamp(deltaSeconds, 0.0, 0.1);
            ik::Vec3 const next = left <= step ? *gMoment.wanted : gMoment.pawnAt + to * (step / left);
            if (PutAt(pawn, next)) {
                gC.hold = gC.hold + (next - gMoment.pawnAt);
                gMoment.carriedUnits += Dist(next, gMoment.pawnAt);
                gMoment.pawnAt = next;
            } else if (PutAt(pawn, *gMoment.wanted)) {
                // Something in the straight line: the last resort, there at once under a dip.
                gC.hold = gC.hold + (*gMoment.wanted - gMoment.pawnAt);
                gMoment.pawnAt = *gMoment.wanted;
                ++gMoment.cuts;
                ++gC.cut;
                log::Info("moment: the way to where the script wants Shepard is blocked: put there under a dip");
            }
            if (Dist(gMoment.pawnAt, *gMoment.wanted) < 1.0) {
                ++gMoment.arrivals;
                log::Info("moment: Shepard is where the script wants him ({}): {}", F(*gMoment.wanted),
                    close && !waited && !gSettings.momentCarry ? "he walked there" : "carried there");
                gMoment.wanted.reset();
                gC.wantedMark.reset();
            }
        }
    }
    gMomentShepardAt = gMoment.pawnAt;
    std::optional<engine::TrackingFrame> frame;
    vr::host_view::State const view = vr::host_view::Latest();
    // The held view's height: the floor lock's on foot (research/69 item 50; the moments too since 2026-11-30).
    StepHeldHeight(pawn, gPov.location != nullptr && now - gPov.pointerMs < 500, view);
    if (view.valid && gInWorld) {
        frame = engine::FromCameraView(engine::UnrealVector{gC.hold.x, gC.hold.y, gC.hold.z},
            engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll}, {view.lookPitch, view.lookYaw, 0},
            {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
        if (view.centreValid) frame->headWorld.z = view.centreZ;
        NoteViewOffset(view);
        MovePlayer(pawn, *frame, view, deltaSeconds);
    } else if (gFoot.frame) {
        frame = gFoot.frame;
        frame->headWorld.x += gC.hold.x - gFoot.location.x;
        frame->headWorld.y += gC.hold.y - gFoot.location.y;
        frame->headWorld.z += gC.hold.z - gFoot.location.z;
        MovePlayer(pawn, *frame, view, deltaSeconds);
    }
    if (auto const at = player::Location(pawn)) {
        gMoment.pawnAt = V(*at);  // after his own step
    }
    if (frame) {
        view_anchor::Hold(frame, HeldFloorView(pawn));
        gHeld = true;
    }
    gDrawnEyes = frame ? std::optional<ik::Vec3>{ik::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z}} : std::nullopt;
    if (!gMoment.provisional) {
        // The player's head drives Shepard while the view is with him (cw::StepHeadDrive; research/69 item 45).
        StepHeadDrive("moment", gMoment.number, pawn, frame.has_value() && !gC.detached, SeatHolding(), gCutBase + gC.cut);
    }
    if (!gMoment.provisional) {
        DofOff();  // the matinee's camera focuses for its own shot: from the player's place it blurred people at random
        // The track walks Shepard's pawn, hidden, while the view stays the player's: every look at him follows the pawn
        // (research/69 "Heads at the drawn eyes": the moments).
        StepEyes();
        StepWalkAlongTick(deltaSeconds);
        if (gFollowShepard && GetTickCount64() - gFollowMs >= 500) {
            gFollowMs = GetTickCount64();
            StartSteer("following Shepard's walk (mevr convo follow)", gMoment.pawnAt);
        }
        if (gSettings.stances || gStancesOverride.value_or(false)) {
            if (!gC.stanceBegin) {
                gC.stanceBegin = true;
                log::Info("moment: {}", WriteStance("moment-begin"));
            } else if (Seconds() - gC.stanceAtS >= 1.5) {
                log::Info("moment: {}", WriteStance("moment"));
            }
        }
    }
    cw::State state = MomentState(now);
    StepMomentMarker(state, pawn, frame, deltaSeconds);  // the floor marker where Shepard's walk ends (cw::StepMarker)
    link.publish(&state);
    gPublished = true;
    ++gWorldTicks;
    if (!gInWorld) {
        gInWorld = true;
        log::Info("moment: in the world: the view held at {} (yaw {:.0f}); arm IK and body follow {}", F(gC.hold), YawDeg(gC.holdRotation),
            frame ? "on" : "waiting for the host's world view");
    }
    // The on-foot record stays fresh: the conversation that follows opens from where the player stands.
    gFoot.location = EnginePoint(gC.hold);
    gFoot.rotation = gC.holdRotation;
    gFoot.pawn = EnginePoint(gC.detached ? gC.detachedAt : gMoment.pawnAt);  // where the player's feet are
    gFoot.have = true;
    gFoot.ms = now;
    SetStatus(std::format("{{\"on\": true, \"world\": true, \"moment\": {}, \"held\": [{:.1f}, {:.1f}, {:.1f}], \"putBack\": {}, \"cuts\": {}}}",
        gMoment.number, gC.hold.x, gC.hold.y, gC.hold.z, gMoment.putBack, gMoment.cuts));
    return true;
}

// ---- Stances from above (research/69 "Stances from above", 2026-11-12; the owner: "capture the conversational stances from a
// top/bottom view so that we can more easily judge the conversations") --------------------------------------------------------
// `mevr convo stance [tag]`, or by itself with `mevr convo stances on` / [Cinematics] worldStances = 1 (after the opening, after
// each walk, at the end): where everyone stands, faces and looks, who walks where, the circle, the squad's held places, the
// player's boundary, and a scan of what stands around them (rays at knee and chest height) to
// %LOCALAPPDATA%\MEVR\stances\<stamp>-<number>-<conversation>-<tag>.json; tools/conversation-stance.py draws them from above.
// `mevr convo ahead`: what still has to move in this scene (people walking now; people of the dialogue who would walk in when
// their lines come; the squad's formation not yet asked for), so a test can stop a scene where nothing will.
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

std::string DisplayName(ue3::Object* actor) {
    if (auto const it = gC.names.find(actor); it != gC.names.end()) {
        return it->second;
    }
    for (squad_weapons::MemberView const& m : squad_weapons::Members()) {
        if (m.pawn == actor && !m.name.empty()) {
            return m.name;
        }
    }
    if (actor != nullptr && (actor == gC.playerPawn)) {
        return "Shepard";
    }
    return ShortName(actor);
}

// The distance (units) a level-geometry ray goes before it hits something, or -1.
double RayUnits(ue3::Object* tracer, ik::Vec3 const& from, ik::Vec3 const& to) {
    ue3::Function* const fn = gTrace.Get();
    if (fn == nullptr || tracer == nullptr) {
        return -1.0;
    }
    ue3::Params p(ue3::runtime::Get(), fn);
    if (!p.Valid()) {
        return -1.0;
    }
    p.Set("TraceStart", EnginePoint(from));
    p.Set("TraceEnd", EnginePoint(to));
    p.SetBool("bTraceActors", false);
    if (!ue3::runtime::Call(tracer, fn, p) || p.Return<ue3::Object*>().value_or(nullptr) == nullptr) {
        return -1.0;
    }
    auto const hit = p.Get<ue3::Vector>("HitLocation");
    return hit ? Dist(V(*hit), from) : -1.0;
}

struct Ahead {
    std::vector<std::string> now;    // walking (or about to) now
    std::vector<std::string> later;  // would walk when their lines come
};

Ahead MovementAhead(ue3::Object* pawn) {
    Ahead out;
    ik::Vec3 const player = gC.hold;
    for (Stay const& st : gStay) {
        if (st.walk.Phase() == cw::WalkPhase::Walking) {
            out.now.push_back(std::format("{} walks ({:.1f} m to go)", DisplayName(st.actor), Dist(st.place, WalkPoint(st.walk.Wanted())) / kUnitsPerMeter));
        } else if (st.walk.Phase() == cw::WalkPhase::Waiting) {
            out.now.push_back(std::format("{} sets off soon", DisplayName(st.actor)));
        }
    }
    if (!CircleOn()) {
        return out;  // staged (the stage's own places), or not in the world: nobody is walked by the circle
    }
    if (gSettings.squadGather && !gC.squadGathered) {
        out.now.push_back("the squad's formation");
    }
    ue3::Object* const conv = gC.object;
    if (!gC.graphRead) {
        gC.graphRead = true;
        gC.graph = ReadGraph(conv);
    }
    int const entry = gCurrentEntry.Read<int>(conv).value_or(-1);
    ue3::Object* const owner = gOwner.Read<ue3::Object*>(conv).value_or(nullptr);
    cw::CircleSettings const& cs = gSettings.circleSettings;
    for (cw::Upcoming const& u : cw::UpcomingPeople(gC.graph, entry, 100000)) {
        ue3::Object* const actor = PersonOfIndex(conv, pawn, u.index);
        if (actor == nullptr || actor == pawn || actor == gC.playerPawn || !ue3::runtime::IsAlive(actor) ||
            gActorHidden.ReadBool(actor).value_or(false) || (actor == owner && cs.ownerAlwaysStays)) {
            continue;
        }
        auto const st = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& s) { return s.actor == actor; });
        if (st == gStay.end() || st->walk.Phase() != cw::WalkPhase::Idle) {
            continue;
        }
        bool const joined = std::any_of(gC.circle.members.begin(), gC.circle.members.end(),
            [&](cw::ConversationCircle::Member const& m) { return m.id < static_cast<int>(gC.circleActors.size()) && gC.circleActors[m.id] == actor; });
        double const away = std::hypot(st->place.x - player.x, st->place.y - player.y);
        std::string notWalker;
        if (joined || away <= cs.inRangeUnits || away > cs.maxWalkUnits || !CanWalk(*st, notWalker)) {
            continue;
        }
        out.later.push_back(std::format("{} ({} lines on, {:.1f} m away)", DisplayName(actor), u.linesAway, away / kUnitsPerMeter));
    }
    return out;
}

std::string AheadLine(Ahead const& a) {
    if (a.now.empty() && a.later.empty()) {
        return "movement ahead: none";
    }
    std::string out = "movement ahead:";
    for (std::string const& s : a.now) {
        out += " now " + s + ";";
    }
    for (std::string const& s : a.later) {
        out += " later " + s + ";";
    }
    out.pop_back();
    return out;
}

std::string WriteStance(std::string const& tag) {
    // A moment (a matinee walking Shepard's hidden pawn while the view stays the player's) has no conversation: its people are
    // everyone shown within 20 m, Shepard's pawn among them where the track has him.
    bool const moment = !gC.on && MomentViewOn();
    if (!moment && (!gC.on || gC.object == nullptr || !ue3::runtime::IsAlive(gC.object))) {
        return "stance: no conversation";
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::BioPawn(controller) : nullptr;
    ue3::Object* const shep = ShepardPawn();
    ue3::Object* const tracer = pawn != nullptr ? pawn : shep;
    ue3::Object* const conv = gC.object;
    ue3::Object* const speaker = conv != nullptr ? gSpeaker.Read<ue3::Object*>(conv).value_or(nullptr) : nullptr;
    ue3::Object* const listener = conv != nullptr ? gListener.Read<ue3::Object*>(conv).value_or(nullptr) : nullptr;
    ue3::Object* const owner = conv != nullptr ? gOwner.Read<ue3::Object*>(conv).value_or(nullptr) : nullptr;
    ik::Vec3 const player = gC.hold;
    ik::Vec3 const eyes = PlayerEyes();
    double const playerYaw = YawDeg(gC.holdRotation);
    // Shepard's head bone: where every look at "Shepard" aims (the game's, rank 99999, and ours) unless the eyes stand in.
    std::optional<Head> const shepardHead = shep != nullptr && ue3::runtime::IsAlive(shep) ? HeadOf(shep) : std::nullopt;
    auto const bodyDrawnAgo = DrawnAgoS(player::Mesh(pawn));  // the player's body: seconds since a view drew it
    std::vector<Tracked> who = gC.actors;
    std::string name = gC.name;
    if (moment) {
        who.clear();
        for (ue3::Object* const o : NearPawns(eyes, 2000.0, 24)) {
            Tracked t;
            t.actor = o;
            t.name = ShortName(o);
            if (auto const at = player::Location(o)) {
                t.start = V(*at);
            }
            who.push_back(t);
        }
        if (shep != nullptr && ue3::runtime::IsAlive(shep)) {
            Tracked t;
            t.actor = shep;
            t.name = ShortName(shep);
            t.start = gMoment.pawnAt;
            who.push_back(t);
        }
        if (std::string const named = authored_moment::PlayerTrackMatinee(); !named.empty() && gMoment.matinee.empty()) {
            gMoment.matinee = named;
        }
        std::string const& matinee = gMoment.matinee;
        name = "moment_" + (matinee.empty() ? std::to_string(gMoment.number) : matinee);
        std::replace(name.begin(), name.end(), '.', '_');  // (the file takes the name after its last dot)
    }
    std::string people;
    ik::Vec3 sum = player;
    int counted = 1;
    for (Tracked const& t : who) {
        if (t.actor == nullptr || !ue3::runtime::IsAlive(t.actor)) {
            continue;
        }
        auto const at = player::Location(t.actor);
        auto const rot = player::Rotation(t.actor);
        if (!at || !rot) {
            continue;
        }
        bool const isShepard = t.actor == shep || t.actor == pawn;
        auto const st = std::find_if(gStay.begin(), gStay.end(), [&](Stay const& s) { return s.actor == t.actor; });
        std::string walk = "null";
        if (st != gStay.end() && st->walk.Phase() != cw::WalkPhase::Idle) {
            // (`kind` and `from` since lane ME1CONT: tools/scene_audit.py's owner-walked reads them, as the sequels' records')
            walk = std::format("{{\"phase\": \"{}\", \"to\": {}, \"kind\": \"{}\", \"from\": {}}}",
                st->walk.Phase() == cw::WalkPhase::Walking ? "walking" : "waiting", P3(WalkPoint(st->walk.Wanted())), st->walkKind,
                P3(st->walkFrom));
        }
        auto const head = HeadOf(t.actor);
        bool const squad = IsSquad(t.actor);
        std::string role = t.actor == speaker || (isShepard && (speaker == pawn || speaker == shep)) ? "speaker"
                         : t.actor == listener || (isShepard && (listener == pawn || listener == shep)) ? "listener" : "bystander";
        std::string hold = "null";
        for (Convo::SquadHold const& h : gC.squadHolds) {
            if (h.pawn == t.actor) {
                if (void* const entry = SquadEntry(PlayerSquad(pawn), t.actor)) {
                    if (auto const heldAt = gSquadMemberHold.Read<ue3::Vector>(entry)) {
                        hold = P3(V(*heldAt));
                    }
                }
            }
        }
        std::string notWalker;
        bool const walker = st != gStay.end() && CanWalk(*st, notWalker);
        // The head: where its face points (the head bone's first axis: 12 degrees off Shepard's eyes for Khalisah looking at
        // him, 2026-11-10's log), the game's own look-at target and where its look-at chain aims in the world, and how far the
        // face is off the player's eyes and off Shepard's head when his body stands away from the player.
        // "You" is where the player's eyes are drawn (`eyes`), not the held place (the game's camera, 0.43 m ahead of them).
        std::string heading = "null";
        if (head) {
            ik::Vec3 const f = head->axis[0];
            double const toYou = AngleDeg(f, eyes - head->at);
            heading = std::format("{{\"yaw\": {:.0f}, \"pitch\": {:.0f}, \"toYouDeg\": {:.0f}, \"toHeldDeg\": {:.0f}",
                std::atan2(f.y, f.x) * kRadToDeg, std::atan2(f.z, std::hypot(f.x, f.y)) * kRadToDeg, toYou, AngleDeg(f, player - head->at));
            if (!isShepard && shepardHead) {
                heading += std::format(", \"toShepardDeg\": {:.0f}", AngleDeg(f, shepardHead->at - head->at));
            }
            heading += "}";
        }
        std::string gameLook = "null";
        if (!isShepard) {
            ue3::Object* const lookData = gPawnLookData.Read<ue3::Object*>(t.actor).value_or(nullptr);
            if (lookData != nullptr && ue3::runtime::IsAlive(lookData)) {
                ue3::Object* const target = gLookDataTarget.Read<ue3::Object*>(lookData).value_or(nullptr);
                std::string aim = "null";
                if (auto const controllers = gLookControllers.ElementsOf(lookData, 32);
                    controllers && controllers->count > 0 && controllers->stride == static_cast<std::int32_t>(sizeof(void*))) {
                    ue3::Object* const link = *static_cast<ue3::Object**>(controllers->At(controllers->count - 1));
                    if (link != nullptr && ue3::runtime::IsAlive(link)) {
                        if (auto const p = gLookTargetLocation.Read<ue3::Vector>(link)) {
                            aim = P3(V(*p));
                        }
                    }
                }
                gameLook = std::format("{{\"target\": \"{}\", \"rank\": {}, \"aim\": {}}}",
                    target != nullptr ? JsonText(target == gEyes ? std::string("you") : target == shep || target == pawn ? std::string("Shepard") : DisplayName(target)) : std::string(),
                    gLookDataRank.Read<std::int32_t>(lookData).value_or(0), aim);
            }
        }
        // Drawn (research/69 "Obvious bugs, measured"): seconds since a view drew its mesh, and whether the player can see its
        // head (in view, a clear line from the eyes, within 12 m): someone in sight must be drawn.
        auto const drawnAgo = DrawnAgoS(player::Mesh(t.actor));
        bool const inSight = !isShepard && head && Dist(head->at, eyes) <= 1200.0 && InHeadView(head->at).value_or(false) &&
                             LineOfSight(tracer, eyes, head->at);
        people += std::format("{}\n  {{\"name\": \"{}\", \"id\": \"{}\", \"at\": {}, \"yaw\": {:.0f}, \"head\": {}, \"start\": {}, "
                              "\"role\": \"{}\", \"owner\": {}, \"squad\": {}, \"shepard\": {}, \"hidden\": {}, \"walks\": {}, "
                              "\"walk\": {}, \"held\": {}, \"looksAt\": \"{}\", \"face\": {}, \"gameLook\": {}, \"inSight\": {}, \"drawnAgoS\": {}, "
                              "\"light\": {}}}",
            people.empty() ? "" : ",", JsonText(DisplayName(t.actor)), JsonText(t.name), P3(V(*at)), YawDeg(*rot),
            head ? P3(head->at) : std::string("null"), P3(t.start), role, t.actor == owner ? "true" : "false", squad ? "true" : "false",
            isShepard ? "true" : "false", gActorHidden.ReadBool(t.actor).value_or(false) ? "true" : "false",
            walker ? "true" : "false", walk, hold,
            st != gStay.end() && st->lookOurs != nullptr ? JsonText(DisplayName(st->lookOurs)) : std::string(), heading, gameLook,
            inSight ? "true" : "false", drawnAgo ? std::format("{:.2f}", std::min(*drawnAgo, 600.0)) : std::string("null"),
            scene_lighting::LightJson(t.actor));  // the judge's `relit` (ME1 has no director's track: what relights them, measured)
        if (!isShepard && Dist(V(*at), player) < 1500.0) {
            sum = sum + V(*at);
            ++counted;
        }
    }
    // Everyone else standing near (not of the conversation: Kirrahe's troops before his speech), within 20 m of the player.
    std::string others;
    {
        int listed = 0;
        for (ue3::Object* const o : LivePawns(WorldOf(tracer))) {
            if (listed >= 64) {
                break;
            }
            if (o == pawn || o == shep || !player::IsBioPawn(o) || gActorHidden.ReadBool(o).value_or(true) ||
                std::any_of(who.begin(), who.end(), [&](Tracked const& t) { return t.actor == o; })) {
                continue;
            }
            auto const at = player::Location(o);
            auto const rot = player::Rotation(o);
            if (!at || !rot || Dist(V(*at), player) > 2000.0) {
                continue;
            }
            others += std::format("{}{{\"name\": \"{}\", \"at\": {}, \"yaw\": {:.0f}}}", others.empty() ? "" : ", ",
                JsonText(DisplayName(o)), P3(V(*at)), YawDeg(*rot));
            ++listed;
        }
    }
    gC.stanceSeen.clear();
    for (Tracked const& t : who) {
        if (t.actor != nullptr && ue3::runtime::IsAlive(t.actor)) {
            auto const at = player::Location(t.actor);
            auto const rot = player::Rotation(t.actor);
            if (at && rot) {
                gC.stanceSeen[t.actor] = {V(*at), YawDeg(*rot)};
            }
        }
    }
    gC.stancePlayer = eyes;
    // What stands around them: rays from the middle of the group at knee and chest height, every 2 degrees, out to 12 m.
    ik::Vec3 const middle = sum * (1.0 / counted);
    double const floor = FloorZ(tracer, {middle.x, middle.y, player.z}).value_or(player.z - 160.0);
    std::string walls;
    constexpr double kHeights[] = {45.0, 130.0};
    constexpr int kRays = 180;
    constexpr double kReach = 1200.0;
    for (double h : kHeights) {
        std::string ray;
        for (int i = 0; i < kRays; ++i) {
            double const a = i * (360.0 / kRays) / kRadToDeg;
            ik::Vec3 const from{middle.x, middle.y, floor + h};
            ik::Vec3 const to = from + ik::Vec3{std::cos(a), std::sin(a), 0.0} * kReach;
            double const d = RayUnits(tracer, from, to);
            ray += std::format("{}{:.0f}", i == 0 ? "" : ",", d);
        }
        walls += std::format("{}{{\"heightM\": {:.2f}, \"units\": [{}]}}", walls.empty() ? "" : ", ", h / kUnitsPerMeter, ray);
    }
    std::string circle = "null";
    if (gC.circle.made) {
        std::string members;
        for (cw::ConversationCircle::Member const& m : gC.circle.members) {
            double const a = m.angleDeg / kRadToDeg;
            ik::Vec3 const at = gC.circle.formation ? ik::Vec3{m.at.x, m.at.y, m.at.z}
                : ik::Vec3{gC.circle.centre.x + std::cos(a) * gC.circle.radius, gC.circle.centre.y + std::sin(a) * gC.circle.radius, gC.circle.centre.z};
            ue3::Object* const actor = m.id < static_cast<int>(gC.circleActors.size()) ? gC.circleActors[m.id] : nullptr;
            members += std::format("{}{{\"name\": \"{}\", \"at\": {}}}", members.empty() ? "" : ", ", JsonText(DisplayName(actor)), P3(at));
        }
        std::string places;
        for (int i = 0; i < static_cast<int>(gC.circle.places.size()); ++i) {
            cw::Vec3 const p = cw::PlacePoint(gC.circle, i, gC.circle.centre.z);
            places += std::format("{}{}", places.empty() ? "" : ", ", P3({p.x, p.y, p.z}));
        }
        std::string plan;
        for (cw::ConversationCircle::Planned const& q : gC.circle.plan) {
            ue3::Object* const actor = q.id < static_cast<int>(gC.circleActors.size()) ? gC.circleActors[static_cast<std::size_t>(q.id)] : nullptr;
            plan += std::format("{}{{\"name\": \"{}\", \"role\": \"{}\", \"place\": {}}}", plan.empty() ? "" : ", ",
                JsonText(DisplayName(actor)), cw::Name(static_cast<cw::FormationRole>(q.role)), q.place);
        }
        circle = std::format("{{\"centre\": {}, \"radius\": {:.0f}, \"people\": {}, \"formation\": {}, \"shape\": \"{}\", "
                             "\"innerPlaces\": {}, \"places\": [{}], \"plan\": [{}], \"members\": [{}]}}",
            P3({gC.circle.centre.x, gC.circle.centre.y, gC.circle.centre.z}), gC.circle.radius, gC.circle.people,
            gC.circle.formation ? "true" : "false", JsonText(gC.circle.shape), gC.circle.innerPlaces, places, plan, members);
    }
    Ahead const ahead = moment ? Ahead{} : MovementAhead(pawn);
    std::string aheadNow, aheadLater;
    for (std::string const& s : ahead.now) aheadNow += std::format("{}\"{}\"", aheadNow.empty() ? "" : ", ", JsonText(s));
    for (std::string const& s : ahead.later) aheadLater += std::format("{}\"{}\"", aheadLater.empty() ? "" : ", ", JsonText(s));
    ik::Vec3 const boundary = gC.boundaryAt.value_or(player);
    std::string const json = std::format(
        "{{\"conversation\": \"{}\", \"number\": {}, \"tag\": \"{}\", \"seconds\": {:.1f}, \"staged\": {}, \"authored\": {}, \"opening\": \"{}\", "
        "\"entry\": {}, \"line\": \"{}\", \"unitsPerMeter\": {:.0f}, \"walkAlong\": {},\n"
        "\"player\": {{\"at\": {}, \"yaw\": {:.0f}, \"eyes\": {}, \"eyesDrawn\": {}, \"bodyFromEyesM\": {}, \"detached\": {}, \"bodyHiddenBy\": {}, \"headDrive\": {}, \"turnedDeg\": {:.0f}, "
        "\"boundary\": {}, \"boundaryM\": {:.2f}, \"floor\": {:.0f}, \"eyesTarget\": {}, \"sceneWants\": {}, \"steering\": {}, "
        "\"armIk\": \"{}\", \"hands\": {}, \"bodyDrawnAgoS\": {}, \"nearPlane\": {:.0f}, \"walk\": {}}},\n"
        "\"motion\": {},\n\"looks\": {},\n"
        "\"people\": [{}],\n\"others\": [{}],\n\"circle\": {},\n\"walls\": {{\"from\": {}, \"floor\": {:.0f}, \"reach\": {:.0f}, \"scans\": [{}]}},\n"
        "\"ahead\": {{\"now\": [{}], \"later\": [{}]}}}}\n",
        JsonText(name), gC.number, JsonText(tag), Seconds(), gC.staged ? "true" : "false",
        gC.authoredKind.empty() ? std::string("null")
                                : std::format("{{\"kind\": \"{}\", \"members\": \"{}\", \"kept\": {}}}", JsonText(gC.authoredKind),
                                      JsonText(gC.authoredWho), gC.authoredKept ? "true" : "false"),
        moment ? "moment" : gC.world ? cw::Name(gC.opening) : "-",
        conv != nullptr ? gCurrentEntry.Read<int>(conv).value_or(-1) : -1, JsonText(gC.subtitle), kUnitsPerMeter,
        moment ? std::format("{{\"paused\": {}, \"gapM\": {:.2f}, \"beside\": {}, \"line\": {}, \"pauses\": {}, \"pausedS\": {:.1f}}}",
                     gWalkAlong.pausedByUs ? "true" : "false", gWalkAlong.gapUnits / kUnitsPerMeter, gWalkAlong.companions,
                     gWalkAlong.line ? "true" : "false", gWalkAlong.state.pauses, gWalkAlong.state.pausedTotalS)
               : std::string("null"),
        P3(player), playerYaw, P3(eyes), gDrawnEyes ? "true" : "false",
        shepardHead ? std::format("{:.2f}", std::hypot(shepardHead->at.x - eyes.x, shepardHead->at.y - eyes.y) / kUnitsPerMeter) : std::string("null"),
        gC.detached ? "true" : "false", gHd.hid ? "\"head-drive\"" : "null", gHd.drive ? "true" : "false", gC.turnedDeg, P3(boundary), gSettings.moveLeashM, floor, gEyesOn ? "true" : "false",
        gC.sceneWants ? P3(*gC.sceneWants) : std::string("null"), gC.steerTo ? "true" : "false",
        JsonText(arm_ik::Status().substr(0, 40)), arm_ik::HandsJson(),
        bodyDrawnAgo ? std::format("{:.2f}", std::min(*bodyDrawnAgo, 600.0)) : std::string("null"), moment ? -1.0f : gDrawnNear,
        moment ? std::string("null") : WalkJson(), moment ? std::string("null") : ContinuityRecordJson(),
        moment || !gC.on ? std::string("null") : cw::LookAuditJson(gC.audit.looks), people, others, circle, P3(middle), floor, kReach, walls, aheadNow, aheadLater);
    wchar_t buffer[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) {
        return "stance: no LOCALAPPDATA";
    }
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
    std::filesystem::path const file = folder / std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}-{:03}-{}-{}-{}.json", t.wYear, t.wMonth, t.wDay,
        t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, gC.number, safeName, safeTag);
    FILE* out = _wfopen(file.c_str(), L"wb");
    if (out == nullptr) {
        return "stance: could not write " + ini::Utf8(file);
    }
    std::fwrite(json.data(), 1, json.size(), out);
    std::fclose(out);
    gC.stanceAtS = Seconds();
    ++gC.stances;
    return std::format("stance: {} ({}); {}", ini::Utf8(file), tag, AheadLine(ahead));
}

// Whether the scene moved since the last stance: someone of it (or the player) a metre away from where it stood then, or
// turned 40 degrees; the one who moved most named.
std::optional<std::string> MovedSinceStance() {
    std::string who;
    double most = 0.0;
    if (double const d = Dist(PlayerEyes(), gC.stancePlayer); d > 75.0) {
        who = "you";
        most = d;
    }
    for (Tracked const& t : gC.actors) {
        auto const seen = gC.stanceSeen.find(t.actor);
        if (t.actor == nullptr || !ue3::runtime::IsAlive(t.actor) || gActorHidden.ReadBool(t.actor).value_or(false)) {
            continue;
        }
        auto const at = player::Location(t.actor);
        auto const rot = player::Rotation(t.actor);
        if (!at || !rot) {
            continue;
        }
        if (seen == gC.stanceSeen.end()) {
            if (most < 1e6) {
                who = std::format("{}-came", t.name);
                most = 1e6;  // someone new in the scene
            }
            continue;
        }
        double const d = Dist(V(*at), seen->second.first);
        double const turn = std::abs(YawDiffDeg(YawDeg(*rot), seen->second.second));
        double const score = std::max(d > 75.0 ? d : 0.0, turn > 40.0 ? turn * 2.0 : 0.0);
        if (score > most) {
            most = score;
            who = std::format("{}-{}", t.name, d > 75.0 ? "moved" : "turned");
        }
    }
    return who.empty() ? std::nullopt : std::optional<std::string>{who};
}

void StanceTick(ue3::Object* /*pawn*/) {
    if (!(gSettings.stances || gStancesOverride.value_or(false)) || !gC.world) {
        return;
    }
    double const now = Seconds();
    if (!gC.stanceBegin) {
        gC.stanceBegin = true;  // as the scene began: the stage's first placements, the player where he stood
        gC.stanceCut = gC.cut;
        log::Info("convo: {}", WriteStance("begin"));
        return;
    }
    if (!gC.openingDone) {
        return;
    }
    if (gC.cut != gC.stanceCut) {
        gC.stanceCut = gC.cut;
        gC.stanceCutS = now;
    }
    if (gC.stanceCutS >= 0.0 && now - gC.stanceCutS >= 0.6) {
        gC.stanceCutS = -1.0;
        log::Info("convo: {}", WriteStance("after-dip"));
        return;
    }
    if (!gC.stanceOpening && now >= 2.0) {
        gC.stanceOpening = true;
        gC.stanceWanted.clear();
        log::Info("convo: {}", WriteStance("opening"));
        return;
    }
    if (!gC.stanceWanted.empty() && now - gC.stanceAtS >= 1.0) {
        std::string const tag = gC.stanceWanted;
        gC.stanceWanted.clear();
        log::Info("convo: {}", WriteStance(tag));
        return;
    }
    if (now - gC.stanceAtS >= 1.5) {
        if (auto const moved = MovedSinceStance()) {
            log::Info("convo: {}", WriteStance(*moved));
        }
    }
}

// A matinee's own camera fade in a moment held in first person (research/69 item 38, "Obvious bugs, measured"): the walk up to
// the Spectre ceremony fades the camera to black over its cut to Shepard on the stairs (InterpTrackFade: black 5.3-6.9 s), and
// the walk-along pause, which stops the matinee, held it near black for about 10 s. The first-person view never cuts, so the
// fade is not drawn (the camera's bEnableFading cleared each camera update; the matinee sets it again while it plays) and, as
// for the script's black screen, a change it covered in the player's view gets the mod's short dip (MomentDip, ResolveBlack).
void StepMatineeFade(ue3::Object* camera) {
    if (camera == nullptr || !MomentViewOn()) {
        gFadeUp = false;
        gDarkSinceMs = 0;
        gDarkReported = false;
        return;
    }
    float const fade = gCameraFadeAmount.Read<float>(camera).value_or(0.0f);
    bool const fading = gCameraEnableFading.ReadBool(camera).value_or(false);
    // The live check (the audit's `dark-view`): the camera as the frame will draw it (after this handler), faded half or more for
    // half a second in a held moment. With the fade taken off it never fires; `mevr convo matineefade off` is its broken run.
    auto const darkCheck = [&] {
        bool const drawnDark = gCameraEnableFading.ReadBool(camera).value_or(false) && fade >= 0.5f;
        std::uint64_t const nowMs = GetTickCount64();
        gDarkSinceMs = drawnDark ? (gDarkSinceMs != 0 ? gDarkSinceMs : nowMs) : 0;
        if (gDarkSinceMs != 0 && nowMs - gDarkSinceMs >= 500 && !gDarkReported) {
            gDarkReported = true;
            log::Info("convo: audit: dark-view: a camera fade of {:.2f} drawn over the held first-person view for {:.1f} s (a moment)", fade,
                static_cast<double>(nowMs - gDarkSinceMs) / 1000.0);
        }
    };
    if (gMatineeFadeShown) {
        gFadeUp = false;
        darkCheck();
        return;
    }
    if (fading) {
        gCameraEnableFading.WriteBool(camera, false);  // FieldRef journals the bitfield write
        ++gFadesHidden;
    }
    bool const up = fading && fade >= 0.5f;
    if (up && !gFadeUp) {
        bool const watching = MomentDip();
        log::Info("moment: the matinee's camera fade is up ({:.2f}): not drawn in the held first-person view{}", fade,
            watching ? "; a dip from black only if it covers a change in view" : "");
    } else if (!up && gFadeUp) {
        gFadeDownMs = GetTickCount64();
        log::Info("moment: the matinee's camera fade is down again ({} camera updates of it not drawn so far)", gFadesHidden);
    }
    gFadeUp = up;
    darkCheck();
}

} // namespace

// The move track's question, from game/AuthoredMoment's provider (inside the engine's physics step: reads only): the track's
// move of the player's pawn is withheld while a moment's view is up, and from its first call when one can start (the
// cinematic game mode, a fresh place on foot).
void MomentMayStart() {
    std::uint64_t const now = GetTickCount64();
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    auto const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    if (!gSettings.moments || CurrentMode() != cw::Mode::World || gLink.publish == nullptr || gMoment.on || gC.on || !(mode && *mode == 6) ||
        pawn == nullptr || !ue3::runtime::IsAlive(pawn) || !FootFresh(now) || gActedOnDeclined || gRemoteDeclined) {
        return;
    }
    auto const at = player::Location(pawn);
    if (!at) {
        return;
    }
    BeginMomentView(V(*at), now, true);
    cw::State const state = MomentState(now);
    gLink.publish(&state);
    gPublished = true;
    log::Info("moment: the cinematic mode began on foot: the view is held at {} until a track moves Shepard (or a camera of the scene's own takes "
              "the view after 0.25 s, or 6 s pass){}", F(gC.hold),
        state.holdRender != 0 ? "" : " (no camera address yet: the hold begins with the next camera update)");
}

bool MomentViewOn() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return sequel_conversation_world::MomentViewOn();  // the sequels' module is the one there (Mod.cpp)
#else
    return gMoment.on && !gMoment.provisional;
#endif
}

ik::Vec3 gViewAt;            // the held view's place last tick
bool gViewAtValid = false;
double gViewSpeed = 0.0;     // the held view's speed over the floor (units a second)
double gLegsStand = 1.0;     // 1: the legs stand by leg IK; 0: they play the script's walk

BodyAwayState BodyAway() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return sequel_conversation_world::BodyAway();  // the sequels' module is the one there (Mod.cpp): arm IK and the body follower
#else
    BodyAwayState away;
    // The player's head drives Shepard (cw::StepHeadDrive, this tick's answer of the scene's own step; research/69 item 45).
    away.headDrives = gHd.drive && gHd.ms != 0 && GetTickCount64() - gHd.ms < 500;
    // The view held away from the pawn (a scripted walk, a walk-in by the view), and since 2026-11-13 every conversation shown
    // in the world: the body is the player's even where the view stands at Shepard's mark. Before, arm IK there kept to its
    // distance test against his animated head (first person within 0.45 m, third person past 0.75 m): the council hearing's
    // first tick put it 2.5 m off, it fell to the third person and never came back, and Shepard's body stood where the stage
    // had him, up to 5.7 m from the player, for the whole hearing and the two conversations after it (the owner's session,
    // research/69 "The body that stayed at the mark").
    bool const scene = gC.detached || (gC.on && gInWorld && !gBodyAwayOldRule);
    bool const seated = SeatHolding();
    if (!gSettings.bodyWithPlayer || !gC.world || !scene || (gMoment.on && gMoment.provisional)) {
        // A moment whose view rejoined him (the head drive, the view with him): his legs stand under the player too (the owner's
        // rule, 2026-11-20: Shepard's authored animation never plays on the body the player is; research/76 Phase 1 item 2). Before,
        // they kept the matinee's legs once the view joined him.
        if (away.headDrives && gSettings.legsStand) {
            away.legsStand = cw::LegsStandWanted({.withHim = true, .seated = seated}) * gLegsStand;
        }
        return away;
    }
    ue3::Object* const controller = player::Controller();
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    auto const at = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Location(pawn) : std::nullopt;
    if (!at) {
        return away;
    }
    away.on = true;
    away.riseUnits = gC.detached ? gC.detachedAt.z - at->z : 0.0;  // (at the mark, or walked with the pawn: the pawn's floor)
    away.legsStand = gSettings.legsStand && !seated ? gLegsStand : 0.0;  // seated: the seat's legs
    if (!gSeatFollow) {
        away.seatCapture = gSeatPlace.phase == cw::SeatPhase::SittingDown;
        away.seatedBody = cw::SeatedBody(gSeatPlace);
        // Which seat: the conversation's number too (the seat count starts again in every conversation, so the first seat of the
        // next one took the last one's frame, held in game/BodyBase: research/76 section 12), as the sequels' do.
        away.seatSerial = gSeatPlace.seats + 0x10000u * gC.number;
    }
    return away;
#endif
}

// The view's speed, and from it how far the legs stand (BodyAwayState::legsStand): every tick of a scene in the world.
void TrackViewSpeed(double deltaSeconds) {
    bool const scene = (gC.on && gC.world) || gMoment.on;
    if (!scene || deltaSeconds <= 0.0) {
        gViewAtValid = false;
        gLegsStand = 1.0;
        return;
    }
    double speed = 0.0;
    if (gViewAtValid) {
        speed = std::hypot(gC.hold.x - gViewAt.x, gC.hold.y - gViewAt.y) / deltaSeconds;
    }
    gViewAt = gC.hold;
    gViewAtValid = true;
    gViewSpeed += (speed - gViewSpeed) * (std::min)(1.0, deltaSeconds * 10.0);  // units a second, smoothed over a tenth
    double const wanted = cw::LegsStandWanted({.viewAway = true, .viewSpeedUps = gViewSpeed});  // (seated: BodyAway's)
    gLegsStand = cw::StepLegsStand(gLegsStand, wanted, deltaSeconds);
}

// The people shown in the player's view (anywhere but behind him, within 30 m), for what a script's black screen covers.
std::vector<cw::Seen> PeopleInView(ue3::Object* pawn, ik::Vec3 const& eye, double facing) {
    std::vector<cw::Seen> seen;
    for (ue3::Object* const p : LivePawns(WorldOf(pawn))) {
        if (p == pawn || !player::IsBioPawn(p) || gActorHidden.ReadBool(p).value_or(true)) {
            continue;
        }
        if (auto const at = player::Location(p)) {
            if (cw::InView({eye.x, eye.y, eye.z}, facing, {at->x, at->y, at->z}, 110.0, 0.0, 3000.0)) {
                seen.push_back({reinterpret_cast<std::uint64_t>(p), {at->x, at->y, at->z}});
            }
        }
    }
    return seen;
}

// A script's black screen during a held moment, taken down by game/AuthoredMoment: whether the mod dips in its place is
// decided over the next ticks, by what the black screen covered in the player's view (cw::CoveredChanges).
struct BlackPending {
    bool on = false;
    std::uint64_t ms = 0;
    ik::Vec3 eye;        // the view it was seen from
    double facing = 0.0;
    std::vector<cw::Seen> before;
};
BlackPending gBlack;

void ScriptBlackScreen(int action) {
    if (!gC.on || !gC.world || !gC.openingDone || (action != 0 && action != 2)) {
        return;
    }
    // Every conversation in the world (worldBlackMoves, the owner 2026-11-16), else the staged scenes only (the rule before).
    bool const follow = BlackMovesPlayer();
    if (!gC.staged && !follow) {
        return;
    }
    double const now = Seconds();
    gC.relocateUntilS = now + 1.0;
    log::Info("convo: at {:.1f} s the script's black screen in {}: the stage's placements of the others for the next second are taken "
              "at once (a new composition); Shepard's mark {}", now, gC.staged ? "a staged scene" : "a conversation in the world",
        follow ? "is where the player goes with him under a dip" : "is walked to by the simulated stick");
}

void DipFromBlack() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    sequel_conversation_world::DipFromBlack();  // the sequels' module publishes the scene's state there (Mod.cpp)
#else
    ++gC.cut;  // published with the scene's state, or the on-foot word's (Arm)
#endif
}

std::uint32_t CutCount() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return sequel_conversation_world::CutCount();
#else
    return gCutBase + gC.cut;
#endif
}

bool MomentDip() {
    if (!gMoment.on) {
        return false;
    }
    ue3::Object* const controller = player::Controller();
    gBlack.on = true;
    gBlack.ms = GetTickCount64();
    gBlack.eye = gC.hold;
    gBlack.facing = YawDeg(gC.holdRotation);
    gBlack.before = PeopleInView(controller != nullptr ? player::Pawn(controller) : nullptr, gBlack.eye, gBlack.facing);
    return true;
}

void ResolveBlack(ue3::Object* pawn) {
    if (!gBlack.on) {
        return;
    }
    std::uint64_t const now = GetTickCount64();
    // A matinee's camera fade (StepMatineeFade) covers its cut for as long as it is up: "covered nothing" is decided only 0.3 s
    // after it is down (the Spectre walk's cut came 0.36 s after the fade passed half).
    bool const window = !gFadeUp && now - std::max(gBlack.ms, gFadeDownMs) > 300;
    std::vector<cw::Seen> const after = PeopleInView(pawn, gBlack.eye, gBlack.facing);
    cw::Covered const covered = cw::CoveredChanges(gBlack.before, after);
    double const nearestM = cw::NearestChange(gBlack.before, after, {gBlack.eye.x, gBlack.eye.y, gBlack.eye.z}) / kUnitsPerMeter;
    if (covered.Total() > 0 && gSettings.dipWithinM >= 0.0f && nearestM > gSettings.dipWithinM) {
        if (window) {
            log::Info("moment: the script's black screen covered a change in view, but none of it near the player ({} gone, {} "
                      "moved at once, {} new; the nearest {:.1f} m away, worldDipWithinM {:.0f}): no dip",
                covered.gone, covered.moved, covered.appeared, nearestM, gSettings.dipWithinM);
            gBlack = {};
        }
    } else if (covered.Total() > 0) {
        ++gC.cut;  // published with the view's state: the host dips from black on a change
        if (gMoment.on) {
            ++gMoment.dips;
        }
        log::Info("moment: the script's black screen covered a change in view ({} of {} people gone, {} moved at once, {} new; the "
                  "nearest {:.1f} m from the player): a dip from black in its place", covered.gone, gBlack.before.size(), covered.moved,
            covered.appeared, nearestM);
        gBlack = {};
    } else if (window) {
        log::Info("moment: the script's black screen covered nothing in view ({} people, none gone, moved or new in 0.3 s): no dip",
            gBlack.before.size());
        gBlack = {};
    }
}

// Every flag that stops Shepard being drawn, when he and his mesh were last rendered, and where they are against the view
// (research/69 "The plan for the blocker", phase A). Reads only.
std::optional<bool> gBodyLogOverride;  // `mevr convo body log on|off`
std::uint64_t gBodyLogMs = 0;

// The renderer's own copy of a mesh's box (research/69 "The culling camera is ahead of the eye"): the scene info behind the
// component (the pointer right after Bounds) holds the bounds it was last sent. Its layout isn't reflected, so the copy is
// looked for: seven floats that read as a box within 60 m of the component's (an origin, positive extents, a radius that
// holds them). A guarded read; a diagnostic only.
bool CopyGuarded(void const* from, void* to, std::size_t bytes) {
    __try {
        std::memcpy(to, from, bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string RendererBox(void const* componentBounds, ik::Vec3 const& origin) {
    void const* info = nullptr;
    if (!CopyGuarded(static_cast<std::uint8_t const*>(componentBounds) + 0x1C, &info, sizeof(info)) || info == nullptr) {
        return "no scene info";
    }
    float words[0x180 / 4] = {};
    if (!CopyGuarded(info, words, sizeof(words))) {
        return "scene info unreadable";
    }
    std::string found;
    int count = 0;
    for (std::size_t i = 0; i + 7 <= std::size(words) && count < 3; ++i) {
        float const* const f = words + i;
        bool finite = true;
        for (int k = 0; k < 7; ++k) {
            finite = finite && std::isfinite(f[k]);
        }
        if (!finite || f[3] < 5.0f || f[4] < 5.0f || f[5] < 5.0f || f[3] > 2000.0f || f[4] > 2000.0f || f[5] > 2000.0f) {
            continue;
        }
        float const corner = std::sqrt(f[3] * f[3] + f[4] * f[4] + f[5] * f[5]);
        if (f[6] < corner * 0.5f || f[6] > corner * 2.5f) {
            continue;
        }
        ik::Vec3 const at{f[0], f[1], f[2]};
        if (Dist(at, origin) > 6000.0) {
            continue;
        }
        found += std::format("{}+0x{:X}: at {} extent ({:.0f}, {:.0f}, {:.0f}), {:.2f} m from the component's", count ? "; " : "",
            i * 4, F(at), f[3], f[4], f[5], Dist(at, origin) / kUnitsPerMeter);
        ++count;
    }
    return count ? found : std::string("none found");
}

std::string BodyLine(ue3::Object* controller, ue3::Object* pawn, std::optional<std::uint8_t> mode) {
    if (pawn == nullptr || !ue3::runtime::IsAlive(pawn)) {
        return "convo: body: no pawn";
    }
    auto const flag = [](ue3::FieldRef& field, void const* object) -> char {
        auto const v = object != nullptr ? field.ReadBool(object) : std::nullopt;
        return v ? (*v ? '1' : '0') : '?';
    };
    ue3::Object* const world = gWorldOfActor.Read<ue3::Object*>(pawn).value_or(nullptr);
    double const now = world != nullptr ? gWorldSeconds.Read<float>(world).value_or(0.0f) : 0.0;
    bool const scene = (gC.on && gC.world) || gMoment.on;
    ik::Vec3 const director = V(gPov.lastLocation);
    ik::Vec3 const view = scene ? gC.hold : director;
    ue3::Object* const mesh = player::Mesh(pawn);
    bool const meshOk = mesh != nullptr && ue3::runtime::IsAlive(mesh);
    std::string meshText = "none";
    if (meshOk) {
        void const* const bounds = gCompBounds.Address(mesh);
        auto const origin = bounds != nullptr ? gCompBoundsOrigin.Read<ue3::Vector>(bounds) : std::nullopt;
        auto const extent = bounds != nullptr ? gCompBoundsExtent.Read<ue3::Vector>(bounds) : std::nullopt;
        meshText = std::format("hiddenGame {} ownerNoSee {} onlyOwnerSee {} ignoreOwnerHidden {} ignoreMembership {}, rendered {:.2f} s ago, "
                               "bounds at {} extent {} ({:.2f} m from the view)",
            flag(gCompHiddenGame, mesh), flag(gCompOwnerNoSee, mesh), flag(gCompOnlyOwnerSee, mesh), flag(gCompIgnoreOwnerHidden, mesh),
            flag(gCompIgnoreMembership, mesh), now - gCompLastRender.Read<float>(mesh).value_or(0.0f),
            origin ? F(V(*origin)) : std::string("?"), extent ? F(V(*extent)) : std::string("?"),
            origin ? Dist(V(*origin), view) / kUnitsPerMeter : -1.0);
        if (bounds != nullptr && origin) {
            meshText += "; the renderer's box " + RendererBox(bounds, V(*origin));
        }
    }
    int listed = 0;
    bool inList = false;
    if (controller != nullptr) {
        if (auto const list = gHiddenActors.ElementsOf(controller, 4096)) {
            listed = list->count;
            for (std::int32_t i = 0; i < list->count && list->stride == static_cast<std::int32_t>(sizeof(void*)); ++i) {
                if (*static_cast<ue3::Object**>(list->At(i)) == pawn) {
                    inList = true;
                }
            }
        }
    }
    ue3::Object* const localPlayer = controller != nullptr ? gBodyLocalPlayer.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
    float const nearClip = localPlayer != nullptr ? gBodyNearClip.Read<float>(localPlayer).value_or(-1.0f) : -1.0f;
    std::string cameras;
    {
        ue3::Reflection& r = ue3::runtime::Get();
        std::int32_t const n = r.ObjectCount();
        int found = 0;
        for (std::int32_t i = 0; i < n && found < 3; ++i) {
            ue3::Object* const o = r.ObjectAt(i);
            if (o == nullptr || !r.IsAlive(o) || !ue3::IsA(o, gConvCameraClass) || r.NameText(o).rfind("Default__", 0) == 0) {
                continue;
            }
            ++found;
            cameras += std::format(" [near {:.1f} fov {:.1f}]", gConvCameraNear.Read<float>(o).value_or(-1.0f),
                gConvCameraFov.Read<float>(o).value_or(-1.0f));
        }
    }
    auto const head = HeadOf(pawn);
    auto const at = player::Location(pawn);
    ue3::Object* const speaker = gC.on && gC.object != nullptr && ue3::runtime::IsAlive(gC.object)
        ? gSpeaker.Read<ue3::Object*>(gC.object).value_or(nullptr) : nullptr;
    return std::format(
        "convo: body: game mode {}, {}{} | pawn hidden {} hide requests {} rendered {:.2f} s ago, at {} | mesh {} | in HiddenActors {} "
        "({} listed) | head bone {} ({:.2f} m from the view) | view {} | director's camera {} ({:.2f} m from the view) | speaker {} "
        "| near plane {:.1f} (LocalPlayer), fov {:.1f} (the director's), conversation camera{}",
        mode ? static_cast<int>(*mode) : -1,
        gMoment.on ? (gMoment.provisional ? "a moment (provisional)" : "a moment") : gC.on ? (gC.world ? "a conversation in the world" : "a conversation") : "no scene",
        gC.detached ? ", the view away from the pawn" : "",
        flag(gActorHidden, pawn), gHiddenRequests.Read<std::int32_t>(pawn).value_or(-1),
        now - gActorLastRender.Read<float>(pawn).value_or(0.0f), at ? F(V(*at)) : std::string("?"), meshText, inList ? 1 : 0, listed,
        head ? F(head->at) : std::string("?"), head ? Dist(head->at, view) / kUnitsPerMeter : -1.0, F(view), F(director),
        Dist(director, view) / kUnitsPerMeter, speaker != nullptr ? ShortName(speaker) : std::string("-"), nearClip, gPov.lastFov,
        cameras.empty() ? std::string(" none") : cameras);
}

void BodyReport(ue3::Object* controller, ue3::Object* pawn, std::optional<std::uint8_t> mode) {
    if (!gBodyLogOverride.value_or(gSettings.bodyLog)) {
        return;
    }
    std::uint64_t const now = GetTickCount64();
    bool const scene = gC.on || gMoment.on || (mode && (*mode == kModeConversation || *mode == 6));
    if (now - gBodyLogMs < (scene ? 1000u : 2000u)) {
        return;
    }
    gBodyLogMs = now;
    log::Info("{}", BodyLine(controller, pawn, mode));
}

bool MomentWithholds() {
    // In a conversation shown in the world a matinee's move track never moves the player's pawn: his place is his own (the
    // walk, the opening's rule). Left to the track, keep-in-place put him back every tick and the track moved him again:
    // 464 times in Benezia's scene, each one a drawn jump of 0.5 m (2026-11-10).
    if (gC.on && gC.world && gC.openingDone && gInWorldForStay) {
        ++gC.trackHeld;
        return true;
    }
    if (!gSettings.moments || CurrentMode() != cw::Mode::World) {
        return false;
    }
    if (gSettings.momentCarry || gSettings.momentView) {
        return false;  // the track moves him: the view goes with him (carry), or is the player's own (view)
    }
    if (gMoment.on) {
        return true;
    }
    ue3::Object* const controller = player::Controller();
    auto const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    return mode && *mode == 6 && FootFresh(GetTickCount64()) && !gC.on;
}

void TryStartup() {
    ue3::Function* const update = ue3::runtime::Ready() ? gUpdateCamera.Get() : nullptr;
    if (update == nullptr) {
        log::Warn("convo: Engine.Camera.UpdateCamera not found: conversations can't be shown in the world (measurements only)");
        return;
    }
    engine::process_event::AddPostHandler(update, &OnUpdateCamera);
    // The AI's walk to a mark: the game mode's movement ban answered for walkers (before the CallFunction hook goes in).
    ue3::Reflection& reflection = ue3::runtime::Get();
    for (ue3::Function* const f : {gAllowMovement.Get(), gAllowMovementHenchman.Get()}) {
        if (f != nullptr && reflection.Parameters(f).size() == 1 && reflection.ParmsSize(f) == 4) {  // only the bool return value
            engine::call_function::AddAnswerHandler(f, &OnAllowMovement);
            gAllowAnswerable = true;
        }
    }
    if (!gAllowAnswerable) {
        log::Warn("convo: BioAiController.DoesGameModeAllowMovement not found (or has parameters): walks to marks slide");
    }
}

// An acted-on line reached (the owner, 2026-12-02: "first person until that line"; the sequels' ActedOnToScreen): the rest of the
// conversation on the 3D screen under one dip. Shepard goes back to where the stage composed him (his pawn may have walked with the
// stick), facing the nearest of its people, so the line's two-person animation plays where it was authored; the people are no
// longer kept, and the lines' facing tracks put them back on their marks (CheckFarShots' rule).
// Shepard back where the stage composed him, facing the nearest of its people: what the acted-on switch and the romance ride
// both do first, so the line's two-person animation plays where it was authored. The words for the log.
std::string PutShepardOnStage() {
    std::string shepard = "Shepard not moved (no place the stage composed him on)";
    ue3::Object* const pawn = gC.playerPawn;
    auto const at = pawn != nullptr && ue3::runtime::IsAlive(pawn) ? player::Location(pawn) : std::nullopt;
    if (at && gC.composedAt) {
        ik::Vec3 const place = *gC.composedAt;
        double const moved = std::hypot(place.x - at->x, place.y - at->y);
        double nearest = 1e9, yawDeg = 0.0;
        for (Stay const& st : gStay) {
            if (st.actor == nullptr || st.actor == pawn || !ue3::runtime::IsAlive(st.actor)) continue;
            auto const them = player::Location(st.actor);
            if (!them) continue;
            double const d = std::hypot(them->x - place.x, them->y - place.y);
            if (d < nearest && d > 1.0) {
                nearest = d;
                yawDeg = std::atan2(them->y - place.y, them->x - place.x) * (180.0 / 3.14159265358979323846);
            }
        }
        bool const put = moved < 30.0 || PutAt(pawn, place);
        if (put && moved >= 30.0) write_journal::Wrote("ConversationWorld.actedOnPut", pawn, 0);
        if (put && nearest < 1e9 && gSetRotation.Get() != nullptr) {
            if (auto rot = player::Rotation(pawn)) {
                rot->yaw = static_cast<std::int32_t>(yawDeg * 65536.0 / 360.0);
                ue3::Params turn(ue3::runtime::Get(), gSetRotation.Get());
                if (turn.Valid() && turn.Set("NewRotation", *rot)) ue3::runtime::Call(pawn, gSetRotation.Get(), turn);
            }
        }
        shepard = !put ? std::string("Shepard's move refused (SetLocation)")
                       : std::format("Shepard at the stage's place for him ({:.2f} m from where he stood){}", moved / kUnitsPerMeter,
                             nearest < 1e9 ? std::format(", facing the nearest of its people ({:.2f} m)", nearest / kUnitsPerMeter)
                                           : std::string());
    }
    return shepard;
}

void ActedOnToScreen(Link const& link, ue3::Object* conv, int entry, int reply) {
    std::string const shepard = PutShepardOnStage();
    log::Info("convo: at {:.1f} s an acted-on line ({} {}): the rest on the 3D screen under a dip; {}", Seconds(),
        reply >= 0 ? "Shepard's reply" : "entry", reply >= 0 ? reply : entry, shepard);
    (void)conv;
    gC.setPiece = true;
    gC.world = false;  // people are no longer kept: the lines' facing tracks put them back on their marks
    gC.actedOnLines = false;
    ++gActedOnConversations;
    ++gC.cut;  // the dip from black over the switch, sent with the word below (the host's FootCut: no scene held)
    StopWorld(link, "an acted-on line: the rest on the 3D screen");
    if (link.publish != nullptr) {
        cw::State state;
        state.active = 0;
        state.cut = gCutBase + gC.cut;
        link.publish(&state);
    }
}

// A scene whose shots are framed from far off is composed for a camera somewhere else (research/59's survey: the framed set
// pieces; research/69 item 3): at least three shots and two thirds of them from more than 8 m away. Once per conversation.
void CheckFarShots() {
    if (!gC.world || gSettings.autoScreen == 0 || !gC.absentWhy.empty() || gC.shots < 3 || gC.shotsFar * 3 < gC.shots * 2) {
        return;
    }
    gC.absentWhy = std::format("{} of the first {} shots are framed from more than 8 m away (the farthest {:.0f} m)", gC.shotsFar, gC.shots,
        gC.cameraFarM);
    // The far shots alone don't move a scene (research/69 item 10: of 100 scenes seen in the world they named the Council's hearing
    // and Benezia's death, both good in first person, and Kirrahe, a set piece already): only with worldAutoScreen = all.
    gC.autoScreened = gSettings.autoScreen == 3;
    log::Info("convo: at {:.1f} s {}: a scene composed for a camera elsewhere; {}", Seconds(), gC.absentWhy,
        gC.autoScreened ? "moved to the 3D screen (worldAutoScreen = all)" : "logged only, still in the world (worldAutoScreen = all would move it)");
    if (gC.autoScreened) {
        gC.setPiece = true;
        gC.world = false;  // people are no longer kept: the lines' facing tracks put them back on their marks
    }
}

bool WantsHooks() {
    return CurrentMode() == cw::Mode::World;
}

bool WantsScriptHook() {
    return gAllowAnswerable && gSettings.stay && gSettings.walk == 1 && CurrentMode() == cw::Mode::World;
}

// ---- The romance ride (cw::IsRomanceConversation; the owner, 2026-12-02) -------------------------------------------------------
// From a romance conversation's acted-on line, and through the love scene's cutscenes (cw::IsRomanceMatinee), the view rides
// Shepard's head: the held place follows his head bone each tick, the yaw is his body's facing (set at the start and at each cut:
// a new body, a new matinee, a jump), never his head's tilt; the player's head looks around on top (6DOF from where it was at the
// start or the last cut). Nothing of ours drives his body (arm IK stands down: not InWorld), so the game's animation plays on it;
// the stick does nothing. The cutscene's own Shepard may be a stand-in pawn (cw::IsRideStandIn: the finales): the ride follows
// whichever is shown. Experimental, off by default ([Cinematics] romanceRide, `mevr convo ride`).
struct RideView {
    bool on = false;
    std::uint32_t number = 0;
    ue3::Object* conv = nullptr;       // the romance conversation it began in (null: begun at a cutscene)
    ue3::Object* body = nullptr;       // whose head it rides: Shepard's pawn or the cutscene's stand-in
    std::string bodyName;
    std::string matinee;               // the love scene's cutscene playing (empty: none seen yet)
    double yawDeg = 0.0;
    ik::Vec3 eyesLocal{};              // the player's drawn eyes against the held place, in the yaw's frame
    bool eyesKnown = false;
    ik::Vec3 lastEye{};
    std::uint64_t startMs = 0;
    std::uint64_t checkMs = 0;         // the last look for a playing romance cutscene and the stand-in
    std::uint64_t matineeMs = 0;       // the last tick one played
    std::uint64_t convMs = 0;          // the last tick its conversation played
    int cuts = 0;
    std::vector<ue3::Object*> hiddenHead;  // a stand-in's head meshes this ride hid (the eye is inside that head; shown at the end)
};
RideView gRomance;
std::array<ue3::FieldRef, 5> gRideHeadMeshes{ue3::FieldRef{"SFXGame.BioPawn", "m_oHeadMesh"},
    ue3::FieldRef{"SFXGame.BioPawn", "m_oHairMesh"}, ue3::FieldRef{"SFXGame.BioPawn", "m_oHeadGearMesh"},
    ue3::FieldRef{"SFXGame.BioPawn", "m_oVisorMesh"}, ue3::FieldRef{"SFXGame.BioPawn", "m_oFacePlateMesh"}};

void SetMeshHidden(ue3::Object* mesh, bool hide) {
    if (mesh == nullptr || !ue3::runtime::IsAlive(mesh) || gPrimitiveSetHidden.Get() == nullptr) return;
    ue3::Params p(ue3::runtime::Get(), gPrimitiveSetHidden.Get());
    p.SetBool("NewHidden", hide);
    ue3::runtime::Call(mesh, gPrimitiveSetHidden.Get(), p);
}

// The ridden body's head shown again (the meshes the ride hid, those still alive).
void ShowRideHead() {
    for (ue3::Object* const mesh : gRomance.hiddenHead) SetMeshHidden(mesh, false);
    gRomance.hiddenHead.clear();
}

// A stand-in's head hidden while the view is inside it (the owner, 2026-12-03: "we were clipping"): the renderer hides only the
// player's own pawn's head (Halcyon's first person), so a cutscene's stand-in showed its head from inside. Shepard's pawn: left
// to the renderer. Only meshes shown now are hidden, and only those are shown again.
void HideRideHead(ue3::Object* body, ue3::Object* pawn) {
    ShowRideHead();
    if (body == nullptr || body == pawn || !ue3::runtime::IsAlive(body)) return;
    for (ue3::FieldRef& field : gRideHeadMeshes) {
        ue3::Object* const mesh = field.Read<ue3::Object*>(body).value_or(nullptr);
        if (mesh == nullptr || !ue3::runtime::IsAlive(mesh) || gCompHiddenGame.ReadBool(mesh).value_or(true)) continue;
        if (std::find(gRomance.hiddenHead.begin(), gRomance.hiddenHead.end(), mesh) != gRomance.hiddenHead.end()) continue;
        SetMeshHidden(mesh, true);
        gRomance.hiddenHead.push_back(mesh);
    }
    if (!gRomance.hiddenHead.empty()) {
        log::Info("convo: ride {}: {}'s head hidden ({} meshes): the view is inside it", gRomance.number, ShortName(body),
            gRomance.hiddenHead.size());
    }
}
std::optional<bool> gRomanceOverride;  // `mevr convo ride on|off`
int gRomanceCount = 0;

bool RideWanted() {
    return gRomanceOverride.value_or(gSettings.romanceRide) && CurrentMode() == cw::Mode::World;
}

// Whose head the ride takes: Shepard's pawn while it is shown, else a shown stand-in (the nearest to the last eye).
ue3::Object* RideBody(ue3::Object* pawn) {
    if (pawn != nullptr && ue3::runtime::IsAlive(pawn) && !gActorHidden.ReadBool(pawn).value_or(false)) {
        if (auto const at = player::Location(pawn); at && std::abs(at->x) + std::abs(at->y) + std::abs(at->z) >= 1.0) return pawn;
    }
    ue3::Object* best = nullptr;
    double bestD = 1e18;
    for (ue3::Object* const o : LivePawns(WorldOf(pawn))) {
        if (o == pawn || !player::IsBioPawn(o) || gActorHidden.ReadBool(o).value_or(true)) continue;
        auto const tag = gActorTagName.Read<ue3::Name>(o);
        if (!tag || !cw::IsRideStandIn(ue3::runtime::NameText(*tag), 1)) continue;
        auto const at = player::Location(o);
        if (!at) continue;
        double const d = Dist(V(*at), gRomance.lastEye);
        if (d < bestD) {
            bestD = d;
            best = o;
        }
    }
    return best != nullptr ? best : pawn;
}

double BodyYawDeg(ue3::Object* body) {
    auto const rot = body != nullptr ? player::Rotation(body) : std::nullopt;
    return rot ? static_cast<double>(rot->yaw) * 360.0 / 65536.0 : YawDeg(gC.holdRotation);
}

// A cut of the ride: the yaw from his face (the head bone's forward axis; the body's own rotation stays 0 in these cutscenes
// while the animation turns him), else the yaw there was when the face points up or down (lying), else the body's; the player's
// head taken afresh, under a dip.
void RideCut(ue3::Object* body, char const* why) {
    auto const head = HeadOf(body);
    auto const faceYaw = head ? cw::RideFaceYawDeg({head->axis[0].x, head->axis[0].y, head->axis[0].z}) : std::nullopt;
    double const bodyYaw = BodyYawDeg(body);
    char const* from = "his face";
    if (faceYaw) {
        gRomance.yawDeg = *faceYaw;
    } else if (gRomance.cuts > 0) {
        from = "the facing there was (his face points up or down)";
    } else {
        gRomance.yawDeg = bodyYaw;
        from = "his body (no face to read)";
    }
    gRomance.eyesKnown = false;
    ++gC.cut;
    ++gRomance.cuts;
    log::Info("convo: ride: {}: the view on {}'s head, facing {:.0f} deg from {} (his body's rotation {:.0f}), under a dip", why,
        ShortName(body), gRomance.yawDeg, from, bodyYaw);
    ue3::Object* const controller = player::Controller();
    HideRideHead(body, controller != nullptr ? player::Pawn(controller) : nullptr);
}

void StartRide(ue3::Object* pawn, ue3::Object* conv, std::string const& matinee, char const* why) {
    gRomance = {};
    gRomance.on = true;
    gRomance.number = ++gRomanceCount;
    gRomance.conv = conv;
    gRomance.matinee = matinee;
    gRomance.startMs = GetTickCount64();
    gRomance.checkMs = gRomance.startMs;
    gRomance.convMs = conv != nullptr ? gRomance.startMs : 0;
    gRomance.matineeMs = matinee.empty() ? 0 : gRomance.startMs;
    if (auto const at = pawn != nullptr ? player::Location(pawn) : std::nullopt) gRomance.lastEye = V(*at);
    gRomance.body = RideBody(pawn);
    gRomance.bodyName = ShortName(gRomance.body);
    RideCut(gRomance.body, why);
}

void EndRide(Link const& link, char const* why) {
    if (!gRomance.on) return;
    log::Info("convo: ride {} ends ({}) after {:.1f} s and {} cuts: {}", gRomance.number, why,
        static_cast<double>(GetTickCount64() - gRomance.startMs) / 1000.0, gRomance.cuts,
        gC.on && gC.object == gRomance.conv ? "the rest of the conversation on the 3D screen" : "the game's own presentation again");
    gRomance.on = false;
    ShowRideHead();
    gCameraHold.on = false;
    gNearHold = false;
    ++gC.cut;  // the dip over the hand-over (the host's FootCut: no scene held)
    if (link.publish != nullptr) {
        cw::State state;
        state.active = 0;
        state.cut = gCutBase + gC.cut;
        link.publish(&state);
    }
    gPublished = false;
}

// A romance conversation's acted-on line: the ride instead of the 3D screen (the conversation's own hold ends quietly: the ride
// publishes its view in the same tick, no frame of the screen between).
void RideFromConversation(Link const& link, ue3::Object* conv, int entry, int reply) {
    std::string const shepard = PutShepardOnStage();
    log::Info("convo: at {:.1f} s an acted-on line of a romance ({} {}): the view rides Shepard's head (the romance ride); {}", Seconds(),
        reply >= 0 ? "Shepard's reply" : "entry", reply >= 0 ? reply : entry, shepard);
    gC.setPiece = true;  // the conversation's own world view is over (the screen, if the ride ends before the conversation)
    gC.world = false;    // people are no longer kept: the lines' tracks put them on their marks
    gC.actedOnLines = false;
    ++gActedOnConversations;
    gPublished = false;  // no word of "inactive" between the two holds
    StopWorld(link, "an acted-on line of a romance: the romance ride");
    StartRide(gC.playerPawn, conv, std::string(), "begun at the acted-on line");
}

// Each tick: the ride's view, or false to let the conversation and moment paths have the tick.
bool TickRide(Link const& link, ue3::Object* pawn, std::optional<std::uint8_t> mode, ue3::Object* conv) {
    std::uint64_t const now = GetTickCount64();
    bool const cinematic = mode && *mode == 6;
    if (!gRomance.on) {
        if (!cinematic || !RideWanted() || link.publish == nullptr || pawn == nullptr || now - gRomance.checkMs < 500) return false;
        gRomance.checkMs = now;
        std::string const matinee = acted_on::PlayingRomanceMatinee(1);
        if (matinee.empty()) return false;
        if (gMoment.on) EndMomentView(link, "a love scene's cutscene: the romance ride", false);
        gPublished = false;
        StopWorld(link, "a love scene's cutscene: the romance ride");
        StartRide(pawn, nullptr, matinee, "a love scene's cutscene began");
        log::Info("convo: ride {}: a love scene's cutscene ({}): the view rides Shepard's head", gRomance.number, matinee);
    }
    if (conv != nullptr && conv == gRomance.conv) gRomance.convMs = now;
    if (cinematic && now - gRomance.checkMs >= 500) {
        gRomance.checkMs = now;
        std::string const matinee = acted_on::PlayingRomanceMatinee(1);
        if (!matinee.empty()) {
            gRomance.matineeMs = now;
            if (matinee != gRomance.matinee) {
                bool const first = gRomance.matinee.empty();
                gRomance.matinee = matinee;
                ue3::Object* const body = RideBody(pawn);
                gRomance.body = body;
                gRomance.bodyName = ShortName(body);
                RideCut(body, first ? "the love scene's first cutscene" : "the love scene's next cutscene");
            }
        }
        ue3::Object* const body = RideBody(pawn);
        if (body != gRomance.body) {
            gRomance.body = body;
            gRomance.bodyName = ShortName(body);
            RideCut(body, "another body plays Shepard");
        }
    }
    // It lasts while its conversation plays, a love scene's cutscene plays, or the script moves between them (2.5 s).
    std::uint64_t const last = std::max(gRomance.matineeMs, gRomance.convMs);
    bool const between = mode && *mode != 0 && now - last < 2500;
    bool const lasts = (conv != nullptr && conv == gRomance.conv) || (conv == nullptr && between);
    if (!RideWanted() || link.publish == nullptr || !lasts) {
        EndRide(link, !RideWanted() ? "the romance ride turned off" : "its conversation and the love scene's cutscenes are over");
        return false;
    }
    ue3::Object* const body = gRomance.body != nullptr && ue3::runtime::IsAlive(gRomance.body) ? gRomance.body : pawn;
    if (auto const head = HeadOf(body)) {
        // The eye in front of his face along the face itself (lying down too: level along the facing it sat inside his head).
        cw::Vec3 const e = cw::RideEyeAlong({head->at.x, head->at.y, head->at.z}, {head->axis[0].x, head->axis[0].y, head->axis[0].z},
            ik::seated_body::kHeadBoneBehindEyeM * kUnitsPerMeter, 0.0);
        ik::Vec3 const eye{e.x, e.y, e.z};
        if (gRomance.eyesKnown && Dist(eye, gRomance.lastEye) > 100.0) RideCut(body, "the script moved Shepard's head a metre at once");
        gRomance.lastEye = eye;
        gC.holdRotation.pitch = 0;
        gC.holdRotation.yaw = static_cast<std::int32_t>(gRomance.yawDeg * 65536.0 / 360.0);
        gC.holdRotation.roll = 0;
        vr::host_view::State const view = vr::host_view::Latest();
        if (!gRomance.eyesKnown && view.valid) {
            // The player's eyes against the held place: the same mapping the host draws (FromCameraView), from any held place.
            engine::TrackingFrame const frame = engine::FromCameraView(engine::UnrealVector{eye.x, eye.y, eye.z},
                engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll}, {view.lookPitch, view.lookYaw, 0},
                {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
            gRomance.eyesLocal = [&] {
                cw::Vec3 const l = cw::ToYawFrame({frame.headWorld.x - eye.x, frame.headWorld.y - eye.y, frame.headWorld.z - eye.z}, gRomance.yawDeg);
                return ik::Vec3{l.x, l.y, l.z};
            }();
            gRomance.eyesKnown = true;
        }
        if (gRomance.eyesKnown) {
            cw::Vec3 const h = cw::RideHold(e, {gRomance.eyesLocal.x, gRomance.eyesLocal.y, gRomance.eyesLocal.z}, gRomance.yawDeg);
            gC.hold = ik::Vec3{h.x, h.y, h.z};
        }
    }
    if (gC.holdFov <= 0.0f) gC.holdFov = 90.0f;
    cw::State state = MomentState(now);
    state.conversation = 0x40000000u + gRomance.number;
    link.publish(&state);
    gPublished = true;
    // "eye": where the drawn eyes are meant to be (the snapshot's eyes against it say whether the view sits in his head).
    SetStatus(std::format("{{\"on\": true, \"ride\": {}, \"body\": \"{}\", \"matinee\": \"{}\", \"yaw\": {:.0f}, \"held\": [{:.1f}, {:.1f}, {:.1f}], "
                          "\"eye\": [{:.1f}, {:.1f}, {:.1f}], \"eyesKnown\": {}, \"headHidden\": {}}}",
        gRomance.number, gRomance.bodyName, gRomance.matinee, gRomance.yawDeg, gC.hold.x, gC.hold.y, gC.hold.z, gRomance.lastEye.x,
        gRomance.lastEye.y, gRomance.lastEye.z, gRomance.eyesKnown ? "true" : "false", gRomance.hiddenHead.size()));
    return true;
}

void Tick(double deltaSeconds, Link const& link) {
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
    gLink = link;
    gFloorNow = link.floor;
    RefreshSettings();
    engine::conversation_hooks::SetKeepProvider(CurrentMode() == cw::Mode::World ? &KeepAtSource : nullptr);
    if (!gSettings.stay || gSettings.walk == 0) {
        EndWalks("worldStay or worldWalk disabled");
    }
    ue3::Object* const controller = player::Controller();
    auto const mode = controller != nullptr ? player::GameMode(controller) : std::nullopt;
    ue3::Object* const pawn = controller != nullptr ? player::Pawn(controller) : nullptr;
    if (mode && *mode == 0) {
        if (auto const frame = view_anchor::Current()) {
            gFoot.frame = frame;
            gFoot.floorView = vr::host_view::Latest();
            NoteViewOffset(gFoot.floorView);
        }
    }
    ResolveBlack(pawn);
    PublishVoices(pawn);
    TrackViewSpeed(deltaSeconds);
    BodyReport(controller, pawn, mode);
    StepFootage(pawn, mode, deltaSeconds);  // a remote shot: the 3D screen at half rate (research/85; Arm publishes it)
    ue3::Object* const conv = controller != nullptr && mode && *mode == kModeConversation ? ConversationNow(controller) : nullptr;
    // The romance ride (the owner, 2026-12-02): its own view, ahead of the moments and the conversation's hold.
    if (TickRide(link, pawn, mode, conv)) {
        return;
    }
    // A moment in the world (a matinee that walks Shepard): its own view, until the cinematic mode ends or a conversation begins.
    if (conv != nullptr && gRemoteDeclined) {
        // A conversation began: the remote shot's cutscene is over (the drop's landing bay follows the transmission's cutscene
        // with no tick out of the cinematic mode between: the next cutscene, the drop's, had stayed on the 3D screen too).
        gRemoteDeclined = false;
        log::Info("moment: a conversation began after the remote shot's cutscene: first person again");
    }
    if (conv == nullptr && TickMoment(link, pawn, mode, deltaSeconds)) {
        return;
    }
    if (gMoment.on) {
        EndMomentView(link, conv != nullptr ? "a conversation began" : gMoment.onFoot ? "the matinee's camera let go" : "the cinematic mode ended",
            conv == nullptr);
    }
    if (conv == nullptr) {
        bool const shown = gC.on && gC.world && gInWorld;
        End(mode && *mode == kModeConversation ? "no conversation object" : "the game left its conversation mode");
        StopWorld(link, "the conversation ended");
        // A cinematic mode straight from a conversation shown in the world (Benezia's intro, 2026-11-11): its track's first move
        // comes a tick or two later and opens a moment from the player's place (End kept it). Meanwhile the host keeps the
        // first-person presentation (armed, as at a scene's start on foot) instead of a flash of the 3D screen; 300 ms at most.
        std::uint64_t const now = GetTickCount64();
        if (shown && mode && *mode == 6) {
            gLeftWorldMs = now;
        }
        bool const momentMayFollow = mode && *mode == 6 && gLeftWorldMs != 0 && now - gLeftWorldMs < 300;
        // A GUI screen straight after it (a merchant's shop, sometimes through a tick of mode 0): the host keeps the world's
        // presentation for it until the screen is published in the room (else a frame of the flat panel; research/69 item 38).
        if (shown) {
            gEndedInWorldMs = now;
        }
        bool const handover = gEndedInWorldMs != 0 && now - gEndedInWorldMs < 300 && mode && (*mode == 0 || *mode == 7);
        Arm(link, CurrentMode() == cw::Mode::World && FootFresh(now) && ((mode && *mode == 0) || momentMayFollow), handover);
        SetStatus(std::format("{{\"on\": false, \"mode\": \"{}\"}}", cw::Name(CurrentMode())));
        return;
    }
    if (!gC.on || gC.object != conv) {
        End("another conversation began");
        Begin(conv, controller);
    }
    if (gC.world && gC.openingDone) {
        RideBase(pawn);  // a lift under him carries the view, before the head follower reads his head bone (it rode too)
        StepSeat(pawn, deltaSeconds);  // ... and so does his sitting down and getting up
    }
    // The player's place follows Shepard's head bone when it jumps (a stage's placement, a cut to a new mark): re-anchored past
    // kReanchorUnits, never for the head's own small moves (gestures, breathing), which the player's real head replaces.
    constexpr double kReanchorUnits = 80.0;  // 0.4 m: his own steps in the comm room moved the player 4 times (2026-11-06)
    auto const shepardHead = MarkHeadOf(pawn);
    // Settled over 3 ticks: a pawn put back (people kept in place) drags his mesh there and back within a tick.
    constexpr int kSettleTicks = 3;
    // What his head bone may do to the player's place (cw::HeadFollowFor): nothing while his mesh settles, while the view walks
    // to him with his pawn hidden (a hidden mesh is not posed: the council's hearing, 2026-11-11), nor after an opening without
    // a cut for moves under 6 m (the hearing's animation moved it 0.88 m twice and the view went with it, 2026-11-10); a move
    // past 6 m there (the script put him elsewhere: a scripted entrance), or any lasting jump after a cut, is followed.
    bool const settleEnds = shepardHead && gC.settleUntilMs != 0 && GetTickCount64() >= gC.settleUntilMs;
    if (settleEnds) {
        gC.settleUntilMs = 0;
        gC.eyeToViewMax = 0.0;  // measured from here on: before, the stage had him at the mark and his mesh elsewhere
    } else if (shepardHead && (gC.settleUntilMs != 0 || (gC.anchorHead && gSettings.follow))) {
        bool const settling = gC.settleUntilMs != 0;
        double const move = gC.anchorHead ? Dist(shepardHead->at, *gC.anchorHead) : 0.0;
        cw::HeadFollow const rule = cw::HeadFollowFor(settling, gC.detached, gC.opening != cw::Opening::Cut, move, kStayMaxUnits);
        if (rule == cw::HeadFollow::Anchor) {
            if (gC.detached && !settling && move >= kStayMaxUnits && !gC.hiddenHeadLogged) {
                gC.hiddenHeadLogged = true;
                log::Info("convo: at {:.1f} s Shepard's head bone reads {:.2f} m from where it was while his pawn is hidden and the "
                          "player's view walks to him: not followed (a hidden mesh is not posed)", Seconds(), move / kUnitsPerMeter);
            }
            gC.anchorHead = shepardHead->at;
            gC.follow = {{gC.hold.x, gC.hold.y, gC.hold.z}, {shepardHead->at.x, shepardHead->at.y, shepardHead->at.z}, 0};
        } else {  // (Follow: not settling, so there is an anchor and following is on)
            ik::Vec3 const a = *gC.anchorHead;
            ik::Vec3 const& h = shepardHead->at;
            if (cw::FollowHeadSettled(gC.follow, {h.x, h.y, h.z}, kReanchorUnits, kSettleTicks)) {
                log::Info("convo: at {:.1f} s Shepard's head bone JUMPED {:.2f} m: the player's place moves with it to ({:.0f}, {:.0f}, {:.0f})",
                    Seconds(), Dist(h, a) / kUnitsPerMeter, gC.follow.place.x, gC.follow.place.y, gC.follow.place.z);
                gC.hold = {gC.follow.place.x, gC.follow.place.y, gC.follow.place.z};
                gC.anchorHead = h;
                if (auto const mark = player::Location(pawn)) {
                    gC.composedAt = V(*mark);  // the script's new place for him: the composition from here
                }
                ++gC.reanchors;
                if (gC.opening != cw::Opening::Cut) {
                    ++gC.cut;  // the script moved him to another place in a scene that had no cut so far: under a dip
                    gC.wantedMark.reset();
                }
            }
        }
    }
    ik::Vec3 const eyes = gC.hold;
    std::uint64_t const now = GetTickCount64();
    if (now >= gNextSampleMs) {
        gNextSampleMs = now + 100;
        Sample(conv, controller, pawn, eyes);
        CheckFarShots();
    }
    if (gC.actedOnLines && gC.world && !gC.setPiece) {
        // An acted-on line's node now (its entry begun, or its reply chosen and spoken): the rest on the 3D screen.
        int const entry = gCurrentEntry.Read<int>(conv).value_or(-1);
        int const reply = thespian::ChosenReply(conv);
        if (cw::ActedOnLineAt(gC.name, 1, entry, reply)) {
            if (RideWanted() && cw::IsRomanceConversation(gC.name, 1)) {
                RideFromConversation(link, conv, entry, reply);
                return;
            }
            ActedOnToScreen(link, conv, entry, reply);
        }
    }
    if (gC.sourceKept > 0 && !gC.sourceLogged) {
        gC.sourceLogged = true;
        log::Info("convo: at {:.1f} s the game's placement of a person onto a mark {:.2f} m away was withheld at its source "
                  "(UBioConversation::SetPositionRotator; the facing applied): nobody jumps, nothing to undo", Seconds(),
            gC.sourceFarUnits / kUnitsPerMeter);
    }
    // ---- The world mode ----
    bool const world = CurrentMode() == cw::Mode::World && !gC.setPiece && link.publish != nullptr;  // live, as the 3D screen's setting
    if (!world) {
        Arm(link, false);  // not ours: the host shows it its own way from this tick (armed, it would wait for us)
        StopWorld(link, gC.setPiece ? "a set piece: on the 3D screen" : CurrentMode() == cw::Mode::World ? "an older host" : "not in the world mode");
        SetStatus(std::format("{{\"on\": true, \"world\": false, \"conversation\": {}, \"shots\": {}, \"speaker\": \"{}\"}}", gC.number,
            gC.shots, ShortName(gC.speaker)));
        return;
    }
    if (!gC.openingDone && (gInWorld || now >= gC.openingUntilMs)) {
        FinishOpening(conv, pawn);
    }
    // The room as the held view maps it: the host's view (its head pose and head look) placed on the held view, as view_anchor does
    // on the game camera; before the host shows the world (its first frames), the frame on foot moved to the held place.
    std::optional<engine::TrackingFrame> frame;
    vr::host_view::State const view = vr::host_view::Latest();
    StepEyeHeight(pawn, view, deltaSeconds);  // the old rule's easing: only in the broken run `mevr convo eyeheight old`
    // The eyes at the player's own height over the floor under Shepard: the floor lock's on foot (research/69 item 50). Not in the
    // opening's first half second: the view is still the one on foot (its base the floor lock's), Shepard perhaps at a mark.
    StepHeldHeight(pawn, gPov.location != nullptr && now - gPov.ms < 500 && gC.openingDone, view);
    if (view.valid && gInWorld) {
        frame = engine::FromCameraView(engine::UnrealVector{gC.hold.x, gC.hold.y, gC.hold.z},
            engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll}, {view.lookPitch, view.lookYaw, 0},
            {view.offsetForward, view.offsetRight, view.offsetUp}, view.head, view.unitsPerMeter);
        if (view.centreValid) frame->headWorld.z = view.centreZ;
        NoteViewOffset(view);  // the world from the held place: the offset an opening or a turn will use
        MovePlayer(pawn, *frame, view, deltaSeconds);  // the player's walk: the pawn, the hold and this frame move together
    } else if (gFoot.frame && gC.holdFrom == std::string_view("the view on foot")) {
        frame = gFoot.frame;
        frame->headWorld.x += gC.hold.x - gFoot.location.x;
        frame->headWorld.y += gC.hold.y - gFoot.location.y;
        frame->headWorld.z += gC.hold.z - gFoot.location.z;
        MovePlayer(pawn, *frame, view, deltaSeconds);  // without a VR view (a flat game): the held view's yaw, `mevr convo walk`
    }
    if (frame) {
        view_anchor::Hold(frame, HeldFloorView(pawn));
        gHeld = true;
        gDrawnEyes = ik::Vec3{frame->headWorld.x, frame->headWorld.y, frame->headWorld.z};
        // The player's head drives Shepard while the view is with him (cw::StepHeadDrive; research/69 item 45).
        StepHeadDrive("conversation", gC.number, pawn, gInWorld && !gC.detached, SeatHolding(), gCutBase + gC.cut);
        if (gC.eyesMeant && GetTickCount64() >= gC.eyesMeantFromMs && GetTickCount64() < gC.eyesMeantUntilMs && view.valid && gInWorld) {
            // The opening placed the eyes with the offset of the last first-person view; if the view drawn now puts them more
            // than 15 cm from that place (no first-person view seen yet: a scene that starts as its save loads), the held
            // place goes after them, once, under the opening's dip.
            double const dx = gC.eyesMeant->x - gDrawnEyes->x, dy = gC.eyesMeant->y - gDrawnEyes->y;
            if (std::hypot(dx, dy) > 15.0) {
                gC.hold = gC.hold + ik::Vec3{dx, dy, 0.0};
                gC.follow.place = {gC.follow.place.x + dx, gC.follow.place.y + dy, gC.follow.place.z};
                ++gC.cut;  // under a dip of its own (the opening's may have cleared)
                log::Info("convo: the opening's eyes were drawn {:.2f} m from Shepard's mark: the held place follows (the view's offset was "
                          "not known yet)", std::hypot(dx, dy) / kUnitsPerMeter);
                // Over a metre is no offset: the opening took a wrong place for Shepard's head (the council hearing with the owner's
                // body scale, 3.53 m, 2026-11-13: research/69 "The view that floated"); a second dip and a jump for the player.
                if (std::hypot(dx, dy) > 100.0 && gC.audit.tripped.find("|opening-off-mark|") == std::string::npos) {
                    gC.audit.tripped += "|opening-off-mark|";
                    log::Info("convo: audit: opening-off-mark: the opening put the eyes {:.2f} m from Shepard's mark; the view was moved again "
                              "(at {:.1f} s)", std::hypot(dx, dy) / kUnitsPerMeter, Seconds());
                }
                gC.eyesMeant.reset();
            }
        } else if (gC.eyesMeant && GetTickCount64() >= gC.eyesMeantUntilMs) {
            gC.eyesMeant.reset();
        }
    } else {
        gDrawnEyes.reset();
    }
    if (shepardHead && !gC.detached) {  // (while the view walks to him the distance is the walk's, not a fault)
        gC.eyeToViewMax = std::max(gC.eyeToViewMax, Dist(shepardHead->at, eyes));
    }
    cw::State state;
    state.active = 1;
    state.conversation = gC.number;
    state.speakerSerial = gC.speakerSerial;
    state.wheel = gC.wheel ? 1 : 0;
    state.wheelHand = static_cast<std::uint8_t>(gSettings.wheelHand);
    state.wheelWidthM = gSettings.wheelWidthM;
    state.wheelDistanceM = gSettings.wheelDistanceM;
    state.subtitleHeightDeg = gSettings.subtitleHeightDeg;
    std::copy(std::begin(gSettings.subtitleCrop), std::end(gSettings.subtitleCrop), std::begin(state.subtitleCrop));
    std::copy(std::begin(gSettings.wheelCrop), std::end(gSettings.wheelCrop), std::begin(state.wheelCrop));
    gRoomFrame = frame;  // for PersonHead (game/Thespian's panel)
    // The subtitle under the speaker's face; Shepard's own lines under the one he talks to.
    ue3::Object* face = gC.speaker;
    if (face == pawn || face == nullptr) {
        face = gListener.Read<ue3::Object*>(conv).value_or(nullptr);
    }
    if (face != nullptr && face != pawn && frame) {
        if (auto const point = FacePoint(face)) {
            XrVector3f const faceT = engine::ToTracking(*frame, engine::UnrealVector{point->x, point->y, point->z});
            XrVector3f out{};
            if (cw::SubtitlePoint(faceT, frame->head.position, gSettings.subtitleBelowM, gSettings.subtitleTowardM, out)) {
                state.subtitle = 1;
                state.subtitleAt[0] = out.x;
                state.subtitleAt[1] = out.y;
                state.subtitleAt[2] = out.z;
            }
        }
    }
    state.cut = gCutBase + gC.cut;
    if (gPov.location != nullptr && now - gPov.ms < 500) {
        state.holdRender = 1;
        state.holdLocation[0] = static_cast<float>(gC.hold.x);
        state.holdLocation[1] = static_cast<float>(gC.hold.y);
        state.holdLocation[2] = static_cast<float>(gC.hold.z);
        state.holdRotation[0] = gC.holdRotation.pitch;
        state.holdRotation[1] = gC.holdRotation.yaw;
        state.holdRotation[2] = gC.holdRotation.roll;
        state.holdFov = gC.holdFov;
        state.povLocationAddress = reinterpret_cast<std::uint64_t>(gPov.location);
        state.povRotationAddress = reinterpret_cast<std::uint64_t>(gPov.rotation);
        state.povFovAddress = reinterpret_cast<std::uint64_t>(gPov.fov);
    }
    gCameraHold.on = gSettings.camera && state.holdRender != 0;
    gNearHold = gSettings.nearPlane && !gNearPlaneOff && state.holdRender != 0;
    gCameraHold.location = {static_cast<float>(gC.hold.x), static_cast<float>(gC.hold.y), static_cast<float>(gC.hold.z)};
    gCameraHold.rotation = gC.holdRotation;
    gCameraHold.fov = gC.holdFov;
    DofOff();
    if (state.holdRender != 0) {
        // The people's light logged as it changes (game/SceneLighting; research/le2-conversations-in-world.md 20.1a): ME1 has no
        // director's lighting track, so here it only measures what relights them (the owner's Eden Prime report, 2026-12-02).
        std::vector<ue3::Object*> people{pawn};
        for (Tracked const& t : gC.actors) people.push_back(t.actor);
        scene_lighting::Watch(people, "convo");
    }
    link.publish(&state);
    gPublished = true;
    ++gWorldTicks;
    if (gInWorldForStay && gSettings.stay) {
        CheckDrawn();
    }
    gInWorldForStay = true;
    if (!gInWorld) {
        gInWorld = true;
        auto const& v = gFoot.floorView;
        auto const basis = engine::ToBasis(engine::UnrealRotation{gC.holdRotation.pitch, gC.holdRotation.yaw, gC.holdRotation.roll});
        double const commonZ = basis.right.z * v.offsetRight + basis.up.z * v.offsetUp + basis.forward.z * v.offsetForward;
        log::Info("floor lock: conversation hold start: locked {}, held base Z {:.3f}, common Z {:+.3f}, "
                  "render centre Z {:.3f}, IK head Z {:.3f}, floor Z {:.3f}",
            v.floorLocked, gC.hold.z, commonZ, gC.hold.z + commonZ, frame ? frame->headWorld.z : 0.0, v.pawnFloorZ);
        log::Info("convo: conversation {} in the world: the view held at {} ({}, yaw {:.0f}){}; arm IK and body follow {}", gC.number,
            F(gC.hold), gC.holdFrom, YawDeg(gC.holdRotation), gSettings.follow ? ", following his head bone's jumps" : "",
            frame ? "on" : "waiting for the host's world view");
    }
    SetStatus(std::format("{{\"on\": true, \"world\": true, \"conversation\": {}, \"shots\": {}, \"speaker\": \"{}\", \"wheel\": {}, "
                          "\"subtitle\": {}, \"subtitleAt\": [{:.3f}, {:.3f}, {:.3f}], \"held\": [{:.1f}, {:.1f}, {:.1f}], \"heldRender\": {}, "
                          "\"reanchors\": {}, \"frame\": {}, \"from\": \"{}\", \"kept\": {}, \"letGo\": {}, \"walks\": {}}}",
        gC.number, gC.shots, ShortName(gC.speaker), state.wheel != 0 ? "true" : "false", state.subtitle != 0 ? "true" : "false",
        state.subtitleAt[0], state.subtitleAt[1], state.subtitleAt[2], gC.hold.x, gC.hold.y, gC.hold.z, state.holdRender != 0 ? "true" : "false",
        gC.reanchors, frame ? "true" : "false", gC.holdFrom, gC.kept, gC.letGo, gC.walks));
}

bool InWorld() {
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    return sequel_conversation_world::InWorld();  // the sequels' module is the one there (Mod.cpp): arm IK runs in its held frame
#else
    return gInWorld;
#endif
}

ue3::Object* LiveConversation() {
    ue3::Object* const controller = player::Controller();
    return controller != nullptr ? ConversationNow(controller) : nullptr;
}

ue3::Object* LiveWheelHandler() {
    ue3::Object* const controller = player::Controller();
    return controller != nullptr ? WheelHandler(controller) : nullptr;
}

bool PersonHead(ue3::Object* actor, double place[3], std::string* name) {
    auto const head = HeadOf(actor);
    if (!head || !gRoomFrame) {
        return false;
    }
    XrVector3f const room = engine::ToTracking(*gRoomFrame, engine::UnrealVector{head->at.x, head->at.y, head->at.z});
    place[0] = static_cast<double>(room.x);
    place[1] = static_cast<double>(room.y);
    place[2] = static_cast<double>(room.z);
    if (name != nullptr) {
        *name = DisplayName(actor);
    }
    return true;
}

std::string Command(std::string const& rest) {
    std::istringstream words(rest);
    std::string verb;
    words >> verb;
    if (verb == "portrait-gaze") return PortraitGaze(words);
    if (verb == "world") {
        std::string what;
        words >> what;
        if (what == "off" || what == "file") {
            gModeOverride.reset();
            return std::format("convo: the mode from the file again: {}", cw::Name(gSettings.mode));
        }
        gModeOverride = what == "on" || what.empty() ? cw::Mode::World : cw::ParseMode(what.c_str(), cw::Mode::World);
        return std::format("convo: conversations {} until `mevr convo world off` (now)", cw::Name(*gModeOverride));
    }
    if (verb == "ride") {
        // `mevr convo ride on|off|file`: the romance ride for this session, or the file's [Cinematics] romanceRide again.
        std::string what;
        words >> what;
        if (what == "file" || what.empty()) {
            gRomanceOverride.reset();
        } else {
            gRomanceOverride = what != "off";
        }
        return std::format("convo: the romance ride {} ({}); {} so far, {}", RideWanted() ? "on" : "off",
            gRomanceOverride ? "this session" : "[Cinematics] romanceRide", gRomanceCount, gRomance.on ? "riding now" : "not riding");
    }
    if (verb == "body") {
        // `mevr convo body [log on|off]`: every flag that stops Shepard being drawn, now; `log`: the same line once a second.
        std::string what, value;
        words >> what >> value;
        if (what == "log") {
            gBodyLogOverride = value != "off";
            return std::format("convo: the body's visibility is {} (`convo: body:`)", *gBodyLogOverride ? "logged once a second in scenes" : "no longer logged");
        }
        ue3::Object* const controller = player::Controller();
        return BodyLine(controller, controller != nullptr ? player::Pawn(controller) : nullptr,
            controller != nullptr ? player::GameMode(controller) : std::nullopt);
    }
    {
        // Continuity and the walking rule (lane ME1CONT): `poseblend|rootlock|facing|cheats|restage|glide|continuity|motion` and
        // `walkrule|walkguard|walktriggers|walking`, each with the rest of the line.
        std::size_t const from = rest.find(verb);
        std::string args = from == std::string::npos ? std::string() : rest.substr(from + verb.size());
        args.erase(0, std::min(args.size(), args.find_first_not_of(' ')));
        while (!args.empty() && (args.back() == ' ' || args.back() == '\r' || args.back() == '\n')) {
            args.pop_back();
        }
        if (auto const out = ContinuityConsole(verb, args)) {
            return *out;
        }
        if (auto const out = WalkConsole(verb, args)) {
            return *out;
        }
    }
    if (verb == "walk") {
        // Tests without controllers: `mevr convo walk <x> <y> [seconds]` is the left stick for that long (default 3 s); `walk off`;
        // `walk toward <yaw> [seconds]` / `walk to <x> <y> [seconds]`: the stick that walks that world way, or straight at that place
        // (the sequels' test pushes: a wall, a ledge, the circle; lane ME1CONT).
        std::string x;
        words >> x;
        if (x == "off" || x.empty()) {
            gWalkOverride = {};
            return x.empty() ? std::string("usage: mevr convo walk <x> <y> [seconds] | toward <yaw> [s] | to <x> <y> [s] | off")
                             : std::string("convo: the walk override is off");
        }
        if (x == "toward" || x == "to") {
            std::string a, b, s;
            words >> a;
            // (`walk to owner [s]`: at the conversation's owner, where it stands now: the walk through the circle)
            std::optional<ue3::Vector> ownerAt;
            if (x == "to" && a == "owner" && gC.object != nullptr && ue3::runtime::IsAlive(gC.object)) {
                if (ue3::Object* const owner = gOwner.Read<ue3::Object*>(gC.object).value_or(nullptr); owner != nullptr && ue3::runtime::IsAlive(owner)) {
                    ownerAt = player::Location(owner);
                }
            }
            if (x == "to" && !ownerAt) words >> b;
            words >> s;
            auto const pa = ownerAt ? std::optional<double>(ownerAt->x) : ini::Number(a);
            auto const pb = ownerAt ? std::optional<double>(ownerAt->y) : x == "to" ? ini::Number(b) : std::optional<double>(0.0);
            if (!pa || !pb) {
                return "usage: mevr convo walk toward <yaw> [seconds] | to <x> <y> [seconds]";
            }
            double const seconds = std::clamp(s.empty() ? 3.0 : ini::Number(s).value_or(3.0), 0.1, 60.0);
            gWalkOverride = {};
            if (x == "to") {
                gWalkOverride.worldTo = std::pair<double, double>{*pa, *pb};
            } else {
                gWalkOverride.worldYawDeg = *pa;
            }
            gWalkOverride.untilMs = GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0);
            std::string const where = x == "to" ? std::format("to ({:.0f}, {:.0f})", *pa, *pb) : std::format("toward yaw {:.0f}", *pa);
            log::Info("convo: the test stick {} for {:.1f} s (mevr convo walk {})", where, seconds, x);
            return std::format("convo: the stick walks {} for {:.1f} s (worldMove {}, conversation {})", where, seconds, gSettings.move ? "on" : "off",
                gC.on ? "running" : "none");
        }
        double sx = 0.0, sy = 0.0, seconds = 3.0;
        std::string y, s;
        words >> y >> s;
        auto const px = ini::Number(x), py = ini::Number(y);
        if (!px || !py) {
            return "usage: mevr convo walk <x> <y> [seconds] | off";
        }
        sx = std::clamp(*px, -1.0, 1.0);
        sy = std::clamp(*py, -1.0, 1.0);
        if (auto const ps = s.empty() ? std::nullopt : ini::Number(s)) {
            seconds = std::clamp(*ps, 0.1, 60.0);
        }
        gWalkOverride = {static_cast<float>(sx), static_cast<float>(sy), GetTickCount64() + static_cast<std::uint64_t>(seconds * 1000.0)};
        return std::format("convo: the stick is ({:.2f}, {:.2f}) for {:.1f} s (worldMove {}, world mode {}, conversation {})", sx, sy, seconds,
            gSettings.move ? "on" : "off", gInWorld ? "up" : "not up", gC.on ? "running" : "none");
    }
    if (verb == "pick" || verb == "skip") {
        // Tests without controllers: the wheel's own reply pick (a wheel location 0..5, as the stick and A choose) or its skip
        // of the current line (what A / X do while a line plays).
        ue3::Object* const handler = WheelHandler(player::Controller());
        ue3::Function* const f = verb == "pick" ? gSelectEntry.Get() : gSkipConversation.Get();
        if (handler == nullptr || f == nullptr) {
            return std::format("convo: no conversation wheel handler{}", f == nullptr ? " (or its function wasn't found)" : "");
        }
        // Only on the game's own terms: a pick while the wheel is up and on a slot it uses, a skip while a line plays. A pick
        // between lines crashed the game inside the script (2026-11-06 12:23, research/59: it reads an empty reply list).
        bool const wheelUp = gDisplayingWheel.ReadBool(handler).value_or(false);
        int location = 0;
        if (verb == "pick") {
            words >> location;
            location = std::clamp(location, 0, 5);
            std::uint8_t const* const used = gSlotsUsed.At<std::uint8_t>(handler, location);
            if (!wheelUp || used == nullptr || *used == 0) {
                return std::format("convo: no pick: {}", !wheelUp ? "the wheel isn't up" : std::format("slot {} isn't used", location));
            }
        } else if (wheelUp) {
            return "convo: no skip: the wheel is up (pick a reply)";
        }
        ue3::Params parms(ue3::runtime::Get(), f);
        if (verb == "pick") {
            parms.Set("nWheelLocation", static_cast<std::uint8_t>(location));
        }
        bool const called = ue3::runtime::Call(handler, f, parms);
        return std::format("convo: {} called {}{}", verb == "pick" ? std::format("SelectConversationEntry({})", location) : "SkipConversation",
            called, parms.ReturnBool() ? std::format(", returned {}", *parms.ReturnBool()) : std::string());
    }
    if (verb == "stance") {
        std::string tag;
        words >> tag;
        return "convo: " + WriteStance(tag.empty() ? std::string("asked") : tag);
    }
    if (verb == "stances") {
        std::string what;
        words >> what;
        if (what == "file") {
            gStancesOverride.reset();
        } else {
            gStancesOverride = what != "off";
        }
        return std::format("convo: stances from above are {} (after the opening, each walk and at the end; %LOCALAPPDATA%\\MEVR\\stances)",
            gSettings.stances || gStancesOverride.value_or(false) ? "written" : "not written");
    }
    if (verb == "follow") {
        // Tests: in a scripted walk the simulated left stick follows Shepard's pawn (a player walking along), or not.
        std::string w;
        words >> w;
        if (w == "on" || w == "off") {
            gFollowShepard = w == "on";
        } else if (!w.empty()) {
            return "usage: mevr convo follow [on | off]";
        }
        return std::format("convo: following Shepard's walk in a moment: {}", gFollowShepard ? "on" : "off");
    }
    if (verb == "audit") {
        // The live audit so far, as the summary will have it (tools/conversation-from-save.ps1 -Report: a scene still playing
        // when the runner stops).
        if (!gC.on) {
            return "convo: audit: no conversation";
        }
        return std::format("convo: audit {{\"name\": \"{}\", \"seconds\": {:.1f}, \"world\": {}, \"audit\": {}}}", JsonText(gC.name),
            Seconds(), gC.world ? "true" : "false", gC.world ? AuditJson() : std::string("null"));
    }
    if (verb == "watch") {
        // `mevr convo watch on|off|auto`: a cutscene with no track for Shepard watched in first person ([Cinematics] worldWatch).
        std::string w;
        words >> w;
        if (w == "on" || w == "off") {
            gWatchOverride = w == "on";
        } else if (w == "auto") {
            gWatchOverride.reset();
        } else if (!w.empty()) {
            return "usage: mevr convo watch [on | off | auto]";
        }
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("convo: worldWatch {} ({}): a cutscene with no track for Shepard {} ({} watched so far)",
            gSettings.watch ? "on" : "off", gWatchOverride ? "mevr convo watch" : "[Cinematics] worldWatch",
            gSettings.watch ? "watched in first person where the player stands" : "on the 3D screen", gMomentsWatched);
    }
    if (verb == "remote") {
        // A remote shot (research/69 item 46): `mevr convo remote screen|follow|auto` (auto: [Cinematics] worldRemoteShots).
        std::string w;
        words >> w;
        if (w == "screen" || w == "follow") {
            gRemoteOverride = w == "screen";
        } else if (w == "auto") {
            gRemoteOverride.reset();
        } else if (!w.empty()) {
            return "usage: mevr convo remote [screen | follow | auto]";
        }
        gSettingsMs = 0;
        RefreshSettings();
        return std::format("convo: remote shots {} ({} so far on the 3D screen)", gSettings.remoteScreen
            ? "on the 3D screen, the player's place kept" : "followed in first person (worldRemoteShots = follow)", gRemoteMoments);
    }
    if (verb == "footage") {
        // The footage at half rate (research/85): `mevr convo footage [on | off | auto]` (on: every frame of the cinematic mode counts
        // as a remote shot, the host's hold tested without one; off: never; auto: the camera's distance decides).
        std::string w;
        words >> w;
        if (w == "on" || w == "off") {
            gFootageForce = w == "on";
        } else if (w == "auto") {
            gFootageForce.reset();
        } else if (!w.empty()) {
            return "usage: mevr convo footage [on | off | auto]";
        }
        return std::format("convo: footage {} ({}; {} remote shots so far, now {})", !gFootageForce ? "by the camera's distance"
            : *gFootageForce ? "forced on in the cinematic mode" : "forced off", "the host shows it at half rate with [Cinematics] remoteRate = half",
            gFootage.shots, gFootage.on ? "on" : "off");
    }
    if (verb == "stepup") {
        // The squad's step-up (cw::SquadStepsUp; [Cinematics] worldSquadStepUp): an A/B within one run.
        std::string w;
        words >> w;
        if (w == "on" || w == "off") {
            gStepUpForce = w == "on";
        } else if (w == "auto") {
            gStepUpForce.reset();
        } else if (!w.empty()) {
            return "usage: mevr convo stepup [on | off | auto]";
        }
        return std::format("convo: an authored formation kept, the squad behind you steps up: {} ({}, past {:.0f} deg); this scene: {} stepped up",
            StepUpWanted() ? "on" : "off", gStepUpForce ? "mevr convo stepup" : "[Cinematics] worldSquadStepUp", gSettings.squadStepUpDeg,
            gC.squadSteppedUp);
    }
    if (verb == "bodyaway" || verb == "showearly") {
        // Broken runs (tools/conversation-audit.ps1 -Canaries): a fixed bug brought back, so the audit shows it can catch it.
        std::string w;
        words >> w;
        bool& broken = verb == "bodyaway" ? gBodyAwayOldRule : gShowEarlyOff;
        if (w == "off" || w == "on") {
            broken = w == "off";
            log::Info("convo: {} {} ({})", verb, w, broken ? "a fixed bug brought back for a broken run" : "as built");
        } else if (!w.empty()) {
            return std::format("usage: mevr convo {} [on | off]", verb);
        }
        return verb == "bodyaway"
            ? std::format("convo: the body with the player in every conversation in the world: {}", broken
                    ? "off (item 35's fix undone: only a view held away, placed by the drawn head, the stick through a cut walks)" : "on")
            : std::format("convo: a scene shown as the walk to it begins: {}", broken ? "off (the script's black screen shows it)" : "on (worldShowEarly)");
    }
    if (verb == "stick") {
        // Tests: `stick left <x> <y> [seconds]` / `stick right <x> [seconds]`: the controller's stick as the conversation's walk and
        // turn read it (the wheel's latch included); `stick off`.
        std::string side, a, b, c;
        words >> side >> a >> b >> c;
        if (side == "off") {
            gTestStick = {};
            return "convo: the test stick is off";
        }
        auto const x = ini::Number(a);
        auto const y = side == "left" ? ini::Number(b) : std::optional<double>(0.0);
        auto const s = ini::Number(side == "left" ? c : b);
        if ((side != "left" && side != "right") || !x || !y) {
            return "usage: mevr convo stick left <x> <y> [seconds] | right <x> [seconds] | off";
        }
        std::uint64_t const until = GetTickCount64() + static_cast<std::uint64_t>(std::clamp(s.value_or(3.0), 0.1, 60.0) * 1000.0);
        if (side == "left") {
            gTestStick.lx = static_cast<float>(std::clamp(*x, -1.0, 1.0));
            gTestStick.ly = static_cast<float>(std::clamp(*y, -1.0, 1.0));
            gTestStick.leftUntilMs = until;
        } else {
            gTestStick.rx = static_cast<float>(std::clamp(*x, -1.0, 1.0));
            gTestStick.rightUntilMs = until;
        }
        return std::format("convo: the {} stick is ({:.2f}, {:.2f}) for {:.1f} s as the controller's (the wheel {}, the stick's latch {})", side, *x,
            *y, s.value_or(3.0), gC.wheel ? "up" : "down", gC.wheelStick.held ? "held" : "free");
    }
    if (verb == "markhead") {
        // A broken run: `markhead old` places the player by Shepard's head scaled about the view's pivot (the council hearing's
        // floating view, 2026-11-13); `markhead new` as built. Never set otherwise.
        std::string w;
        words >> w;
        if (w == "old" || w == "new") {
            gMarkHeadOld = w == "old";
            log::Info("convo: markhead {} ({})", w, gMarkHeadOld ? "a fixed bug brought back for a broken run" : "as built");
        }
        return std::format("convo: Shepard's head for the player's place: {}", gMarkHeadOld ? "old (scaled about the view: a broken run)" : "new");
    }
    if (verb == "eyeheight") {
        // A broken run (research/69 item 50): `eyeheight old` brings back the old rule (the opening's height from the head bone or
        // the view on foot, then eased at 1 m/s and 0.3 m/s; no held lock in the host), `eyeheight live` the rule (the floor
        // lock's height every frame). Never set otherwise.
        std::string w;
        words >> w;
        if (w == "old" || w == "live") {
            gEyeHeightOld = w == "old";
            log::Info("convo: eyeheight {} ({})", w, gEyeHeightOld ? "a fixed bug brought back for a broken run" : "as built");
        }
        return std::format("convo: the held view's height: {}", gEyeHeightOld ? "old (eased toward the player's: a broken run)"
                                                                               : "live (the floor lock's on foot, every frame)");
    }
    if (verb == "endfacing") {
        std::string w;
        words >> w;
        if (w == "on" || w == "off") gEndFacingOff = w == "off";
        return std::format("convo: at a held conversation's end the controller and the pawn {} turned to the held facing",
            gEndFacingOff ? "are not (a broken run)" : "are");
    }
    if (verb == "sticklatch" || verb == "stickturn" || verb == "matineefade") {
        // Broken runs: `sticklatch off` walks the stick that picked a reply at once; `stickturn off` turns nobody with the right
        // stick; `matineefade off` draws a moment's camera fade (the dark Spectre walk). Never set otherwise.
        std::string w;
        words >> w;
        bool& broken = verb == "sticklatch" ? gStickLatchOff : verb == "stickturn" ? gStickTurnOff : gMatineeFadeShown;
        if (w == "on" || w == "off") {
            broken = w == "off";
            log::Info("convo: {} {} ({})", verb, w, broken ? "a fixed bug brought back for a broken run" : "as built");
        } else if (!w.empty()) {
            return std::format("usage: mevr convo {} [on | off]", verb);
        }
        return std::format("convo: {}: {}", verb, broken ? "off (a broken run)" : "on");
    }
    if (verb == "stall") {
        std::uint32_t ms = 0;
        double afterS = 0.0;
        words >> ms >> afterS;
        if (ms == 0 || ms > 8000 || afterS < 0.0) {
            return "usage: mevr convo stall <ms 1..8000> [afterS]: the game thread sleeps once, in a conversation shown in the world";
        }
        gTestStall = {ms, GetTickCount64() + static_cast<std::uint64_t>(afterS * 1000.0)};
        return std::format("convo: stall: the game thread will sleep {} ms in {:.1f} s (once a conversation is shown in the world)", ms, afterS);
    }
    if (verb == "hide" || verb == "nearplane") {
        // Broken runs for the "was it drawn" rules (research/69 "Obvious bugs, measured"): `hide body|person on|off` hides the
        // player's body mesh or the conversation owner's while a scene plays in the world; `nearplane off` draws the director's
        // near plane from the eyes. Never set otherwise.
        std::string what = verb == "nearplane" ? std::string("plane") : std::string();
        if (verb == "hide") {
            words >> what;
        }
        std::string w;
        words >> w;
        if ((verb == "hide" && what != "body" && what != "person") || (!w.empty() && w != "on" && w != "off")) {
            return verb == "hide" ? std::string("usage: mevr convo hide body|person [on | off]") : std::string("usage: mevr convo nearplane [on | off]");
        }
        bool& flag = what == "body" ? gHideBodyTest : what == "person" ? gHidePersonTest : gNearPlaneOff;
        if (!w.empty()) {
            // hide ... on: hidden (a bug brought in); nearplane off: the fix undone.
            flag = verb == "hide" ? w == "on" : w == "off";
            log::Info("convo: {} {} {} (a broken run's switch: {})", verb, what, w, flag ? "the bug brought in" : "as built");
        }
        return verb == "hide" ? std::format("convo: hide {}: {}", what, flag ? "on (hidden while a scene plays in the world)" : "off")
                              : std::format("convo: the on-foot near plane kept from the eyes: {}", flag ? "off (the director's drawn)" : "on");
    }
    if (verb == "seat") {
        // `mevr convo seat [place|follow|upright on|off]`: a seat is a place (the rule, research/76 section 11); follow is the broken
        // run (the view follows his authored sit-down) for this session; upright off: the view at the sit's own head (section 12.4).
        std::string w;
        words >> w;
        if (w == "upright") {
            std::string v;
            words >> v;
            if (v == "on" || v == "off") gSeatUprightOn = v == "on";
            return std::format("convo: a seat's view at his upright seated head: {}", gSeatUprightOn ? "on (the rule)" : "off (the sit's head)");
        }
        if (w == "place" || w == "follow") {
            gSeatFollow = w == "follow";
            gSeat = {};
            gSeatPlace = {};
        }
        return std::format("convo: seats: {} (phase {}, seats {}, the view moved {:.2f} m)",
            gSeatFollow ? "follow (the broken run: the view follows his sit-down)" : "a place (the rule: one move under a dip)",
            cw::Name(gSeatPlace.phase), gSeatPlace.seats, gSeatPlace.movedUnits / kUnitsPerMeter);
    }
    if (verb == "legs") {
        // `mevr convo legs [on|off]`: the legs standing under the player in held scenes (the rule); off is the broken run.
        std::string w;
        words >> w;
        if (w == "on" || w == "off") arm_ik::SetSceneLegs(w == "on");
        return std::format("convo: the legs stand under the player in held scenes: {} (now {:.2f})",
            arm_ik::SceneLegsOn() ? "on (the rule)" : "off (the broken run: the scene's animated legs)", BodyAway().legsStand);
    }
    if (verb == "headdrive") {
        // `mevr convo headdrive [on|off|auto]`: the player's head drives Shepard in a held scene (on by rule); off is the old rule's
        // broken run (his body the animation's wherever it leans: eyes-off-body must catch it).
        std::string w;
        words >> w;
        if (w == "on" || w == "off") {
            gHeadDriveOverride = w == "on";
        } else if (w == "auto") {
            gHeadDriveOverride.reset();
        } else if (!w.empty()) {
            return "usage: mevr convo headdrive [on | off | auto]";
        }
        return std::format("convo: the player's head drives Shepard in held scenes: {}{}; now {} (his drawn head {} from the eyes, at most "
                           "{:.2f} m this scene; hidden {} times, now {})", gHeadDriveOverride.value_or(true) ? "on" : "off",
            gHeadDriveOverride ? " (mevr convo headdrive)" : " (the rule)", gHd.drive ? "driving" : "not driving",
            std::isfinite(gHd.gapM) ? std::format("{:.2f} m", gHd.gapM) : std::string("unknown"), gHd.maxGapM, gHd.hides,
            gHd.hid ? "hidden" : "shown");
    }
    if (verb == "eyes") {
        // Tests (A/B): the eyes stand-in off, or back to worldLookEyes.
        std::string w;
        words >> w;
        if (w == "off") {
            gEyesOverride = false;
        } else if (w == "on") {
            gEyesOverride.reset();
        } else if (!w.empty()) {
            return "usage: mevr convo eyes [on | off]";
        }
        return std::format("convo: eyes stand-in {} ({}); now {}", gEyesOverride.value_or(gSettings.lookEyes) ? "on" : "off",
            gEyesOverride ? "mevr convo eyes off" : "worldLookEyes", gEyesOn ? "standing in for Shepard's body" : "not needed");
    }
    if (verb == "turn") {
        // Tests: the right stick's turn without controllers (`turn <degrees>`, + to the right), as one snap flick.
        std::string d;
        words >> d;
        auto const degrees = ini::Number(d);
        if (!degrees) {
            return "usage: mevr convo turn <degrees>";
        }
        if (!gC.on || !gC.world || !gC.openingDone) {
            return "convo: no conversation in the world past its opening";
        }
        ik::Vec3 const before = PlayerEyes();
        TurnBy(*degrees);
        return std::format("convo: turned {:.0f} deg (in all {:.0f}); the eyes were at {}", *degrees, gC.turnedDeg, F(before));
    }
    if (verb == "goto") {
        // Tests: the simulated stick toward the scene's wanted mark for Shepard (`goto`), or a point (`goto <x> <y>`).
        if (!gC.on) {
            return "convo: no conversation";
        }
        std::string x, y;
        words >> x >> y;
        std::optional<ik::Vec3> to;
        if (auto const px = ini::Number(x), py = ini::Number(y); px && py) {
            auto const at = gC.playerPawn != nullptr ? player::Location(gC.playerPawn) : std::nullopt;
            to = ik::Vec3{*px, *py, at ? at->z : gC.hold.z};
        }
        StartSteer("asked (mevr convo goto)", to);
        return gC.steerTo ? std::format("convo: steer: toward {}", F(*gC.steerTo))
                          : std::string(gC.sceneWants || to ? "convo: steer: already there" : "convo: steer: no place the scene wants Shepard on");
    }
    if (verb == "ahead") {
        if (!gC.on) {
            return "convo: no conversation";
        }
        ue3::Object* const controller = player::Controller();
        return "convo: " + AheadLine(MovementAhead(controller != nullptr ? player::BioPawn(controller) : nullptr));
    }
    if (verb == "end") {
        // Tests (a survey's conversation that loops past its time, a pass that wants only an opening): ended the way the game
        // ends one early, BioWorldInfo.EndCurrentConversation (0xB58790: the conversation flagged ended, its EndConversation,
        // then the world lets go of it, m_oCurrentConversation = None). EndConversation called on the conversation alone left
        // the world updating it: its next tick read the current reply through lists already gone and the game ended 20 ms
        // later (MassEffect1.exe+0xC87E81 in 0xC87830, 1 of 3 forced ends of Benezia's scene, 2026-11-13; research/69 item 37).
        ue3::Object* const controller = player::Controller();
        ue3::Object* const info = controller != nullptr ? gActorWorldInfo.Read<ue3::Object*>(controller).value_or(nullptr) : nullptr;
        ue3::Object* const current = ConversationNow(controller);
        if (info == nullptr || current == nullptr || gEndCurrentConversation.Get() == nullptr) {
            return "convo: no conversation to end";
        }
        ue3::Params p(ue3::runtime::Get(), gEndCurrentConversation.Get());
        bool const called = ue3::runtime::Call(info, gEndCurrentConversation.Get(), p);
        bool const letGo = gCurrentConversation.Read<ue3::Object*>(info).value_or(nullptr) != current;
        log::Info("convo: mevr convo end: BioWorldInfo.EndCurrentConversation called {}, the world {} the conversation{}", called,
            letGo ? "let go of" : "still holds", current == gC.object ? "" : " (not the one followed)");
        return std::format("convo: BioWorldInfo.EndCurrentConversation called {}; the world {} the conversation", called,
            letGo ? "let go of" : "still holds");
    }
    if (verb == "dump" || verb.empty()) {
        auto const gameMode = player::GameMode(player::Controller());
        std::string out = std::format("convo: mode {}; game mode {}; ", cw::Name(CurrentMode()), gameMode ? static_cast<int>(*gameMode) : -1);
        if (!gC.on) {
            return out + "no conversation";
        }
        out += std::format("conversation {} ({}), {:.1f} s, {} shots, speaker {}, entry {}, wheel {}; actors:", gC.number, gC.name,
            Seconds(), gC.shots, ShortName(gC.speaker), gC.entry, gC.wheel ? "up" : "down");
        for (Tracked const& t : gC.actors) {
            auto const at = ue3::runtime::IsAlive(t.actor) ? player::Location(t.actor) : std::nullopt;
            out += std::format(" {} {}", t.name, at ? F(V(*at)) : std::string("gone"));
        }
        return out;
    }
    return "usage: mevr convo [dump | world on|off|screen|vr | pick <0..5> | skip | end | stance [tag] | stances on|off|file | ahead | "
           "goto [x y] | turn <deg> | eyes [on|off] | follow [on|off] | bodyaway|showearly [on|off] | stepup [on|off|auto] | audit]";
}

std::string StatusJson() {
    std::lock_guard lock(gStatusMutex);
    return gStatusJson;
}

void LogStats() {
    if (gInWorld) {
        log::Info("convo: in the world for {} ticks (conversation {}, {} shots so far)", gWorldTicks, gC.number, gC.shots);
    }
    if (gAiStalled != 0) {
        log::Info("convo: walk: {} walks to a mark the game's AI couldn't make since the last line like this (they stayed)", gAiStalled);
        gAiStalled = 0;
    }
    if (gAiFellBack != 0) {
        log::Info("convo: walk: {} walks the game's AI refused taken over by the engine's walking since the last line like this", gAiFellBack);
        gAiFellBack = 0;
    }
    if (gUnseenTaken != 0) {
        log::Info("convo: walk: {} marks no walk could make put on out of the player's sight since the last line like this", gUnseenTaken);
        gUnseenTaken = 0;
    }
    if (engine::voice_place::Installed()) {
        engine::voice_place::Stats const v = engine::voice_place::Take();
        if (v.voices != 0 || v.placed != 0 || v.offThread != 0 || v.faults != 0) {
            log::Info("convo: voices: {} people's voices placed now; {} of {} sound source updates placed this period{}{}", v.voices, v.placed,
                v.updates, v.offThread != 0 ? std::format("; {} seen on another thread and left alone", v.offThread) : "",
                v.faults != 0 ? std::format("; {} faults in the hook (after three it places nothing)", v.faults) : "");
        }
    }
}

void Shutdown(Link const& link) {
    ReleaseWalkAlong("the mod unloads");
    EndShownEarly(false);
    if (gEyes != nullptr && ue3::runtime::IsAlive(gEyes) && gActorDestroy.Get() != nullptr) {
        ue3::Params p(ue3::runtime::Get(), gActorDestroy.Get());
        ue3::runtime::Call(gEyes, gActorDestroy.Get(), p);
    }
    gEyes = nullptr;
    ClearVoices();
    engine::conversation_hooks::SetKeepProvider(nullptr);
    End("the mod unloads");
    StopWorld(link, "the mod unloads");
}

} // namespace mevr::game::conversation_world
