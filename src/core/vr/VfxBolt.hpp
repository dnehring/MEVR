// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/VfxDash.hpp"

#include <cstdint>
#include <string_view>

// The power VFX's second kit: the bolt (research/86 shape A and section 10; docs/trilogy-plan.md T59): Throw, Pull and Warp
// from the player's tracked palm to what they hit. Its look follows Andromeda's Throw and Pull as a reference (research/86 section
// 10.4: the owner, 2026-11-24; the look only, none of its files) in Mass Effect's own biotic colours, made for VR:
//   the charge: a compact orb in the palm (never over 0.15 m), motes drawn into it;
//   the release: a short fan of streaks opening 0.3 m beyond the hand, never toward the eyes;
//   the flight: a comet (a hot core in a halo, a short tail of ribbons, sparks shed along the way, a haze that bends the picture)
//     riding the game's own projectile where it is seen, else flying from the palm to the target at the power's speed;
//     Pull's tether, a flowing ribbon from the palm to the comet; Warp's churn of dark-violet wisps around it;
//   the impact: a burst that opens away from the player, scaled down and dimmed when it is near (it never whites out the view);
//   Pull's hold: the target wreathed in wisps, the palm crackling, while it floats;
//   nothing within 0.20 m of the eyes, faded from 0.45 m in.
// Stateless, as the dash: a frame is a function of the time since the cast and the event the mod sends each tick, in tracking
// space (metres, +Y up). Unit-tested in tests/VfxBoltTests.cpp; drawn by plugin/VfxDraw into the same Frame as the dash.
namespace mevr::vr::vfx::bolt {

enum class Kind : std::uint8_t { Throw = 0, Pull = 1, Warp = 2 };
char const* Name(Kind kind);  // "throw", "pull", "warp"

// The kind a player's power is drawn as, by its shown name (core/vr/PowerWheel's table, any case): Throw; Pull, Lift and Lash as
// Pull (Pull and Lift hold the target: `holdS`, the seconds the hold is drawn); Warp, Flare and Singularity's flight as Warp.
// False: the power flies no bolt (Stasis, Reave, Shockwave, the shields...).
bool KindOfPower(std::string_view name, Kind* kind, float* holdS);

// Which kinds a cast flies a bolt for ([Vfx] boltPowers): a list of kind names ("throw", "pull", "warp") or "all", any case,
// separated by commas or spaces; bit (1 << Kind) each. The owner, 2026-11-25: only the throw kind by default ("throw";
// "throw, pull, warp" is the bolt as it was). Unknown words are skipped; an empty or unreadable list is the default.
constexpr unsigned kDefaultBoltKinds = 1u << static_cast<unsigned>(Kind::Throw);
unsigned KindsFromList(std::string_view list);
inline bool Flies(unsigned kinds, Kind kind) { return (kinds & (1u << static_cast<unsigned>(kind))) != 0; }

// What the mod sends each tick while a bolt runs (plain data, size-checked by the host).
struct Event {
    std::uint32_t size = sizeof(Event);
    std::uint32_t serial = 0;        // + 1 per cast
    std::uint8_t active = 0;         // 0: nothing to draw
    std::uint8_t kind = 0;           // Kind
    std::uint8_t haveProjectile = 0; // `projectile` is the game's own projectile this tick
    std::uint8_t running = 1;        // the clock advanced since the last tick (0: the game is paused)
    float gameSeconds = 0.0f;        // since the cast, on the caster's clock
    float releaseS = 0.30f;          // when the cast leaves the hand (the game's release)
    float speedMS = 40.0f;           // the flight's speed when the game's projectile isn't seen (m/s)
    float impactS = -1.0f;           // the hit, once the mod has seen it (-1: from the release at `speedMS`)
    float holdS = 0.0f;              // Pull: how long the target floats after the hit (0: no hold)
    XrVector3f palm{};               // the left palm's centre
    XrVector3f palmOut{0.0f, 0.0f, -1.0f};  // out of the palm (unit)
    XrVector3f projectile{};         // the game's projectile now (haveProjectile)
    XrVector3f target{};             // what it flies to: the target's centre, or the place
    // Round cover (core/vr/PowerArc, research/86 section 10.10): the flight is the quadratic curve from the palm through
    // `bend` to the target, else the straight line. The game's projectile, where it is seen, flies the same curve (steered).
    XrVector3f bend{};
    std::uint8_t curved = 0;
    std::uint8_t padding[3] = {};
};

// The bolt's clock: when it leaves the hand, when it arrives, when nothing more is drawn.
struct Timeline {
    float release = 0.30f;
    float arrive = 0.55f;
    float end = 1.15f;
};
Timeline TimelineOf(Event const& event);

// The colours of a kind: Throw the trilogy's blue-white core in electric blue with violet edges, Pull a paler cyan-blue
// (Andromeda's ribbon), Warp the darker violet-magenta of dark energy.
Settings Palette(Kind kind, Settings const& base);

// The look's numbers (metres, seconds).
struct Look {
    float orbMaxM = 0.08f;           // the palm's orb at its fullest (Andromeda's is head-sized: in VR at 0.5 m it would fill the view)
    float fanStartM = 0.30f;         // the release's streaks begin this far beyond the palm
    float fanLengthM = 0.70f;
    float cometCoreM = 0.10f;
    float cometHaloM = 0.50f;        // Andromeda's comet is about 0.4-0.5 m across
    float tailM = 1.3f;              // the tail's length behind the head
    float burstRadiusM = 1.6f;
    float nearHaloM = 1.2f;          // the comet's halo fades when its head is nearer the eyes than this
    float burstNearM = 3.0f;         // an impact nearer the eyes than this is drawn smaller and dimmer, in proportion
    float faceClearM = 0.20f;        // nothing nearer the eyes than this ...
    float faceFadeM = 0.45f;         // ... and fading from here in
};

// Appends the bolt's sprites, trails, lights and waves to `out` (no clearing: the dash and the hand may be in it), `ahead`
// seconds after the event was sent, with the eyes at `eyes`. Sets nothing when the event isn't active or is over.
void Evaluate(Event const& event, float ahead, XrVector3f eyes, Settings const& settings, Look const& look, Frame& out);

// Where the comet's head is at game time `t` (the game's projectile while it is seen and flying, else the flight from the palm
// to the target: the curve through `bend` when `curved`, else the straight line), and whether it is flying then.
XrVector3f HeadAt(Event const& event, Timeline const& timeline, float t, bool* flying = nullptr);

// The way it flies, at u in [0, 1] from the palm to the target (the curve when `curved`), and its length (metres).
XrVector3f PathAt(Event const& event, float u);
float PathLength(Event const& event);

}  // namespace mevr::vr::vfx::bolt
