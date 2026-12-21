// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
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

// The game's delays (SFXPowerScript_BioticCharge / SFXPowerCustomAction_BioticCharge): the departure starts, the pawn is moved
// (and hidden), the hit lands (the pawn shown again, the game's own blast at the target).
struct Timing {
    float startDelay = 0.5f;      // TeleportStartDelay
    float teleportDelay = 0.8667f;  // TeleportDelay
    float impactDelay = 1.1f;     // ImpactDelay: 1.1 to 1.8 s by the distance (ME2: over 40 m)
};

// Resonance's clock from the game's: the charge [0, startDelay] onto Resonance's [0, 0.30], the flight [startDelay,
// teleportDelay] onto [0.30, 0.70], then real seconds after the teleport. Negative before the cast.
float ResonanceTime(float gameSeconds, Timing const& timing);
inline constexpr float kTeleport = 0.70f;  // Resonance's teleport (its T_ARRIVE)
inline constexpr float kEnd = 1.80f;       // nothing draws after this (Resonance time), or after the impact's burst if later
// The hit, on Resonance's clock (the game's ImpactDelay after its teleport), and the kit's end (the burst done).
float ImpactTime(Timing const& timing);
float EndTime(Timing const& timing);
// The kit's end on the game's clock (seconds since the cast).
float EndGameSeconds(Timing const& timing);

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
    // What the charge hits (its centre, tracking space): the impact's burst is there. Without it, 1.6 m past B at chest height.
    XrVector3f target{};
    bool haveTarget = false;
};

