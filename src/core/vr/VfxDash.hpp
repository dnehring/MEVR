// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <cstdint>
#include <vector>

// The power VFX's first kit: Biotic Charge's dash (research/86 section 9; docs/trilogy-plan.md T59). It is the owner's Resonance
// Blast (their asset pipeline: `runners/resonance_timeline.py` for the clock, `runners/vfx_shell_mesh.py` for the arrowhead; the
// owner's own work, MIT since 2026-11-23) put on ME2's and ME3's charge clock, in Mass Effect's biotic colours.
//
// Game-independent and stateless: a frame is a function of the time since the cast and the dash as the mod sees it this frame,
// in tracking space (metres, +Y up). The mods send A, B and the body every tick, so effects anchored in the world follow the
// game's teleport (A and B jump in tracking space when the pawn is moved) and effects on the body follow the player's arms.
// Unit-tested in tests/VfxDashTests.cpp.
namespace mevr::vr::vfx {

// The game's two delays (SFXPowerScript_BioticCharge / SFXPowerCustomAction_BioticCharge): the departure starts, the pawn is moved.
struct Timing {
    float startDelay = 0.5f;      // TeleportStartDelay
    float teleportDelay = 0.8667f;  // TeleportDelay
};

// Resonance's clock from the game's: the charge [0, startDelay] onto Resonance's [0, 0.30], the flight [startDelay,
// teleportDelay] onto [0.30, 0.70], then real seconds after the teleport. Negative before the cast.
float ResonanceTime(float gameSeconds, Timing const& timing);
inline constexpr float kTeleport = 0.70f;  // Resonance's teleport (its T_ARRIVE)
inline constexpr float kEnd = 1.80f;       // nothing draws after this (Resonance time)

// The player's drawn body this frame (tracking space). Without it (the arms not drawn first person) the head stands in: a
// column under the eyes.
struct Body {
    bool valid = false;
    XrVector3f head{};
    XrVector3f leftShoulder{}, leftElbow{}, leftWrist{};
    XrVector3f rightShoulder{}, rightElbow{}, rightWrist{};
};

struct Input {
    float gameSeconds = 0.0f;  // since the cast
    Timing timing;
    // The floor where the dash starts (the player's feet at the cast) and where it lands. The player stands at A until the
    // teleport and at B after it (in tracking space the mod sends both moved back by the dash after the teleport).
    XrVector3f a{};
    XrVector3f b{};
    XrVector3f eyes{};         // the eyes now (the body's stand-in, and where the arrowhead starts ahead of)
    Body body;
};

struct Colour {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

// Mass Effect's biotic palette, drawn the modern way (the owner, 2026-11-23: "a blend ... true to the design language").
struct Settings {
    int shards = 600;          // streaming off the body (Resonance drew 1200 in third person)
    int reformShards = 300;    // converging onto the body at the arrival
    int sparks = 90;           // the charge's crackle on the arms
    float shardSize = 0.03f;   // metres, the streak's width (Resonance's 3rd-person shards were larger)
    float sparkSize = 0.025f;
    // The arrowhead: Resonance's dash recipe drew it at --radius 0.6 --length 1.9 (--flatten 0.42 --flare 1.0) for a camera
    // 4 m behind; seen from inside the dash it is drawn smaller, and starts with its whole stack ahead of the eyes.
    float shellRadius = 0.35f;
    float shellLength = 1.0f;
    float shellAheadM = 0.6f;  // the stack's back edge starts this far ahead of the eyes (never around the head)
    float shellHeightM = 1.1f; // above the floor in flight
    // Linear light. ME's biotics are a saturated blue-violet (sRGB about 97, 89, 255), white-hot at the core.
    Colour core{0.70f, 0.80f, 1.00f, 1.0f};
    Colour biotic{0.12f, 0.10f, 1.00f, 1.0f};
    Colour shard{0.02f, 0.015f, 0.08f, 1.0f};  // the dark body of a departing shard
};

enum class SpriteKind : std::uint8_t { Spark, Shard, Reform };

// A camera-facing sprite. `velocity` (m/s) orients and stretches streaks; `stretch` is the length over the width.
struct Sprite {
    XrVector3f pos{};
    XrVector3f velocity{};
    float size = 0.0f;
    float stretch = 1.0f;
    Colour colour;
    SpriteKind kind = SpriteKind::Spark;
};

// The arrowhead: the shell mesh (ShellMesh) placed with its tip at `tip`, its local +X along `forward`, local +Y along `up`.
struct Shell {
    bool visible = false;
    XrVector3f tip{};
    XrVector3f forward{0.0f, 0.0f, -1.0f};
    XrVector3f up{0.0f, 1.0f, 0.0f};
    float opacity = 0.0f;
    float warp = 0.0f;  // how strongly it bends what is behind it, 0..1
};

// The landing ring on the floor at B: seen once the arrowhead lands, gone as the body re-forms.
struct Ring {
    bool visible = false;
    XrVector3f centre{};
    float radius = 0.0f;
    float opacity = 0.0f;
};

struct Frame {
    float resonanceT = 0.0f;
    std::vector<Sprite> sprites;
    Shell shell;
    Ring ring;
    bool done = false;  // past kEnd: nothing more to draw
};

void Evaluate(Input const& in, Settings const& settings, Frame& out);

// The dash's frame from A and B: `forward` along the floor from A to B (unit), `length` A to B along it.
struct DashFrame {
    XrVector3f forward{0.0f, 0.0f, -1.0f};
    XrVector3f side{1.0f, 0.0f, 0.0f};
    float length = 0.0f;
};
DashFrame MakeDashFrame(XrVector3f a, XrVector3f b);

// The arrowhead's mesh (vfx_shell_mesh.py's `build`): `shells` nested nose cones about the travel axis, open at the back, each
// further-back shell larger. Local frame: tip at the origin, travel +X, up +Y, right +Z; metres. u = shell index + s (0 at the tip,
// 1 at the rim; the material fades back shells by floor(u) and bands the rims by frac(u)), v runs around the axis.
struct MeshVertex {
    XrVector3f pos{};
    float u = 0.0f;
    float v = 0.0f;
};
struct Mesh {
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
};
Mesh ShellMesh(int shells, float length, float radius, float flatten, float flare, int segU = 18, int segV = 48);
// How far the stack reaches behind its tip (the last shell's rim).
float ShellDepth(int shells, float length);
inline constexpr int kShells = 4;

}  // namespace mevr::vr::vfx
