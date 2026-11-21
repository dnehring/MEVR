// SPDX-License-Identifier: MIT
// Scene actions (core/vr/SceneAction; research/75-scene-actions.md): the table's lookup and the phases of one drink, judged from
// plain facts. The scene, in metres, x forward, y left, z up: the player stands at the origin, eyes 1.70 m up, facing +x; the
// glass stands on the bar 0.55 m ahead at 1.05 m; the mouth is the eyes' midpoint 8 cm down.

#include "core/vr/SceneAction.hpp"

#include <cmath>
#include <cstdio>
#include <string_view>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SceneActionTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace sa = mevr::vr::scene_action;
using sa::Vec3;

constexpr double kTick = 1.0 / 90.0;
Vec3 const kGlass{0.55, 0.0, 1.05};
Vec3 const kMouth{0.08, 0.0, 1.62};
Vec3 const kForward{1.0, 0.0, 0.0};
Vec3 const kUpright{0.0, 0.0, 1.0};

Vec3 Tilted(double degreesTowardFace) {
    double const r = degreesTowardFace * 3.14159265358979323846 / 180.0;
    return {-std::sin(r), 0.0, std::cos(r)};  // the top tipped back toward the face (-forward)
}

sa::Facts Scene() {
    sa::Facts f;
    f.scene = true;
    f.withHim = true;
    f.dtS = kTick;
    f.hands[0].valid = f.hands[1].valid = true;
    f.hands[0].at = {0.25, 0.25, 1.0};
    f.hands[1].at = {0.25, -0.25, 1.0};
    f.propValid = true;
    f.prop = kGlass;
    f.mouthValid = true;
    f.mouth = kMouth;
    f.faceForward = kForward;
    f.propUp = kUpright;
    return f;
}

sa::Step Run(sa::State& s, sa::Facts const& f, sa::Settings const& settings, double seconds, sa::Change stopAt = sa::Change::None) {
    sa::Step last;
    for (double t = 0.0; t < seconds; t += f.dtS) {
        sa::Step const step = sa::Advance(s, f, settings);
        if (step.change != sa::Change::None) last = step;
        if (stopAt != sa::Change::None && step.change == stopAt) break;
    }
    return last;
}

// Offer, the right hand to the glass, a squeeze: held. Returns the facts with the hand at the glass and squeezed.
sa::Facts Grab(sa::State& s, sa::Settings const& settings) {
    sa::Begin(s);
    sa::Facts f = Scene();
    sa::Advance(s, f, settings);
    f.hands[1].at = kGlass + Vec3{0.0, -0.03, 0.02};
    sa::Advance(s, f, settings);
    f.hands[1].grip = 0.9;
    sa::Advance(s, f, settings);
    return f;
}

void TableLookup() {
    CHECK(!sa::Rows().empty());
    sa::Row const* const row =
        sa::Find(sa::Game::LE3, "SeqAct_Interp BioD_CitHub_WardsFlux.TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0");
    CHECK(row != nullptr);
    if (row != nullptr) {
        CHECK(row->kind == sa::Kind::Drink && row->enabled && sa::Usable(*row));
        CHECK(row->handStart < row->equip && row->effect <= row->putDown);
    }
    // Case, the bare path, another game, another matinee, a longer package name.
    CHECK(sa::Find(sa::Game::LE3, "biod_cithub_wardsflux.theworld.persistentlevel.main_sequence.drinking.seqact_interp_0") == row);
    CHECK(sa::Find(sa::Game::LE2, "BioD_CitHub_WardsFlux.TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0") == nullptr);
    CHECK(sa::Find(sa::Game::LE3, "BioD_CitHub_WardsFlux.TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_2") == nullptr);
    CHECK(sa::Find(sa::Game::LE3, "XBioD_CitHub_WardsFlux.TheWorld.PersistentLevel.Main_Sequence.Drinking.SeqAct_Interp_0") == nullptr);
    sa::Row const* const kasumi =
        sa::Find(sa::Game::LE2, "BioD_Nor_280Kasumi.TheWorld.PersistentLevel.Main_Sequence.Drinks.SeqAct_Interp_3");
    CHECK(kasumi != nullptr && kasumi->enabled && sa::Usable(*kasumi));
    // A conversation line is in the table but never acts by default.
    unsigned lines = 0, enabled = 0;
    for (sa::Row const& r : sa::Rows()) {
        if (r.enabled) {
            ++enabled;
            CHECK(sa::Usable(r));
        }
        if (r.matinee.find("Node_Data_Sequence") != std::string_view::npos) {
            ++lines;
            CHECK(!r.enabled);
        }
    }
    CHECK(enabled >= 2 && lines > 0);
    sa::Kind k;
    CHECK(sa::KindFrom("Drink", &k) && k == sa::Kind::Drink);
    CHECK(sa::KindFrom("handshake", &k) && k == sa::Kind::Handshake);
    CHECK(!sa::KindFrom("dance", &k));
}

