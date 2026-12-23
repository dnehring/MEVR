// SPDX-License-Identifier: MIT
// The hot-reloadable part of MEVR. Everything that changes often lives behind these entry
// points; the host ASI only owns the loader hookup, the engine tick and the Present hook.

#include "mod/ModApi.hpp"
#include "mod/GameplayActions.hpp"

#include "core/DevChannels.hpp"
#include "core/Exe.hpp"
#include "core/Hook.hpp"
#include "core/Hotkey.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/AimRay.hpp"
#include "core/vr/Calibration.hpp"
#include "core/vr/Controllers.hpp"
#include "core/vr/Floor.hpp"
#include "core/vr/HostView.hpp"
#include "game/Player.hpp"
#include "game/HandCalibration.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/Output.hpp"
#include "core/vr/TestRequest.hpp"
#include "core/vr/ViewSync.hpp"
#include "engine/SettingsFile.hpp"
#include "engine/Addresses.hpp"
#include "engine/BonePose.hpp"
#include "engine/CallFunction.hpp"
#include "engine/CodeDump.hpp"
#include "engine/BodyBounds.hpp"
#include "engine/ShadowOptions.hpp"
#include "engine/NameLookup.hpp"
#include "engine/VoicePlace.hpp"
#include "engine/CoverAcquire.hpp"
#include "engine/ConversationHooks.hpp"
#include "engine/ExitHooks.hpp"
#include "engine/SelectionGaze.hpp"
#include "engine/Engine.hpp"
#include "engine/GameAdapter.hpp"
#if defined(MEVR_LE2_DIAGNOSTIC)
#include "engine/Legacy.hpp"
#endif
#include "engine/NativesDump.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/ReflectCheck.hpp"
#include "engine/SceneView.hpp"
#include "game/ArmIk.hpp"
#include "game/BodyCalibration.hpp"
#include "game/BodyFollow.hpp"
#include "game/CallTrace.hpp"
#include "game/MakoGunner.hpp"
#include "game/CameraProbe.hpp"
#include "game/CombatStance.hpp"
#include "game/Sprint.hpp"
#include "game/PowerArc.hpp"
#include "game/ProjectileBus.hpp"
#include "game/PowerVfx.hpp"
#include "core/vr/VfxBolt.hpp"
#include "core/vr/VfxDash.hpp"
#include "game/Comfort.hpp"
#include "game/ConsoleRequest.hpp"
#if defined(MEVR_LE2_DIAGNOSTIC)
#include "engine/Le2DiagnosticHost.hpp"
#include "engine/Le2ControlHost.hpp"
#endif
#include "game/SystemSettings.hpp"
#include "game/GameVignette.hpp"
#include "game/LensEffects.hpp"
#include "game/PlanarReflections.hpp"
#include "game/GameArt.hpp"
#include "game/OmniTool.hpp"
#include "game/HoloProbe.hpp"
#include "game/ArmFxProbe.hpp"
#include "game/GameMenuRequest.hpp"
#include "game/GuiCursor.hpp"
#include "game/Fingers.hpp"
#include "game/GamepadBridge.hpp"
#include "game/GamepadMapping.hpp"
#include "game/InputArbiter.hpp"
#include "game/GunKick.hpp"
#include "game/AnimDriver.hpp"
#include "game/SquadGaze.hpp"
#include "game/DanceStage.hpp"
#include "game/Hair.hpp"
#include "game/GunHand.hpp"
#include "game/HandContact.hpp"
#include "game/HandAim.hpp"
#include "game/HandTargets.hpp"
#include "game/HeadSim.hpp"
#include "game/HeadTracking.hpp"
#include "game/HudPieces.hpp"
#include "game/ScreenReticle.hpp"
#include "game/Interact.hpp"
#include "game/Le3GalaxyRetention.hpp"
#include "game/Le3GalaxyCapture.hpp"
#if defined(MEVR_GAME_LE2)
#include "game/FirewalkerCrewPose.hpp"
#include "game/Le2GalaxyCapture.hpp"
#include "game/SkycarSeat.hpp"
#include "game/SkycarHide.hpp"
#include "game/SkycarRestyle.hpp"
#include "game/SkycarShell.hpp"
#include "game/HammerheadScope.hpp"
#include "game/SkycarPassenger.hpp"
#include "ue3/Handles.hpp"
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/GalaxyProjectorFlow.hpp"  // the ray's haptics (game/GalaxyRay)
#endif
#include "game/Mako.hpp"
#include "game/AtlasArms.hpp"
#include "game/MountedGun.hpp"
#include "game/TargetLaser.hpp"
#include "game/Holsters.hpp"
#include "game/CockpitRuntime.hpp"
#include "game/VehicleControls.hpp"
#include "game/VehicleSeat.hpp"
#include "game/FocusPause.hpp"
#include "game/CameraCollision.hpp"
#include "game/CameraShake.hpp"
#include "game/MenuPause.hpp"
#include "game/Posture.hpp"
#include "game/VrCover.hpp"
#include "game/ScriptedCover.hpp"
#include "engine/KismetCoverCheck.hpp"
#include "game/ScopeCapture.hpp"
#include "game/Sights.hpp"
#include "game/SkeletonProbe.hpp"
#include "game/GalaxyDump.hpp"
#include "game/GalaxyMap.hpp"
#include "game/WorldUi.hpp"
#include "game/WorldDrawn.hpp"
#include "game/PausedBody.hpp"
#include "game/PoseCovers.hpp"
#include "game/AiWalk.hpp"
#include "game/TutorialHints.hpp"
#include "game/ConversationExit.hpp"
#include "game/ConversationWorld.hpp"
#include "game/SequelConversationWorld.hpp"
#include "game/SceneAction.hpp"
#include "game/AuthoredMoment.hpp"
#include "game/ConversationFlow.hpp"
#include "game/SoundPlace.hpp"
#include "game/Thespian.hpp"
#include "core/vr/ConversationWorld.hpp"
#include "game/PowerWheel.hpp"
#include "game/SequelCooldowns.hpp"
#include "game/BioticGod.hpp"
#include "game/Spectator.hpp"
#include "game/SquadAck.hpp"
#include "game/SquadContext.hpp"
#include "game/SquadOrders.hpp"
#include "game/SquadPlace.hpp"
#include "game/SquadPowerWheel.hpp"
#include "game/BodyBase.hpp"
#include "game/BodyScale.hpp"
#include "game/Voice.hpp"
#include "core/vr/Voice.hpp"
#include "game/SquadWeapons.hpp"
#include "game/SupportGrip.hpp"
#include "game/Throwables.hpp"
#include "game/Traversal.hpp"
#include "game/Knockdown.hpp"
#include "game/HitReaction.hpp"
#include "game/Le3Traversal.hpp"
#include "game/Melee.hpp"
#include "game/Vent.hpp"
#include "game/Reload.hpp"
#include "game/ViewAnchor.hpp"
#include "game/ViewLevel.hpp"
#include "game/Weapon.hpp"
#include "ue3/Runtime.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

