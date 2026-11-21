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
    // Taken again, drunk, then let go: put down (the matinee runs on).
    f.hands[1].grip = 1.0;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::Grabbed && s.grabs == 2);
    f.prop = kMouth + Vec3{0.05, 0.0, -0.02};
    f.propUp = Tilted(40.0);
    CHECK(Run(s, f, settings, 1.0, sa::Change::Drunk).change == sa::Change::Drunk);
    f.hands[1].grip = 0.0;
    step = sa::Advance(s, f, settings);
    CHECK(step.change == sa::Change::PutDown && s.phase == sa::Phase::Finished);
    CHECK(sa::OwnsArms(s.phase) && !sa::HoldsMatinee(s.phase));
    // Finished: nothing more until the scene ends.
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
    CHECK(step.change == sa::Change::Cancelled && step.why == "B" && s.phase == sa::Phase::Cancelled);
    CHECK(!sa::OwnsArms(s.phase) && !sa::HoldsMatinee(s.phase));
    // B while held.
    sa::State t;
    sa::Facts g = Grab(t, settings);
    g.cancel = true;
    step = sa::Advance(t, g, settings);
    CHECK(step.change == sa::Change::Cancelled && step.hand == 1);
    // No grab within offerS: the authored animation plays.
    sa::State u;
    sa::Begin(u);
    sa::Facts h = Scene();
    step = Run(u, h, settings, settings.offerS + 1.0, sa::Change::Cancelled);
    CHECK(step.change == sa::Change::Cancelled && u.phase == sa::Phase::Cancelled && u.offerS >= settings.offerS);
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
    // A cancelled one ends quietly (nothing of ours to put back).
    sa::State s;
    sa::Begin(s);
    sa::ForceCancel(s, "test");
    sa::Facts f = Scene();
    f.scene = false;
    CHECK(sa::Advance(s, f, settings).change == sa::Change::None && s.phase == sa::Phase::Idle);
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
    return gFailures;
}