void GrabInRange() {
    sa::Settings const settings;
    sa::State s;
    CHECK(sa::Begin(s).change == sa::Change::Offered && s.phase == sa::Phase::Offer);
    sa::Facts f = Scene();
    CHECK(sa::Advance(s, f, settings).change == sa::Change::None);
    // The right hand comes within 10 cm: a tick (InRange), then the squeeze takes it.
    f.hands[1].at = kGlass + Vec3{-0.06, 0.0, 0.04};
    sa::Step step = sa::Advance(s, f, settings);
    CHECK(step.change == sa::Change::InRange && step.hand == 1);
    CHECK(sa::Advance(s, f, settings).change == sa::Change::None);  // once on entering
    f.hands[1].grip = 0.5;  // not yet past gripOn
    CHECK(sa::Advance(s, f, settings).change == sa::Change::None);
    f.hands[1].grip = 0.8;
    step = sa::Advance(s, f, settings);
    CHECK(step.change == sa::Change::Grabbed && step.hand == 1 && s.phase == sa::Phase::Held && s.hand == 1);
    CHECK(sa::OwnsArms(s.phase) && sa::HoldsMatinee(s.phase));
}

void GrabOutOfRange() {
    sa::Settings const settings;
    sa::State s;
    sa::Begin(s);
    sa::Facts f = Scene();
    f.hands[1].at = kGlass + Vec3{-0.12, 0.0, 0.0};  // 12 cm: out of reach of the grab
    sa::Advance(s, f, settings);
    f.hands[1].grip = 1.0;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::None && s.phase == sa::Phase::Offer);
    // Squeezed away, then moved in while squeezed: no grab (a squeeze is an edge).
    f.hands[1].at = kGlass;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::InRange && s.phase == sa::Phase::Offer);
    // Let go and squeeze again in range: taken.
    f.hands[1].grip = 0.0;
    sa::Advance(s, f, settings);
    f.hands[1].grip = 1.0;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::Grabbed);
    // Not with him (the view walked off his body): no grab at all.
    sa::State t;
    sa::Begin(t);
    sa::Facts g = Scene();
    g.withHim = false;
    g.hands[1].at = kGlass;
    sa::Advance(t, g, settings);
    g.hands[1].grip = 1.0;
    CHECK(sa::Advance(t, g, settings).change == sa::Change::None && t.phase == sa::Phase::Offer);
    // A squeeze held from before the offer is no grab.
    sa::State u;
    sa::Facts h = Scene();
    h.hands[1].at = kGlass;
    h.hands[1].grip = 1.0;
    sa::Advance(u, h, settings);  // (idle: the edges are still tracked)
    sa::Begin(u);
    CHECK(sa::Advance(u, h, settings).change != sa::Change::Grabbed);
}

void MouthHoldAndTilt() {
    sa::Settings const settings;
    // The judgement itself.
    double tilt = 0.0;
    CHECK(sa::AtMouth(kMouth + Vec3{0.06, 0.0, -0.03}, kMouth, kForward, Tilted(30.0), settings, &tilt) && std::abs(tilt - 30.0) < 0.01);
    CHECK(!sa::AtMouth(kMouth + Vec3{0.06, 0.0, -0.03}, kMouth, kForward, kUpright, settings));         // upright: not drinking
    CHECK(!sa::AtMouth(kMouth + Vec3{0.06, 0.0, -0.03}, kMouth, kForward, Tilted(-30.0), settings));    // tipped away from the face
    CHECK(!sa::AtMouth(kMouth + Vec3{0.14, 0.0, 0.0}, kMouth, kForward, Tilted(30.0), settings));       // 14 cm off
    CHECK(!sa::AtMouth(kMouth, kMouth, kForward, Vec3{std::nan(""), 0.0, 1.0}, settings));

    sa::State s;
    sa::Facts f = Grab(s, settings);
    CHECK(s.phase == sa::Phase::Held);
    // The glass carried to the mouth upright: never completes.
    f.prop = kMouth + Vec3{0.06, 0.0, -0.02};
    f.propUp = kUpright;
    CHECK(Run(s, f, settings, 2.0).change == sa::Change::None && s.phase == sa::Phase::Held);
    // Tilted toward the face: completes after holdS, not before.
    f.propUp = Tilted(35.0);
    Run(s, f, settings, settings.holdS - 0.1);
    CHECK(s.phase == sa::Phase::Held);
    sa::Step const step = Run(s, f, settings, 0.2, sa::Change::Drunk);
    CHECK(step.change == sa::Change::Drunk && s.phase == sa::Phase::Done);
    // A tilt broken before holdS starts the time again.
    sa::State t;
    sa::Facts g = Grab(t, settings);
    g.prop = kMouth + Vec3{0.05, 0.0, -0.02};
    g.propUp = Tilted(35.0);
    Run(t, g, settings, 0.3);
    g.propUp = kUpright;
    sa::Advance(t, g, settings);
    g.propUp = Tilted(35.0);
    Run(t, g, settings, 0.3);
    CHECK(t.phase == sa::Phase::Held);
    // Under a dip nothing is judged.
    g.dip = true;
    Run(t, g, settings, 1.0);
    CHECK(t.phase == sa::Phase::Held);
}