namespace {

#if defined(MEVR_GAME_LE2)
void UpdateSkycarPassenger(std::optional<unsigned char> mode, float deltaSeconds) {
    using namespace mevr;
    static bool ready = false;
    static float untilNextCheck = 0.f;
    if (mode != 4) {
        ready = false;
        untilNextCheck = 0.f;
        return;
    }
    untilNextCheck -= deltaSeconds;
    if (ready || untilNextCheck > 0.f) return;
    untilNextCheck = .25f;

    static ue3::ClassRef componentClass{"Engine.SkeletalMeshComponent", ue3::kEveryGame};
    static ue3::FieldRef base{"Engine.Actor", "Base", ue3::kEveryGame};
    static ue3::FieldRef hidden{"Engine.Actor", "bHidden", ue3::kEveryGame};
    static ue3::FieldRef attached{"Engine.ActorComponent", "bAttached", ue3::kEveryGame};
    static ue3::FieldRef animSets{"Engine.SkeletalMeshComponent", "AnimSets", ue3::kEveryGame};
    static ue3::FieldRef sequences{"Engine.AnimSet", "Sequences", ue3::kEveryGame};
    static ue3::FunctionRef reattach{"Engine.Actor.ReattachComponent", ue3::kEveryGame};
    auto& r = ue3::runtime::Get();
    auto* taxi = game::player::Pawn(game::player::Controller());
    auto* componentType = componentClass.Get();
    if (taxi == nullptr || componentType == nullptr || !r.IsAlive(taxi) ||
        r.NameText(r.ClassOf(taxi)) != "SFXVehicleHover_TaxiCab") return;

    // The actor's primary component can resolve to its head. Look for the
    // exact cooked body subobject even if it has not registered with the actor.
    for (int i = 0, count = r.ObjectCount(); i < count; ++i) {
        auto* body = r.ObjectAt(i);
        if (body == nullptr || !r.IsAlive(body) || !r.IsA(body, componentType) || r.NameText(body) != "Body") continue;
        auto* actor = r.OuterOf(body);
        if (actor == nullptr || !r.IsAlive(actor) || r.NameText(actor) != "MEVR_LiaraPassenger" ||
            r.FullName(actor) != "SkeletalMeshActor BioD_Exp1Lvl2_100Carchase.TheWorld.PersistentLevel.MEVR_LiaraPassenger") continue;
        if (base.Read<ue3::Object*>(actor).value_or(nullptr) != taxi || hidden.ReadBool(actor).value_or(true)) return;
        if (attached.ReadBool(body).value_or(false)) {
            ready = true;
            return;
        }

        // The level can register the actor before its animation export resolves.
        // Reattach only after the passenger's cooked animation is live.
        const auto sets = animSets.Read<ue3::TArray<ue3::Object*>>(body);
        if (!sets || sets->count != 1 || sets->data == nullptr || sets->data[0] == nullptr ||
            !r.IsAlive(sets->data[0]) || r.NameText(sets->data[0]) != "MEVR_LiaraPassengerAnimSet") return;
        const auto clips = sequences.Read<ue3::TArray<ue3::Object*>>(sets->data[0]);
        if (!clips || clips->count != 1 || clips->data == nullptr || clips->data[0] == nullptr ||
            !r.IsAlive(clips->data[0]) || r.NameText(clips->data[0]) != "MEVR_LiaraPassengerMotion") return;

        if (auto* fn = reattach.Get()) {
            ue3::Params params(r, fn);
            if (params.Set("ComponentToReattach", body) && ue3::runtime::Call(actor, fn, params)) {
                ready = attached.ReadBool(body).value_or(false);
                if (ready) log::Info("LE2 Skycar: Liara's seated animation component initialized");
            }
        }
        return;
    }
}
#endif

constexpr double kStartupRetrySeconds = 1.0;
// The status block (heartbeat and every module's LogStats): every 5 s while developing; the players' build every 30 s (the log
// grew about 5 MB an hour at 5 s, mostly these lines; docs/release-checklist.md "Logs"). [Debug] heartbeatS overrides, read once.
double HeartbeatSeconds() {
    static double const seconds = [] {
        int const fileValue = mevr::dev_channels::ReadDebugInt(mevr::engine::SettingsFile(), L"heartbeatS");
        return fileValue > 0 ? static_cast<double>(fileValue) : (mevr::dev_channels::kDevelopmentBuild ? 5.0 : 30.0);
    }();
    return seconds;
}

std::unique_ptr<mevr::hook::Context> gInit;
std::atomic<bool> gActive{false};  // read on the render thread too
// LE1: the host runs Halcyon's renderer (HostServices::controllers set). Then the mod does no VR
// output, render-path head tracking, reflection fix or XInput hooking of its own (the renderer
// does all of those), and gets the motion controllers from the host.
mevr::HostServices const* gHost = nullptr;
bool gHostOwnsVr = false;
bool gToldHostOwnsVr = false;
bool gToldStateMismatch = false;
// Host renderer (HostServices v4): it publishes its view (game/view_anchor maps the controllers
// into the world with it) and takes our word on hand aim (its head aim stops while we aim).
bool gHostView = false;
// Host renderer: this tick's controllers and view came from the host (state sizes match; always
// in the monolithic build, which shares them).
bool gHostDataOk = false;
// Host renderer: a headset session has shown up (the host published a view or a controller
// sample) since the host started. Until then, arm IK's desktop test stands in for it.
bool gHeadsetSeen = false;
// Host renderer: hand aim comes on by itself the first time a motion controller aims, unless `,`
// has decided it this session.
bool gHandAimChosen = false;
bool gHandAimReported = false;  // what the host was last told
// Host renderer: arm IK comes on by itself the first time tracked controllers have a view to be
// placed in, unless `.` has decided it this session.
bool gArmIkChosen = false;
// Host renderer (HostServices v6): it draws the reticle along the gun's aim ray we publish.
bool gToldNoAimRay = false;
bool gAimRaySent = false;  // a ray was published (cleared again at shutdown)
bool gToldNoSight = false;
bool gSightSent = false;  // a sight was published (cleared again at shutdown)
float gTickSeconds = 0.0f;  // this tick's delta, for what runs deep in the tick (the scope capture's hold)
// Host renderer (HostServices v7): it runs the two-handed grip's pad mapping.
bool gToldNoSupportGrip = false;
bool gHooked = false;  // ProcessEvent hook live (after the script packages loaded)
// Our reflection layer (ue3/, research/34) found and checked against LExSDKv2 (once per load).
bool gReflectChecked = false;
bool gEngineProbe = false;
bool gEngineProbePassed = false;
bool gEngineRequests = false;
bool gToldLayerOff = false;  // the startup gate said it goes on without the layer
bool gSceneViewHooked = false;
bool gGamepadHooked = false;  // XInput hooks (once the game has loaded an XInput DLL)
bool gCallFunctionHooked = false;  // installed the first time hand aim is turned on
bool gHandAimAvailable = false;
bool gMeleeOn = false;
#if defined(MEVR_GAME_LE3)
// ME3's stroke melee (game/Melee's staged rules): on by default since the owner's answer of 2026-11-17, as on ME1 and ME2
// ([Throwables] melee = 0 turns strikes off on every game); the heavy "chamber and strike" stays opt-in (`mevr melee
// heavy-gestures on`) until docs/trilogy-plan.md question 7 is answered.
bool gMeleeRequests = true;
bool gMeleeGestures = true;
#else
bool gMeleeRequests = false;  // read only by ME3's staged adapter (ME1 and ME2 feed their strokes elsewhere)
bool gMeleeGestures = false;
#endif
bool gMeleeHeavyGestures = false;
#if defined(MEVR_GAME_LE3)
// ME3's double A at cover (research/81 section 9.5): off by default until a run has crossed the first hours' 18 vault and climb-up
// places; the flip is game/Le3Traversal.hpp's kDoubleTapByDefault (`mevr traversal gestures on|off` for a session).
bool gTraversalGestures = mevr::game::traversal::le3::kDoubleTapByDefault;
#else
bool gTraversalGestures = false;
#endif
bool gTraversalOn = false;  // native custom-action observers require the CallFunction hook
bool gPowerVfxOn = false;   // the charge's StartPhase handler is registered (game/PowerVfx)
bool gBonePoseTried = false;  // the arm writeback hook goes in the first time arm IK is turned on
bool gBonePoseHooked = false;
bool gBodyBoundsHooked = false;  // the player's body bounds padded (engine/BodyBounds): goes in with the arm writeback
bool gShadowOptionsTried = false;   // ME1's ApplyGraphicsOptions with the shadow option off (engine/ShadowOptions)
bool gShadowOptionsHooked = false;
// The cover test hook (engine/cover_acquire) goes in the first time noCover is wanted (game/posture).
bool gCoverHookTried = false;
bool gCoverHooked = false;
// The sequels' native Kismet cover check (engine/kismet_cover_check) goes in once game/scripted_cover has started.
bool gKismetCoverTried = false;
bool gKismetCoverHooked = false;
bool gSelectionHookTried = false;
bool gSelectionHooked = false;
bool gConversationHooksTried = false;
bool gConversationHooked = false;
// People leaving a first-person conversation (engine/ExitHooks, game/ConversationExit): goes in once it is first wanted.
bool gExitHookTried = false;
bool gExitHooked = false;
// The sound source update (engine/VoicePlace): goes in once the conversation hooks or game/SoundPlace (people near the player,
// the gun; research/69 A1, A2) first want it.
bool gVoicePlaceTried = false;
bool gVoicePlaceHooked = false;
// `]` is the one switch a player needs: once a VR session runs, every VR feature comes on with
// it (stereo, 6DOF, hand aim, arm IK), and turning VR off (or quitting from the headset) turns
// them off. The headset sleeping doesn't count as off. Within a session the feature keys switch
// each one individually (A/B tests, isolating a problem); the next `]` on resets them.
bool gVrFeatures = false;

mevr::Hotkey gVrToggleKey{VK_OEM_6};    // ]  VR on / off, with all VR features
mevr::Hotkey gModeToggleKey{VK_OEM_4};  // [  head-tracked / screen
mevr::Hotkey gHeadPathKey{VK_OEM_5};    // \  head path: render / camera / off (A/B)
mevr::Hotkey gHeadSimKey{VK_OEM_7};     // '  desktop head simulator: sweep / nod / off
mevr::Hotkey gStereoKey{VK_OEM_1};      // ;  stereo: mono / alternate-eye (render path, headset)
mevr::Hotkey gPositionKey{VK_OEM_2};    // /  6DOF: head position moves the view (render path)
mevr::Hotkey gHandAimKey{VK_OEM_COMMA}; // ,  aim weapons with the right controller (on foot)
mevr::Hotkey gArmIkKey{VK_OEM_PERIOD};  // .  VRIK arms follow the controllers (no headset: desktop test pose)
mevr::Hotkey gCinemaKey{VK_OEM_PLUS};   // =  conversations, cutscenes, menus on the virtual screen
mevr::Hotkey gLockstepKey{VK_OEM_MINUS}; // -  lockstep on / off (frame pacing A/B)
bool gAutoCinema = true;
// The game mode can flicker (e.g. between conversation lines); switch the screen only once a
// state has held this long, so every flicker isn't a layer change.
constexpr double kScreenSwitchSeconds = 0.3;
bool gScreenWanted = false;
bool gScreenShown = false;
double gScreenWantedFor = 0.0;

double gRetryTimer = kStartupRetrySeconds;  // first attempt on the first tick
double gHeartbeatElapsed = 0.0;
unsigned gHeartbeatFrames = 0;
unsigned gHeartbeats = 0;

// Lockstep: after each engine tick, wait until that frame is presented, so the head pose read
// for the next frame is predicted for the display time it will actually be shown at (vrframework
// guide 07). Off by default: in game it serialized the game and render threads, dropping 88 fps
// to 50 (2026-10-08). The runtime reprojects each image from the pose it carries, so a pose
// predicted a frame ahead (vr::output::SetLockstep) costs little. Pairing images with views doesn't depend on it (view_sync consumes one view per
// Present). The timeout only guards against a frame that never presents: it's long enough that
// an ordinary hitch never trips it, since a timed-out wait lets the game run a frame ahead.
constexpr std::uint32_t kLockstepTimeoutMs = 100;
// Several timeouts in a row mean a view whose frame never presented is stuck at the front of
// the queue (every image would get the previous frame's view): drop it.
constexpr unsigned kDriftTimeouts = 3;
bool gLockstep = false;
unsigned gLockstepWaits = 0;
unsigned gLockstepTimeouts = 0;
unsigned gConsecutiveTimeouts = 0;
// Presents seen when the last wait timed out: if none came since, presenting has stopped
// (e.g. minimized), so waiting would only slow the game to the timeout rate.
std::optional<std::uint64_t> gPresentsAtTimeout;
unsigned gDriftRecoveries = 0;
double gLockstepWaitMs = 0.0;

void WaitForThisFrameToPresent() {
    using namespace mevr;
    if (!gLockstep || !vr::output::WantsHeadTracking() || !vr::output::ShowsFrames() || !vr::view_sync::HasPendingFrame()) {
        gConsecutiveTimeouts = 0;
        return;
    }
    if (gPresentsAtTimeout) {
        if (vr::view_sync::PresentCount() == *gPresentsAtTimeout) {
            return;  // still no Present since the last timeout
        }
        gPresentsAtTimeout.reset();
    }
    LARGE_INTEGER start{};
    LARGE_INTEGER end{};
    LARGE_INTEGER frequency{};
    QueryPerformanceCounter(&start);
    bool const presented = vr::view_sync::WaitForPresent(kLockstepTimeoutMs);
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    ++gLockstepWaits;
    gLockstepWaitMs += static_cast<double>(end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart;
    if (presented) {
        gConsecutiveTimeouts = 0;
        return;
    }
    ++gLockstepTimeouts;
    gPresentsAtTimeout = vr::view_sync::PresentCount();
    if (++gConsecutiveTimeouts >= kDriftTimeouts) {
        vr::view_sync::DropOldest();
        gConsecutiveTimeouts = 0;
        ++gDriftRecoveries;
    }
}

// The script packages are in once Engine.Camera.UpdateCamera exists (head tracking's first function,
// the old gate). Every game asks our reflection layer, retrying ue3::runtime::Init each second until it's up
// (research/34 stage 3; before, LExSDKv2's object scan; LE2 since M1, LE3 since L3-1). No game reads the engine
// through LExSDKv2 when the layer is off (T04, docs/trilogy-plan.md).
bool ScriptPackagesLoaded() {
    using namespace mevr;
    if (!ue3::runtime::Init()) {
        if (ue3::runtime::Pending()) {
            return false;  // the game is still starting: the next try is in a second
        }
        // Off for good (it said why): the game modules stand down, nothing is left to wait for.
        if (!gToldLayerOff) {
            gToldLayerOff = true;
            log::Warn("script hooks: our reflection layer is off, so the script packages can't be waited for; going on "
                      "without them (the game features stay off)");
        }
        return true;
    }
    return ue3::runtime::Get().FindFunction("Engine.Camera.UpdateCamera") != nullptr;
}

// Script-level hooks need Engine.u/SFXGame.u loaded, which happens after attach. Handlers are
// registered before the ProcessEvent hook goes live so the table never changes under it.
void TryInstallScriptHooks() {
    using namespace mevr;
    // The LE3 developer build must pass the SDK cross-check before installing even the
    // standalone view hook. Other games and SDK-free players retain their existing order.
    auto installSceneView = [&] {
        if (!gSceneViewHooked && !gHostOwnsVr) {
            gSceneViewHooked = engine::scene_view::Install(*gInit, &game::head_tracking::OnBeforePrimaryView);
        }
    };
#if !defined(MEVR_GAME_LE3) || defined(MEVR_NO_LESDK)
    installSceneView();
#endif
    // Once the script packages are in (our reflection layer is up by then on LE1), before the modules
    // that use it start: the world's path, and the layer proven against LExSDKv2 (research/34).
    if (!gReflectChecked) {
        if (!ScriptPackagesLoaded()) {
            return;
        }
        gReflectChecked = true;
        ue3::runtime::Init();  // LE2/LE3: says once that there's no layout yet
        engine::ResolveWorld();
#if defined(MEVR_GAME_LE3) && !defined(MEVR_NO_LESDK)
        if (!engine::reflect_check::Run(*gInit)) {
            log::Error("LE3 startup refused: SDK reflection cross-check failed; gameplay hooks remain disabled until the mod reloads");
            gActive = false;
            return;
        }
#else
        engine::reflect_check::Run(*gInit);
#endif
    }
#if defined(MEVR_GAME_LE3) && !defined(MEVR_NO_LESDK)
    installSceneView();
#endif
    // Without the scene view hook (or a head source) head tracking stays inert; it still reads
    // the game mode, which the probes and features use.
    if (!game::head_tracking::TryStartup(gSceneViewHooked)) {
        return;
    }
    if (!gHostOwnsVr && !game::planar_reflections::TryStartup(false)) {
        log::Warn("reflections: SceneCaptureComponent.SetFrameRate not found; reflection fix off");
    }
    if (!game::skeleton_probe::TryStartup()) {  // also starts engine::skeleton (arm IK uses it)
        log::Warn("skeleton probe: bone query functions not found");
    }
    if (!game::weapon::TryStartup()) {
        log::Warn("weapon: BioWeaponRanged.GetMuzzleLoc not found (or not LE1): shots and hands keep the controller's aim");
    }
    game::holsters::TryStartup();  // logs what it found; holsters stay off without it
    game::combat_stance::TryStartup();  // the weapon drawn, like exploring (research/38)
    game::sprint::TryStartup();  // the sprint button as a faster run (skip handlers, before the hook)
    gPowerVfxOn = game::power_vfx::TryStartup();  // the Biotic Charge's dash for the host's power VFX (research/86 section 9.7)
    game::power_arc::TryStartup();  // the sequels' projectiles steered round cover (research/86 section 10.10)
    game::squad_weapons::TryStartup();  // likewise for the squad weapon menu
    game::throwables::TryStartup();  // and physical grenades and melee (registers its launch handlers)
#if defined(MEVR_GAME_LE1)
    game::vent::TryStartup();  // and the physical vent of a hot gun (research/45)
#endif
    game::reload::TryStartup();  // the sequels' reload by hand (research/le2-vrik.md; ME1: n/a, it has the vent)
    game::posture::TryStartup();  // and physical cover and crouch
    game::hit_reaction::TryStartup();  // the game's hit flinch refused for the player in VR (research/92: post-handlers, before the hook)
    game::vr_cover::TryStartup();  // the game's cover protection for a VR player (research/23 section 6: answer handlers, before the hook)
    game::scripted_cover::TryStartup();  // the level scripts' "in cover?" from the body (research/23 section 9: an answer handler, before the hook)
    gHandAimAvailable = game::hand_aim::TryStartup();
#if defined(MEVR_GAME_LE1)
    game::mako::TryStartup(*gInit);  // the turret's aim and the firing weapon's muzzle
    game::mako_controls::TryStartup();  // the Mako's physical lever and stick (research/46: the SetInputs handlers)
    game::cockpit_runtime::TryStartup();  // the cockpit riding in the Mako (research/47: a camera-update handler, inert until asked)
#elif defined(MEVR_GAME_LE3)
    game::mounted_gun::TryStartup();  // ME3's mounted guns (research/le3-mounted-guns.md): the gun Tick's post-handler
#endif
    game::focus_pause::TryStartup();  // [Game] pauseUnfocused (research/47: a BioWorldInfo.Tick handler)
    game::tutorial_hints::TryStartup();  // [Game] hints: ME2's and ME3's tutorial hints off (answer and post handlers, before the hooks)
    game::camera_collision::TryStartup();  // [Game] cameraCollision (research/69: the camera pulled to Shepard's knees)
    game::camera_shake::TryStartup();  // [Comfort] screenShake, viewShake (research/71: the view shaken by shots and the run)
    game::galaxy_dump::TryStartup();  // the galaxy map's Flash calls, traced on request (research/51 section 8)
    game::le3_galaxy_retention::Startup(*gInit);
    game::world_ui::TryStartup();  // the camera-update handler that holds Shepard's view while a game screen stands in the room
    game::lens_effects::TryStartup();  // camera-mode ModifyPostProcessSettings handlers (conversation/shop/zoom DOF, bloom, grain)
    game::ai_walk::TryStartup();  // the shared AI walk's movement-ban answer (ME1), before the CallFunction hook goes in
#if defined(MEVR_GAME_LE1)
    game::conversation_world::TryStartup();  // ... and the one that holds it through a conversation in the world (research/59)
#endif
    game::conversation_exit::TryStartup();   // people leaving a conversation in the world walk away first (its hook's provider)
#if defined(MEVR_GAME_LE3)
    game::le3_galaxy_capture::TryStartup();  // ME3's: the sequels' flow over the CIC's projector (game/GalaxyProjectorFlow)
#elif defined(MEVR_GAME_LE2)
    game::le2_galaxy_capture::TryStartup();  // ME2's: the sequels' flow over the CIC's projector (game/GalaxyProjectorFlow)
#else
    game::galaxy_map::TryStartup();  // the camera-update handler holding the view in the CIC while the map is open in-world
#endif
    if (gHostOwnsVr && gHost->version >= 36 && gHost->floorLockSampleSize == sizeof(vr::floor_lock::PawnSample)) {
        game::player::PublishFloorLockOnCamera(gHost->setFloorLockSample);
    }
    game::sights::TryStartup();  // the scoped shots' aimed fire (a CallFunction handler, registered before the hook)
    game::view_level::TryStartup();  // the level camera (PlayerTick and SetWeaponRecoil handlers, before the hooks)
    gMeleeOn = game::melee::TryStartup();
#if defined(MEVR_GAME_LE3)
    if (gMeleeOn) {
        log::Info("melee: ME3's stroke melee {} by default (requests {}, gestures {}; heavy chamber gestures {}: question 7; "
                  "[Throwables] melee = 0 turns strikes off; `mevr melee requests|gestures on|off`)",
            gMeleeRequests && gMeleeGestures ? "on" : "off", gMeleeRequests ? "on" : "off", gMeleeGestures ? "on" : "off",
            gMeleeHeavyGestures ? "on" : "off");
    }
#endif
    gTraversalOn = game::traversal::TryStartup();  // shared traversal lifecycle with separate LE2/LE3 native admission
    game::power_wheel::TryStartup();  // the bolt from the hand: BioPawn.ReleasePower's timing (research/55 section 9)
    game::sequel_cooldowns::TryStartup();  // individual cooldowns on ME2/ME3 (research/107: ME3's bracket, before the hook)
    game::biotic_god::TryStartup();  // "I am a biotic god" mode (research/120): its aim-error handler after Sights' (registered later)
    if (!gHandAimAvailable) {
        log::Warn("hand aim: BioPlayerController.GetAdjustedAimFor not found; hand aim unavailable");
    }
    if (!engine::process_event::Install(*gInit)) {
        log::Error("ProcessEvent hook failed; mod inactive");
        gActive = false;
        return;
    }
    game::head_tracking::SetReady();
    gHooked = true;
}

// Every script call passes through the CallFunction hook, so it only goes in once hand aim is
// first turned on (game thread, outside any script call; handlers already registered).
void EnsureCallFunctionHook() {
    using namespace mevr;
    if (!gCallFunctionHooked) {
        gCallFunctionHooked = engine::call_function::Install(*gInit);
        if (!gCallFunctionHooked) {
            log::Warn("hand aim: script hook failed; only native aim queries are redirected");
        }
    }
}

// UpdateSkelPose runs for every skeletal mesh, so its hook only goes in once arm IK is first
// turned on (game thread, outside the engine tick).
void EnsureBonePoseHook() {
    using namespace mevr;
    if (!gBonePoseTried) {
        gBonePoseTried = true;
        gBonePoseHooked = engine::bone_pose::Install(*gInit);
        gBodyBoundsHooked = engine::body_bounds::Install(*gInit);
    }
}

// The engine's name lookup (engine/NameLookup): resolved once the script packages are in, for the AI's walk to a mark.
void EnsureNameLookup() {
    using namespace mevr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        engine::name_lookup::Resolve(*gInit);
    }
}

// The cover test runs for every pawn that tests for cover, so its hook only goes in once noCover is
// first wanted (game thread, outside the pawns' tick).
void EnsureCoverHook() {
    using namespace mevr;
    // ME1's shadows kept off at their source (engine/ShadowOptions, research/62): once, whenever VR wants them off.
    if (!gShadowOptionsTried && engine::adapter::kVrCharacterShadowsOff && !engine::adapter::kVrDynamicShadows) {
        gShadowOptionsTried = true;
        gShadowOptionsHooked = engine::shadow_options::Install(*gInit);
    }
    if (!gCoverHookTried && game::posture::WantsCoverHook()) {
        gCoverHookTried = true;
        gCoverHooked = engine::cover_acquire::Install(*gInit);
    }
    if (!gKismetCoverTried && game::scripted_cover::WantsHook()) {
        gKismetCoverTried = true;
        gKismetCoverHooked = engine::kismet_cover_check::Install(*gInit);
        engine::kismet_cover_check::SetAfter(gKismetCoverHooked ? &game::scripted_cover::AfterNativeCheck : nullptr);
    }
}

// The conversation's placement function and BioWorldInfo's interruption of an ambient conversation (research/69): their hooks
// go in once the first-person conversation mode is first asked for (game thread, outside the conversation's own update).
// On the sequels the sequels' module asks for them (ME3: the controller's placement and the move track; ME2: the move track),
// and any hook in counts (the move track's goes in without the placement's): it must come out before an unload.
void EnsureConversationHooks() {
    using namespace mevr;
#if defined(MEVR_GAME_LE1)
    if (!gConversationHooksTried && game::conversation_world::WantsHooks()) {
        gConversationHooksTried = true;
        gConversationHooked = engine::conversation_hooks::Install(*gInit);
    }
#else
    if (!gConversationHooksTried && game::sequel_conversation_world::WantsHooks()) {
        gConversationHooksTried = true;
        bool const all = engine::conversation_hooks::Install(*gInit);
        gConversationHooked = all || engine::conversation_hooks::MoveTrackInstalled();
    }
#endif
}

// A person's removal held back while the player sees them (research/conversation-exits.md): the hook on BioActorBehavior's
// SetActive native, and for the walk away the CallFunction hook (game/AiWalk's movement-ban answer) and the name lookup.
void EnsureExitHook() {
    using namespace mevr;
    if (!gExitHookTried && game::conversation_exit::WantsHook()) {
        gExitHookTried = true;
        gExitHooked = engine::exit_hooks::Install(*gInit);
    }
    if (gExitHooked && game::conversation_exit::WantsWalks()) {
        EnsureCallFunctionHook();
        EnsureNameLookup();
    }
}

#if defined(MEVR_GAME_LE1)
// The sound source update (engine/VoicePlace): LE1 ISACT only (kSoundSourceUpdate == 0 on LE2/LE3).
void EnsureVoicePlaceHook() {
    using namespace mevr;
    if (!gVoicePlaceTried && (game::conversation_world::WantsHooks() || game::sound_place::WantsHook())) {
        gVoicePlaceTried = true;
        gVoicePlaceHooked = engine::voice_place::Install(*gInit);
    }
    if (game::conversation_world::WantsScriptHook()) {
        EnsureCallFunctionHook();  // a walk to a mark answers the game mode's ban on AI movement in the script hook
        EnsureNameLookup();        // ... and switches the walker's AI on through the game's AbilityEnable('ALL')
    }
}
#endif

// The selection update runs once a tick on the player controller; its hook goes in once A's gaze is first wanted
// (game thread, outside the controller's tick; research/40).
void EnsureSelectionHook() {
    using namespace mevr;
    if (!gSelectionHookTried && game::interact::WantsHook()) {
        gSelectionHookTried = true;
        gSelectionHooked = engine::selection_gaze::Install(*gInit);
    }
}

void SetVrFeatures(bool on) {
    using namespace mevr;
    gVrFeatures = on;
    log::Info("VR features {}", on ? "on: stereo, 6DOF, hand aim, arm IK (; / , . switch each)" : "off");
    game::head_tracking::SetStereo(on ? game::head_tracking::Stereo::AlternateEye : game::head_tracking::Stereo::Mono);
    game::head_tracking::SetPositional(on);
    if (on) {
        EnsureBonePoseHook();
    }
    game::arm_ik::SetEnabled(on);
    if (gHandAimAvailable) {
        if (on) {
            EnsureCallFunctionHook();
        }
        game::hand_aim::SetEnabled(on);
    }
}

// Arm IK's desktop test (the right hand held in front of the chest) stands in for the controllers
// only where no headset can be followed: our renderer with no VR session, or the host's renderer
// before any headset session has shown up. Decided every tick (before arm IK's), never latched: a
// view lost for a moment (the Insert menu, a flat conversation, a tracking blip, the first tick
// after a hot reload) leaves the arms to the animation instead of switching to the test.
bool NoHeadset() {
    using namespace mevr;
    if (!gHostOwnsVr) {
        return !vr::output::Running();
    }
    if (!gHostDataOk) {
        return false;  // the host's state is unreadable: assume a headset rather than risk the test in one
    }
    if (!gHeadsetSeen) {
        // Any view or controller sample means an XR session ran. The host keeps the sequences
        // across hot reloads, and the mod mirrors them each tick (MirrorHostState).
        gHeadsetSeen = vr::host_view::Latest(UINT64_MAX).sequence != 0 || vr::controllers::Latest(UINT64_MAX).sequence != 0;
    }
    return !gHeadsetSeen;
}

// `.`: arm IK on or off. With no headset to follow, it's the desktop test (NoHeadset).
void ToggleArmIk() {
    using namespace mevr;
    bool const on = game::arm_ik::Toggle();
    if (on) {
        EnsureBonePoseHook();
    }
    log::Info(".: arm IK {}{}", on ? "on" : "off",
        on && NoHeadset() ? " (no headset to follow: desktop test, right hand held in front of the chest)" : "");
}

// Host renderer: arm IK, like hand aim, comes on by itself once tracked controllers have a view.
void UpdateHostArmIk() {
    using namespace mevr;
    if (!gHostView || !gHooked || gArmIkChosen || game::arm_ik::Enabled()) {
        return;
    }
    if (vr::controllers::Latest().active && game::view_anchor::Current()) {
        EnsureBonePoseHook();
        game::arm_ik::SetEnabled(true);
        log::Info("arm IK on: tracked controllers in a head-tracked view (. toggles)");
    }
}

// Host renderer: hand aim needs the host's view, and the CallFunction hook (the weapon asks for
// its aim from script). Comes on the first time the right controller aims, unless `,` decided.
void UpdateHostHandAim() {
    using namespace mevr;
    if (!gHostView || !gHooked || !gHandAimAvailable) {
        return;
    }
    if (!gHandAimChosen && !game::hand_aim::Enabled()) {
        vr::controllers::State const controllers = vr::controllers::Latest();
        if (controllers.active && controllers.right.aimValid) {
            EnsureCallFunctionHook();
            game::hand_aim::SetEnabled(true);
            log::Info("hand aim on: motion controllers are active, so the right controller aims (, toggles)");
        }
    }
    // Tell the host only what actually works, or its head aim stops with nothing in its place:
    // without the CallFunction hook, shots fired from script keep the game's aim; without the
    // host's controllers and view (state sizes differ: an older host), hand aim has nothing to
    // aim with.
    bool const aiming = game::hand_aim::Enabled() && gCallFunctionHooked && gHostDataOk;
    if (aiming != gHandAimReported) {
        gHandAimReported = aiming;
        gHost->setHandAim(aiming);
    }
}

// The host can take the gun's aim ray: v6 services, built with the same Ray (hot reload replaces
// only the mod). The monolithic build passes its own services, so this holds there too.
bool HostTakesAimRay() {
    using namespace mevr;
    return gHostView && gHost->version >= 6 && gHost->setAimRay != nullptr &&
        gHost->aimRaySize == sizeof(vr::aim_ray::Ray);
}

void PublishSight(mevr::vr::aim_ray::Ray const& ray);  // below, with the other v10+ services
mevr::vr::aim_ray::Ray gTickAimRay;  // this tick's ray as published (invalid until PublishAimRay sends one): for the HUD pieces

// Host renderer: the gun's aim ray (muzzle and barrel, tracking space) for its reticle, every
// tick; `valid` false whenever shots don't follow the barrel.
void PublishAimRay() {
    using namespace mevr;
    if (!gHostView || !gHostDataOk) {
        return;
    }
    if (!HostTakesAimRay()) {
        if (!gToldNoAimRay) {
            gToldNoAimRay = true;
            log::Warn("aim ray: the host (services v{}, ray size {} vs {}) can't take it: no reticle along the gun; close the "
                      "game and redeploy the host", gHost->version, gHost->version >= 6 ? gHost->aimRaySize : 0u,
                sizeof(vr::aim_ray::Ray));
        }
        return;
    }
    vr::aim_ray::Ray const ray = game::hand_aim::AimRay();
    gHost->setAimRay(&ray);
    gAimRaySent = true;
    gTickAimRay = ray;
    PublishSight(ray);
}

// Host renderer (HostServices v7): its XInput hook builds the pad, so it runs the two-handed grip's
// mapping with our distance and settings, and tells us whether it holds.
bool HostTakesSupportGrip() {
    using namespace mevr;
    return gHostOwnsVr && gHost->version >= 7 && gHost->setSupportGrip != nullptr && gHost->supportGripHeld != nullptr;
}

void PublishSupportGrip() {
    using namespace mevr;
    if (!gHostOwnsVr) {
        return;  // our renderer: game/gamepad_bridge reads support_grip itself
    }
    if (!HostTakesSupportGrip()) {
        if (!gToldNoSupportGrip) {
            gToldNoSupportGrip = true;
            log::Warn("support grip: the host (services v{}) can't take it: no two-handed grip, and [Controls] leftTrigger "
                      "isn't applied; close the game and redeploy the host", gHost->version);
        }
        game::support_grip::SetHeld(false);
        return;
    }
    vr::pad_policy::Policy const policy = game::support_grip::PadPolicy();
    if (auto const publishPolicy = PadPolicyPublisher(gHost);
        publishPolicy != nullptr && gHost->padPolicySize == sizeof(vr::pad_policy::Policy)) {
        publishPolicy(&policy);
    } else {
        gHost->setSupportGrip(policy.supportDistance, policy.supportAcquire, policy.supportRelease,
            static_cast<std::uint32_t>(policy.flags & 0xFFFFFFFFull));
    }
    game::support_grip::SetHeld(gHost->supportGripHeld());
}

// A v10+ field of the host's services: the host says how big its struct is, so a field is read only
// if it reaches past it (and only from v10 on, where servicesSize itself exists).
bool HostHas(std::size_t offset, std::size_t size) {
    return gHost != nullptr && gHost->version >= 10 && gHost->servicesSize >= offset + size;
}
#define MEVR_HOST_HAS(field) HostHas(offsetof(mevr::HostServices, field), sizeof(mevr::HostServices::field))

// Host renderer (HostServices v13): the sight on the held gun, from the same aim ray, and what the host
// showed (which eye looks through it; a scope's picture up: aimed fire for scoped shots).
bool HostTakesSight() {
    using namespace mevr;
    return gHostView && MEVR_HOST_HAS(sightView) && gHost->setSight != nullptr && gHost->sightView != nullptr &&
        gHost->sightSize == sizeof(vr::sights::Sight);
}

void PublishSight(mevr::vr::aim_ray::Ray const& ray) {
    using namespace mevr;
    if (!HostTakesSight()) {
        if (!gToldNoSight) {
            gToldNoSight = true;
            log::Warn("sights: the host (services v{}) can't draw gun sights: close the game and redeploy the host", gHost->version);
        }
        return;
    }
    game::sights::SetHaptic(gHost->version >= 9 ? gHost->hapticPulse : nullptr);
    vr::sights::Sight const sight = game::sights::Current(ray);
    gHost->setSight(&sight);
    gSightSent = true;
    std::uint32_t const view = gHost->sightView();
    game::sights::SetHostView(view);
    // The scope's real zoomed render (HostServices v20, research/39): pointed along this tick's sight.
    game::scope_capture::Link link;
    if (MEVR_HOST_HAS(setScopeCapture) && gHost->setScopeCapture != nullptr &&
        gHost->scopeCaptureSize == sizeof(vr::scope_capture::Capture)) {
        link.publish = gHost->setScopeCapture;
    }
    game::scope_capture::Tick(gTickSeconds, sight, ray, view, link);
}

// Host renderer (HostServices v24): the spectator camera, if the host's Frame matches ours.
mevr::game::spectator::Link SpectatorLink() {
    using namespace mevr;
    game::spectator::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(setSpectator) && gHost->setSpectator != nullptr && gHost->spectatorSize == sizeof(vr::spectator::Frame)) {
        link.publish = gHost->setSpectator;
    }
    if (link.publish != nullptr) {
        link.eyeFovs = EyeFovsService(gHost);  // v47: the headset's field for fovDeg = auto
    }
    return link;
}

