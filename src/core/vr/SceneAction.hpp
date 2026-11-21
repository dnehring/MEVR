// SPDX-License-Identifier: MIT
#pragma once

#include "core/ik/Ik.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>

// Scene actions: the player performs Shepard's scripted hand action in a first-person scene (the owner, 2026-11-20 night, of
// ME3's Purgatory drink: "We see it physically in front of us. We pick it up ourselves through the model. There's no animation.
// We pull the drink up to our lips, all in VR"; "This will be a part of a core rule set ... an interaction system to allow this to
// scale"). research/75-scene-actions.md is the design and the guide to adding a kind or a game.
//
// The shared core: which scenes (a table generated from the hands census, research/74, by tools/scene-actions.py), and the
// phases of one action, judged from plain facts each tick (positions in metres, one world frame). The game modules
// (game/SceneAction, its per-game adapters) read the facts from the engine and do what each change asks: hold the matinee,
// carry the prop, move the matinee to its keys, put everything back. Engine-agnostic; tested offline (tests/SceneActionTests.cpp).
namespace mevr::vr::scene_action {

using Vec3 = ik::Vec3;

enum class Kind : std::uint8_t { Drink, Press, Take, Give, Salute, Handshake };
enum class Game : std::uint8_t { LE1, LE2, LE3 };

std::string_view Name(Kind kind);
// "drink" ... "handshake" (case-insensitive); false for anything else.
bool KindFrom(std::string_view text, Kind* out);

// One scene of the table (src/core/vr/SceneActionTable.inc, generated; times in the matinee's seconds).
struct Row {
    Game game = Game::LE3;
    std::string_view package;      // the level package (BioD_CitHub_WardsFlux)
    std::string_view matinee;      // the SeqAct_Interp's path in it (TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0)
    Kind kind = Kind::Drink;
    bool enabled = false;          // acts by default (else only `mevr action offer`)
    char confidence = 'h';         // the census's: 'h', 'm', 'l'
    std::string_view propGroup;    // the matinee's group showing the thing in the world (the glass on the bar); empty: none
    std::string_view handProps;    // the props the matinee equips into his hand, '|'-separated (for the logs and the records)
    float handStart = 0.0f;        // his first hand key (the action's animation): the matinee is held before it
    float equip = 0.0f;            // the prop comes into his hand
    float effect = 0.0f;           // the action's effect (the liquid gone): the matinee is moved here when the gesture completes
    float putDown = 0.0f;          // the prop leaves his hand
    float end = 0.0f;              // the matinee's length
};

// The generated rows (all games).
std::span<Row const> Rows();
// The row whose `package` and `matinee` the object path ends with ("<package>.<matinee>", case-insensitive; a class prefix
// before the path, "SeqAct_Interp BioD_X.TheWorld...", is fine), for that game; null if none.
Row const* Find(Game game, std::string_view objectPath);
// Whether the times make sense for the kind (handStart < equip <= effect <= putDown <= end, all finite and >= 0).
bool Usable(Row const& row);

struct Settings {
    bool on = true;               // [SceneActions] on
    double grabM = 0.10;          // a grip squeezed with the hand this near the prop takes it
    double rangeLeaveM = 0.13;    // ... the hand counts as in range until this far (a tick on entering)
    double mouthM = 0.12;         // the held prop this near the mouth (the eyes' midpoint 8 cm down) ...
    double tiltDeg = 15.0;        // ... tilted at least this much toward the face ...
    double holdS = 0.4;           // ... for this long completes the drink
    double offerS = 20.0;         // no grab this long after the offer: the scene ends at once, without the drink (0: never)
    double drunkS = 15.0;         // the glass held this long after the drink: put down for the player (0: never)
    double reachM = 0.50;         // a prop standing farther from the chest (flat) is put on its surface this near at the offer (0: never)
    double sideM = 0.10;          // ... this far to the side of the hand that will take it (the right)
    double gripOn = 0.6;          // the grip squeezed past this ...
    double gripOff = 0.35;        // ... and let go under this
};

// The rule of the system (the owner, 2026-11-20 night: "it will be strange to ever have Shepard's animation ever take place. This is
// a rule"; a general rule of first person): Shepard's authored animation never plays on the body the player sees. There is no
// phase in which the matinee runs at its own rate: it is held until the player is done (or B, or the offer's timeout), then the
// scene ends at once (Ending: the matinee played through to its end in a tick or two, its outputs firing as at a normal end, the
// body the player's all through).
enum class Phase : std::uint8_t {
    Idle,       // no action
    Offer,      // the matinee held before his hand key, the prop within reach, waiting for a grab
    Held,       // the prop in the player's hand (the world prop carried)
    Done,       // the gesture completed (the drink): the prop still in the player's hand until put down
    Ending,     // put down, B or the offer's timeout: the scene ends at once (`State::drunk` says whether the drink was taken)
};
std::string_view Name(Phase phase);

struct HandFacts {
    bool valid = false;
    double grip = 0.0;   // 0..1
    Vec3 at;             // the grab point (the controller's grip, or the drawn hand), world, metres
};

struct Facts {
    bool scene = false;   // the action's matinee is playing in a held first-person scene
    bool withHim = false; // the view with his body (his pawn under it)
    bool dip = false;     // under a dip from black (nothing is judged)
    bool cancel = false;  // B pressed this tick (an edge)
    double dtS = 0.0;
    HandFacts hands[2];   // 0 left, 1 right
    bool propValid = false;
    Vec3 prop;            // the prop's place (where it stands, or where it is carried), world, metres
    bool mouthValid = false;
    Vec3 mouth;           // the drawn eyes' midpoint 8 cm down
    Vec3 faceForward;     // the head's forward (unit)
    Vec3 propUp;          // the carried prop's up axis (unit; the glass's)
};

enum class Change : std::uint8_t {
    None,
    Offered,     // Idle -> Offer (the module holds the matinee)
    InRange,     // a hand came within grabM of the prop (a tick)
    Grabbed,     // Offer -> Held (`hand`; the module carries the prop: a click)
    PutBack,     // Held -> Offer (let go away from the mouth, or the view left him: the prop back where it stood)
    Drunk,       // Held -> Done (the gesture completed: the module moves the matinee to its effect key: a pulse)
    PutDown,     // Done -> Ending (let go, or drunkS: the prop put down, the scene ends at once)
    Cancelled,   // Offer/Held -> Ending without the drink (`why`: B, the timeout, the console; the scene ends at once)
    Ended,       // the scene ended under the action (a load, a screen, the mode off): the module puts back what is still there
};
std::string_view Name(Change change);

struct State {
    Phase phase = Phase::Idle;
    int hand = -1;            // the hand holding the prop (Held, Done)
    bool drunk = false;       // the gesture completed (Ending: the end after the drink, else without it)
    bool gripDown[2] = {false, false};
    bool inRange[2] = {false, false};
    double offerS = 0.0;      // time offered without the prop in hand
    double mouthS = 0.0;      // time the held prop has been at the mouth, tilted
    double doneS = 0.0;       // time held after the drink
    // For the records: the last tick's distances (metres; NaN when not known).
    double handToPropM[2] = {0.0, 0.0};
    double propToMouthM = 0.0;
    double tiltDeg = 0.0;
    unsigned grabs = 0;
    unsigned putBacks = 0;
};

struct Step {
    Change change = Change::None;
    int hand = -1;
    std::string_view why;   // Cancelled / Ended / PutBack / PutDown: the reason, for the log
};

// Starts an action (Idle or a finished one -> Offer). Returns Offered.
Step Begin(State& state);
// One tick. While Idle, Finished or Cancelled nothing changes but Ended (the scene gone resets to Idle).
Step Advance(State& state, Facts const& facts, Settings const& settings);
// The console's and a test's shortcuts: take the prop with `hand` now (Offer -> Held), complete the gesture now (Held -> Done;
// from Offer it grabs first), cancel (Offer/Held -> Cancelled).
Step ForceGrab(State& state, int hand);
Step ForceComplete(State& state);
Step ForceCancel(State& state, std::string_view why);
// The prop is at the mouth and tilted toward the face (the gesture's judgement, without the time).
bool AtMouth(Vec3 prop, Vec3 mouth, Vec3 faceForward, Vec3 propUp, Settings const& settings, double* tiltDeg = nullptr);
// The phases in which the player's arms are the controllers' (the scene's animation is not his): every phase but Idle.
bool OwnsArms(Phase phase);
// The phases in which the matinee is held by the action (paused: Offer, Held, Done).
bool HoldsMatinee(Phase phase);
// The phase in which the module plays the matinee through to its end at once (Ending).
bool EndsAtOnce(Phase phase);
// Whether Shepard's authored animation is shown in a phase: never (the rule above; a test walks every phase).
bool ShowsAuthored(Phase phase);

// ---- Where the prop is offered and put down (the owner, 2026-11-20 night: "placed within reach in the bar") ----------------------
// `surfaceAt(point)`: the height of the surface under a point (the bar top; traced from a little above it down), or none.
using SurfaceAt = std::function<std::optional<double>(Vec3 point)>;

struct Placement {
    bool move = false;      // false: the prop stays where it stands
    Vec3 at;                // where it goes (its own height over the surface kept)
    std::string_view how;   // for the log
};

// The offer: a prop standing farther than `reachM` (flat) from the chest (the eyes' column) goes on the surface it stands on, at
// `reachM` from the chest, `sideM` toward `right` (the side of the hand that takes it), upright. Where that point is off the surface
// (short of the bar's edge), the nearest point on the surface along the way to where it stands (2 cm steps), 4 cm in from the edge;
// no surface anywhere (`homeSurface` unknown): it stays. `right`: the player's right, flat (unit).
Placement OfferPlace(Vec3 eyes, Vec3 right, Vec3 home, std::optional<double> homeSurface, Settings const& settings,
    SurfaceAt const& surfaceAt);
// The put-down: where the hand let go, on the surface under it when that is the prop's own surface (within 6 cm of its height)
// and no more than 0.35 m below the hand; else `fallback` (where it was offered).
Placement PutDownPlace(Vec3 hand, Vec3 home, std::optional<double> homeSurface, Vec3 fallback, SurfaceAt const& surfaceAt);

} // namespace mevr::vr::scene_action