void PutBackAndPutDown() {
    sa::Settings const settings;
    sa::State s;
    sa::Facts f = Grab(s, settings);
    // Let go away from the mouth: back where it stood, the offer goes on.
    f.hands[1].grip = 0.1;
    sa::Step step = sa::Advance(s, f, settings);
    CHECK(step.change == sa::Change::PutBack && s.phase == sa::Phase::Offer && s.putBacks == 1);
    // Taken again, drunk, then let go: put down, the scene ends at once (never the authored animation).
    f.hands[1].grip = 1.0;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::Grabbed && s.grabs == 2);
    f.prop = kMouth + Vec3{0.05, 0.0, -0.02};
    f.propUp = Tilted(40.0);
    CHECK(Run(s, f, settings, 1.0, sa::Change::Drunk).change == sa::Change::Drunk);
    f.hands[1].grip = 0.0;
    step = sa::Advance(s, f, settings);
    CHECK(step.change == sa::Change::PutDown && s.phase == sa::Phase::Ending && s.drunk);
    CHECK(sa::OwnsArms(s.phase) && !sa::HoldsMatinee(s.phase) && sa::EndsAtOnce(s.phase) && !sa::ShowsAuthored(s.phase));
    // Ending: nothing more until the scene is gone (the module plays it through to its end at once).
    CHECK(Run(s, f, settings, 1.0).change == sa::Change::None);
    f.scene = false;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::Ended && s.phase == sa::Phase::Idle);
    // The view leaving him while held: put back.
    sa::State t;
    sa::Facts g = Grab(t, settings);
    g.withHim = false;
    step = sa::Advance(t, g, settings);
    CHECK(step.change == sa::Change::PutBack && t.phase == sa::Phase::Offer);
    // Held after the drink past drunkS: put down for the player.
    sa::State u;
    sa::Facts h = Grab(u, settings);
    sa::ForceComplete(u);
    CHECK(u.phase == sa::Phase::Done);
    CHECK(Run(u, h, settings, settings.drunkS + 0.5, sa::Change::PutDown).change == sa::Change::PutDown);
}