// Host renderer (HostServices v25): the galaxy map as a hologram, if the host's View matches ours.
mevr::game::galaxy_map::Link GalaxyMapLink() {
    using namespace mevr;
    game::galaxy_map::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(takeGalaxyPick) && gHost->setGalaxyHologram != nullptr && gHost->takeGalaxyPick != nullptr &&
        gHost->galaxyHologramSize == sizeof(vr::galaxy_holo::Scene)) {
        link.setScene = gHost->setGalaxyHologram;
        link.takePick = gHost->takeGalaxyPick;
    }
    return link;
}

// Host renderer (HostServices v28): the power wheel at the left hand, if the host's View matches ours; v29 its lock's marker.
mevr::game::power_wheel::Link PowerWheelLink() {
    using namespace mevr;
    game::power_wheel::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(setPowerWheel) && gHost->setPowerWheel != nullptr &&
        gHost->powerWheelSize == sizeof(vr::power_wheel::View)) {
        link.publish = gHost->setPowerWheel;
        link.haptic = gHost->hapticPulse;
        if (MEVR_HOST_HAS(hapticPulseHz)) {
            link.hapticHz = gHost->hapticPulseHz;
        }
        if (MEVR_HOST_HAS(hapticContinuous)) {
            link.hapticContinuous = gHost->hapticContinuous;
        }
        if (MEVR_HOST_HAS(setPowerLock) && gHost->setPowerLock != nullptr && gHost->powerLockSize == sizeof(vr::power_wheel::LockView)) {
            link.publishLock = gHost->setPowerLock;
        }
    }
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
#endif
    return link;
}

// Host renderer (HostServices v27): the game's screens in the room, if the host's State matches ours.
mevr::game::world_ui::Link WorldUiLink() {
    using namespace mevr;
    game::world_ui::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(setWorldUi) && gHost->setWorldUi != nullptr && gHost->worldUiSize == sizeof(vr::world_ui::State)) {
        link.setState = gHost->setWorldUi;
        if (MEVR_HOST_HAS(reserveWorldUi)) link.reserve = gHost->reserveWorldUi;
    }
    if (gHostOwnsVr && MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.railOpen = (gHost->mainMenu() & kOmniRailOpen) != 0;  // the host's omni-tool rail (research/57)
    }
    return link;
}

std::optional<mevr::vr::floor::State> HostFloor();

// Host renderer (HostServices v33): conversations in the world (research/59), if the host's State matches ours.
mevr::game::conversation_world::Link ConversationWorldLink() {
    using namespace mevr;
    game::conversation_world::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(setConversationWorld) && gHost->setConversationWorld != nullptr &&
        gHost->conversationWorldSize == sizeof(vr::conversation_world::State)) {
        link.publish = gHost->setConversationWorld;
    }
    link.floor = HostFloor();
    return link;
}

// Host renderer (HostServices v21): the interaction prompt at the object, if the host's Label matches ours.
mevr::game::interact::Link InteractLink() {
    using namespace mevr;
    game::interact::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(setInteractLabel) && gHost->setInteractLabel != nullptr &&
        gHost->interactLabelSize == sizeof(vr::interact::Label)) {
        link.publish = gHost->setInteractLabel;
    }
    return link;
}

// Host renderer (HostServices v22): the HUD pieces on the body (the weapon panel on the gun), if the host's Pieces
// matches ours.
mevr::game::hud_pieces::Link HudPiecesLink() {
    using namespace mevr;
    game::hud_pieces::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(setHudPieces) && gHost->setHudPieces != nullptr &&
        gHost->hudPiecesSize == sizeof(vr::hud_pieces::Pieces)) {
        link.publish = gHost->setHudPieces;
    }
    return link;
}

// Host renderer (HostServices v10): the head's height above the floor, if the host's struct matches ours.
// Per-tick cache populated at the top of OnTick() so HostFloor(), ActionSceneWhy(), and ActionGeneration()
// do not repeat host queries and GEngine->PlayerController->Pawn traversals 10-15x every tick.
struct ModTickContext {
    bool active = false;
    void const* world = nullptr;
    std::optional<mevr::vr::floor::State> floor;
    bool floorRead = false;
    std::uint32_t hostMenuBits = 0;
    bool hostMenuRead = false;
    bool hostCalibrating = false;
    bool hostCalibratingRead = false;
    mevr::ue3::Object* pc = nullptr;
    bool pcRead = false;
    std::optional<std::uint8_t> gameMode;
    bool gameModeRead = false;
    mevr::ue3::Object* bioPawn = nullptr;
    bool bioPawnRead = false;
    bool trackMoves = false;
    bool trackMovesRead = false;

    void Begin(void const* w) {
        *this = {};
        active = true;
        world = w;
    }
    void InvalidateEngine(void const* w = nullptr) {
        if (!active) return;
        world = w != nullptr ? w : mevr::engine::World();
        pc = nullptr;
        pcRead = false;
        gameMode = std::nullopt;
        gameModeRead = false;
        bioPawn = nullptr;
        bioPawnRead = false;
        trackMoves = false;
        trackMovesRead = false;
    }
    void End() { active = false; }
};
ModTickContext gTickCtx;

mevr::ue3::Object* TickPc() {
    using namespace mevr;
    if (!gTickCtx.active) return game::player::Controller();
    void const* const curWorld = engine::World();
    if (curWorld != gTickCtx.world) gTickCtx.InvalidateEngine(curWorld);
    if (!gTickCtx.pcRead) {
        gTickCtx.pc = game::player::Controller();
        gTickCtx.pcRead = true;
    }
    return gTickCtx.pc;
}
std::optional<std::uint8_t> TickGameMode(mevr::ue3::Object* pc) {
    using namespace mevr;
    if (!gTickCtx.active) return game::player::GameMode(pc);
    if (!gTickCtx.gameModeRead) {
        gTickCtx.gameMode = game::player::GameMode(pc);
        gTickCtx.gameModeRead = true;
    }
    return gTickCtx.gameMode;
}
mevr::ue3::Object* TickBioPawn(mevr::ue3::Object* pc) {
    using namespace mevr;
    if (!gTickCtx.active) return game::player::BioPawn(pc);
    if (!gTickCtx.bioPawnRead) {
        gTickCtx.bioPawn = game::player::BioPawn(pc);
        gTickCtx.bioPawnRead = true;
    }
    return gTickCtx.bioPawn;
}
bool TickTrackMoves(mevr::ue3::Object* pawn) {
    using namespace mevr;
    if (!gTickCtx.active) return game::authored_moment::TrackMoves(pawn);
    if (!gTickCtx.trackMovesRead) {
        gTickCtx.trackMoves = game::authored_moment::TrackMoves(pawn);
        gTickCtx.trackMovesRead = true;
    }
    return gTickCtx.trackMoves;
}

struct TickCtxGuard {
    explicit TickCtxGuard(void const* world) { gTickCtx.Begin(world); }
    ~TickCtxGuard() { gTickCtx.End(); }
};

std::optional<mevr::vr::floor::State> HostFloor() {
    using namespace mevr;
    if (gTickCtx.active && gTickCtx.floorRead) {
        return gTickCtx.floor;
    }
    if (!gHostOwnsVr || !MEVR_HOST_HAS(floor) || gHost->floor == nullptr || gHost->floorStateSize != sizeof(vr::floor::State) ||
        !gHostDataOk) {
        if (gTickCtx.active) {
            gTickCtx.floor = std::nullopt;
            gTickCtx.floorRead = true;
        }
        return std::nullopt;
    }
    vr::floor::State floor;
    gHost->floor(&floor);
    if (gTickCtx.active) {
        gTickCtx.floor = floor;
        gTickCtx.floorRead = true;
    }
    return floor;
}

// Host renderer: the body holsters' right-grip report and controller pulses (HostServices v9), the
// grip holding the gun, the contact buzz and the floor (v10).
mevr::game::holsters::Link HolsterLink() {
    using namespace mevr;
    game::holsters::Link link;
    if (!gHostOwnsVr) {
        link.gripHoldsSupported = true;  // our own pad mapping (game/gamepad_bridge) knows every flag
        return link;
    }
    if (gHost->version >= 9) {
        if (gHost->rightGripFree != nullptr) {
            link.rightGrip = gHost->rightGripFree();
        }
        link.haptic = gHost->hapticPulse;
    }
    // The grip holding the gun needs a mapping that knows kFlagRightGripHolds: any v10 host does.
    link.gripHoldsSupported = gHost->version >= 10 && link.rightGrip.has_value();
    if (MEVR_HOST_HAS(hapticPulseHz)) {
        link.hapticHz = gHost->hapticPulseHz;
    }
    if (MEVR_HOST_HAS(hapticContinuous)) {
        link.hapticContinuous = gHost->hapticContinuous;
    }
    link.floor = HostFloor();
    return link;
}

// Host renderer: the game's weapon wheel at the hand (HostServices v12: the wheel panel, the pad's native wheel flags), and
// the controller pulses (v9/v10).
mevr::game::squad_weapons::Link SquadLink() {
    using namespace mevr;
    game::squad_weapons::Link link;
    if (!gHostOwnsVr) {
        return link;  // our own renderer shows no wheel panel
    }
    // v12: the pad's native wheel flags (every current host); the wheel panel's settings only where the host takes them
    // (LE1's; the sequels' hosts show the game's wheel at the hand with the panel's defaults).
    if (MEVR_HOST_HAS(setWheelPanel)) {
        link.supported = true;
        if (gHost->setWheelPanel != nullptr && gHost->wheelPanelSize == sizeof(vr::squad_menu::wheel::Panel)) {
            link.setWheelPanel = gHost->setWheelPanel;
        }
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(hapticPulseHz)) {
        link.hapticHz = gHost->hapticPulseHz;
    }
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
    return link;
}

// Host renderer: physical grenades and melee (research/20): the grips' reports (v9 right, v11 left), the
// controller pulses and buzz (v9/v10), and whether the pad mapping can keep B and X from the game (v14).
mevr::game::throwables::Link ThrowablesLink() {
    using namespace mevr;
    game::throwables::Link link;
    if (!gHostOwnsVr) {
        link.buttonFlags = true;  // our own pad mapping (game/gamepad_bridge) knows every flag
        return link;
    }
    if (gHost->version >= 9) {
        if (gHost->rightGripFree != nullptr) {
            link.rightGrip = gHost->rightGripFree();
        }
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(leftGripAway) && gHost->leftGripAway != nullptr) {
        link.leftGrip = gHost->leftGripAway();
    }
    if (MEVR_HOST_HAS(hapticPulseHz)) {
        link.hapticHz = gHost->hapticPulseHz;
    }
    if (MEVR_HOST_HAS(hapticContinuous)) {
        link.hapticContinuous = gHost->hapticContinuous;
    }
    link.buttonFlags = gHost->version >= 14;
    return link;
}