struct Colour {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

// Mass Effect's biotic palette, drawn the modern way (the owner, 2026-11-23: "a blend ... true to the design language"): the
// colours are linear light with no upper limit (the renderer blooms what is over 1 and burns the hottest to white).
struct Settings {
    int shards = 320;          // needle streaks streaming off the body (Resonance drew 1200 in third person)
    int trails = 90;           // the comet's ribbons: the paths of as many more particles, drawn as tapered trails
    int smokeWisps = 45;       // dark-energy smoke peeled off with the stream, dragged part of the way and eaten by noise
    int coronaWisps = 84;      // the biotic corona flickering up off the arms while they are lit
    int hazeSprites = 28;      // heat shimmer: distortion only (the arms, the stream, the landing)
    int reformShards = 220;    // converging onto the body at the arrival
    int reformTrails = 36;
    int sparks = 110;          // motes: the charge's crackle on the arms
    float shardSize = 0.012f;  // metres, a needle's width
    float trailWidth = 0.022f; // at the head; the tail tapers to nothing
    float sparkSize = 0.018f;
    float wispSize = 0.07f;
    // The arrowhead: Resonance's dash recipe drew it at --radius 0.6 --length 1.9 (--flatten 0.42 --flare 1.0) for a camera
    // 4 m behind; seen from inside the dash it is drawn smaller, and starts with its whole stack ahead of the eyes.
    float shellRadius = 0.35f;
    float shellLength = 1.0f;
    float shellAheadM = 0.6f;  // the stack's back edge starts this far ahead of the eyes (never around the head)
    float shellHeightM = 1.1f; // above the floor in flight
    // Linear light, by heat (Heat(): 1 the hottest, 0 the coldest). ME's biotics: a blue-white core in electric blue, violet
    // edges (sRGB about 97, 89, 255), and the dark-energy smoke around them.
    Colour hot{2.2f, 2.5f, 3.4f, 1.0f};
    Colour bright{0.30f, 0.55f, 2.6f, 1.0f};
    Colour biotic{0.32f, 0.14f, 1.6f, 1.0f};
    Colour deep{0.10f, 0.02f, 0.35f, 1.0f};
    Colour smoke{0.012f, 0.008f, 0.035f, 1.0f};
    // The lights the effect throws on the room (Frame::lights), as multiples of `bright`.
    float handLight = 1.2f;
    float streamLight = 2.4f;
    float impactLight = 4.0f;
    // The impact's burst at the target (a partial explosion, opening away from the player): its flying debris, its smoke and
    // how far its shock front runs.
    int burstDebris = 170;
    int burstSmoke = 8;
    float burstRadiusM = 2.6f;
    // The body's projection (Resonance's hologram and echoes; research/86 section 9.9): a body of light in a charge pose lunges
    // from just ahead of the player to the target, shedding from its back as it goes, and leaves ghost bodies along the path that
    // fade. Points over the body's capsules, brightest at its outline, at the player's height.
    bool projection = true;
    bool arrowhead = false;    // the arrowhead's shells in flight (from behind they read as rings): off while the projection runs
    int projectionPoints = 2600;
    int echoes = 5;
    int echoPoints = 900;
    float projectionPointSize = 0.036f;
};

// The palette at a heat in [0, 1] (alpha 1).
Colour Heat(Settings const& settings, float heat);

// A kit's own colours, by heat (as Settings' hot .. smoke). A frame's sprites and ribbons each name theirs (`palette`): 0 the
// draw's Settings, 1.. the frame's `palettes[i]` (the bolt's kinds: core/vr/VfxBolt), so the dash, the biotic hand and a bolt of
// another colour are drawn together in one pass.
struct Palette {
    Colour hot, bright, biotic, deep, smoke;
};
// 0 the draw's, 1..3 the bolt's kinds, 4 the omni-tool's orange (the Tech tile's hand, research/88 section 15, and ME3's
// omni-blade), 5..7 the biotic arm's zones (research/106 section 10: each ability's region of the arm a little its own colour).
// The host's shader holds kPalettes - 1 of them (plugin/VfxDraw `palAlt`); a sprite's palette is packed in 3 bits, so 8 at most.
inline constexpr int kPalettes = 8;
inline constexpr int kTechPalette = 4;
inline constexpr std::uint8_t kOmniBladePalette = kTechPalette;  // one orange: the blade and the tech hand share the slot
inline constexpr int kArmZonePalette = 5;  // 5, 6, 7
Palette PaletteOf(Settings const& settings);
// The omni-tool's colours by heat (white-hot, amber, orange, ember, smoke), for the tech hand.
Palette TechPalette();
// The omni-tool's orange for ME3's omni-blade: TechPalette.
Palette OmniBladePalette();

// Spark: a mote. Shard / Reform: a needle streak along its motion. Wisp: a soft flame of noise eaten away as it ages (`life`),
// coloured by its own density and heat. Haze: no light, only a shimmer of what is behind it (`distort`). Point: a soft dot of its
// own colour (the projection's body).
enum class SpriteKind : std::uint8_t { Spark, Shard, Reform, Wisp, Haze, Point };

// A camera-facing sprite. `velocity` (m/s) orients and stretches streaks; `stretch` is the length over the width.
struct Sprite {
    XrVector3f pos{};
    XrVector3f velocity{};
    float size = 0.0f;
    float stretch = 1.0f;
    Colour colour;              // rgb the light (linear, may exceed 1), a the opacity
    SpriteKind kind = SpriteKind::Spark;
    float life = 0.0f;          // 0 born .. 1 gone (wisps erode with it)
    float seed = 0.0f;          // 0..1, the sprite's own noise
    float heat = 1.0f;          // wisps: the heat of their densest part
    float distort = 0.0f;       // how much it bends what is behind it, 0..1
    std::uint8_t palette = 0;   // 0 the draw's Settings, else Frame::palettes[palette]
    // 1: meant to be seen close (the hand and the arm, 0.3-0.6 m from the eyes): only the eyes' nearest few centimetres fade it,
    // not the stream's or the arms' own near fades (research/88 section 16: the arm's energy faded to 40% and its veins to none).
    std::uint8_t nearOk = 0;
    // 1: light only: a wisp's dark smoke hides nothing behind it (the judge, round 9: the arm's wisps darkened the snow past its edge).
    std::uint8_t glowOnly = 0;
    // Points: 1 a light on the surface under it, not a glow in the air: it lights the game's own colour there (its plates and seams
    // catching it), a little of its own colour kept for what is near black (the owner, 2026-12-02: the arm's energy "act as a type of
    // light source and partially illuminate the armor underneath").
    std::uint8_t lights = 0;
    // The share of its light that blooms: 1 all (the default), 0 none (drawn after the bloom), between both drawn twice, its opacity
    // split (research/106, round 5: the bloom adds about four and a half times an effect's light spread round it, right for a streak in
    // the air, but the arm's dense weave at full bloom painted ME2's dark forearm one flat violet, and at none lost the soft diffusion
    // round ME1's strands the owner likes).
    float bloom = 1.0f;
};

// A ribbon: a particle's path sampled back in time (the kit is stateless: its places are functions of time), points[0] the head.
inline constexpr int kTrailPoints = 8;
struct Trail {
    std::array<XrVector3f, kTrailPoints> points{};
    std::array<float, kTrailPoints> shade{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};  // each point's share of the opacity
    float width = 0.0f;         // at the head; tapers to the tail
    float heat = 1.0f;          // at the head; cools to the tail
    float opacity = 0.0f;
    std::uint8_t palette = 0;   // as Sprite's
    std::uint8_t nearOk = 0;    // as Sprite's
    float bloom = 1.0f;         // as Sprite's
    std::uint8_t even = 0;     // 1: a channel on the arm (research/106 section 10): as wide and as hot head to tail, no taper
    std::uint8_t soft = 0;      // 1: only a soft glow across it, no core line (the light a vein gives off, the owner 2026-12-01)
    // With `soft`, 1: the glow billows, a cloud of noise drifting along `along` toward its larger end, its edge wandering (the owner,
    // 2026-12-01: the light "far too uniform and makes it look very flat"); `seed` keeps each vein's cloud its own.
    std::uint8_t billow = 0;
    std::uint16_t seed = 0;     // 0..1023
    std::array<float, kTrailPoints> along{};  // metres along its line at each point, 0..60 (the billow's noise is fixed to it)
    // 1: coloured by `zone` at each point (the arm's zone coordinate, 0..3: cobalt, the draw's violet, magenta, indigo, palettes 5, 0,
    // 6, 7), blended between points and between zones, in place of `palette`.
    std::uint8_t zoned = 0;
    std::array<float, kTrailPoints> zone{};
};

// A power's badge on the arm (research/106 section 10, stage 4; the owner, 2026-12-01: "the biotic power refill level on the arm like
// the concept art", "further into the forearm and hand", "just has the icon and the fill", "the location on the body is significant,
// since it acts like zones"; 2026-12-02: "on top of the armor and ... angle aware, so they will not just be a flat circle", "the lack
// of cohesion between the icons and the biotic veins"): in its group on the forearm's top or the back of the hand, lying on the
// armour (a decal bent round the arm, seen at the angle the eye sees the armour), on the vein that feeds it, just the power's icon
// and the arc of its refill beside it (the badges concept), lit as the veins are, a flash when the refill reaches it. The renderer
// draws it from its icon atlas (plugin/VfxDraw's emblem pass).
inline constexpr int kMaxEmblems = 9;
struct Emblem {
    XrVector3f pos{};           // the point of the armour under the badge's centre (a millimetre off it)
    XrVector3f normal{};        // the armour's outward normal there (unit)
    XrVector3f right{};         // the badge's +x on the armour: along the arm (unit; toward the hand, or back where that reads upside down)
    float size = 0.046f;        // metres wide (its height two thirds of that)
    float curve = 0.0f;         // the armour's bend across the badge (1/m; it lies on the arm's round)
    // Metres it hovers over the armour, parallel to it (the owner, 2026-12-02: "slightly 3d and hover a few cm above the surface"): the
    // renderer draws its light on the armour at `pos`, its arc this far out, its icon a little further.
    float hover = 0.0f;
    float fill = 1.0f;          // 0 just cast .. 1 ready
    float since = 1e3f;         // seconds since it was ready again (the flash)
    float seconds = 0.0f;       // the seconds still to run (the game's own count; 0 ready)
    float alpha = 1.0f;         // how much of it shows: facing the eye, the shell's end
    float zone = 0.0f;          // the arm's zone coordinate there (its colour: ZoneAt)
    std::uint8_t palette = 0;   // 0: its colour by `zone`; else this palette's bright (kTechPalette: the Tech tile's orange)
    std::int32_t icon = 0;      // the power's icon: vr::power_wheel's ids (plugin/PowerIcons' Icon, or GameIcon(the game's frame, ours))
    std::uint8_t gesture = 0;   // the motion that casts it (ArmShellHeader::gesture); its mark is drawn as ribbons beside it
};

// A light the effect throws on the room (the renderer adds it to what the eye sees, from the scene's depth).
struct Light {
    XrVector3f pos{};
    Colour colour;              // rgb intensity (linear)
    float radius = 1.0f;        // metres: nothing beyond
};

// A ring that ripples the picture: a pressure wave in a plane (the floor at A and B; across the path at the departure).
struct Wave {
    XrVector3f centre{};
    XrVector3f normal{0.0f, 1.0f, 0.0f};
    float radius = 0.0f;
    float width = 0.2f;         // metres across the band
    float distort = 0.0f;       // 0..1
    float glow = 0.0f;          // the band's own light, 0..1 of `bright`
};
inline constexpr int kMaxLights = 4;
inline constexpr int kMaxWaves = 4;

// The arrowhead: the shell mesh (ShellMesh) placed with its tip at `tip`, its local +X along `forward`, local +Y along `up`.
struct Shell {
    bool visible = false;
    XrVector3f tip{};
    XrVector3f forward{0.0f, 0.0f, -1.0f};
    XrVector3f up{0.0f, 1.0f, 0.0f};
    float opacity = 0.0f;
    float warp = 0.0f;  // how strongly it bends what is behind it, 0..1
};

// The player's move through the dash (research/86 section 9.11; the owner, 2026-11-23: a dash, one behaviour, no choice). The
// game moves the pawn in one frame at its TeleportDelay; in VR the view sweeps there instead over the last `sweepS` before it
// (eased in and out, straight, never turned), through a biotic tunnel that narrows onto the way ahead and opens after the
// teleport, the world streaking toward it while it moves. Before the teleport the game's camera is still at A, so everything
// the sweep passes is in front of it (culled as it would be): the sweep runs then, not after.
namespace move {
struct Timing {
    float sweepS = 0.18f;   // the view from A to B, ending at the teleport
    float leadS = 0.10f;    // the tunnel closing before the sweep
    float openS = 0.30f;    // ... and opening after the teleport
    float settleS = 0.12f;  // what the game's own camera lands off the swept place, eased out
};
// The sweep's progress on the dash's clock: 0 before, 1 from the teleport on.
float Sweep(float clock, float teleportDelay, Timing const& timing = {});
// Its speed against its peak (0..1): what streaks the world.
float Speed(float clock, float teleportDelay, Timing const& timing = {});
// The tunnel's strength (0..1).
float Tunnel(float clock, float teleportDelay, Timing const& timing = {});

// The host's hold of the view, a frame at a time, in the game's world units: the view's base kept at anchor + sweep * move,
// the anchor the game's camera where the sweep began, so the pawn's own small moves meanwhile change nothing and the game's
// teleport landing a frame early or late moves nothing either. After the sweep the view stays at the swept place until the game's
// camera has jumped there (or `waitS`), then what it landed off is eased out over `settleS`.
struct Hold {
    std::uint32_t serial = 0;
    bool anchored = false;
    XrVector3f anchor{};
    bool swept = false;
    float sweptAtClock = 0.0f;  // the dash's clock as the sweep ended (the wait for the teleport counts it: a pause waits nothing)
    bool settling = false;
    double settleFromS = 0.0;
    float settleSpanS = 0.0f;
    XrVector3f offset{};  // the last answer: the frame's second pass reuses it
};
struct HoldInput {
    std::uint32_t serial = 0;
    bool active = false;
    float sweep = 0.0f;       // Sweep() now
    float clock = 0.0f;       // the dash's clock now (the caster's game time: stops while the game is paused)
    XrVector3f move{};        // B - A, world units
    XrVector3f camera{};      // the game's camera this frame, world units
    double nowS = 0.0;        // a steady clock (seconds)
    float settleS = 0.12f;
    float waitS = 0.25f;      // the longest the swept place waits for the game's teleport (on the dash's clock) ...
    float returnS = 0.35f;    // ... after which the view goes back to the game's camera this slowly (the charge didn't move it)
    float maxMove = 4000.0f;  // past this (40 m at 100 units a metre) no sweep
};
// The offset to add to the game's camera this frame (world units); zero when nothing is held.
XrVector3f Step(Hold& hold, HoldInput const& in);
} // namespace move

struct Frame {
    float resonanceT = 0.0f;
    std::vector<Sprite> sprites;
    std::vector<Trail> trails;
    Shell shell;
    XrVector3f impactAt{};      // where the burst is (also when it isn't drawn yet): 0.6 m short of the target, toward the player
    std::array<Light, kMaxLights> lights{};
    int lightCount = 0;
    std::array<Wave, kMaxWaves> waves{};
    int waveCount = 0;
    float tunnel = 0.0f;        // the move's tunnel (move::Tunnel), 0..1
    float streak = 0.0f;        // the world streaking toward `travel` (move::Speed), 0..1
    XrVector3f travel{0.0f, 0.0f, -1.0f};  // the way the dash goes (A to B along the floor, unit)
    bool done = false;  // past EndTime: nothing more to draw
    std::array<Palette, kPalettes> palettes{};  // [1..]: the colours a kit set for its own sprites and ribbons ([0] unused)
    std::uint32_t palettesSet = 0;              // bit i: palettes[i] is set (else the draw's Settings)
    std::array<Emblem, kMaxEmblems> emblems{};  // the biotic arm's emblems (AppendArmSkin), drawn by the renderer's emblem pass
    int emblemCount = 0;