void CancelAndTimeout() {
    sa::Settings const settings;
    // B while offered.
    sa::State s;
    sa::Begin(s);
    sa::Facts f = Scene();
    sa::Advance(s, f, settings);
    f.cancel = true;
    sa::Step step = sa::Advance(s, f, settings);
    // B: the scene ends at once without the drink, the arms still the player's (never the authored animation).
    CHECK(step.change == sa::Change::Cancelled && step.why == "B" && s.phase == sa::Phase::Ending && !s.drunk);
    CHECK(sa::OwnsArms(s.phase) && !sa::HoldsMatinee(s.phase) && sa::EndsAtOnce(s.phase) && !sa::ShowsAuthored(s.phase));
    // B while held.
    sa::State t;
    sa::Facts g = Grab(t, settings);
    g.cancel = true;
    step = sa::Advance(t, g, settings);
    CHECK(step.change == sa::Change::Cancelled && step.hand == 1 && t.phase == sa::Phase::Ending && !t.drunk);
    // No grab within offerS: the scene ends at once, without the drink.
    sa::State u;
    sa::Begin(u);
    sa::Facts h = Scene();
    step = Run(u, h, settings, settings.offerS + 1.0, sa::Change::Cancelled);
    CHECK(step.change == sa::Change::Cancelled && u.phase == sa::Phase::Ending && !u.drunk && u.offerS >= settings.offerS);
    CHECK(sa::EndsAtOnce(u.phase) && sa::OwnsArms(u.phase));
    // B after the drink is the put-down: the end after the drink.
    sa::State y;
    sa::Facts m = Grab(y, settings);
    sa::ForceComplete(y);
    m.cancel = true;
    step = sa::Advance(y, m, settings);
    CHECK(step.change == sa::Change::PutDown && step.why == "B" && y.phase == sa::Phase::Ending && y.drunk);
    // The offer's time stops while the prop is held, and goes on after a put-back.
    sa::State v;
    sa::Facts k = Grab(v, settings);
    Run(v, k, settings, settings.offerS + 1.0);
    CHECK(v.phase == sa::Phase::Held);
    // offerS 0: never times out.
    sa::Settings never = settings;
    never.offerS = 0.0;
    sa::State w;
    sa::Begin(w);
    Run(w, Scene(), never, 60.0);
    CHECK(w.phase == sa::Phase::Offer);
    // The console's cancel works from Offer and Held only.
    sa::State x;
    CHECK(sa::ForceCancel(x, "test").change == sa::Change::None);
    sa::Begin(x);
    CHECK(sa::ForceCancel(x, "test").change == sa::Change::Cancelled);
}

void LoadMidAction() {
    sa::Settings const settings;
    for (int phase = 0; phase < 3; ++phase) {
        sa::State s;
        sa::Facts f = Grab(s, settings);
        if (phase == 0) {
            f.hands[1].grip = 0.0;
            sa::Advance(s, f, settings);  // back to Offer
        } else if (phase == 2) {
            sa::ForceComplete(s);
        }
        sa::Phase const before = s.phase;
        f.scene = false;  // a load: the matinee is gone
        sa::Step const step = sa::Advance(s, f, settings);
        CHECK(step.change == sa::Change::Ended && s.phase == sa::Phase::Idle && s.hand == -1);
        CHECK(before != sa::Phase::Idle);
    }
    // An ending one ends when the matinee is gone (the module puts back what is still there, the rate among it).
    sa::State s;
    sa::Begin(s);
    sa::ForceCancel(s, "test");
    sa::Facts f = Scene();
    f.scene = false;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::Ended && s.phase == sa::Phase::Idle);
}

// The rule (the owner, 2026-11-20 night): no phase shows Shepard's authored animation, and every phase of an action gives the
// arms to the player; every way out of an action (put down, B, the timeout, the console) is the end at once.
void NoAuthoredPhase() {
    for (sa::Phase const p : {sa::Phase::Idle, sa::Phase::Offer, sa::Phase::Held, sa::Phase::Done, sa::Phase::Ending}) {
        CHECK(!sa::ShowsAuthored(p));
        CHECK(sa::OwnsArms(p) == (p != sa::Phase::Idle));
        CHECK(sa::EndsAtOnce(p) == (p == sa::Phase::Ending));
        CHECK(!(sa::HoldsMatinee(p) && sa::EndsAtOnce(p)));
    }
    sa::Settings const settings;
    // Every exit, from every phase it can come from: Ending.
    sa::State a;
    sa::Begin(a);
    sa::ForceCancel(a, "console");
    CHECK(a.phase == sa::Phase::Ending);
    sa::State b;
    sa::Facts f = Grab(b, settings);
    sa::ForceComplete(b);
    f.hands[1].grip = 0.0;
    CHECK(sa::Advance(b, f, settings).change == sa::Change::PutDown && b.phase == sa::Phase::Ending);
    sa::State c;
    sa::Facts g = Grab(c, settings);
    sa::ForceComplete(c);
    CHECK(Run(c, g, settings, settings.drunkS + 0.5, sa::Change::PutDown).change == sa::Change::PutDown && c.phase == sa::Phase::Ending);
    // A new offer after an end starts clean.
    sa::Begin(c);
    CHECK(c.phase == sa::Phase::Offer && !c.drunk && c.hand == -1);
}