// Host renderer: the flat squad orders' gesture (research/54): the left grip's report (v11) and the controller pulses (v9).
mevr::game::voice::Link VoiceLink() {
    using namespace mevr;
    game::voice::Link link;
    link.menuOpen = game::body_calibration::Calibrating();
    if (!gHostOwnsVr) {
        return link;
    }
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = link.menuOpen || (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(hapticContinuous)) {
        link.hapticContinuous = gHost->hapticContinuous;
    }
    if (MEVR_HOST_HAS(leftGripAway) && gHost->leftGripAway != nullptr) {
        link.leftGrip = gHost->leftGripAway();
    }
    if (MEVR_HOST_HAS(voiceCommand) && gHost->setVoiceListen != nullptr && gHost->takeVoiceLine != nullptr && gHost->voiceState != nullptr &&
        gHost->voiceLineSize == sizeof(vr::voice::Line) && gHost->voiceStateSize == sizeof(vr::voice::State)) {
        link.has = true;
        link.setListen = gHost->setVoiceListen;
        link.takeLine = gHost->takeVoiceLine;
        link.state = gHost->voiceState;
        link.setKeyterms = gHost->setVoiceKeyterms;
        link.command = gHost->voiceCommand;
        if (MEVR_HOST_HAS(takeVoiceModelAnswer) && gHost->askVoiceModel != nullptr && gHost->takeVoiceModelAnswer != nullptr) {
            link.askModel = gHost->askVoiceModel;
            link.takeModelAnswer = gHost->takeVoiceModelAnswer;
        }
    }
    return link;
}

mevr::game::thespian::Link ThespianLink() {
    using namespace mevr;
    game::thespian::Link link;
    link.voice = VoiceLink();
    link.otherUiOwnsInput = [] {
#if defined(MEVR_GAME_LE3)
        if (!gHostOwnsVr || HostBlocksThespian(gHost)) return true;
#endif
        return game::body_calibration::Calibrating() ||
            (gHostOwnsVr && MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr &&
                (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0);
    };
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    link.otherUiWhy = []() -> char const* {
#if defined(MEVR_GAME_LE3)
        if (!gHostOwnsVr) return "the host owns no VR session";
        if (HostBlocksThespian(gHost)) {
            return "the host's spoken-input lease is not held: no input focus in the XR session, a menu, the calibration, or no "
                   "conversation panel context this frame";
        }
#endif
        if (game::body_calibration::Calibrating()) return "the calibration runs";
        if (gHostOwnsVr && MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
            unsigned const bits = gHost->mainMenu();
            if ((bits & kMainMenuOpen) != 0) return "our menu is open";
            if ((bits & kOmniRailOpen) != 0) return "the omni-tool's rail is open";
        }
        return nullptr;
    };
#endif
    if (MEVR_HOST_HAS(setThespian) && gHost->setThespian != nullptr && gHost->thespianPanelSize == sizeof(vr::thespian::Panel)) {
        link.setPanel = gHost->setThespian;
    }
    return link;
}

mevr::game::squad_orders::Link SquadOrdersLink() {
    using namespace mevr;
    game::squad_orders::Link link;
    if (!gHostOwnsVr) {
        return link;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(leftGripAway) && gHost->leftGripAway != nullptr) {
        link.leftGrip = gHost->leftGripAway();
    }
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
    return link;
}

// Squad placement by an arc (game/SquadPlace): the right hand's pulses (v9) and the arc's drawing (v32).
// The power VFX's dash (HostServices v45, research/86 section 9.7): sent only to a host whose DashEvent is ours.
mevr::game::power_vfx::Link PowerVfxLink() {
    mevr::game::power_vfx::Link link;
    auto const publish = VfxPublisher(gHost);
    if (publish != nullptr && gHost->vfxSize == sizeof(mevr::vr::vfx::DashEvent)) {
        link.publish = publish;
        link.haptic = gHost->hapticPulse;   // the charge felt in the hands (research/86 9.11)
    }
    auto const publishHand = VfxHandPublisher(gHost);
    if (publishHand != nullptr && gHost->vfxHandSize == sizeof(mevr::vr::vfx::HandEvent)) {
        link.publishHand = publishHand;   // the biotic hand (research/88 section 7)
    }
    auto const publishBolt = VfxBoltPublisher(gHost);
    if (publishBolt != nullptr && gHost->vfxBoltSize == sizeof(mevr::vr::vfx::bolt::Event)) {
        link.publishBolt = publishBolt;   // the bolt (research/86 section 10.7)
    }
    return link;
}

mevr::game::squad_place::Link SquadPlaceLink() {
    using namespace mevr;
    game::squad_place::Link link;
    if (!gHostOwnsVr) {
        return link;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(setSquadPlace) && gHost->setSquadPlace != nullptr && gHost->squadPlaceSize == sizeof(vr::squad_place::View)) {
        link.publish = gHost->setSquadPlace;
    }
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
    return link;
}

// Host renderer (HostServices v51): the squad's power wheel at the right hand (game/SquadPowerWheel), drawn if the host's View
// matches ours.
mevr::game::squad_power_wheel::Link SquadPowerWheelLink() {
    using namespace mevr;
    game::squad_power_wheel::Link link;
    if (!gHostOwnsVr) {
        return link;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (auto* const publish = SquadPowerWheelPublisher(gHost);
        publish != nullptr && gHost->squadPowerWheelSize == sizeof(vr::squad_power_wheel::View)) {
        link.publish = publish;
    }
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
    return link;
}

#if defined(MEVR_GAME_LE1)
// Host renderer: the physical vent (research/45): the left grip's report (v11) and the controller pulses (v9/v10).
mevr::game::vent::Link VentLink() {
    using namespace mevr;
    game::vent::Link link;
    if (!gHostOwnsVr) {
        return link;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(leftGripAway) && gHost->leftGripAway != nullptr) {
        link.leftGrip = gHost->leftGripAway();
    }
    if (MEVR_HOST_HAS(hapticPulseHz)) {
        link.hapticHz = gHost->hapticPulseHz;
    }
    return link;
}
#endif

// Host renderer: the sequels' reload by hand: the controller pulses (v9, and the frequency where the host has it).
mevr::game::reload::Link ReloadLink() {
    using namespace mevr;
    game::reload::Link link;
    if (!gHostOwnsVr) {
        return link;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    if (MEVR_HOST_HAS(hapticPulseHz)) {
        link.hapticHz = gHost->hapticPulseHz;
    }
    return link;
}

// The level camera (game/view_level, research/24): what it needs from the host this tick.
mevr::game::view_level::Link ViewLevelLink() {
    using namespace mevr;
    game::view_level::Link link;
    if (gHostOwnsVr) {
        if (gHostView && gHostDataOk) {
            vr::host_view::State const view = vr::host_view::Latest();
            link.headTrackedView = view.valid;
            link.headAim = view.headAim;
        }
        link.handAim = gHandAimReported;
        if (gHost->version >= 9) {
            link.haptic = gHost->hapticPulse;
        }
    } else {
        link.headTrackedView = vr::output::WantsHeadTracking();
        link.handAim = game::hand_aim::Enabled() && gCallFunctionHooked;
    }
    return link;
}

// Staged action adapters share current host ownership. These checks also run at native dispatch,
// not only at the preceding tick (the console and asynchronous UI can run before claim updates).
bool ActionRuntimeReady() {
#if defined(MEVR_LE2_DIAGNOSTIC)
    return false;
#else
    return gActive && gHooked && !gEngineProbe && mevr::ue3::runtime::Up();
#endif
}
std::uint32_t HostMenuBits() {
    using namespace mevr;
    if (gTickCtx.active && gTickCtx.hostMenuRead) {
        return gTickCtx.hostMenuBits;
    }
    std::uint32_t const bits = (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) ? gHost->mainMenu() : 0u;
    if (gTickCtx.active) {
        gTickCtx.hostMenuBits = bits;
        gTickCtx.hostMenuRead = true;
    }
    return bits;
}
bool ActionMenuOpen() {
    using namespace mevr;
    return (HostMenuBits() & (kMainMenuOpen | kOmniRailOpen)) != 0 ||
        game::world_ui::WristScreenUp() || game::view_anchor::Held() ||
        game::power_wheel::IsOpen() || game::squad_weapons::IsOpen() || game::squad_power_wheel::IsOpen();
}
bool ActionCalibrating() {
    using namespace mevr;
    if (game::body_calibration::Calibrating()) return true;
    if (gTickCtx.active && gTickCtx.hostCalibratingRead) {
        return gTickCtx.hostCalibrating;
    }
    bool cal = false;
    if (MEVR_HOST_HAS(calibration) && gHost->calibration &&
        gHost->calibrationStateSize == sizeof(vr::calibration::HostState)) {
        vr::calibration::HostState state;
        gHost->calibration(&state);
        cal = (state.flags & vr::calibration::kCalibrating) != 0;
    }
    if (gTickCtx.active) {
        gTickCtx.hostCalibrating = cal;
        gTickCtx.hostCalibratingRead = true;
    }
    return cal;
}
bool ActionForeground() {
    DWORD pid = 0;
    HWND const window = GetForegroundWindow();
    return window != nullptr && GetWindowThreadProcessId(window, &pid) != 0 && pid == GetCurrentProcessId();
}
// Why the scene keeps the physical actions (the vault, melee, the gestures) from the player now, or nullptr: they may run. Each
// reason in its own words, for the refusals' log lines: everything here used to be logged as "authored seated scene blocks
// traversal", and in the owner's run of 2026-11-18 three A presses that confirmed our squad menu after a conversation read as a
// 45 s lockout of the vault (research/le2-traversal.md "The refusal that named the wrong reason"). The texts are literals.
char const* ActionSceneWhy() {
    using namespace mevr;
    if (!ActionRuntimeReady()) return "the mod's engine access isn't up";
    auto const bits = HostMenuBits();
    if ((bits & kMainMenuOpen) != 0) return "our menu is open";
    if ((bits & kOmniRailOpen) != 0) return "the omni-tool's rail is open";
    if (game::world_ui::WristScreenUp()) return "a game screen is up on the wrist";
    if (game::view_anchor::Held()) return "the view is held (a game screen or a scene)";
    if (game::power_wheel::IsOpen()) return "the power wheel is open";
    if (game::squad_power_wheel::IsOpen()) return "the squad's power wheel is open";
    if (game::squad_weapons::IsOpen()) return "the squad's weapon wheel is open";
    if (ActionCalibrating()) return "calibrating";
    auto* pc = TickPc();
    if (!ue3::runtime::IsAlive(pc)) return "no player controller";
    auto const mode = TickGameMode(pc);
    if (mode != 0) {
        if (!mode) return "not on foot (the game's mode unknown)";
        using M = engine::adapter::Mode;
        switch (engine::adapter::GameMode(static_cast<int>(*mode))) {
        case M::Vehicle: return "not on foot (a vehicle)";
        case M::Atlas: return "not on foot (an Atlas mech)";
        case M::PowerWheel: return "not on foot (the power wheel)";
        case M::WeaponWheel: return "not on foot (the weapon wheel)";
        case M::Command: return "not on foot (squad command)";
        case M::Injured: return "not on foot (injured Shepard)";
        case M::Conversation: return "not on foot (a conversation)";
        case M::Cinematic: return "not on foot (a cutscene)";
        case M::Gui: return "not on foot (a game screen)";
        case M::Movie: return "not on foot (a movie or load)";
        case M::Galaxy: return "not on foot (the galaxy map)";
        case M::Orbital: return "not on foot (orbital scan)";
        case M::Minigame: return "not on foot (a minigame)";
        default: return "not on foot (the game's mode unknown)";
        }
    }
    auto* pawn = TickBioPawn(pc);
    if (!ue3::runtime::IsAlive(pawn)) return "no player pawn";
    // Native adapters additionally query movement-ignore/action/physics/combat. A physical seated
    // calibration is intentionally NOT consulted: only authored context denies traversal.
    if (TickTrackMoves(pawn)) return "an authored scene moves Shepard (a matinee's move track)";
    return nullptr;
}
bool ActionSceneAllowed() {
    return ActionSceneWhy() == nullptr;
}
bool ActionHandFree(int hand) {
    using namespace mevr;
    if (hand < 0 || hand > 1 || game::support_grip::Held() || game::squad_place::Holding() ||
        game::power_wheel::OwnsLeftHand()) return false;
    if (hand == 0) return !game::throwables::ClaimedLeft() && !game::vent::ClaimedLeft() && !game::voice::ClaimedLeft() &&
        !game::reload::ClaimedLeft();
    return !game::throwables::RightHandBusy() && !game::throwables::ClaimedRight() &&
        !game::holsters::RightHandInSlot() && game::holsters::SecondsSinceDraw() >= 0.3;
}
bool PhysicalControlsAllowed() {
    using namespace mevr;
    return gHostOwnsVr && gHostDataOk && ActionSceneAllowed() &&
        vr::host_view::Latest().valid && vr::controllers::Latest().active;
}
bool ActionControlsReleased(mevr::vr::controllers::Hand const& hand) {
    return hand.trigger < 0.15f && hand.squeeze < 0.15f && !hand.primary && !hand.secondary && !hand.menu && !hand.stickClick;
}
bool AllowMeleeGesture(int hand) {
    auto const state = mevr::vr::controllers::Latest();
#if defined(MEVR_GAME_LE3)
    // ME3's omni-blade: the right fist with the weapon away counts as released controls (game/Melee's FistAway).
    return ActionSceneAllowed() && state.active && ActionHandFree(hand) &&
        (ActionControlsReleased(hand == 0 ? state.left : state.right) || mevr::game::melee::FistAway(hand)) &&
        !mevr::game::traversal::Moving();
#else
    return ActionSceneAllowed() && state.active && ActionHandFree(hand) &&
        ActionControlsReleased(hand == 0 ? state.left : state.right) && !mevr::game::traversal::Moving();
#endif
}
bool AllowMeleeDiagnostic(int hand) {
    auto const state = mevr::vr::controllers::Latest();
    // Desktop diagnostics don't infer XR focus. They require THIS process in the foreground,
    // and neither controller may carry an outstanding press/claim into the assisted request.
    return ActionSceneAllowed() && ActionForeground() && ActionHandFree(hand) &&
        ActionControlsReleased(state.left) && ActionControlsReleased(state.right) && !mevr::game::traversal::Moving();
}
#if defined(MEVR_GAME_LE3)
// ActionHandFree for ME3's double A (traversal), with the gun's grips free: the support grip (the gun in both hands) takes no hand.
bool TraversalHandFree(int hand) {
    using namespace mevr;
    if (!game::support_grip::Held()) return ActionHandFree(hand);
    if (hand < 0 || hand > 1 || game::squad_place::Holding() || game::power_wheel::OwnsLeftHand()) return false;
    if (hand == 0) return !game::throwables::ClaimedLeft() && !game::vent::ClaimedLeft() && !game::voice::ClaimedLeft() &&
        !game::reload::ClaimedLeft();
    return !game::throwables::RightHandBusy() && !game::throwables::ClaimedRight() &&
        !game::holsters::RightHandInSlot() && game::holsters::SecondsSinceDraw() >= 0.3;
}
#endif
bool AllowTraversalGesture() {
    auto const state = mevr::vr::controllers::Latest();
    // A is the explicit double-tap; it is the only competing button admitted here.
    auto right = state.right;
    right.primary = false;
#if defined(MEVR_GAME_LE3)
    // The owner (2026-11-27, research/81 section 9.8.6 (a)): ME3's double A vaults and climbs with the gun held, as ME2's (whose
    // double A asks no hand): the grips that hold it (the right grip's `[Holsters] gripHolds`, the left's support grip) don't count
    // against it. Triggers, the other buttons and the hands' claims (a grenade, the vent, the radio, a reload) still do.
    auto left = state.left;
    left.squeeze = 0;
    right.squeeze = 0;
    return ActionSceneAllowed() && state.active && TraversalHandFree(0) && TraversalHandFree(1) &&
        ActionControlsReleased(left) && ActionControlsReleased(right) && !mevr::game::melee::Busy();
#else
    return ActionSceneAllowed() && state.active && ActionHandFree(0) && ActionHandFree(1) &&
        ActionControlsReleased(state.left) && ActionControlsReleased(right) && !mevr::game::melee::Busy();
#endif
}
bool AllowTraversalDiagnostic() {
    auto const state = mevr::vr::controllers::Latest();
    return ActionSceneAllowed() && ActionForeground() && ActionHandFree(0) && ActionHandFree(1) &&
        ActionControlsReleased(state.left) && ActionControlsReleased(state.right) && !mevr::game::melee::Busy();
}
struct ActionContext {
    void const* world = nullptr;
    void const* pc = nullptr;
    void const* pawn = nullptr;
    int mode = -1;
    bool allowed = false;
    bool focused = false;
    std::uint64_t squadGeneration = 0;
    bool trackingEpochKnown = false;
    std::uint32_t recenters = 0;
    std::uint32_t sessions = 0;
    bool operator==(ActionContext const&) const = default;
};
ActionContext gActionContext;
std::uint64_t gActionGeneration = 0;
std::uint64_t ActionGeneration() {
    using namespace mevr;
    auto* pc = ActionRuntimeReady() ? TickPc() : nullptr;
    if (!ue3::runtime::IsAlive(pc)) pc = nullptr;
    auto const floor = HostFloor();
    // Epoch counters also change on a small recenter that doesn't trip the pose-jump detector.
    // Ignore measured height/validity/sequence: seated calibration and per-frame floor jitter
    // must not reset gestures or traversal. Host availability itself remains a transition.
    ActionContext const current{engine::World(), pc, pc ? TickBioPawn(pc) : nullptr,
        pc ? static_cast<int>(TickGameMode(pc).value_or(255)) : -1,
        ActionSceneAllowed(), vr::controllers::Latest().active, game::squad_context::Generation(),
        floor.has_value(), floor ? floor->recenters : 0, floor ? floor->sessions : 0};
    if (!(current == gActionContext)) { gActionContext = current; ++gActionGeneration; }
    return gActionGeneration;
}
mevr::game::melee::Link MeleeLink(bool diagnostic = false) {
    using namespace mevr;
    game::melee::Link link;
    auto const state = vr::controllers::Latest();
    auto const view = vr::host_view::Latest();
    link.enabled = gMeleeRequests;
    link.gestures = gMeleeGestures && !diagnostic;
    link.focused = diagnostic ? ActionForeground() : state.active;
    link.menuOpen = ActionMenuOpen() || ActionCalibrating();
    link.sceneWhy = ActionSceneWhy();
    link.authoredSeated = link.sceneWhy != nullptr;
    link.allowRequest = diagnostic ? AllowMeleeDiagnostic : AllowMeleeGesture;
    if (MEVR_HOST_HAS(hapticPulse)) link.haptic = gHost->hapticPulse;
    if (MEVR_HOST_HAS(hapticPulseHz)) link.hapticHz = gHost->hapticPulseHz;
    // The host's pad mapping keeps B from the game (gamepad::kFlagNoMeleeButton, v14); our own renderer's mapping knows every flag.
    link.buttonFlags = !gHostOwnsVr || gHost->version >= 14;
    link.input.allowed = ActionSceneAllowed() && (diagnostic || (view.valid && state.active));
    link.input.generation = ActionGeneration();
    link.input.chamberHeavy = gMeleeHeavyGestures && !diagnostic;
    auto const yaw = game::arm_ik::TorsoYaw().value_or(ik::YawOf(
        view.head.orientation.x, view.head.orientation.y, view.head.orientation.z, view.head.orientation.w));
    vr::controllers::Hand const* hands[] = {&state.left, &state.right};
    for (int hand = 0; hand < 2; ++hand) {
        auto& out = link.input.hands[static_cast<std::size_t>(hand)];
        auto const& source = *hands[hand];
        out.available = link.allowRequest(hand);
#if defined(MEVR_GAME_LE3)
        out.neutral = ActionControlsReleased(source) || game::melee::FistAway(hand);
#else
        out.neutral = ActionControlsReleased(source);
#endif
        // The shared optional chamber hold supplies heavy intent after fresh native admission.
        // Controls remain released: no fire, grip, squad, power or menu binding is stolen.
        out.heavy = false;
        out.motion.now = static_cast<double>(state.timeMs) * 0.001;
        out.motion.tracked = state.active && source.gripValid && view.valid;
        out.motion.position = {source.grip.position.x - view.head.position.x,
            source.grip.position.y - view.head.position.y, source.grip.position.z - view.head.position.z};
        out.motion.bodyForward = ik::body_slots::YawForward(yaw);
        out.motion.suppressed = !out.available;
    }
    return link;
}

mevr::game::arm_ik::OverlayMenu BodyOverlayMenu() {
    using namespace mevr;
    game::arm_ik::OverlayMenu menu;
#if defined(MEVR_GAME_LE3)
    menu.eligible = ActionRuntimeReady() && gHostOwnsVr && gHostDataOk && gHostView &&
        vr::host_view::Latest().valid && !ActionCalibrating();
    // The existing live-adjustment mode publishes poses-only active controllers deliberately:
    // preserve that live body preview. Normal shared menu publishes Hidden, never unmask it here.
    menu.open = MEVR_HOST_HAS(mainMenu) && gHost->mainMenu &&
        (gHost->mainMenu() & kMainMenuOpen) != 0 && !vr::controllers::Latest().active;
    if (auto const floor = HostFloor()) {
        menu.epochKnown = true;
        menu.sessions = floor->sessions;
        menu.recenters = floor->recenters;
    }
#endif
    return menu;
}

// Vaulting and climbing (game/traversal, research/le2-traversal.md): the right A, the menu, the vignette and the cue's service.
mevr::game::traversal::Link TraversalLink(bool diagnostic = false) {
    using namespace mevr;
    game::traversal::Link link;
    link.menuOpen = ActionMenuOpen() || ActionCalibrating();
    link.sceneWhy = ActionSceneWhy();
    link.authoredSeated = link.sceneWhy != nullptr;
    link.sceneGeneration = ActionGeneration();
    link.allowNativeTraversal = diagnostic ? AllowTraversalDiagnostic : AllowTraversalGesture;
    link.le3DoubleTap = gTraversalGestures && !diagnostic;
    if (MEVR_HOST_HAS(setTraversalPresentation) && gHost->setTraversalPresentation != nullptr &&
        gHost->traversalPresentationSize == sizeof(vr::traversal::Presentation)) {
        link.setPresentation = gHost->setTraversalPresentation;
        link.allowPresentation = ActionSceneAllowed;
        if (auto const floor = HostFloor()) {
            link.viewSpaceKnown = true;
            link.viewRecenters = floor->recenters;
            link.viewSessions = floor->sessions;
        }
    }
    if (!gHostOwnsVr) {
        return link;
    }
    if (gHostView && gHostDataOk) {
        link.headTrackedView = vr::host_view::Latest().valid;
    }
    vr::controllers::State const controllers = vr::controllers::Latest();
    link.controllers = controllers.active;
    link.rightA = controllers.right.primary;
    if (MEVR_HOST_HAS(setVignette)) {
        link.setVignette = gHost->setVignette;
    }
    if (MEVR_HOST_HAS(setTraversal) && gHost->traversalCueSize == sizeof(vr::traversal::Cue)) {
        link.setCue = gHost->setTraversal;
    }
    if (gHost->version >= 9) {
        link.haptic = gHost->hapticPulse;
    }
    return link;
}

// Host renderer (HostServices v15): the guided calibration's state (research/25): whether it runs (the mod stands
// down) and which controllers' [Calibration.<key>] applies.
mevr::game::body_calibration::Link BodyCalibrationLink() {
    using namespace mevr;
    game::body_calibration::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(calibration) && gHost->calibration != nullptr &&
        gHost->calibrationStateSize == sizeof(vr::calibration::HostState)) {
        link.state = gHost->calibration;
    }
    return link;
}

// Host renderer (HostServices v16): our VR main menu's state, for its "pause while open" (research/28).
mevr::game::menu_pause::Link MenuPauseLink() {
    mevr::game::menu_pause::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(mainMenu)) {
        link.state = gHost->mainMenu;
    }
    return link;
}

// Host renderer (HostServices v19): our main menu's Game menu and Holster buttons (research/28): the request to take,
// and whether the menu is open (v16).
mevr::game::game_menu_request::Link GameMenuRequestLink() {
    using namespace mevr;
    game::game_menu_request::Link link;
    if (gHostOwnsVr && MEVR_HOST_HAS(takeGameMenuRequest)) {
        link.take = gHost->takeGameMenuRequest;
        if (MEVR_HOST_HAS(takeGameUiRequest) && gHost->takeGameUiRequest != nullptr) link.take = gHost->takeGameUiRequest;
    }
    link.worldUi = WorldUiLink();
    if (gHostOwnsVr && MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.menuOpen = (gHost->mainMenu() & kMainMenuOpen) != 0;
    }
    if (gHostOwnsVr) {
        link.offer = GameMenuOffersPublisher(gHost);  // v44: what the menu's Leave entry needs to know (research/28 "Leave")
    }
    return link;
}

// Host renderer (HostServices v17): comfort (research/31): the pad flags for our own turn and walking toward the left
// hand, and the vignette.
mevr::game::comfort::Link ComfortLink() {
    using namespace mevr;
    game::comfort::Link link;
    if (!gHostOwnsVr) {
        return link;  // our own renderer: no comfort options (LE2/LE3 for now)
    }
    if (MEVR_HOST_HAS(setVignette) && gHost->setVignette != nullptr && HostTakesSupportGrip()) {
        link.supported = true;
        link.setVignette = gHost->setVignette;
    }
    if (gHostView && gHostDataOk) {
        link.headTrackedView = vr::host_view::Latest().valid;
    }
    if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
        link.mainMenuOpen = (gHost->mainMenu() & (kMainMenuOpen | kOmniRailOpen)) != 0;
    }
    return link;
}

