// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace ME2VR::EngineProbe
{
// Read-only discovery: resolve GEngine at the community SDK's LE2 RVA, walk to the
// primary ULocalPlayer, confirm the (LE1-identical) ULocalPlayer field offsets read sane
// live, and dump the FViewportClient::Draw vtable slot. Self-latches after one success.
// Call freely from the Present hook; it no-ops once it has dumped or until the engine is up.
void TryDumpOnce() noexcept;

// Live re-resolve of the primary (P1) ULocalPlayer via GEngine->GamePlayers[0].
// Returns 0 until the engine + a local player exist. SEH-guarded.
std::uintptr_t GetPrimaryLocalPlayer() noexcept;
// LE3 discovery probes (read-only, Diagnostics=1 only). See engine_probe.cpp for what they hunt.
void AimProbeTick() noexcept;
// [HEADAIM] HMD -> aim injection (LE3 rotator at 0x114, discovered by AimProbe). See the .cpp.
void DriveHeadAim(float headYawDeg, float headPitchDeg, bool allowAim) noexcept;
void SetHeadAimEnabled(bool on) noexcept;    bool GetHeadAimEnabled() noexcept;
int  ReadGameMode() noexcept;         // EGameModes; -1 = unreadable, callers must fail OPEN to VR
const char* GameModeName(int m) noexcept;
bool IsHeadAimActive() noexcept;
void GetAimSeedRem(int* yawUU, int* pitchUU) noexcept;
void SetHeadAimInvertYaw(bool on) noexcept;  bool GetHeadAimInvertYaw() noexcept;
void SetHeadAimInvertPitch(bool on) noexcept; bool GetHeadAimInvertPitch() noexcept;
// [AIMSCOPE] restrict head aim to weapon-drawn only. OFF by default: aim drives ControlRotation,
// which is also what LE3 uses to decide what the player is facing for world interactions.
void SetHeadAimWeaponOnly(bool on) noexcept; bool GetHeadAimWeaponOnly() noexcept;
// [AIMCOVER] ON = head aim stands down in cover (the fix). OFF = pre-fix behaviour, for A/B testing.
void SetHeadAimCoverOff(bool on) noexcept; bool GetHeadAimCoverOff() noexcept;
void ModeProbeTick() noexcept;
void CamProbeTick() noexcept;   // [CAMPROBE] camera-mode chain discovery
void GuiProbeStart() noexcept;  // [GUICEN] GFx/GUI object census thread (menu-name discovery)
bool GetNamedGuiActive() noexcept; // [GUINAME] a named 3D-model menu (squad/bench/outfit) is open
void TakeCensusStats(unsigned* fastMaxUs, unsigned* slowMaxUs, int* objects) noexcept;   // [FRAMETIME]
// True when LE3's PlayerController owns both movement and look input away from gameplay.
// These are verified SDK fields (bIgnoreMoveInput@0x781 / bIgnoreLookInput@0x782), and unlike
// per-screen UObjects they remain asserted while the user moves between menu pages.
bool IsMenuInputOwned(unsigned char* moveValue = nullptr, unsigned char* lookValue = nullptr) noexcept;


// True when the game is paused (AWorldInfo.Pauser != null) - i.e. a full-screen blocking menu
// (journal/squad/pause) is up. Gameplay and conversations are NOT paused. Reliable, noise-free.
bool IsGamePaused() noexcept;

// [MEVR] research/22 (T10): the world's identity (its WorldInfo's address, 0 when unreadable) and whether the player
// controller has a pawn, for ME1's frame pacing (its per-level recovery budget). Pure reads, SEH-guarded; false if unreadable.
bool ReadWorldIdentitySEH(std::uint64_t* world, bool* hasPawn) noexcept;

// Diagnostic: fill out[0..4] = {P1, PlayerController, WorldInfo, Pauser, bPlayersOnly} for logging.
void GetPauseChain(unsigned long long out[5]) noexcept;

// Discovery: dump the GFx UI object graph (class names) reachable from P1, to find the signal that a
// full-screen screen (galaxy map / journal / squad) is open. Read-only; trigger on a hotkey.
void DumpGfxState() noexcept;

// True while the galaxy map is open (PlayerCamera current mode = BioCameraBehaviorGalaxy). Used to
// auto-flatten (mono) the galaxy map. Conversations/gameplay use other camera modes -> stay stereo.
bool IsGalaxyMapOpen() noexcept;

// First-person (ported from ME2). Per-SFXCameraMode-state eye offset + head/body hide; the active state
// is chosen by the live camera-mode class name. Call ApplyFirstPerson every frame from the present hook.
void ApplyFirstPerson() noexcept;
bool IsConvoCamera() noexcept;         // [VRCINE] live camera is a conversation camera
int  ConvoFpSetHeadHidden(std::uintptr_t actor, bool hide) noexcept;
bool ConvoFpDisableDof() noexcept;
bool ConvoFpReadStageDofActive(std::uintptr_t stage, bool* outActive) noexcept;
bool ConvoFpSetStageDofActive(std::uintptr_t stage, bool active) noexcept;

// [MEVR] Exact installed-script getter source (Engine.PlayerController -> Camera), not value scanning.
// One CalcSceneView-scoped edit; restore the same live camera field only if it still contains our value.
struct CameraFovEdit {
    std::uintptr_t camera = 0;
    std::uintptr_t address = 0;
    float previous = 0.0f;
    float written = 0.0f;
};
bool CamFovReady() noexcept;
bool GetCameraFovDeg(float* outDeg) noexcept;
bool BeginCameraFovEdit(float deg, CameraFovEdit& edit) noexcept;
void RestoreCameraFovEdit(CameraFovEdit& edit) noexcept;
bool IsGameplayCamera() noexcept;      // camera is SFXCameraMode_* (gameplay incl. ADS)
bool IsWeaponOut() noexcept;           // [HEADAIM] Combat-family camera mode (holds through blends)
bool IsPhotoCamera() noexcept;         // [PHOTOVR] SFXCameraMode_PhotoFree: render it as gameplay stereo
// [COMBATCTX] LE3 forbids drawing weapons in hub areas and says so by swapping the player pawn to a
// *NonCombat class. IsRoamingArea() is that area verdict; IsCombatContext() is the full answer
// (combat-capable area AND weapon actually up). Both hold their value through camera blends.
bool IsRoamingArea() noexcept;
bool IsCombatContext() noexcept;
bool GetCoverThirdPerson() noexcept;   // [COVER] third person while in cover
void SetCoverThirdPerson(bool on) noexcept;
// [AIMCOVER] live cover state. Head aim must stand down here: the game drives ControlRotation for
// the cover lean/peek and two writers fight, the same failure [FPSTORM] fixed for sprinting.
bool IsInCover() noexcept;
void SetFirstPerson(bool on) noexcept;   // F6
bool GetFirstPerson() noexcept;
void SetMeshHide(bool on) noexcept;      // F7: head-hide test, independent of FP camera
bool GetMeshHide() noexcept;

// Per-state config (eye offset X=fwd, Y=right, Z=up). Tunable from the First Person menu tab.
struct FpStateCfg { bool on; bool hideHead; bool hideBody; bool hideWeapon; float x; float y; float z; };
int FpStateCount() noexcept;
FpStateCfg* GetFpStateCfg(int id) noexcept;
const char* FpStateLabel(int id) noexcept;
FpStateCfg FpStateDefault(int id) noexcept;
}