// The glass on the bar within reach (the owner, 2026-11-20 night). The frame: x forward, y left, z up; the eyes at 1.70 m; the bar
// top at 1.05 m from x = barFrom to 1.30 m (|y| < 2 m); the glass's origin at its base, on the bar 1.20 m ahead.
void Placements() {
    sa::Settings const settings;  // reachM 0.50, sideM 0.10
    Vec3 const eyes{0.0, 0.0, 1.70};
    Vec3 const right{0.0, -1.0, 0.0};
    Vec3 const home{1.20, 0.0, 1.05};
    auto const bar = [](double from) {
        return sa::SurfaceAt([from](Vec3 p) -> std::optional<double> {
            if (p.x >= from && p.x <= 1.30 && std::abs(p.y) < 2.0) return 1.05;
            return std::nullopt;
        });
    };
    // The bar reaches the player: at 0.50 m from the chest, a little to the right, on the bar top.
    sa::Placement p = sa::OfferPlace(eyes, right, home, 1.05, settings, bar(0.30));
    CHECK(p.move && std::abs(std::hypot(p.at.x, p.at.y) - 0.50) < 0.01 && p.at.y < -0.05 && p.at.y > -0.15);
    CHECK(std::abs(p.at.z - 1.05) < 1e-9);
    // The bar's edge 0.70 m away: the nearest point on it, 4 cm in from the edge.
    p = sa::OfferPlace(eyes, right, home, 1.05, settings, bar(0.70));
    CHECK(p.move && p.at.x >= 0.72 && p.at.x <= 0.80 && std::abs(p.at.z - 1.05) < 1e-9);
    // The glass a little above its surface (its origin 2 cm up): kept 2 cm up.
    p = sa::OfferPlace(eyes, right, home + Vec3{0.0, 0.0, 0.02}, 1.05, settings, bar(0.30));
    CHECK(p.move && std::abs(p.at.z - 1.07) < 1e-9);
    // Already within reach, no surface known, or no surface anywhere: it stays.
    CHECK(!sa::OfferPlace(eyes, right, {0.50, 0.0, 1.05}, 1.05, settings, bar(0.30)).move);
    CHECK(!sa::OfferPlace(eyes, right, home, std::nullopt, settings, bar(0.30)).move);
    CHECK(!sa::OfferPlace(eyes, right, home, 1.05, settings, sa::SurfaceAt{}).move);
    sa::Settings off = settings;
    off.reachM = 0.0;
    CHECK(!sa::OfferPlace(eyes, right, home, 1.05, off, bar(0.30)).move);
    // A surface at another height (a shelf under the reach): not the glass's, so the bar's edge.
    auto const shelf = [](Vec3 p) -> std::optional<double> {
        if (p.x < 0.70) return 0.80;
        if (p.x <= 1.30) return 1.05;
        return std::nullopt;
    };
    p = sa::OfferPlace(eyes, right, home, 1.05, settings, shelf);
    CHECK(p.move && p.at.x >= 0.72 && std::abs(p.at.z - 1.05) < 1e-9);
    // The put-down: on the bar under the hand; in the air off the bar, or high above it: where it was offered.
    Vec3 const offered{0.49, -0.10, 1.05};
    p = sa::PutDownPlace({0.60, 0.05, 1.15}, home, 1.05, offered, bar(0.30));
    CHECK(p.move && std::abs(p.at.x - 0.60) < 1e-9 && std::abs(p.at.z - 1.05) < 1e-9);
    p = sa::PutDownPlace({0.20, 0.05, 1.15}, home, 1.05, offered, bar(0.30));
    CHECK(p.move && std::abs(p.at.x - offered.x) < 1e-9);
    p = sa::PutDownPlace({0.60, 0.05, 1.50}, home, 1.05, offered, bar(0.30));
    CHECK(p.move && std::abs(p.at.x - offered.x) < 1e-9);
}

void ForcedSteps() {
    sa::State s;
    sa::Begin(s);
    CHECK(sa::ForceGrab(s, 0).change == sa::Change::Grabbed && s.hand == 0);
    CHECK(sa::ForceComplete(s).change == sa::Change::Drunk && s.phase == sa::Phase::Done);
    sa::State t;
    sa::Begin(t);
    CHECK(sa::ForceComplete(t).change == sa::Change::Drunk && t.hand == 1);  // from the offer: grabs with the right hand first
    CHECK(sa::ForceGrab(t, 1).change == sa::Change::None);
}

} // namespace

int RunSceneActionTests() {
    gFailures = 0;
    TableLookup();
    GrabInRange();
    GrabOutOfRange();
    MouthHoldAndTilt();
    PutBackAndPutDown();
    CancelAndTimeout();
    LoadMidAction();
    ForcedSteps();
    NoAuthoredPhase();
    Placements();
    return gFailures;
}