#if defined(MEVR_GAME_LE1) || defined(MEVR_GAME_LE3)
// The Mako (game/mako, research/44; link reused by LE3 mounted_gun): VR's view and whether our menu is open, this tick.
mevr::game::mako::Link MakoLink() {
    using namespace mevr;
    game::mako::Link link;
    if (gHostOwnsVr) {
        link.headTrackedView = gHostView && gHostDataOk && vr::host_view::Latest().valid;
        if (MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr) {
            link.mainMenuOpen = (gHost->mainMenu() & kMainMenuOpen) != 0;
        }
        // The physical lever and stick (research/46). A host before v23 ignores their pad flags: they stay off there.
        link.controls.headTrackedView = link.headTrackedView;
        link.controls.mainMenuOpen = link.mainMenuOpen;
        if (MEVR_HOST_HAS(setMakoControls) && gHost->setMakoControls != nullptr) {
            link.controls.supported = true;
            if (gHost->makoControlsSize == sizeof(vr::mako_controls::View)) {
                link.controls.publish = gHost->setMakoControls;
            }
        }
        link.controls.floor = HostFloor();
        if (gHost->version >= 9) {
            link.controls.hapticPulse = gHost->hapticPulse;
        }
        if (MEVR_HOST_HAS(hapticContinuous)) {
            link.controls.hapticContinuous = gHost->hapticContinuous;
        }
    } else {
        link.headTrackedView = vr::output::WantsHeadTracking();
    }
    return link;
}
#endif

// The weapon drawn, like exploring (game/combat_stance, research/38): VR's view and the support grip, this tick.
mevr::game::combat_stance::Link CombatStanceLink() {
    using namespace mevr;
    game::combat_stance::Link link;
    if (gHostOwnsVr) {
        link.headTrackedView = gHostView && gHostDataOk && vr::host_view::Latest().valid;
    } else {
        link.headTrackedView = vr::output::WantsHeadTracking();
    }
    link.supportHeld = game::support_grip::Held();
    return link;
}

// Host renderer (HostServices v8): while the test loop takes a snapshot, our state for its JSON.
void PublishStatus() {
    using namespace mevr;
    if (!gHostOwnsVr || gHost->version < 8 || gHost->statusWanted == nullptr || gHost->setStatus == nullptr ||
        !gHost->statusWanted()) {
        return;
    }
    namespace json = vr::test_request;
    auto const mode = gHooked ? game::head_tracking::GameMode() : std::nullopt;
    char const* type = "none";
    switch (game::weapon::Type()) {
    case game::weapon::RangedType::Smg: type = "SMG"; break;
    case game::weapon::RangedType::Heavy: type = "heavy weapon"; break;
    case game::weapon::RangedType::Pistol: type = "pistol"; break;
    case game::weapon::RangedType::Shotgun: type = "shotgun"; break;
    case game::weapon::RangedType::AssaultRifle: type = "assault rifle"; break;
    case game::weapon::RangedType::Sniper: type = "sniper rifle"; break;
    case game::weapon::RangedType::Unknown: type = game::weapon::Key() != 0 ? "unknown" : "none"; break;
    }
    std::string const status = std::format(
        "{{\"built\": {}, \"scriptHooks\": {}, \"gameMode\": {}, \"noHeadset\": {}, "
        "\"armIk\": {{\"enabled\": {}, \"status\": {}, \"handSource\": {}, \"rightHandAimsGun\": {}, \"supportRequested\": {}, \"hands\": {}}}, "
        "\"handAim\": {{\"enabled\": {}, \"toldHost\": {}, \"shots\": {}}}, "
        "\"weapon\": {{\"type\": {}, \"key\": \"0x{:X}\", \"status\": {}}}, "
        "\"supportGrip\": {{\"held\": {}, \"blend\": {}}}, \"holsters\": {}, \"squad\": {}, \"sights\": {}, \"scopeCapture\": {}, \"throwables\": {}, \"vent\": {}, \"reload\": {}, "
        "\"posture\": {}, \"viewLevel\": {}, \"gunKick\": {}, \"calibration\": {}, \"menuPause\": {}, \"gameMenu\": {}, \"torso\": {}, \"comfort\": {}, \"stance\": {}, \"interact\": {}, "
        "\"fingers\": {}, \"hudPieces\": {}, \"mako\": {}, \"makoGunner\": {}, \"cockpitProbe\": {}, \"makoControls\": {}, \"spectator\": {}, \"galaxyMap\": {}, \"worldUi\": {}, \"squadContext\": {}, \"squadOrders\": {}, \"squadAck\": {}, \"voice\": {}, \"powerWheel\": {}, \"guiCursor\": {}, \"vrCover\": {}, \"squadPlace\": {}, \"squadPowerWheel\": {}, \"bodyScale\": {}, \"conversationWorld\": {}, \"sprint\": {}, \"soundPlace\": {}, \"cameraCollision\": {}, \"cameraShake\": {}}}",
        json::JsonString(__DATE__ " " __TIME__), gHooked ? "true" : "false", mode ? std::to_string(*mode) : std::string("null"),
        NoHeadset() ? "true" : "false", game::arm_ik::Enabled() ? "true" : "false", json::JsonString(game::arm_ik::Status()),
        json::JsonString(game::arm_ik::HandSource()), game::arm_ik::RightHandAimsGun() ? "true" : "false",
        game::arm_ik::SupportRequested() ? "true" : "false", game::arm_ik::HandsJson(), game::hand_aim::Enabled() ? "true" : "false",
        gHandAimReported ? "true" : "false", game::hand_aim::StatusJson(), json::JsonString(type), static_cast<unsigned long long>(game::weapon::Key()),
        json::JsonString(game::weapon::Status()), game::support_grip::Held() ? "true" : "false",
        json::JsonNumber(game::support_grip::Blend()), game::holsters::StatusJson(), game::squad_weapons::StatusJson(),
        game::sights::StatusJson(), game::scope_capture::StatusJson(), game::throwables::StatusJson(), game::vent::StatusJson(), game::reload::StatusJson(), game::posture::StatusJson(),
        game::view_level::StatusJson(), game::gun_kick::StatusJson(), game::body_calibration::StatusJson(), game::menu_pause::StatusJson(), game::game_menu_request::StatusJson(),
        game::body_follow::StatusJson(), game::comfort::StatusJson(), game::combat_stance::StatusJson(),
        game::interact::StatusJson(), game::fingers::StatusJson(), game::hud_pieces::StatusJson(), game::mako::StatusJson(), game::mako_gunner::StatusJson(), game::cockpit_runtime::StatusJson(), game::mako_controls::StatusJson(),
        game::spectator::StatusJson(), game::galaxy_map::StatusJson(), game::world_ui::StatusJson(), game::squad_context::StatusJson(), game::squad_orders::StatusJson(), game::squad_ack::StatusJson(), game::voice::StatusJson(), game::power_wheel::StatusJson(), game::gui_cursor::StatusJson(), game::vr_cover::StatusJson(), game::squad_place::StatusJson(), game::squad_power_wheel::StatusJson(), game::body_scale::StatusJson(),
#if defined(MEVR_GAME_LE1)
        game::conversation_world::StatusJson(),
#else
        std::string("null"),
#endif
        game::sprint::StatusJson(), game::sound_place::StatusJson(), game::camera_collision::StatusJson(), game::camera_shake::StatusJson());
    // Blocks of modules added since (appended before the closing brace, so the long list above stays as it is).
    std::string full = status;
    if (!full.empty() && full.back() == '}') {
        full.pop_back();
#if defined(MEVR_GAME_LE3)
        full += ", \"melee\": " + vr::test_request::JsonString(game::melee::Status());
        full += ", \"galaxyProjector\": " + game::le3_galaxy_capture::StatusJson();  // the sequels' flow (game/GalaxyProjectorFlow)
#endif
#if defined(MEVR_GAME_LE2)
        full += ", \"galaxyProjector\": " + game::le2_galaxy_capture::StatusJson();  // the sequels' flow (game/GalaxyProjectorFlow)
#endif
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        full += ", \"sceneAction\": " + game::scene_action::Json();  // research/75-scene-actions.md
#endif
        full += ", \"handContact\": " + game::hand_contact::StatusJson();
        full += ", \"gunHand\": " + game::gun_hand::StatusJson();
        full += ", \"bodyBase\": " + game::body_base::StatusJson();
        full += ", \"hair\": " + game::hair::StatusJson();
        full += ", \"animDriver\": " + game::anim_driver::StatusJson();
        full += ", \"squadGaze\": " + game::squad_gaze::StatusJson();
        full += ", \"conversationExit\": " + game::conversation_exit::StatusJson();
        full += ", \"knockdown\": " + game::knockdown::SnapshotJson();
        full += ", \"hitReaction\": " + game::hit_reaction::SnapshotJson();
        full += ", \"powerVfx\": " + game::power_vfx::StatusJson();  // research/86 section 9.7
        full += ", \"bioticGod\": " + game::biotic_god::StatusJson();  // research/120
        full += ", \"powerArc\": " + game::power_arc::StatusJson();  // research/86 section 10.10
#if defined(MEVR_GAME_LE3)
        full += ", \"mountedGun\": " + game::mounted_gun::StatusJson();  // research/le3-mounted-guns.md
        full += ", \"atlas\": " + game::atlas_arms::StatusJson();  // research/135 section 4
        full += ", \"targetLaser\": " + game::target_laser::StatusJson();  // research/136
#endif
        full += ", \"traversal\": " + game::traversal::StatusJson();
        // The level's package, for a bug report's "The moment" (research/100): the World's path up to its first dot.
        std::string map;
        if (auto const* world = static_cast<ue3::Object const*>(engine::World()); world != nullptr && ue3::runtime::IsAlive(world)) {
            std::string const path = ue3::runtime::Get().PathName(world);
            map = path.substr(0, path.find('.'));
        }
        full += ", \"map\": " + vr::test_request::JsonString(map) + "}";
    }
    gHost->setStatus(full.c_str());
}

// Host renderer: copies the host's latest controllers and view into the mod (first thing each
// tick, so everything after sees this tick's).
void MirrorHostState() {
    using namespace mevr;
#if defined(MEVR_MOD_DLL)
    // A v4+ host says how big its structs are; older hosts can't, so trust them.
    bool const sizesMatch = gHost->version < 4 || (gHost->controllerStateSize == sizeof(vr::controllers::State) &&
        gHost->viewStateSize == sizeof(vr::host_view::State));
    if (sizesMatch) {
        vr::controllers::State controllers;
        gHost->controllers(&controllers);
        vr::controllers::Mirror(controllers);  // keeps the host's timestamp, so it still ages
        if (gHostView) {
            vr::host_view::State view;
            gHost->view(&view);
            vr::host_view::Mirror(view);
        }
    } else if (!gToldStateMismatch) {
        gToldStateMismatch = true;
        log::Error("host state sizes differ from the mod's (controllers {} vs {}, view {} vs {}): close the game and "
            "redeploy the host; controllers and the view ignored, hand aim stays with the host", gHost->controllerStateSize,
            sizeof(vr::controllers::State), gHost->viewStateSize, sizeof(vr::host_view::State));
    }
    gHostDataOk = sizesMatch;
#else
    gHostDataOk = true;  // monolithic: host and mod already share this state
#endif
}

