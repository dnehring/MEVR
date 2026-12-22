// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

// The power wheel's icons (research/55; the user's concept of 2026-11-04), painted on the CPU from signed distance
// fields: glowing silhouettes, fields and particles in each discipline's colours (biotics violet, tech cyan, combat
// amber), made once when the wheel is first shown. Ours, not the game's art.
namespace mevr::host::power_icons {

inline constexpr unsigned kPixels = 256;  // square

enum class Icon : int {
    Generic,
    // Biotics
    Throw,
    Lift,
    Warp,
    Singularity,
    Stasis,
    Barrier,
    // Tech
    Overload,
    Damping,
    Sabotage,
    Hacking,
    NeuralShock,
    ShieldBoost,
    // Combat and weapon powers
    Adrenaline,
    Immunity,
    Unity,
    Marksman,
    Overkill,
    Carnage,
    Assassination,
    NoPower,  // the wheel's way back to neutral (vr::power_wheel::kNoPowerIcon)
    // The squad power wheel's weapons (vr::power_wheel::WeaponIcon, the game's weapon type order)
    Pistol,
    Shotgun,
    AssaultRifle,
    SniperRifle,
    Smg,
    Count,
};
char const* Name(Icon icon);
// The icon for a power by its 2DA label (TK_Throw, SD_Singularity, EL_EMP_Delivery...); Generic if unknown.
Icon ForPower(std::string_view label);

// Straight-alpha sRGB RGBA8 (0xAABBGGRR), kPixels square: what ImGui's textures take.
std::vector<std::uint32_t> Picture(Icon icon);
// The icon as projected light (the user, 2026-11-05: the wheels as the omni-tool's projection, "the holographic effect ... for
// all of the icons", not cartoony): the picture's bright core strokes only, as white light the wheel tints (orange, cyan when
// chosen): bright edges over a see-through body that fades toward the bottom, a soft halo, a faint ghost a few pixels up, and
// fine scanlines. Same format and size as Picture.
std::vector<std::uint32_t> Hologram(std::vector<std::uint32_t> const& picture);

// The game's own power icons (the owner, 2026-12-01: "using the games own icons would be best"), from the player's own game-art
// cache (game/GameArt): LE1's GUI_SF_InGameGui.PC_MainWheel's sprite exported as IconFiller (39 frames); LE2's
// GUI_SF_ME2_PowerWheel.ME2_PowerWheel's icon sprite (74 frames, not exported: found as the sprite whose frame labels name Pull
// and Shockwave); LE3's GUI_SF_PowerIcons.PowerIcons' icon sprite (461 frames, not exported either: the sprite whose labels
// name Pull and Shockwave, as ME2's; SFXPowerCustomActionBase.Icon - 1 its frame). None where nothing names a game.
enum class GameIcons : std::uint8_t { None, Le1, Le2, Le3 };
#if defined(MEVR_GAME_LE2)
inline constexpr GameIcons kHostGameIcons = GameIcons::Le2;
#elif defined(MEVR_GAME_LE3)
inline constexpr GameIcons kHostGameIcons = GameIcons::Le3;
#else
inline constexpr GameIcons kHostGameIcons = GameIcons::Le1;  // LE1's host, and the offline tools (mevr-vfx-preview)
#endif
// Frame `frame` of that game's icon sprite, drawn by core/gfx, centred in the same picture as Picture's (white art on clear).
// Empty when the cache is missing (looked for again every 5 s: a first run writes it a few seconds into the first level) or the
// frame draws nothing (ME2's 67-73 are empty in its own movie).
std::vector<std::uint32_t> GamePicture(int frame, GameIcons game = kHostGameIcons);
// The sprite's frame count; 0 while the cache is missing.
int GameIconFrames(GameIcons game = kHostGameIcons);
// Offline tools: whose icons the painter below draws (before the first Want); a host's are its own game's.
void PaintGameIconsOf(GameIcons game);

// A wheel icon id's picture (core/vr/PowerWheel's ids: the game's own where its art cache has it, else ours), painted once on a
// worker thread. Never paint on the render thread: one picture is 9-35 ms of a fast core, and the biotic arm's six badges held
// ME3's render thread 118 ms at their first frame (2026-12-03). Null until painted; the first ask queues it.
struct Painted {
    std::vector<std::uint32_t> pixels;    // as Picture's
    std::vector<std::uint32_t> hologram;  // Hologram(pixels): the wheels' look (another 6-7 ms)
    bool standIn = false;              // a game icon painted as ours: its cache wasn't there yet, or its frame draws nothing
};
std::shared_ptr<Painted const> Ready(int id);
// Queued for painting, without looking (as a header names its icons, a few frames before the render thread needs them).
void Want(int id);
// Painted again at the next ask (a stand-in, once the game's cache may be there); the old one stays Ready's answer meanwhile.
void Forget(int id);
// Every icon asked for so far, painted (offline tools that draw one frame and stop).
void WaitPainted();

}  // namespace mevr::host::power_icons
