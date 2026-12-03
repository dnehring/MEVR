// SPDX-License-Identifier: MIT
#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The arm's cooldown overlay (the owner's concept art, 2026-12-01; research/88 section 16): with a gesture tile equipped
// (Biotics or Tech), looking at the left forearm brings up a badge per gesture with a power (its icon, the seconds still to run
// and an arc filling as it recharges) on the arm itself, the open hand's motions along the forearm, the fist's on the hand, and
// wraps the arm in its discipline's energy (the host's effect kit: core/vr/VfxDash EvaluateHand's `arm`). The owner's choices
// the same day: the equipped tile's powers; on ME2 and ME3, whose powers share one cooldown, every badge counts down together;
// shown by looking at the arm (the left trigger's focus brings the energy, not the badges). This is the game-independent part:
// when the gaze is on the arm, where each badge sits, and the timer's text. game/PowerWheel fills the View; plugin/PowerWheel
// draws the badges (one canvas facing the eyes, each badge where its place on the arm is seen). Unit-tested in
// tests/ArmOverlayTests.cpp.
//
// Conventions: tracking space (metres, +Y up); the drawn left arm's elbow and wrist, the hand's fingers' direction (unit).
namespace mevr::vr::arm_overlay {

inline constexpr int kBadges = 9;          // vr::biotics::kGestures, in its order (lift, push, pull, shield, slam, the fist's four)
inline constexpr int kLabelBytes = 32;

// One gesture's power, as the mod sends it.
struct Badge {
    char label[kLabelBytes] = {};  // UTF-8, as shown
    std::int32_t icon = 0;         // plugin/PowerIcons' Icon
    std::uint8_t gesture = 0;      // vr::biotics::Index of its gesture
    std::uint8_t enabled = 1;      // 0: the game won't cast it now (drawn dim)
    std::uint8_t padding[2] = {};
    float cooldown = 0.0f;         // the part of its cooldown still to run, 0..1 (0: ready)
    float seconds = 0.0f;          // the seconds still to run (the game's own count)
};

// What the host draws (pw::View::arm, sent with the power wheel's View every tick; host and mod deploy together).
struct View {
    float alpha = 0.0f;            // 0 hidden .. 1 shown (StepLook's fade)
    std::uint8_t tech = 0;         // the Tech tile's: the omni-tool's orange, not the biotics' violet
    std::uint8_t count = 0;        // badges[0..count)
    std::uint8_t padding[2] = {};
    XrVector3f elbow{};            // the drawn left arm, tracking space
    XrVector3f wrist{};
    XrVector3f fingers{0.0f, 0.0f, -1.0f};  // along the hand toward the fingers (unit)
    Badge badges[kBadges] = {};
};

// ---- When it shows: the gaze on the arm --------------------------------------------------------------------------------
struct Settings {
    float showDeg = 22.0f;         // the gaze within this of the arm (elbow to the fingers) brings it up...
    float hideDeg = 32.0f;         // ...and it stays until the gaze is this far off
    // ...and only while the forearm lies across the line of sight, at least this far off it: a hand pointed at an enemy (the
    // power's aim) runs along it and brings nothing up (the fake headset's first run, 2026-12-01).
    float minAxisDeg = 30.0f;
    float maxDistM = 0.95f;        // the arm nearer the eyes than this
    float fadeInS = 0.15f;
    float fadeOutS = 0.30f;
    float fastMS = 1.3f;           // the hand moving faster than this (a cast, a reach) hides it
    float handM = 0.10f;           // the hand's length past the wrist that counts as the arm
};
struct LookInput {
    double time = 0.0;             // seconds, a steady clock
    bool allowed = false;          // a gesture tile equipped, on foot, the left hand tracked, no wheel or menu open
    XrVector3f eye{};
    XrVector3f gaze{0.0f, 0.0f, -1.0f};  // the head's forward (unit)
    XrVector3f elbow{};
    XrVector3f wrist{};
    XrVector3f fingers{0.0f, 0.0f, -1.0f};
    float handSpeedMS = 0.0f;
};
struct LookState {
    bool on = false;
    float alpha = 0.0f;
    double lastTime = -1.0;
};
// The angle (degrees) between the gaze and the nearest point of the arm (elbow to handM past the wrist, along the fingers) as
// seen from the eye; 180 when the arm is behind the eye.
float GazeDeg(LookInput const& in, Settings const& settings = {});
// The angle (degrees) between the forearm's direction (elbow to wrist) and the gaze: about 0 for an arm pointed along the line
// of sight (aiming), 90 for one held across it.
float AxisDeg(LookInput const& in);
// One tick: whether the overlay is wanted (with hysteresis) and its eased alpha.
float StepLook(LookState& state, LookInput const& in, Settings const& settings = {});

// ---- Where each badge sits ---------------------------------------------------------------------------------------------
// Along the arm (0 the elbow, 1 the wrist; past 1 the hand, in forearm lengths) and to which side of it (-1 or +1).
struct Slot {
    bool used = false;
    float along = 0.0f;
    float side = 0.0f;
};
// The open hand's motions on the forearm (push, pull, lift, slam, shield: between 0.22 and 0.86), the fist's on the hand (punch,
// yank, lift, slam: past the wrist), alternating sides so neighbours never touch; indexed by vr::biotics::Index.
std::array<Slot, kBadges> Slots(std::array<bool, kBadges> const& present);
// The slot's point in the room: on the arm's axis at `along`, `sideM` across it (square to the arm and to the eye's ray, so it
// reads beside the arm from the eye), `liftM` toward the eye (the badge floats above the arm's surface).
XrVector3f Anchor(View const& arm, Slot const& slot, XrVector3f eye, float sideM = 0.05f, float liftM = 0.04f);
// Where the eye's ray through `point` meets the plane of `plane` (+Z its normal), in the plane's x (right) and y (up), metres;
// none when the point is behind the eye or the ray runs along the plane.
struct Point2 {
    float x = 0.0f;
    float y = 0.0f;
};
std::optional<Point2> Project(XrVector3f point, XrVector3f eye, XrPosef const& plane);
// Badges the arm's turn brought together pushed apart up and down, never across (each stays over its place on the arm), in
// place; `w` and `h` a badge's size with its margin, in the centres' units (y up or down alike).
void Separate(std::vector<Point2>& centres, float w, float h, int passes = 6);
// The badge's timer: "3.8s" (one decimal under a minute), "75s", "READY" when it has nothing to run.
std::string SecondsText(float seconds, float cooldown);

// ---- Which arm: the new design or the first overlay ---------------------------------------------------------------------
// The owner, 2026-12-02, after the arm as part of the armour (research/106 v2) in the headset: "keep everything about the new
// design. It looks great", and "the biotic ability that it looks like is on my arm right now looks kind of cool, so I'd like to be
// able to test both": [PowerWheel] armEmblems (new: the emblems in a line on the armour, game/ArmFxProbe's shell; old: this file's
// floating badges, by the gaze) and armEnergy (new: the shell's strands round the arm; old: the effect kit's energy round the arm
// by the gaze; both). The new design shows while a gesture tile is equipped, the old by the gaze on the arm, neither with no tile.
enum class Emblems : std::uint8_t { New, Old, Off };
enum class Energy : std::uint8_t { New, Old, Both, Off };
struct Choice {
    bool shellEmblems = false;    // the shell's emblems (vr::vfx kSkinBands)
    bool shellEnergy = false;     // the shell's strands (vr::vfx kSkinSwirl)
    bool floatingBadges = false;  // this file's badges, by the gaze (View::count)
    bool gazeEnergy = false;      // the effect kit's energy round the arm, by the gaze (EvaluateHand's `arm`)
};
// `shellReady`: a shell for what Shepard wears (none on ME3 yet, or for an armour `mevr-rig shell-all` didn't reach): without one
// the first overlay stands in for whatever the settings ask of the new design.
Choice Choose(Emblems emblems, Energy energy, bool shellReady);
// "new", "old", "off" (and "both" for the energy); false for anything else (the setting keeps its default).
bool ParseEmblems(std::string_view text, Emblems& out);
bool ParseEnergy(std::string_view text, Energy& out);
char const* Name(Emblems emblems);
char const* Name(Energy energy);

}  // namespace mevr::vr::arm_overlay