void PollHotkeys() {
    using namespace mevr;
    if (gHostOwnsVr) {
        // `,` still switches hand aim (A/B against Halcyon's head aim). Everything else is
        // Halcyon's (Insert menu, R recenter, K first person).
        if (gHandAimKey.Pressed()) {
            if (!gHostView || !gHandAimAvailable) {
                log::Info(",: hand aim unavailable{}", gHostView ? "" : " (the host publishes no view: redeploy the host ASI)");
            } else {
                gHandAimChosen = true;
                bool const on = game::hand_aim::Toggle();
                if (on) {
                    EnsureCallFunctionHook();
                }
                log::Info(",: hand aim {}", on ? "on (the right controller aims)" : "off (Halcyon's head aim)");
            }
        }
        if (gArmIkKey.Pressed()) {
            gArmIkChosen = true;
            ToggleArmIk();
        }
        for (Hotkey* key : {&gVrToggleKey, &gModeToggleKey, &gHeadPathKey, &gHeadSimKey, &gStereoKey, &gPositionKey,
                 &gCinemaKey, &gLockstepKey}) {
            if (key->Pressed() && !gToldHostOwnsVr) {
                gToldHostOwnsVr = true;
                log::Info("Halcyon's renderer is active: our VR keys are off except , (hand aim) and . (arm IK); "
                          "its menu is \\ (or both thumbsticks held)");
            }
        }
        return;
    }
    if (gVrToggleKey.Pressed()) {
        bool const enable = !vr::output::IsEnabled();
        vr::output::SetEnabled(enable);
        log::Info("]: VR {}", enable ? "ON" : "OFF");
    }
    if (gModeToggleKey.Pressed()) {
        auto const mode = vr::output::GetMode() == vr::output::Mode::HeadTracked
            ? vr::output::Mode::Screen
            : vr::output::Mode::HeadTracked;
        vr::output::SetMode(mode);
        log::Info("[: {}", mode == vr::output::Mode::HeadTracked ? "head-tracked" : "screen");
    }
    if (gHeadPathKey.Pressed()) {
        log::Info("\\: head path {}", game::head_tracking::Name(game::head_tracking::CyclePath()));
    }
    if (gHeadSimKey.Pressed()) {
        log::Info("': head simulator {}{}", game::head_sim::Name(game::head_sim::Cycle()),
            vr::output::WantsHeadTracking() ? " (ignored while VR is head-tracked)" : "");
    }
    if (gStereoKey.Pressed()) {
        log::Info(";: stereo {}", game::head_tracking::Name(game::head_tracking::CycleStereo()));
    }
    if (gPositionKey.Pressed()) {
        log::Info("/: 6DOF {}", game::head_tracking::TogglePositional() ? "on" : "off");
    }
    if (gLockstepKey.Pressed()) {
        gLockstep = !gLockstep;
        vr::output::SetLockstep(gLockstep);
        log::Info("-: lockstep {}", gLockstep ? "on" : "off");
    }
    if (gCinemaKey.Pressed()) {
        gAutoCinema = !gAutoCinema;
        log::Info("=: conversations and cutscenes on the virtual screen {}", gAutoCinema ? "on" : "off");
    }
    if (gArmIkKey.Pressed()) {
        ToggleArmIk();
    }
    if (gHandAimKey.Pressed()) {
        if (!gHandAimAvailable) {
            log::Info(",: hand aim unavailable");
        } else {
            bool const on = game::hand_aim::Toggle();
            if (on) {
                EnsureCallFunctionHook();
            }
            log::Info(",: hand aim {}", on ? "on" : "off");
        }
    }
}

void Heartbeat() {
    using namespace mevr;
    if (gHeartbeats == 0) {
        engine::code_dump::SaveOnce();  // the game is up, so its code is decrypted by now
    }
    log::Info("heartbeat #{}: {:.1f} fps, GWorld={}, objects={}, script hooks {}",
        ++gHeartbeats, gHeartbeatFrames / gHeartbeatElapsed, engine::World(), engine::ObjectCount(),
        gHooked ? "live" : "waiting for script packages");
    if (gHooked) {
        engine::natives_dump::SaveIfRequested();  // opt-in (MEVR_DUMP_NATIVES), once
        game::head_tracking::LogStats();
        game::planar_reflections::LogStats();
        game::hand_aim::LogStats();
        game::weapon::LogStats();
        game::view_anchor::LogStats();
        game::arm_ik::LogStats();
        game::support_grip::LogStats();
        game::holsters::LogStats();
        game::squad_weapons::LogStats();
        game::power_wheel::LogStats();
        game::sights::LogStats();
        game::scope_capture::LogStats();
        game::cockpit_runtime::LogStats();
        game::throwables::LogStats();
        game::melee::LogStats();
        game::vent::LogStats();
        game::reload::LogStats();
        game::posture::LogStats();
        game::vr_cover::LogStats();
        game::scripted_cover::LogStats();
        game::view_level::LogStats();
        game::traversal::LogStats();
        game::gun_kick::LogStats();
        game::hand_contact::LogStats();
        game::gun_hand::LogStats();
        game::hair::LogStats();
        game::combat_stance::LogStats();
        game::pose_covers::LogStats();
        game::paused_body::LogStats();
        game::knockdown::LogStats();
        game::hit_reaction::LogStats();
        game::sprint::LogStats();
        game::power_vfx::LogStats();
        game::power_arc::LogStats();
        game::fingers::LogStats();
        game::comfort::LogStats();
        game::interact::LogStats();
        game::squad_context::LogStats();
        game::squad_orders::LogStats();
        game::squad_place::LogStats();
        game::squad_power_wheel::LogStats();
    game::body_scale::LogStats();
    game::body_base::LogStats();
#if defined(MEVR_GAME_LE1)
        game::conversation_world::LogStats();
#endif
        game::conversation_exit::LogStats();
        game::authored_moment::LogStats();
        game::sound_place::LogStats();
        if (MEVR_HOST_HAS(logWorldUiStats) && gHost->logWorldUiStats != nullptr) gHost->logWorldUiStats();
        game::squad_ack::LogStats();
        game::voice::LogStats();
        game::mako::LogStats();
#if defined(MEVR_GAME_LE3)
        game::mounted_gun::LogStats();
        game::atlas_arms::LogStats();
        game::target_laser::LogStats();
#endif
        game::mako_gunner::LogStats();
        game::mako_controls::LogStats();
        game::spectator::LogStats();
        game::body_calibration::LogStats();
        game::skeleton_probe::Tick();
    }
    engine::scene_view::LogStats();
    game::gamepad_bridge::LogStats();
    vr::output::LogStats();
    if (gLockstepWaits > 0) {
        log::Info("    lockstep: {} waits (game thread {}), avg {:.2f} ms, {} timeouts, {} drift recoveries",
            gLockstepWaits, GetCurrentThreadId(), gLockstepWaitMs / gLockstepWaits, gLockstepTimeouts, gDriftRecoveries);
    }
    gLockstepWaits = gLockstepTimeouts = gDriftRecoveries = 0;
    gLockstepWaitMs = 0.0;
}

} // namespace

namespace mevr::mod::gameplay_actions {
std::string MeleeCommand(std::string const& args) {
#if defined(MEVR_GAME_LE3)
    if (!ActionRuntimeReady()) return "melee: normal gameplay module context required (engine probe/diagnostic host refused)";
    std::istringstream words(args);
    std::string verb, value, extra;
    words >> verb >> value >> extra;
    if (verb.empty() || verb == "status") return std::format("melee: requests {}; gestures {}; heavy chamber gestures {}; {}",
        gMeleeRequests, gMeleeGestures, gMeleeHeavyGestures, game::melee::Status());
    if ((verb == "requests" || verb == "gestures" || verb == "heavy-gestures") &&
        (value == "on" || value == "off") && extra.empty()) {
        if (verb == "requests") gMeleeRequests = value == "on";
        else if (verb == "gestures") gMeleeGestures = value == "on";
        else gMeleeHeavyGestures = value == "on";
        // Reset the release latch even if the setting is toggled twice between ticks.
        auto link = MeleeLink(); link.input.allowed = false; game::melee::Tick(0.0, link);
        return "melee: " + verb + " " + value + "; native/physical acceptance still pending";
    }
    if ((verb == "light" || verb == "heavy") && (value.empty() || value == "left" || value == "right") && extra.empty())
        return game::melee::Request(verb == "heavy" ? ik::melee::Intent::Heavy : ik::melee::Intent::Light,
            value == "left" ? 0 : 1, MeleeLink(true));
    // ME1's test verbs on ME3's staged adapter: strike, the right hand's light request; punch, the right fist (with the weapon
    // away: the omni-blade, game/Melee's DispatchFist; `mevr weapon away` first).
    if (verb == "strike" && value.empty())
        return game::melee::Request(ik::melee::Intent::Light, 1, MeleeLink(true));
    if (verb == "punch" && value.empty())
        return game::melee::Punch(MeleeLink(true));
    return "melee: status | requests on/off | gestures on/off | heavy-gestures on/off (right chamber hold then strike) | light [left/right] | heavy [left/right] | punch | strike";
#else
    return game::melee::Console(args);  // `mevr melee punch|strike` (ME1 and ME2 reach game/Melee from game/ConsoleRequest)
#endif
}
std::string TraversalCommand(std::string const& args) {
#if defined(MEVR_GAME_LE3)
    if (!ActionRuntimeReady()) return "traversal: normal gameplay module context required (engine probe/diagnostic host refused)";
    std::istringstream words(args);
    std::string verb, value, extra;
    words >> verb >> value >> extra;
    if (verb == "gestures" && (value == "on" || value == "off") && extra.empty()) {
        gTraversalGestures = value == "on";
        auto link = TraversalLink(); link.authoredSeated = true;
        game::traversal::Tick(0, link); // consume any held traverse press before rearming
        return "traversal: double-tap gestures " + value + "; evade remains an explicit diagnostic command";
    }
    return game::traversal::Command(args, TraversalLink(true));
#else
    return game::traversal::Command(args);
#endif
}
} // namespace mevr::mod::gameplay_actions

MEVR_MOD_API bool MevrModStartup(mevr::loader::spi::Interface* spi, mevr::HostServices const* host) {
    using namespace mevr;
    // Version 2 and up: fields are only appended, so read what both sides know. (The monolithic
    // build passes no logger: host and mod already share one log.)
    if (host != nullptr && host->version >= 2) {
        if (host->log != nullptr) {
            log::SetSink(host->log);  // separate DLL: log through the host's file
        }
        gHost = host;
        gHostOwnsVr = host->controllers != nullptr;
        // Nothing past `controllers` from a v3 host: v3 had two layouts (mod/ModApi.hpp).
        gHostView = gHostOwnsVr && host->version >= 4 && host->view != nullptr && host->setHandAim != nullptr;
        if (host->version >= 4) {
            engine::process_event::UseHost(host->setProcessEventCallback);
        }
    }
    log::Info("mod startup (built {} {}){}", __DATE__, __TIME__, gHostOwnsVr ? "; VR renderer: the host's (Halcyon)" : "");
    if (gHostOwnsVr && !gHostView) {
        log::Warn("the host ASI is older than this mod (services v{}): no view to aim with, so hand aim stays off; "
                  "close the game and redeploy the host", host->version);
    }
    if (gHost != nullptr && gHost->version < 5) {
        log::Warn("the host ASI is older than this mod (services v{}): it unloads the mod even when a hook couldn't be "
                  "removed; close the game and redeploy the host", gHost->version);
    }
    game::hand_calibration::SetCameraOffsetPublisher(CameraOffsetPublisher(gHost));
    log::Info("camera diagnostics: {}", CameraOffsetPublisher(gHost) != nullptr ? "in-memory publication" : "host service unavailable; no diagnostic writes");
    game::view_anchor::UseHostView(gHostOwnsVr);
    // Crash breadcrumbs (v18, research/36): our writes into engine memory and our CallFunction handlers, kept by the
    // host and written out if the game crashes.
    if (MEVR_HOST_HAS(endScriptCall) && gHost->recordWrite != nullptr && gHost->beginScriptCall != nullptr &&
        gHost->endScriptCall != nullptr) {
        write_journal::Connect(gHost->recordWrite);
        engine::call_function::SetBreadcrumbs(gHost->beginScriptCall, gHost->endScriptCall);
    } else if (gHost != nullptr) {
        log::Info("the host (services v{}) keeps no crash breadcrumbs of the mod's writes", gHost->version);
    }

    // Our RVA table, checked again in this DLL (the host's gate passed it at attach; research/34 stage 4). The host's
    // hooks are recognised by their jumps. Resolve uses these results.
    exe::Init(engine::addresses::Table(), "exe (mod)");
    // Hook names get this prefix, so the host's and the mod's hooks never collide ("LE1MEVRmod_UObject::CallFunction").
    gInit = std::make_unique<hook::Context>(spi, MEVR_GAME_NAME_A "MEVRmod");
    if (spi == nullptr) {
        log::Warn("no SPI interface from the host: the mod hooks with its own MinHook");
    }
    gEngineProbe = engine::DevelopmentEngineProbe();
    if (gEngineProbe) {
        gEngineRequests = mevr::vr::settings_file::Int(L"Debug", L"engineProbeRequests", 0, engine::SettingsFile().c_str()) != 0;
        gEngineProbePassed = false;
        gActive = true;
        log::Info("engine-probe: renderer and gameplay disabled; waiting for reflection");
        return true;
    }
#if defined(MEVR_LE2_DIAGNOSTIC)
    // The LE2 diagnostic host's observers read the engine through LExSDKv2 (engine/Legacy: that build only, never a
    // players' build; T04).
    if (!engine::legacy::Init(*gInit)) {
        gInit.reset();
        return false;
    }
    bool const controlRegistered = engine::le2_control::Start(gInit.get());
    log::Info("LE2 diagnostic host: bound control consumer {}; renderer, gameplay and shared request polling disabled",
              controlRegistered ? "registered; awaiting owned invitation" : "unavailable (fail closed)");
#endif
    gActive = true;
    return true;
}