    // Resets every field to its default value while preserving vector capacities (prevents stale fields across frames).
    void Reset() {
        std::vector<Sprite> keptSprites = std::move(sprites);
        std::vector<Trail> keptTrails = std::move(trails);
        keptSprites.clear();
        keptTrails.clear();
        *this = Frame{};
        sprites = std::move(keptSprites);
        trails = std::move(keptTrails);
    }
};

void Evaluate(Input const& in, Settings const& settings, Frame& out);

// What the mod sends the host each game tick while a dash runs (HostServices v45 setVfx; research/86 section 9.7): tracking
// space, size-checked (the host draws only a matching one), plain data. The host runs the clock on between ticks and draws
// it into each eye while fresh.
struct DashEvent {
    std::uint32_t size = sizeof(DashEvent);
    std::uint32_t serial = 0;        // + 1 per cast
    std::uint8_t active = 0;         // 0: nothing to draw (the dash ended or was cancelled)
    std::uint8_t bodyValid = 0;      // the arm bones below were read
    std::uint8_t haveTarget = 0;     // `target` below was read
    std::uint8_t running = 1;        // the clock advanced since the last tick (0: the game is paused; nothing runs on between ticks)
    float gameSeconds = 0.0f;        // since the cast, on the caster's own clock (the game runs the charge's timers on it)
    float startDelay = 0.5f;         // the game's TeleportStartDelay ...
    float teleportDelay = 0.8667f;   // ... TeleportDelay ...
    float impactDelay = 1.1f;        // ... and ImpactDelay
    XrVector3f a{};                  // the floor under the caster where the dash starts ...
    XrVector3f b{};                  // ... and where it lands
    XrVector3f target{};             // what it hits (its centre)
    XrVector3f head{}, leftShoulder{}, leftElbow{}, leftWrist{}, rightShoulder{}, rightElbow{}, rightWrist{};
    XrVector3f worldMove{};          // B - A in the game's world units (the view's sweep, move::Step); zero: no sweep
};
// The kit's input from an event `ahead` seconds after it was sent, with the eyes at `eyes` (the host's).
Input ToInput(DashEvent const& event, float ahead, XrVector3f eyes);

// ---- The biotic hand (research/88 section 7; the owner, 2026-11-23) ------------------------------------------------------
// With the Biotics tile equipped and the left trigger held, the left hand glows: an aura of biotic motes and wisps on the hand,
// a crackle along the forearm, the room lit blue, and a ring of light around the wrist that fills as the powers recharge (one
// ring where the game shares one cooldown, a segment per gesture where it doesn't). The glow is the timer: an ember while
// cooling, full when ready, a flare the moment one is ready again (biotics::StepLook decides; this draws it).
// What the mod sends each tick (HostServices v46 setVfxHand): size-checked, plain data, tracking space.
inline constexpr int kHandRingMax = 9;   // a segment per gesture at most (biotics::kGestures, the fist layer included)
// The hand's look: the biotic aura above, or ME3's omni-blade (the fist's melee with the weapon away for the non-biotic classes,
// the owner 2026-12-03): an orange hologram blade out of the omni-tool past the fist, `glow` how far it is out, `flare` the strike.
enum class HandLook : std::uint8_t { Biotic = 0, OmniBlade = 1 };
inline constexpr int kHandSides = 2;     // the host keeps one event per hand (`side`): the left's biotics, the right's melee
struct HandEvent {
    std::uint32_t size = sizeof(HandEvent);
    std::uint8_t visible = 0;        // anything to draw (primed, or a flare)
    std::uint8_t ring = 0;           // the ring's segments, 0..kHandRingMax
    std::uint8_t bones = 0;          // `wrist` and `elbow` are the drawn arm's (else from the controller)
    std::uint8_t tech = 0;           // the Tech tile's gestures: the omni-tool's orange (kTechPalette), not the biotics' blue
    std::uint8_t side = 0;           // 0 the left hand, 1 the right
    HandLook look = HandLook::Biotic;
    std::uint8_t reserved[2]{};
    float glow = 0.0f;               // 0..1 (StepLook)
    float flare = 0.0f;              // 0..1
    // 0..1 the whole forearm and hand wrapped in the energy (the arm's cooldown overlay looked at, or the focus; the owner's
    // concept of 2026-12-01, research/88 section 16): veins of light flowing to the hand, arcs crackling over it, its surface
    // lit in points as the Charge's body of light was. Grew 2026-12-01: host and mod deploy together.
    float arm = 0.0f;
    float fill[kHandRingMax]{};      // each segment's recharge, 1 ready
    std::uint8_t ready[kHandRingMax]{};
    XrVector3f wrist{};              // the left wrist
    XrVector3f elbow{};              // the left elbow
    XrVector3f palm{0.0f, 1.0f, 0.0f};    // out of the left palm (unit)
    XrVector3f fingers{0.0f, 0.0f, -1.0f};  // along the hand toward the fingers (unit)
};
// Appends the hand's sprites, light and ring to `out` (no clearing: the dash's frame may be in it) at the host's time `timeS`.
void EvaluateHand(HandEvent const& hand, float timeS, Settings const& settings, Frame& out);

// ---- The arm's shell, drawn (research/106 section 9) ---------------------------------------------------------------------
// The posed shell (core/vr/ArmShell on the drawn body, game/ArmFxProbe) the mod sends each tick (HostServices v52 setArmShell):
// each point and its outward normal in tracking space and its part (0 the forearm, 1 the wrist, 2 the fingers, 3 the upper arm's
// share). The check that the shell sits on the armour where the game draws no debug lines (ME1).
struct ShellPoint {
    XrVector3f pos{};
    XrVector3f normal{};
    std::uint8_t kind = 0;      // bits 0-2 the part; kShellLine: a plate line's vertex; kShellLineStart: a line's first vertex
    // How much the point faces the arm's back (the back of the hand and the forearm's top; -127 its palm side .. 127), from the
    // armour's rest pose, so a turned wrist doesn't move it: where the badges sit (the badges concept). Only with the header's
    // kShellDorsal (in what was padding: the dumps before 2026-12-02 hold whatever was there).
    std::int8_t dorsal = 0;
    float along = 0.0f;         // -1 the shoulder, 0 the elbow, 1 the wrist, past 1 the hand
    float lineDist = 1e3f;      // metres to the nearest plate line (surface points)
};
inline constexpr std::uint8_t kShellDorsal = 1u;  // ArmShellHeader::flags
// ArmShellHeader::flags: the Tech tile's powers on the arm (the owner, 2026-12-02: the tech powers show the omni-tool, with the same
// countdown badges): the game's own omni-tool on it (the mod asks for it), the same badges in its orange, none of the biotic energy.
inline constexpr std::uint8_t kShellTech = 2u;
// ArmShellHeader::flags: the right arm's shell (`mevr-rig shell --side right`), the host's second slot beside the left's: the squad's
// power wheel's omni-tool watch (kSkinWatch, AppendWatch). A host older than 2026-12-03 takes it for the left arm's.
inline constexpr std::uint8_t kShellRight = 4u;
inline constexpr std::uint8_t kShellPart = 7u;
inline constexpr std::uint8_t kShellStream = 32u;  // with kShellLine: a channel's vertex (the shell's streams), not a plate line's
inline constexpr std::uint8_t kShellLine = 64u;
inline constexpr std::uint8_t kShellLineStart = 128u;

// What the host draws of the shell (research/106 section 10), sent with the points (v52 setArmShell): the fit check's dots, or the
// biotic skin's layers.
inline constexpr std::uint8_t kSkinChannels = 1u;  // stage 1: energy along the plate lines
inline constexpr std::uint8_t kSkinRim = 2u;       // stage 2: the edge glow
inline constexpr std::uint8_t kSkinLight = 4u;     // stage 3: light on the plates, the wrist band
inline constexpr std::uint8_t kSkinBands = 8u;     // stage 4: the powers' refill meters
// v2's energy (the owner, 2026-12-02, photos of his own arm: "The energy going around my arm in the same pattern"): strands of light
// spiralling round the arm from the elbow to the hand, crossing, in place of stage 1's veins (kSkinChannels, kept).
inline constexpr std::uint8_t kSkinSwirl = 16u;
// The omni-tool watch on the right wrist (the owner, 2026-12-03: the squad's power wheel's light "coming from an omni wrist watch";
// an overlay drawn over the arm "won't ever look cohesive ... borrow from" the biotic arm): the omni-tool's orange laid on Shepard's
// own armour round the forearm's end as the left arm's skin lights its plates (AppendWatch). With kShellRight.
inline constexpr std::uint8_t kSkinWatch = 32u;
// Stage 4 (the owner, 2026-12-01: "the refill meter for each power"): the arm in a band per power on the hand (the gesture powers,
// in the gestures' order; one where the game shares one cooldown), the hand's end first, each band's energy filled from its
// shoulder end toward the hand as far as that power has recharged.
inline constexpr int kArmMeters = 9;
struct ArmShellHeader {
    std::uint32_t size = sizeof(ArmShellHeader);
    std::uint8_t mode = 0;      // 0 a dot per point (the fit check), 1 the biotic skin
    std::uint8_t layers = 0;    // the skin's layers (kSkin...)
    std::uint8_t meters = 0;    // the bands (kSkinBands), 0..kArmMeters; 0: no meters (all full)
    std::uint8_t flags = 0;     // kShellDorsal: the points carry `dorsal`; kShellTech (before 2026-12-02 this byte was padding, always 0)
    float strength = 1.0f;      // 0..1 how charged the arm is
    float fill[kArmMeters]{};   // each band's recharge: 0 just cast .. 1 ready
    float since[kArmMeters]{};  // seconds since it was ready again (its band's surge), large when long ago
    std::int32_t icon[kArmMeters]{};  // each band's power's icon (its emblem; vr::power_wheel's ids), 0 none
    float seconds[kArmMeters]{};      // each band's power's seconds still to run (the emblem's count)
    // How open the player's left hand is, 0 a fist .. 1 open: the left controller's grip and trigger let go, the thumb lifted where
    // the controller can tell. Open with the palm toward the eye, the badges go to the palm's side (the owner, 2026-12-02: "When the
    // hand is fully open and facing me ... show the icons in the same space but now projected on the open hand and wrist").
    float open = 0.0f;
    // HostServices v59 (the owner, 2026-12-20: one gesture per power, and "a non intrusive visual to map the gesture to the power
    // icon on the arm"): each band's gesture, vr::biotics Index(gesture) + 1 (1 lift .. 9 fistslam), 0 none. Its badge gets a faint
    // mark beside it pointing the way the hand moves (ArmGestureMark).
    std::uint8_t gesture[kArmMeters]{};
};
// The header as it was before the meters (12 bytes): the dumps of 2026-12-01 hold it; readers take it with no meters.
inline constexpr std::uint32_t kArmShellHeaderV1 = 12;
// The header before the gestures (v52 to v58): what a host older than v59 accepts, and what the mod sends one.
inline constexpr std::uint32_t kArmShellHeaderV2 = static_cast<std::uint32_t>(offsetof(ArmShellHeader, gesture));
// A header as sent (this one's size or kArmShellHeaderV2's) into `out` at today's size, the missing fields at their defaults.
// False for any other size.
inline bool ReadArmShellHeader(ArmShellHeader const& in, ArmShellHeader& out) {
    if (in.size != sizeof(ArmShellHeader) && in.size != kArmShellHeaderV2) return false;
    out = ArmShellHeader{};
    std::memcpy(&out, &in, in.size);
    out.size = sizeof(ArmShellHeader);
    return true;
}

// The mark beside a badge saying which motion casts its power (gesture 1..9 as ArmShellHeader::gesture): a head tracing the way the
// hand moves (up a lift, down a slam, away along the forearm a push, back toward the player a pull), a ring for the open hand and a
// filled dot for a fist; the shield's (no way: the hand held at the chest) a ring swelling in place. Unit-tested.
enum class MarkHead : std::uint8_t { None, Open, Fist };
enum class MarkWay : std::uint8_t { None, Up, Down, Away, Toward };
struct GestureMark {
    MarkHead head = MarkHead::None;
    MarkWay way = MarkWay::None;
};
GestureMark ArmGestureMark(std::uint8_t gesture);
// The trace's loop at the host's time `timeS`: 0..1 along the way while it travels (kMarkTravelS of every kMarkPeriodS), below 0
// while it rests. Every badge's together, so they are compared at a glance.
inline constexpr float kMarkPeriodS = 2.2f;
inline constexpr float kMarkTravelS = 1.1f;
float MarkTravel(float timeS);

// The badges' last choice of places (AppendArmSkin, stage 4), for the host's log: `serial` grows with each fresh choice.
struct BadgeNote {
    std::uint32_t serial = 0;
    char text[768]{};
};
BadgeNote const& LastBadgeNote();

// Appends a dot per point whose normal faces `eye` (the side of the arm the eye sees: ME1 gives the effects no depth to hide the
// far side), coloured by its part, to `out`. Returns the dots appended.
std::size_t AppendShell(ShellPoint const* points, std::size_t count, XrVector3f eye, Frame& out);
// Appends the biotic skin's layers on the posed shell (points: the surface's, then the plate lines' vertices) at the host's time
// `timeS`. Returns the sprites and ribbons appended.
std::size_t AppendArmSkin(ArmShellHeader const& header, ShellPoint const* points, std::size_t count, XrVector3f eye, float timeS,
                          Settings const& settings, Frame& out);

// ---- The omni-tool watch (kSkinWatch; 2026-12-03) ---------------------------------------------------------------------------
// The squad's power wheel at the right hand takes its light from a watch on the right wrist, the left wheel's omni-tool display's
// mirror. It is the right arm's shell lit, not a picture: a band of the omni-tool's orange round the forearm's end (kWatchFrom ..
// kWatchTo along the arm, short of the wrist joint), lighting the armour under it in cells with a bright ring at each edge, a lit
// face on the back of the wrist and a hot emitter over it, where the wheel's light leaves from.
inline constexpr float kWatchFrom = 0.80f;
inline constexpr float kWatchTo = 0.96f;
inline constexpr float kWatchFace = 0.88f;
struct WatchLook {
    float open = 1.0f;       // 0..1 how far it has powered up (the wheel's opening): the band fills round from the face
    float sincePick = 1e3f;  // seconds since a tile was lit: the face flashes
};
struct WatchPlace {
    bool valid = false;
    XrVector3f face{};       // the armour at the face's centre, on the back of the wrist
    XrVector3f emitter{};    // over it: where the wheel's light leaves from
    XrVector3f back{};       // out of the face (unit)
    XrVector3f axis{};       // along the forearm toward the hand (unit)
};
// Where the watch sits on a posed right-arm shell: the band's points facing the arm's back (`dorsal`) and the forearm's axis.
// Invalid without enough of the forearm or without `dorsal`.
WatchPlace WatchPlaceOf(ShellPoint const* points, std::size_t count);
// Appends the watch's light on the shell at the host's time `timeS`. Returns the sprites appended; `place` (may be null) its place.
std::size_t AppendWatch(ShellPoint const* points, std::size_t count, XrVector3f eye, float timeS, WatchLook const& look, Frame& out,
                        WatchPlace* place = nullptr);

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