MEVR_MOD_API void MevrModTick(float deltaSeconds) {
    using namespace mevr;
    if (!gActive) {
        return;
    }
    if (gEngineProbe) {
        gRetryTimer += deltaSeconds;
        if (!gReflectChecked && gRetryTimer >= kStartupRetrySeconds) {
            gRetryTimer = 0.0;
            if (ue3::runtime::Init() &&
                ue3::runtime::Get().FindClass("SFXGame.SFXWeapon") != nullptr &&
                ue3::runtime::Get().FindFunction("Engine.Camera.UpdateCamera") != nullptr) {
                engine::ResolveWorld();
                gEngineProbePassed = engine::reflect_check::Run(*gInit);
                gReflectChecked = true;
                log::Info("engine-probe: reflection checks finished");
            }
        }
        if (gEngineProbePassed && gEngineRequests) game::console_request::Tick(deltaSeconds);
        return;
    }
#if defined(MEVR_LE2_DIAGNOSTIC)
    engine::le2_diagnostic::Tick(deltaSeconds);
    return;
#endif
#if defined(MEVR_GAME_LE3) && !defined(MEVR_NO_LESDK)
    // Several consumers below run before gHooked (requests, settings, hand aim and IK).
    // Keep them idle until the SDK contract has passed, including the initial wait for scripts.
    if (!gReflectChecked) {
        gRetryTimer += deltaSeconds;
        if (gRetryTimer >= kStartupRetrySeconds) {
            gRetryTimer = 0.0;
            TryInstallScriptHooks();
        }
        if (!gReflectChecked || !gActive) return;
    }
#endif
    gTickSeconds = deltaSeconds;
    if (gHostOwnsVr) {
        MirrorHostState();
        gGamepadHooked = true;  // the host's XInput hook feeds the controllers to the game
    }
    // A load's new world can free the old level's classes while GObjects' count stays put: the class index starts over
    // (every game; gotchas/stale-class-index).
    void const* const tickWorld = engine::World();
    if (ue3::runtime::NoteWorld(tickWorld)) {
        engine::process_event::PruneDead();
        engine::call_function::PruneDead();
    }
    TickCtxGuard const tickCtxGuard(tickWorld);
    (void)ActionGeneration();
    PollHotkeys();
#if defined(MEVR_DEV_TOOLS)
    if (dev_channels::Allowed(engine::SettingsFile())) {
        game::console_request::Tick(deltaSeconds);  // the test loop's console.request (research/22); off in the players' build
        gTickCtx.InvalidateEngine();
    }
#endif
    if (!gHooked || !gGamepadHooked) {
        gRetryTimer += deltaSeconds;
        if (gRetryTimer >= kStartupRetrySeconds) {
            gRetryTimer = 0.0;
            if (!gHooked) {
                TryInstallScriptHooks();
                if (!gActive) return; // a rejected startup must not continue this tick's feature work
            }
            if (!gGamepadHooked && gActive) {
                gGamepadHooked = game::gamepad_bridge::TryInstall(*gInit);
            }
        }
    }
    // Refresh game mode and world-drawn BEFORE system_settings::Tick so [SystemSettings] sees this tick's mode and world state.
    if (gHooked) {
        game::head_tracking::RefreshGameMode();
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        game::world_drawn::Tick();
#endif
        if (gHostOwnsVr && MEVR_HOST_HAS(setFloorLockSample) && gHost->setFloorLockSample != nullptr &&
            gHost->floorLockSampleSize == sizeof(vr::floor_lock::PawnSample)) {
            auto const sample = game::player::PublishedFloorLockSample();  // with the held view's word (research/69 item 50)
            gHost->setFloorLockSample(&sample);
        }
    }
    game::system_settings::Tick(deltaSeconds, HasMotionBlurProtection(gHost), SecondEyeIsReplay(gHost));  // research/62: conditional menu-return reset
    game::game_vignette::Tick(deltaSeconds, gHostOwnsVr);  // the game's vignette off in VR (research/78 "A moving head")
    game::lens_effects::Tick(deltaSeconds, gHostOwnsVr);   // depth of field and bloom off in VR (the owner, 2026-12-10)
    auto const blankedRaw = gHostOwnsVr ? BlankedCapturesPublisher(gHost) : nullptr;
    auto const blankedPub = blankedRaw != nullptr && gHost->blankedCaptureSize == sizeof(vr::scene_capture::BlankedTarget)
        ? blankedRaw : nullptr;
    game::planar_reflections::Tick(deltaSeconds, gHostOwnsVr, blankedPub);  // planar reflection captures held / blanked / raised (research/128)
    // The guided calibration's results and whether it runs, before anything uses them.
    game::body_calibration::Tick(BodyCalibrationLink());
    if (gHooked) {
        game::menu_pause::Tick(MenuPauseLink());  // the main menu's "pause while open"
        // Its Game menu and Holster buttons, after the unpause above (research/28, HostServices v19).
        if (gHostOwnsVr) {
            auto menuLink = GameMenuRequestLink();
            menuLink.menuOpen = menuLink.menuOpen || game::body_calibration::Calibrating();
            game::game_menu_request::Tick(menuLink);
            game::game_art::Tick();  // the game's UI art for the omni-tool's rail, cached once (research/57)
            // The game pointer's input as the game's own GUI events (research/57 section 6, HostServices v30), and mevr guikey's.
            game::gui_cursor::Tick(MEVR_HOST_HAS(takeGuiEvents) ? gHost->takeGuiEvents : nullptr,
                menuLink.menuOpen);
        }
        // Menu requests and GUI cursor events can open/close game screens and change gameMode mid-tick.
        gTickCtx.InvalidateEngine();
    }
    if (gHostOwnsVr) {
        UpdateHostHandAim();
        UpdateHostArmIk();
    }
    if (gHooked && !gHostOwnsVr) {
        if (!gVrFeatures && vr::output::Running()) {
            SetVrFeatures(true);
        } else if (gVrFeatures && !vr::output::IsEnabled()) {
            SetVrFeatures(false);
        }
        // Cutscenes and conversations cut between cameras, and menus have no world to look
        // around in: show them on the virtual screen (the chosen mode returns afterwards).
        auto const mode = game::head_tracking::GameMode();
        bool const wanted = gAutoCinema && mode && engine::adapter::IsFlatScreenMode(*mode);
        gScreenWantedFor = wanted == gScreenWanted ? gScreenWantedFor + deltaSeconds : 0.0;
        gScreenWanted = wanted;
        if (gScreenShown != gScreenWanted && (gScreenWantedFor >= kScreenSwitchSeconds || !gAutoCinema)) {
            gScreenShown = gScreenWanted;
            vr::output::SetScreenOverride(gScreenShown);
        }
    }
    if (gHooked) {
        game::hand_targets::SetDesktopTest(NoHeadset());
        // The held gun first (arm IK aims it), then arm IK (uses this tick's view anchor, so before
        // OnTickEnd), then which way shots go and the reticle's ray.
        game::weapon::Tick(game::hand_aim::Enabled() || game::arm_ik::Enabled());
        game::body_follow::NoteFloor(HostFloor());  // the recenter counter: the body re-anchors (research/29)
#if defined(MEVR_GAME_LE1)
        // The Mako (research/44): the controller's aim for the turret and the vehicle's motion, before comfort reads it
        // for the vignette and hand aim publishes the ray.
        game::mako::Tick(deltaSeconds, MakoLink());
#elif defined(MEVR_GAME_LE3)
        {
            // ME3's mounted guns (research/le3-mounted-guns.md): the seat, its base's motion, the hand's aim (a prototype, off).
            game::mako::Link const vehicle = MakoLink();
            game::mounted_gun::Link gunLink;
            gunLink.headTrackedView = vehicle.headTrackedView;
            gunLink.mainMenuOpen = vehicle.mainMenuOpen;
            gunLink.floor = HostFloor();  // the player's eye height at the gun (research/le3-mounted-guns.md section 8)
            if (gHostOwnsVr && gHost->version >= 9) {
                gunLink.haptic = gHost->hapticPulse;
            }
            game::mounted_gun::Tick(deltaSeconds, gunLink);
            if (game::mounted_gun::AimRay()) {
                EnsureCallFunctionHook();  // the gun's shots are aimed in the script hook (game/hand_aim)
            }
            // ME3's Atlas (research/135 section 4): its two arms on the player's hands, the cannon's aim, the left hand's swing.
            game::atlas_arms::Tick(deltaSeconds, game::atlas_arms::Link{gunLink.mainMenuOpen, gunLink.haptic});
            if (game::atlas_arms::AimRay()) {
                EnsureCallFunctionHook();
            }
        }
#endif
        if (game::mako::GunnerAiming()) {
            EnsureCallFunctionHook();  // the gunner's shots are aimed in the script hook (game/hand_aim), controllers or not
        }
        // Our own turn (snap or smooth) before arm IK: the view anchor then maps the view the next frame shows, so the
        // hands and the body are posed for it (research/31). Its pad flags go out with the support grip's below.
        game::comfort::Tick(deltaSeconds, ComfortLink());
        // A shot's kick of the gun model (research/24 section 8): this tick's, for arm IK's request.
        game::gun_kick::Tick(deltaSeconds);
#if defined(MEVR_GAME_LE2)
        // The console's faces in our material: the car's bytes watched, then the fills armed (v54; research/130 5g).
        game::skycar_restyle::SetHost(MEVR_HOST_HAS(copyVertexBuffer) ? gHost->copyVertexBuffer : nullptr,
            MEVR_HOST_HAS(armVertexFill) ? gHost->armVertexFill : nullptr, MEVR_HOST_HAS(vertexFillsDone) ? gHost->vertexFillsDone : nullptr);
        game::skycar_hide::SetHost(MEVR_HOST_HAS(findIndexBuffer) ? gHost->findIndexBuffer : nullptr,
            MEVR_HOST_HAS(editIndexBuffer) ? gHost->editIndexBuffer : nullptr);
        if (game::skycar_shell::Tick()) EnsureBonePoseHook();  // the player's own cutscene car on the taxi, Liara in it (research/130)
        if (MEVR_HOST_HAS(setSkycarTaxi) && gHost->setSkycarTaxi) gHost->setSkycarTaxi(game::skycar_shell::AttachedTaxi());
        if (MEVR_HOST_HAS(setSkycarCinematicMenu) && gHost->setSkycarCinematicMenu)
            gHost->setSkycarCinematicMenu(game::skycar_passenger::CinematicMenu());
#endif
        if (game::vehicle_seat::Tick(deltaSeconds, MEVR_HOST_HAS(readSkycarSeat) ? gHost->readSkycarSeat : nullptr,
                game::arm_ik::Enabled())) {
            EnsureBonePoseHook();
        }
        game::arm_ik::Tick(deltaSeconds, BodyOverlayMenu());
        game::vehicle_seat::Animate();
        // What the player's tree composes in first person, covered (research/76 Phase 1: his look-at chain, the sequels' steps).
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        game::pose_covers::Tick(game::arm_ik::FirstPerson(), game::combat_stance::StartStepsActive(),
            game::sequel_conversation_world::WalkLegsMoving());
#else
        game::pose_covers::Tick(game::arm_ik::FirstPerson(), false);
#endif
        // Phase 1 (Sense): proximity/zone claims and voice radio squeeze run BEFORE arbitration & consumers so
        // voice::ClaimedLeft() and melee::BIsGameButton() are fresh on THIS tick (zero 1-tick lag).
        game::throwables::Link const throwablesLink = ThrowablesLink();
        game::throwables::Claim(throwablesLink);
#if defined(MEVR_GAME_LE1)
        game::vent::Link const ventLink = VentLink();
        game::vent::Claim(ventLink);
#endif
        game::voice::Link const voiceLink = VoiceLink();
        game::voice::Claim(deltaSeconds, voiceLink);
        game::melee::RefreshBKept();
        auto const buildArbiterInputs = [&] {
            game::input_arbiter::TickInputs in{};
            auto const m = game::head_tracking::GameMode();
            in.menuOpen = ActionMenuOpen();
            in.calibrating = ActionCalibrating();
            in.onFoot = m && *m == 0;
            in.inVehicle = game::vehicle_controls::InVehicle(m);
            in.vehicleOpticsAvailable = game::vehicle_controls::OpticsR3Available();
            in.powerHoldEnabled = game::holsters::PowerHoldEnabled();
            in.meleeKeepsB = !game::melee::BIsGameButton();
            in.squadPlaceHolding = game::squad_place::Holding();
            in.squadPowerWheelOpen = game::squad_power_wheel::IsOpen();
            in.powerWheelOpen = game::power_wheel::IsOpen();
            return in;
        };
        // Phase 2 (Arbitrate): resolve exclusive R3, B, left-squeeze, and right-grip grants before Execute consumers.
        game::input_arbiter::BeginTick(buildArbiterInputs());
#if defined(MEVR_GAME_LE2)
        game::hammerhead_scope::Tick(deltaSeconds);  // the Hammerhead's gun-camera zoom on its windshield (arbiter R3)
#endif
        game::holsters::Link const holsterLink = HolsterLink();
        game::holsters::Tick(deltaSeconds, holsterLink);
        // The hands that touch someone buzz (research/73): the writer's last contact, after arm IK's tick.
        game::hand_contact::Tick(deltaSeconds, {holsterLink.haptic, holsterLink.hapticHz, holsterLink.hapticContinuous});
        // Hair that moves (docs/trilogy-hair-plan.md): the people near and their hair, for the pose hook's hair stage.
        if (game::hair::Wanted()) {
            EnsureBonePoseHook();
        }
        game::hair::Tick(deltaSeconds);
        game::anim_driver::Tick(deltaSeconds);
        game::squad_gaze::Tick(deltaSeconds);  // the squad's idle looks (core/vr/SquadGaze)
        game::dance_stage::Tick(deltaSeconds);
#if defined(MEVR_GAME_LE2)
        if(game::firewalker_crew::Tick()) EnsureBonePoseHook();
        UpdateSkycarPassenger(game::head_tracking::GameMode(), deltaSeconds);
        if (game::skycar_seat::TickPassenger(deltaSeconds)) EnsureBonePoseHook();
#endif
        // The power wheel at the left hand (research/55) before the squad's: a pinch that equips a power is never a squad pull.
        if (game::sequel_cooldowns::WantsScriptHook()) {
            EnsureCallFunctionHook();  // ME3's individual cooldowns narrow the game's SetSharedCooldown in the script hook (research/107)
        }
        if (game::biotic_god::WantsScriptHook()) {
            EnsureCallFunctionHook();  // the biotic god mode's aim error and ME1's Barrier come through script calls (research/120)
        }
        game::biotic_god::Tick();  // after the cooldown module's bits, so ME2's individual timers are the ones sped
        game::power_wheel::Tick(deltaSeconds, PowerWheelLink());
        {
            // The arm's shell drawn while `mevr armfx shell on` (test only, research/106 section 9): our renderer's dots go only to a
            // host whose ShellPoint is ours (v52).
            auto const shellPublish = ArmShellPublisher(gHost);
            game::arm_fx_probe::Tick(shellPublish != nullptr && gHost->armShellPointSize == sizeof(mevr::vr::vfx::ShellPoint) ? shellPublish
                                                                                                                         : nullptr,
                gHost != nullptr && gHost->version >= 59);  // v59: the header with the badges' gestures
        }
        game::squad_weapons::Tick(deltaSeconds, SquadLink());
        game::throwables::Tick(deltaSeconds, throwablesLink);
        // Melee by gesture, every game (game/Melee, research/20): ME1's strokes came through the grenades' tick just above; ME2
        // feeds ME1's rules itself, ME3 runs its staged opt-in rules. Before the support grip's tick, which asks it whether B is
        // kept from the game (squad placement's).
        game::melee::Tick(deltaSeconds, MeleeLink());
#if defined(MEVR_GAME_LE1)
        game::vent::Tick(deltaSeconds, ventLink);
#endif
        // Refresh arbitration after power_wheel::Tick() and melee::Tick() so reload::Tick() reads this tick's
        // powerWheelOpen and meleeKeepsB (zero 1-tick lag).
        game::input_arbiter::Refresh(buildArbiterInputs());
        // The reload by hand (the sequels): a left squeeze at the clip pouch nothing above claimed, carried into the receiver.
        auto reloadLink = ReloadLink();
        reloadLink.blockedByUi = ActionMenuOpen() || ActionCalibrating() || game::squad_place::Holding();
        game::reload::Tick(deltaSeconds, reloadLink);
        // Physical cover and crouch (research/23): the cover test's hook goes in once noCover is wanted.
        EnsureCoverHook();
        game::posture::Link postureLink;
        postureLink.floor = HostFloor();
        postureLink.runtimeOwned = gHostOwnsVr && gHostDataOk && ActionRuntimeReady();
        postureLink.focused = vr::host_view::Latest().valid && vr::controllers::Latest().active;
        postureLink.menuOpen = ActionMenuOpen();
        postureLink.calibrating = ActionCalibrating();
        postureLink.sceneGeneration = ActionGeneration();
        postureLink.controlsAllowed = PhysicalControlsAllowed;
        game::posture::Tick(deltaSeconds, postureLink);
        game::vr_cover::Tick();  // after posture: whether the game's cover is refused this tick
        game::scripted_cover::Tick();  // likewise: whether the level scripts' cover checks are answered from the body
        if (game::posture::RefusingCover()) {
            EnsureCallFunctionHook();  // VR cover answers the damage call's IsInCover in the script hook, controllers or not
        }
        if (HostTakesSupportGrip()) {
            game::support_grip::SetHeld(gHost->supportGripHeld());
        }
        game::support_grip::Tick(deltaSeconds, game::arm_ik::SupportRequested());
        game::camera_probe::Tick();
        game::camera_collision::Tick();  // the game's camera collision off in first person on foot (research/69)
        game::camera_shake::Tick();      // the game's camera shakes scaled or off in VR (research/71)
        // The weapon drawn, like exploring (research/38): the stance for the next pose, the speed ramp, draw rates.
        game::combat_stance::Tick(deltaSeconds, CombatStanceLink());
        game::sprint::Tick(deltaSeconds, CombatStanceLink().headTrackedView,
            PhysicalControlsAllowed(), PhysicalControlsAllowed);
        game::hand_aim::Tick();
#if defined(MEVR_GAME_LE3)
        game::target_laser::Tick();  // the laser that marks the Reaper on Rannoch (research/136)
#endif
        game::view_level::Tick(ViewLevelLink());
        gTickAimRay = {};
        PublishAimRay();
        // The weapon panel on the gun (research/41): from this tick's ray.
        game::hud_pieces::Tick(gTickAimRay, HudPiecesLink());
        // What A uses: from where the head looks, and its prompt at the object (research/40).
        EnsureSelectionHook();
        game::interact::Tick(deltaSeconds, gSelectionHooked, InteractLink());
        // The squad's world for squad orders (research/54): the scene every refreshS, a pose sample every tick.
        game::squad_context::Tick(deltaSeconds);
        // The flat squad orders by gesture (research/54), on this tick's scene: after the grenades' and the vent's claims.
        game::squad_orders::SetMenuOpen(SquadOrdersLink().menuOpen);
        // Voice transcript/LLM dispatch runs after squad_context & squad_orders::SetMenuOpen refresh this tick's scene/menu.
        game::voice::Tick(deltaSeconds, voiceLink);
        game::squad_orders::Tick(deltaSeconds, SquadOrdersLink());
        game::squad_place::Tick(deltaSeconds, SquadPlaceLink());  // the right B's arc: a move through the same dispatcher
        // The squad's power wheel at the right hand (the right stick click), after the power wheel's tick, whose lent targeting is
        // this tick's.
        game::squad_power_wheel::Tick(deltaSeconds, SquadPowerWheelLink());
        // Which hand holds the gun (research/89): after every feature that claims the free hand's squeeze this tick; the host
        // swaps the hands in its next sample while the gun is in the left.
        game::gun_hand::Tick(deltaSeconds, {GunHandPublisher(gHost)});
        if (gPowerVfxOn) {
            if (game::power_vfx::WatchesGame()) {
                EnsureCallFunctionHook();  // the charge's phases come through script calls (BioPowerScript.StartPhase)
            }
            game::power_vfx::Tick(deltaSeconds, PowerVfxLink());
        }
        if (game::power_arc::WatchesGame()) {
            EnsureCallFunctionHook();  // ME3's spawn and both games' hits come through script calls
        }
        game::power_arc::Tick(deltaSeconds);  // the steered projectiles (research/86 section 10.10)
        // Always tick traversal so late-streamed packages (LE3) can finish TryStartup after initial load.
        game::traversal::Tick(deltaSeconds, TraversalLink());
        if (game::traversal::Ready()) {
            gTraversalOn = true;
            EnsureCallFunctionHook();  // the climb/mantle custom action's script calls (game/traversal)
        }
        // A knockdown on foot hides the body under a dip (research/76 section 10.2): after traversal, whose cue its dip overrides.
        {
            game::knockdown::Link knock;
            mevr::game::traversal::Link const tl = TraversalLink();
            knock.vr = gHostOwnsVr;
            knock.setCue = tl.setCue;
            knock.haptic = tl.haptic;
            game::knockdown::Tick(deltaSeconds, knock);
        }
        // The game's hit flinch refused in VR first person (research/92): its handlers judge with this tick's facts.
        {
            if (gHostOwnsVr) EnsureCallFunctionHook();  // its post-handlers are CallFunction's
            game::hit_reaction::Link hit;
            hit.vr = gHostOwnsVr;
            hit.haptic = TraversalLink().haptic;
            game::hit_reaction::Tick(deltaSeconds, hit);
        }
#if defined(MEVR_GAME_LE1)
        {
            auto const floor = HostFloor();  // the cockpit takes a new seat at each recenter (research/47)
            game::cockpit_runtime::Tick(floor ? std::optional<std::uint32_t>(floor->recenters) : std::nullopt);
        }
#endif
        // Final same-tick pad policy publish after voice, squad_place, squad_power_wheel, and cockpit have updated.
        game::input_arbiter::Refresh(buildArbiterInputs());
        game::support_grip::RefreshPadOptions();
        PublishSupportGrip();
        game::screen_reticle::Tick(MEVR_HOST_HAS(hideScreenReticle) && gHost->hideScreenReticle != nullptr &&
                                  gHost->hideScreenReticle());
        // The spectator camera (research/49): after everything that moves the head, the pawn and the cockpit this tick.
        game::spectator::Tick(deltaSeconds, SpectatorLink());
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        game::galaxy_projector::flow::SetHaptic(gHostOwnsVr ? gHost->hapticPulse : nullptr);  // the ray's hover and pick
        game::galaxy_projector::flow::SetPostProcessGuarded(HasMotionBlurProtection(gHost));  // ME2's depth of field kept
#endif
#if defined(MEVR_GAME_LE3)
        game::le3_galaxy_capture::Tick(GalaxyMapLink().setScene, HostFloor());
#elif defined(MEVR_GAME_LE2)
        game::le2_galaxy_capture::Tick(GalaxyMapLink().setScene, HostFloor());
#else
        game::galaxy_map::Tick(GalaxyMapLink());
#endif
        game::world_ui::Tick(WorldUiLink());
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        // The sequels' conversations in the world, ME1's rules (T49): after world_ui, its Hold is ours in mode 5 (ME2) or 7 (ME3).
        // Its source hooks (engine/ConversationHooks) and their providers are its own: ME1's modules below don't tick here.
        EnsureConversationHooks();
        // Our menu's state (the report's scene trail is written as it opens) and the people's pose blend's hook (lane POSE1).
        game::sequel_conversation_world::NoteMainMenu(MEVR_HOST_HAS(mainMenu) && gHost->mainMenu != nullptr &&
            (gHost->mainMenu() & kMainMenuOpen) != 0);
        if (game::sequel_conversation_world::WantsPoseHook()) EnsureBonePoseHook();
        game::sequel_conversation_world::Tick(deltaSeconds, ConversationWorldLink());
        // Scene actions (research/75): after the scene's tick, the player performs Shepard's scripted hand action in a held scene.
        {
            game::holsters::Link const haptics = HolsterLink();
            game::scene_action::Tick(deltaSeconds, {haptics.haptic, haptics.hapticHz});
        }
        // People leaving a conversation shown in the world walk away first (ME1's module with the sequels' adapter): after the
        // scene's tick, who is in it and what the eyes see (research/conversation-exits.md section 9).
        EnsureExitHook();
        game::conversation_exit::Tick(deltaSeconds);
#endif
        // Conversations (research/59): measured always; in the world, Shepard's view held (after world_ui: its Hold is ours in mode 5).
#if defined(MEVR_GAME_LE1)
        EnsureConversationHooks();
        EnsureVoicePlaceHook();
        game::conversation_world::Tick(deltaSeconds, ConversationWorldLink());
        EnsureExitHook();
        game::conversation_exit::Tick(deltaSeconds);  // after the scene's tick: who is in it, what the eyes see
#endif
        game::thespian::Tick(deltaSeconds, ThespianLink());  // shared panel and selection policy, native game adapter
#if defined(MEVR_GAME_LE1)
        game::conversation_flow::Tick();  // the chain starts' lines flagged ambient before the level's script starts them (research/59)
        game::authored_moment::Tick();    // what the level's script does to the player: a track's walk, a teleport (research/69)
        game::sound_place::Tick(deltaSeconds);  // on foot: people near the player and the gun heard from where they are (research/69 A1, A2)
#endif
        // Shepard's body posed by us while a pause stops the game posing him (ME3): after everything that publishes a pose.
        game::paused_body::Tick();
        game::head_tracking::OnTickEnd();
    }
    PublishStatus();
    WaitForThisFrameToPresent();

    gHeartbeatElapsed += deltaSeconds;
    ++gHeartbeatFrames;
    if (gHeartbeatElapsed >= HeartbeatSeconds()) {
        Heartbeat();
        gHeartbeatElapsed = 0.0;
        gHeartbeatFrames = 0;
    }
}

MEVR_MOD_API void MevrModOnPresent(IDXGISwapChain* swapChain) {
#if defined(MEVR_LE2_DIAGNOSTIC)
    (void)swapChain;
#else
    if (gActive) {
        mevr::vr::output::OnPresent(swapChain);
    }
#endif
}

MEVR_MOD_API bool MevrModPrepareUnload() {
#if defined(MEVR_GAME_LE3)
    // Restore before shutdown clears hooks/runtime. Native admission may refuse; keep the
    // current generation active so the host's existing reload poll can retry. Shutdown's
    // successful reset is tentative: an ordinary next menu tick can acquire pause again.
    mevr::game::menu_pause::Shutdown(false);
    bool const postureReady = mevr::game::posture::PrepareUnload();
    return !mevr::game::menu_pause::Paused() && postureReady;
#else
    return true;
#endif
}

MEVR_MOD_API void MevrModShutdown() {
    using namespace mevr;
    gActive = false;
    if (gEngineProbe) {
        engine::ForgetWorld();
        ue3::runtime::Shutdown();
        gReflectChecked = false;
        gEngineProbe = gEngineProbePassed = gEngineRequests = false;
        gInit.reset();
        gHost = nullptr;
        log::Info("engine-probe: shut down");
        log::SetSink(nullptr);
        return;
    }
#if defined(MEVR_LE2_DIAGNOSTIC)
    engine::le2_diagnostic::Shutdown();
    engine::le2_control::Shutdown();
    gInit.reset();
    gHost = nullptr;
    return;
#endif
    // The process is exiting (v5 hosts say so): nothing waits for other threads, and the host
    // leaves the DLL mapped anyway.
    bool const exiting = gHost != nullptr && gHost->version >= 5 && gHost->processExiting != nullptr &&
        gHost->processExiting();
    // The first thing that leaves this DLL's code reachable after shutdown: the host must not
    // unload it then.
    char const* keepLoaded = nullptr;
    auto const removed = [&keepLoaded](bool ok, char const* what) {
        if (!ok && keepLoaded == nullptr) {
            keepLoaded = what;
        }
    };
    vr::output::SetScreenOverride(false);
    gScreenWanted = gScreenShown = false;
    gScreenWantedFor = 0.0;
    // The host has already detached the present callback, so the render thread is out.
    vr::output::Shutdown();
    game::le3_galaxy_capture::Shutdown(exiting);
#if defined(MEVR_GAME_LE2)
    game::le2_galaxy_capture::Shutdown(exiting);
#endif
    if (gInit) removed(game::le3_galaxy_retention::Shutdown(*gInit, exiting), "the CIC streaming hook couldn't be removed");
    if (gInit && gHooked) {
        removed(engine::process_event::Uninstall(*gInit), "the ProcessEvent hook couldn't be removed");
    }
#if defined(MEVR_GAME_LE1)
    if (gInit) {
        removed(game::mako::UninstallFireHook(*gInit, !exiting), "the ranged fire hook couldn't be removed, or a call was still inside it");
    }
#endif
    if (gInit && gSceneViewHooked) {
        removed(engine::scene_view::Uninstall(*gInit, !exiting),
            "the CalcSceneView hook couldn't be removed, or a call was still inside it");
    }
    if (gInit && gGamepadHooked) {
        removed(game::gamepad_bridge::Uninstall(*gInit), "an XInput hook couldn't be removed");
    }
    if (gInit && gCallFunctionHooked) {
        removed(engine::call_function::Uninstall(*gInit), "the CallFunction hook couldn't be removed");
    }
    game::arm_ik::Shutdown();  // stops the writes before the hook goes
#if defined(MEVR_GAME_LE1)
    game::vent::PutPartBack(exiting);  // the rack's part at rest, its pose stage cleared (research/45 section 6)
#endif
    if (gInit && gBonePoseHooked) {
        removed(engine::bone_pose::Uninstall(*gInit, !exiting),
            "the UpdateSkelPose hook couldn't be removed, or a call was still inside it");
    }
    if (gInit && gBodyBoundsHooked) {
        removed(engine::body_bounds::Uninstall(*gInit, !exiting),
            "the UpdateBounds hook couldn't be removed, or a call was still inside it");
    }
    gBodyBoundsHooked = false;
    if (gInit && gShadowOptionsHooked) {
        removed(engine::shadow_options::Uninstall(*gInit, !exiting),
            "the ApplyGraphicsOptions hook couldn't be removed, or a call was still inside it");
    }
    gShadowOptionsTried = gShadowOptionsHooked = false;
    game::vr_cover::Shutdown();  // a cover normal still held, back
    game::posture::Shutdown(exiting);  // stands Shepard up from a crouch of ours; stops refusing cover
    if (gInit && gCoverHooked) {
        removed(engine::cover_acquire::Uninstall(*gInit, !exiting),
            "the cover test hook couldn't be removed, or a call was still inside it");
    }
    gCoverHookTried = gCoverHooked = false;
    game::scripted_cover::Shutdown();
    if (gInit && gKismetCoverHooked) {
        removed(engine::kismet_cover_check::Uninstall(*gInit, !exiting),
            "the native Kismet cover check's hook couldn't be removed, or a call was still inside it");
    }
    gKismetCoverTried = gKismetCoverHooked = false;
    game::interact::Shutdown(InteractLink());  // no more swaps, the host's label hidden
    game::hud_pieces::Shutdown(HudPiecesLink());  // the weapon panel back on the HUD
    if (gInit && gSelectionHooked) {
        removed(engine::selection_gaze::Uninstall(*gInit, !exiting),
            "the selection update hook couldn't be removed, or a call was still inside it");
    }
    gSelectionHookTried = gSelectionHooked = false;
    gBonePoseTried = gBonePoseHooked = false;
    engine::call_function::ClearHandlers();
    gCallFunctionHooked = false;
    gHandAimAvailable = false;
    gVrFeatures = false;
    if (gHostView && gHandAimReported) {
        gHost->setHandAim(false);  // the host's head aim comes back (it also forgets on unload)
    }
    if (gAimRaySent && HostTakesAimRay()) {
        vr::aim_ray::Ray const none;
        gHost->setAimRay(&none);  // no reticle without the mod (the host also forgets on unload)
    }
    gAimRaySent = false;
    gToldNoAimRay = false;
    if (gSightSent && HostTakesSight()) {
        vr::sights::Sight none{};
        none.kind = 0;
        gHost->setSight(&none);  // no sight without the mod (the host also forgets on unload)
    }
    gSightSent = false;
    gToldNoSight = false;
    // Disables and destroys the scope's scene capture (game thread: the host unloads the mod from its tick), unless
    // the process is exiting. Before sights' shutdown and the reflection layer's.
    game::spectator::Shutdown(exiting);  // its capture and the head it hid, on the game thread
    game::screen_reticle::Shutdown(exiting);
    game::world_ui::Shutdown(WorldUiLink());  // the host forgets the screen
    game::pose_covers::Shutdown();  // the covers stop (each call put its values back already)
    game::conversation_exit::Shutdown(exiting);                   // every held removal made (before the scene module goes)
#if defined(MEVR_GAME_LE1)
    game::conversation_world::Shutdown(ConversationWorldLink());  // the host forgets the conversation's held view
    game::conversation_flow::Shutdown();                          // the conversations' ambient flags put back
#else
    game::scene_action::Shutdown();  // the matinee it held goes on, the prop it carried back where it stood
    game::sequel_conversation_world::Shutdown(ConversationWorldLink());
#endif
    game::authored_moment::Shutdown();                            // the move track's question taken back
    game::thespian::Shutdown();                                   // Shepard's voice no longer silenced
#if defined(MEVR_GAME_LE1)
    game::sound_place::Shutdown();                                // nobody named near the player, the gun neither
#endif
    if (gInit && gConversationHooked) {  // after the two modules above took their providers back
        removed(engine::conversation_hooks::Uninstall(*gInit, !exiting),
            "the conversation hooks couldn't be removed, or a call was still inside one");
    }
    if (gInit && gVoicePlaceHooked) {
        removed(engine::voice_place::Uninstall(*gInit, !exiting),
            "the sound source hook couldn't be removed, or a call was still inside it");
    }
    if (gInit && gExitHooked) {  // after game/ConversationExit took its provider back
        removed(engine::exit_hooks::Uninstall(*gInit, !exiting), "the conversation exit hook couldn't be removed, or a call was still inside it");
    }
    gExitHookTried = gExitHooked = false;
    gVoicePlaceTried = gVoicePlaceHooked = false;
    gConversationHooksTried = gConversationHooked = false;
    if (keepLoaded != nullptr && !exiting) {
        if (gHost != nullptr && gHost->version >= 5 && gHost->keepLoaded != nullptr) {
            gHost->keepLoaded(keepLoaded);  // the host pins this DLL instead of unloading it
        } else {
            log::Error("{}, but the host (services v{}) unloads the mod anyway: the game may crash; redeploy the host",
                keepLoaded, gHost != nullptr ? gHost->version : 0);
        }
    }
    game::power_wheel::Shutdown(PowerWheelLink());  // the host's wheel closed
    game::sequel_cooldowns::Shutdown(exiting);  // ME2's cleared bits set back (game thread: the host unloads the mod from its tick)
    game::biotic_god::Shutdown(exiting);  // every value the mode changed put back (research/120)
#if defined(MEVR_GAME_LE1)
    game::galaxy_map::Shutdown(GalaxyMapLink(), exiting);  // the host forgets the hologram; the window's captures go
#endif
    if (gHost != nullptr && MEVR_HOST_HAS(setSpectator) && gHost->setSpectator != nullptr) {
        gHost->setSpectator(nullptr);  // the desktop window gets Halcyon's mirror back (the host also forgets on unload)
    }
#if defined(MEVR_GAME_LE1)
    game::cockpit_runtime::Shutdown(exiting);  // what it spawned, on the game thread; before the reflection layer's
#endif
    game::scope_capture::Shutdown(exiting);
    if (gHost != nullptr && MEVR_HOST_HAS(setScopeCapture) && gHost->setScopeCapture != nullptr) {
        gHost->setScopeCapture(nullptr);  // the host forgets it too (also on unload)
    }
    game::sights::Shutdown(exiting);  // shows the scope's hidden lens part again (game/scope_parts)
    if (HostTakesSupportGrip()) {
        // No grip without the mod, LT back on the trigger (the host also forgets on unload).
        gHost->setSupportGrip(-1.0f, 0.12f, 0.22f, game::gamepad::kFlagLeftTrigger | game::gamepad::kFlagSupportAims);
    }
    gToldNoSupportGrip = false;
    game::support_grip::Shutdown();
    game::input_arbiter::Shutdown();
    game::holsters::Shutdown();
    game::squad_weapons::Shutdown(exiting);  // unpauses the game if its menu paused it
    game::throwables::Shutdown();
    game::squad_context::Shutdown();
    game::squad_orders::Shutdown();
    game::squad_place::Shutdown();
    game::squad_power_wheel::Shutdown(SquadPowerWheelLink());
    game::body_scale::Shutdown();
    game::body_base::Shutdown();
    game::squad_ack::Shutdown();
    game::voice::Shutdown();
#if defined(MEVR_GAME_LE1)
    game::vent::Shutdown();
#endif
    game::reload::Shutdown();
    game::weapon::Shutdown();
    game::camera_probe::Shutdown();
    game::sprint::Shutdown();  // the run speed back
    game::power_vfx::Shutdown(PowerVfxLink());  // the host's dash forgotten
    game::power_arc::Shutdown();  // a steered projectile's seeking back
    game::projectile_bus::Shutdown();
    game::combat_stance::Shutdown();  // the game's speed ramp and animation rates back, the pre-stage stopped
    game::fingers::Shutdown();
    game::call_trace::Shutdown();
    game::view_level::Shutdown();
    game::traversal::Shutdown();
    game::knockdown::Shutdown(exiting);
    game::hit_reaction::Shutdown(exiting);
    gTraversalOn = false;
    game::melee::Shutdown();
    gMeleeOn = gMeleeRequests = gMeleeGestures = gMeleeHeavyGestures = gTraversalGestures = false;
    gActionContext = {};
    ++gActionGeneration;
    game::gun_kick::Shutdown();
    game::hand_contact::Shutdown();
    game::gun_hand::Shutdown({GunHandPublisher(gHost)});
    game::anim_driver::Shutdown();
    game::squad_gaze::Shutdown();
    game::dance_stage::Shutdown();
#if defined(MEVR_GAME_LE2)
    game::firewalker_crew::Shutdown();
#endif
    game::hair::Shutdown();
    if (gHost != nullptr && MEVR_HOST_HAS(setVignette) && gHost->setVignette != nullptr) {
        gHost->setVignette(0.0f);  // no vignette without the mod (the host also forgets on unload)
    }
    game::comfort::Shutdown();
#if defined(MEVR_GAME_LE1)
    // The physical controls: throttle and steering zero, the picture gone. Their pad flags went with setSupportGrip's reset above.
    game::mako_controls::Shutdown(exiting, gHost != nullptr && MEVR_HOST_HAS(setMakoControls) ? gHost->setMakoControls : nullptr);
#endif
    game::vehicle_seat::Stop(exiting);
#if defined(MEVR_GAME_LE2)
    if (gHost && MEVR_HOST_HAS(setSkycarTaxi) && gHost->setSkycarTaxi) gHost->setSkycarTaxi(0);
    if (gHost && MEVR_HOST_HAS(setSkycarCinematicMenu) && gHost->setSkycarCinematicMenu) gHost->setSkycarCinematicMenu(false);
    game::skycar_shell::Stop(exiting);
    game::hammerhead_scope::Stop(exiting);
#endif
#if defined(MEVR_GAME_LE1)
    game::mako::Shutdown();  // the turret's pose seam cleared, the vehicle forgotten
    game::mako_gunner::Shutdown();  // the gunner's triggers let go
#elif defined(MEVR_GAME_LE3)
    game::mounted_gun::Shutdown();  // a held test fire let go, the gun forgotten
    game::target_laser::Shutdown();  // the fight's own numbers back
    game::atlas_arms::Shutdown();  // the drawn arms taken off the machine
#endif
    game::body_calibration::Shutdown();
    game::menu_pause::Shutdown(exiting);  // unpauses the game if the main menu paused it
    game::focus_pause::Shutdown();
    game::camera_collision::Shutdown();
    game::camera_shake::Shutdown();
    game::game_menu_request::Shutdown();
    game::game_art::Shutdown();
    game::omni_tool::Shutdown();
    game::holo_probe::Shutdown();  // the experiment's copy destroyed
    game::hand_aim::Shutdown();
    game::view_anchor::Shutdown();
    game::skeleton_probe::Shutdown();
    gHooked = false;
    gSceneViewHooked = false;
    gGamepadHooked = false;
    game::planar_reflections::Shutdown(exiting);
    game::game_vignette::Shutdown();
    game::lens_effects::Shutdown(exiting);
    game::world_drawn::Shutdown();
    engine::process_event::ClearHandlers();
    game::head_tracking::Shutdown();
    write_journal::Connect(nullptr);
    engine::call_function::SetBreadcrumbs(nullptr, nullptr);
    game::hand_calibration::SetCameraOffsetPublisher(nullptr);
    gHost = nullptr;
    gHostOwnsVr = false;
    gToldHostOwnsVr = false;
    gToldStateMismatch = false;
    engine::process_event::UseHost(nullptr);
    gHostView = false;
    gHostDataOk = false;
    gHeadsetSeen = false;
    game::hand_targets::SetDesktopTest(false);
    gHandAimChosen = false;
    gHandAimReported = false;
    gArmIkChosen = false;
    engine::ForgetWorld();
    ue3::runtime::Shutdown();
    gReflectChecked = false;
    gToldLayerOff = false;
    gInit.reset();
    if (keepLoaded == nullptr && !exiting) {
        mevr::hook::Finalize();  // all hooks uninstalled and drained; safe to free MinHook's trampoline heap
    }
    log::Info("mod shut down");
    log::SetSink(nullptr);
}
