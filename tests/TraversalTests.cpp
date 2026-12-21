// SPDX-License-Identifier: MIT
// Offline tests for the traversal rules (core/vr/Traversal, research/le2-traversal.md): the double A, the commit's judgement, the
// record of a move, the level view, the comfort mask and the cue.

#include "core/vr/Traversal.hpp"
#include "game/OneCallWrites.hpp"

#include <excpt.h>

#include <array>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/TraversalTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

bool Near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

namespace tv = mevr::vr::traversal;

// The player standing next to an obstacle the game admits, on foot, focused, nothing selected.
tv::PressInput At(double t, bool down, bool eligible = true) {
    tv::PressInput in;
    in.nowS = t;
    in.down = down;
    in.eligible = eligible;
    return in;
}

// A press: down at `t` for `hold` seconds (ticks at 90 Hz). Returns the tap of the tick it went down.
tv::Tap Tap(tv::PressTracker& p, double& t, double hold, tv::PressInput base = At(0.0, false)) {
    tv::Tap first = tv::Tap::None;
    base.down = true;
    base.nowS = t;
    first = p.Step(base);
    for (double h = 1.0 / 90.0; h < hold; h += 1.0 / 90.0) {
        base.nowS = t + h;
        p.Step(base);
    }
    t += hold;
    base.down = false;
    base.nowS = t;
    p.Step(base);
    return first;
}

void Idle(tv::PressTracker& p, double& t, double seconds, tv::PressInput base = At(0.0, false)) {
    base.down = false;
    for (double h = 0.0; h < seconds; h += 1.0 / 90.0) {
        base.nowS = t + h;
        p.Step(base);
    }
    t += seconds;
}

void TestNames() {
    CHECK(std::string(tv::Label(tv::Kind::Vault)) == "Vault");
    CHECK(std::string(tv::Label(tv::Kind::ClimbUp)) == "Climb up");
    CHECK(std::string(tv::Label(tv::Kind::None)).empty());
    CHECK(tv::ParseView("Level") == tv::View::Level);
    CHECK(tv::ParseView("game") == tv::View::Game);
    CHECK(!tv::ParseView("sideways"));
    CHECK(tv::ParseMask(" blink ") == tv::Mask::Blink);
    CHECK(tv::ParseMask("vignette") == tv::Mask::Vignette);
    CHECK(tv::ParseMask("off") == tv::Mask::None);
    // The defaults: the game's camera, no mask; the cue and the step to the vault on (the owner's "C", 2026-11-19).
    tv::Settings const s;
    CHECK(s.cue && s.view == tv::View::Game && s.mask == tv::Mask::None);
    CHECK(s.stepTo && Near(s.stepReachM, 1.5f) && Near(s.stepFacingDeg, 75.0f));
    CHECK(Near(s.doubleTapS, 0.45f));
}

void TestDoubleTap() {
    // Two quick taps next to the obstacle: the second is the double tap.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);
        Idle(p, t, 0.15);
        CHECK(Tap(p, t, 0.08) == tv::Tap::Double);
        CHECK(p.Last().why == tv::PressWhy::Fresh && p.Last().serial == 2);
        // A third tap right after starts again (one move per double tap).
        Idle(p, t, 0.1);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);
    }
    // Too slow: two single presses.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);
        Idle(p, t, 0.5);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);
        // The double tap's timing is the setting's.
        tv::PressTracker q;
        double u = 0.0;
        Idle(q, u, 0.2);
        tv::PressInput base = At(0.0, false);
        base.nowS = u;
        base.down = true;
        CHECK(q.Step(base, 0.8) == tv::Tap::First);
        base.down = false;
        base.nowS = u + 0.1;
        q.Step(base, 0.8);
        base.down = true;
        base.nowS = u + 0.7;
        CHECK(q.Step(base, 0.8) == tv::Tap::Double);
    }
    // A held A never counts again: one press, however long.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2);
        CHECK(Tap(p, t, 2.0) == tv::Tap::First);
        CHECK(p.Last().serial == 1);
    }
    // A press begun in a menu (and let go after it closed) can't begin a double tap; nor a press without input focus.
    {
        tv::PressTracker p;
        double t = 0.0;
        tv::PressInput menu = At(0.0, false);
        menu.menuOpen = true;
        Idle(p, t, 0.2, menu);
        CHECK(Tap(p, t, 0.08, menu) == tv::Tap::Other);
        CHECK(p.Last().why == tv::PressWhy::FromMenu);
        Idle(p, t, 0.1);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);  // not a double tap: the first was the menu's
        tv::PressInput unfocused = At(0.0, false);
        unfocused.focused = false;
        tv::PressTracker q;
        double u = 0.0;
        Idle(q, u, 0.2, unfocused);
        CHECK(Tap(q, u, 0.08, unfocused) == tv::Tap::Other);
        Idle(q, u, 0.1);
        CHECK(Tap(q, u, 0.08) == tv::Tap::First);
    }
    // A coming back from a menu: down while the menu was open, still held when it closes: never a press of its own.
    {
        tv::PressTracker p;
        double t = 0.0;
        tv::PressInput menu = At(0.0, false);
        menu.menuOpen = true;
        Idle(p, t, 0.2, menu);
        menu.down = true;
        menu.nowS = t;
        p.Step(menu);  // went down in the menu
        tv::PressInput open = At(t + 0.05, true);
        CHECK(p.Step(open) == tv::Tap::None);  // the menu closed, A still held: nothing
        open.down = false;
        open.nowS = t + 0.10;
        p.Step(open);
        CHECK(p.Last().serial == 1 && p.Last().why == tv::PressWhy::FromMenu);
    }
    // Something selected for Use: A uses it first; no double tap (the game's Use, its binding's first command, takes the press).
    {
        tv::PressTracker p;
        double t = 0.0;
        tv::PressInput use = At(0.0, false);
        use.useFirst = true;
        Idle(p, t, 0.2, use);
        CHECK(Tap(p, t, 0.08, use) == tv::Tap::Other);
        CHECK(p.Last().why == tv::PressWhy::UseFirst);
        Idle(p, t, 0.1, use);
        CHECK(Tap(p, t, 0.08, use) == tv::Tap::Other);
        // Selected only at the second press: no vault either.
        tv::PressTracker q;
        double u = 0.0;
        Idle(q, u, 0.2);
        CHECK(Tap(q, u, 0.08) == tv::Tap::First);
        Idle(q, u, 0.1, use);
        CHECK(Tap(q, u, 0.08, use) == tv::Tap::Other);
    }
    // Away from any obstacle: a single A does nothing of ours; a first tap a step away still pairs with a second next to it.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2, At(0.0, false, false));
        CHECK(Tap(p, t, 0.08, At(0.0, false, false)) == tv::Tap::First);
        CHECK(p.Last().why == tv::PressWhy::NotEligible);
        Idle(p, t, 0.1, At(0.0, false, false));
        CHECK(Tap(p, t, 0.08, At(0.0, false, false)) == tv::Tap::First);  // still nothing to vault: no double tap
        Idle(p, t, 0.6);
        CHECK(Tap(p, t, 0.08, At(0.0, false, false)) == tv::Tap::First);
        Idle(p, t, 0.1);  // eligible now
        CHECK(Tap(p, t, 0.08) == tv::Tap::Double);
    }
    // Pressed while a move runs, or not on foot: never a double tap.
    {
        tv::PressTracker p;
        double t = 0.0;
        tv::PressInput moving = At(0.0, false);
        moving.traversing = true;
        Idle(p, t, 0.2, moving);
        CHECK(Tap(p, t, 0.08, moving) == tv::Tap::Other);
        CHECK(p.Last().why == tv::PressWhy::DuringTraversal);
        Idle(p, t, 0.1);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);
        tv::PressInput conversation = At(0.0, false);
        conversation.onFoot = false;
        tv::PressTracker q;
        double u = 0.0;
        Idle(q, u, 0.2, conversation);
        CHECK(Tap(q, u, 0.08, conversation) == tv::Tap::Other);
        CHECK(q.Last().why == tv::PressWhy::NotOnFoot);
    }
    // The verdict is the state before the tick: the game may already have reacted (begun a move) on the tick the press is seen.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2);
        CHECK(Tap(p, t, 0.08) == tv::Tap::First);
        Idle(p, t, 0.1);
        tv::PressInput now = At(t, true);
        now.traversing = true;  // the move began this very tick
        CHECK(p.Step(now) == tv::Tap::Double);
    }
}

void TestJudge() {
    // The mod's double tap: allowed once; the same press can't commit a second move.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2);
        Tap(p, t, 0.08);
        Idle(p, t, 0.1);
        double const pressAt = t;
        CHECK(Tap(p, t, 0.08) == tv::Tap::Double);
        tv::Commit const c = tv::Judge(p, pressAt + 0.01);
        CHECK(c.why == tv::CommitWhy::Allowed && c.press == 2);
        CHECK(Near(c.sincePressS, 0.01, 1e-9));
        CHECK(tv::Judge(p, pressAt + 0.02).why == tv::CommitWhy::Repeated);
    }
    // The game's own move on a single press (its in-cover A): judged a single tap, not ours.
    {
        tv::PressTracker p;
        double t = 0.0;
        Idle(p, t, 0.2);
        double const pressAt = t;
        Tap(p, t, 0.08);
        CHECK(tv::Judge(p, pressAt - 0.01).why == tv::CommitWhy::SingleTap);  // began in the engine tick before the mod saw the press
    }
    // No press near it: the game began it by itself (a script, a held button).
    {
        tv::PressTracker p;
        CHECK(tv::Judge(p, 5.0).why == tv::CommitWhy::NoPress);
        double t = 0.0;
        Idle(p, t, 0.2);
        Tap(p, t, 0.08);
        CHECK(tv::Judge(p, t + 1.0).why == tv::CommitWhy::NoPress);
    }
    // A press that couldn't commit (from a menu).
    {
        tv::PressTracker p;
        double t = 0.0;
        tv::PressInput menu = At(0.0, false);
        menu.menuOpen = true;
        Idle(p, t, 0.2, menu);
        double const pressAt = t;
        Tap(p, t, 0.08, menu);
        CHECK(tv::Judge(p, pressAt + 0.02).why == tv::CommitWhy::NotFresh);
    }
}

void TestMoveRecord() {
    tv::MoveRecord r;
    r.Begin(tv::Kind::Vault);
    CHECK(r.Active());
    // A vault as ME2 plays it (research/le2-traversal.md): the custom action 0.9 s; the pawn moved by its root motion in steps (still,
    // then 1.1 m up at once, then 2 m on at once, then down); the camera smooth, 0.5 m up and back over 1.6 s, with a 2 cm bob at 5 Hz
    // and pitched down 4 degrees at the middle; the pawn blocking no actors for the first 0.4 s; then the blend-out until 1.8 s.
    double const pi = 3.14159265358979;
    for (int i = 0; i <= 180; ++i) {
        double const t = i / 100.0;
        tv::Sample s;
        s.t = t;
        double const along = t < 0.55 ? 0.0 : 200.0;
        double const up = t < 0.36 ? 0.0 : t < 0.80 ? 110.0 : 0.0;
        s.pawn = {along, 0.0, up};
        s.pawnYaw = t < 0.5 ? 0.0 : 10.0;
        double const u = std::min(t / 1.6, 1.0);
        double const k = u * u * (3.0 - 2.0 * u);  // eased in and out, as the game's camera arrives
        s.camera = {230.0 * k, 0.0, 75.0 + 50.0 * std::sin(pi * k) + 1.0 * std::sin(2.0 * pi * 5.0 * t)};
        s.pitch = -4.0 * std::sin(pi * k);
        s.roll = i == 50 ? 2.0 : 0.0;
        s.collision = t >= 0.4;
        s.running = t <= 0.9;
        r.Add(s);
        if (i == 90) {
            r.End(0.9);
        }
    }
    CHECK(!r.Settled());  // the 5 Hz bob goes on: never at rest
    tv::Summary const s = r.Current();
    CHECK(s.kind == tv::Kind::Vault && s.samples == 181);
    CHECK(Near(s.seconds, 0.9));
    CHECK(Near(s.horizontalM, 2.0));
    CHECK(Near(s.riseM, 1.1, 1e-9));
    CHECK(Near(s.dropM, 0.0, 1e-9));
    CHECK(Near(s.yawTurnDeg, 10.0));
    CHECK(Near(s.pawnStepM, 2.0, 1e-9));  // the root motion's step
    CHECK(Near(s.pitchMinDeg, -4.0, 1e-3) && Near(s.pitchMaxDeg, 0.0, 1e-9));
    CHECK(Near(s.rollMaxDeg, 2.0) && Near(s.rollMinDeg, 0.0));
    CHECK(Near(s.collisionOffS, 0.4, 0.011));
    CHECK(Near(s.cameraTravelM, 2.3, 1e-9));
    CHECK(Near(s.cameraRiseM, 0.5, 0.011));
    CHECK(Near(s.cameraDropM, 0.0, 0.011));
    // The 2 cm peak-to-peak bob (left at about 1.2x by the 0.3 s average at 5 Hz, plus the arc's curvature), not the 0.5 m rise.
    CHECK(s.cameraBobM > 0.015 && s.cameraBobM < 0.07);
    CHECK(s.cameraPeakSpeedMS > 1.8 && s.cameraPeakSpeedMS < 2.8);
    CHECK(s.maxStepM < 0.05);
    CHECK(s.settledS < 0.0);  // a 5 Hz bob never lets it rest
    tv::Summary const finished = r.Finish();
    CHECK(!r.Active() && finished.samples == 181);
    // The same arc without the bob (as ME2's camera was measured): the bob measure stays small.
    tv::MoveRecord smooth;
    smooth.Begin(tv::Kind::Vault);
    for (int i = 0; i <= 180; ++i) {
        double const t = i / 100.0;
        double const u = std::min(t / 1.6, 1.0);
        double const k = u * u * (3.0 - 2.0 * u);
        tv::Sample a;
        a.t = t;
        a.camera = {230.0 * k, 0.0, 75.0 + 50.0 * std::sin(pi * k)};
        smooth.Add(a);
    }
    CHECK(smooth.Current().cameraBobM < 0.035);
    // A camera at rest after the end: settled, and when.
    tv::MoveRecord q;
    q.Begin(tv::Kind::ClimbUp);
    for (int i = 0; i <= 150; ++i) {
        double const t = i / 100.0;
        tv::Sample still;
        still.t = t;
        still.camera = {t < 1.0 ? 100.0 * t : 100.0, 0.0, 0.0};
        q.Add(still);
        if (i == 50) {
            q.End(0.5);
        }
    }
    CHECK(q.Settled());
    CHECK(Near(q.Current().settledS, 0.5, 0.011));
}

void TestLevelView() {
    double const pi = 3.14159265358979;
    // The game's camera through a move: a 0.5 m rise and back over 1.6 s, with a 2 cm bob at 5 Hz, pitched and rolled by the body.
    auto const game = [pi](double t) {
        tv::Pose g;
        g.location = {100.0 * t, 5.0, 75.0 + 50.0 * std::sin(pi * t / 1.6) + 1.0 * std::sin(2.0 * pi * 5.0 * t)};
        g.pitch = -6.0 * std::sin(pi * t);
        g.yaw = 10.0 + t;
        g.roll = 3.0 * std::sin(pi * t);
        return g;
    };
    tv::Pose camera;
    camera.location = {0.0, 0.0, 75.0};
    camera.yaw = 10.0;
    // Without the height filter (the default): the game's place, height and yaw; level (the start's pitch, no roll).
    tv::LevelView v;
    v.Begin(camera);
    CHECK(v.Started());
    for (int i = 1; i <= 160; ++i) {
        tv::Pose const g = game(i / 100.0);
        tv::Pose const p = v.During(g, 0.01);
        CHECK(Near(p.location.x, g.location.x) && Near(p.location.y, 5.0) && Near(p.location.z, g.location.z) && Near(p.yaw, g.yaw));
        CHECK(Near(p.pitch, 0.0) && Near(p.roll, 0.0));
    }
    // With the filter (tauS 0.03): the bob halved, the arc followed within 8 units (2 tauS times its 98 units/s at the steepest).
    tv::LevelView f;
    f.Begin(camera);
    double worstOffArc = 0.0;
    for (int i = 1; i <= 160; ++i) {
        double const t = i / 100.0;
        tv::Pose const p = f.During(game(t), 0.01, 0.03);
        if (t > 0.2) {
            worstOffArc = std::max(worstOffArc, std::abs(p.location.z - (75.0 + 50.0 * std::sin(pi * t / 1.6))));
        }
    }
    CHECK(worstOffArc < 8.0);
    tv::LevelView steady;
    steady.Begin(camera);
    double bobLeft = 0.0;
    for (int i = 1; i <= 300; ++i) {
        double const t = i / 100.0;
        tv::Pose g;
        g.location = {0.0, 0.0, 75.0 + std::sin(2.0 * pi * 5.0 * t)};
        tv::Pose const p = steady.During(g, 0.01, 0.03);
        if (t > 1.0) {
            bobLeft = std::max(bobLeft, std::abs(p.location.z - 75.0));
        }
    }
    CHECK(bobLeft < 0.6);  // a 1-unit bob at 5 Hz: about half left
    // The hand-back to the game's camera over settleS (from the last During: x 160, height about 75).
    v.End();
    tv::Pose after;
    after.location = {200.0, 5.0, 95.0};
    after.pitch = 2.0;
    after.yaw = 12.0;
    std::optional<tv::Pose> const start = v.After(after, 0.0, 0.25);
    CHECK(start && Near(start->pitch, 0.0) && std::abs(start->location.z - 75.0) < 3.0);
    std::optional<tv::Pose> const half = v.After(after, 0.125, 0.25);
    CHECK(half && Near(half->pitch, 1.0, 1e-9) && Near(half->location.x, 180.0, 1e-6));
    CHECK(!v.After(after, 0.25, 0.25));  // handed back
    CHECK(!v.Started());
    // Yaw across the seam in the hand-back: from 179 to -179 is 2 degrees, not 358.
    tv::LevelView w;
    tv::Pose seam;
    seam.yaw = 179.0;
    w.Begin(seam);
    w.During(seam, 0.01);
    w.End();
    tv::Pose other;
    other.yaw = -179.0;
    std::optional<tv::Pose> const mid = w.After(other, 0.125, 0.25);
    CHECK(mid && (Near(mid->yaw, 180.0, 1e-6) || Near(mid->yaw, -180.0, 1e-6)));
    CHECK(Near(tv::SignedDegrees(540.0), 180.0) && Near(tv::SignedDegrees(-190.0), 170.0));
}

void TestMask() {
    tv::Settings s;
    CHECK(tv::MaskAmount(tv::Mask::None, s, true, 0.3, -1.0) == 0.0f);
    s.vignetteStrength = 0.7f;
    CHECK(Near(tv::MaskAmount(tv::Mask::Vignette, s, true, 0.3, -1.0), 0.7f, 1e-6));
    CHECK(tv::MaskAmount(tv::Mask::Vignette, s, false, 1.3, 0.1) == 0.0f);
    s.blinkInS = 0.1f;
    s.blinkHoldS = 0.3f;
    s.blinkOutS = 0.2f;
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, true, 0.0, -1.0), 0.0f, 1e-6));
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, true, 0.05, -1.0), 0.5f, 1e-5));
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, true, 0.25, -1.0), 1.0f, 1e-6));   // held black
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, true, 0.5, -1.0), 0.5f, 1e-5));    // fading back while the move runs on
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, true, 0.7, -1.0), 0.0f, 1e-6));
    // A move that ended at 0.2 s: black until then, then back over blinkOutS.
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, false, 0.2, 0.0), 1.0f, 1e-6));
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, false, 0.3, 0.1), 0.5f, 1e-5));
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, false, 0.45, 0.25), 0.0f, 1e-6));
    // Ended during the fade in: from where it got to.
    CHECK(Near(tv::MaskAmount(tv::Mask::Blink, s, false, 0.15, 0.1), 0.25f, 1e-5));
}

void TestCue() {
    // The point halfway over the cover, on its top, raised.
    tv::Vec3 const p = tv::CuePoint({0.0, 0.0, 100.0}, tv::Vec3{200.0, 40.0, 100.0}, 110.0, 18.0);
    CHECK(Near(p.x, 100.0) && Near(p.y, 20.0) && Near(p.z, 128.0));
    tv::Vec3 const q = tv::CuePoint({0.0, 0.0, 100.0}, std::nullopt, std::nullopt, 18.0, 60.0);
    CHECK(Near(q.x, 0.0) && Near(q.z, 178.0));
    // The label upright, facing the head, its height the angle at that distance (clamped 4..20 cm).
    tv::Quad quad;
    CHECK(tv::PlaceCue({0.0f, 1.0f, -2.0f}, {0.0f, 1.6f, 0.0f}, 2.6f, 4.0f, quad));
    CHECK(Near(quad.pose.orientation.x, 0.0) && Near(quad.pose.orientation.z, 0.0));
    CHECK(Near(std::abs(quad.pose.orientation.w), 1.0, 1e-6));  // the head straight behind +Z: no turn
    double const distance = std::sqrt(0.36 + 4.0);
    CHECK(Near(quad.height, 2.0 * distance * std::tan(1.3 * 3.14159265358979 / 180.0), 1e-5));
    CHECK(Near(quad.width, quad.height * 4.0, 1e-6));
    CHECK(tv::PlaceCue({2.0f, 1.6f, 0.0f}, {0.0f, 1.6f, 0.0f}, 2.6f, 4.0f, quad));
    // Turned to face -X (the head): +Z rotated -90 degrees about +Y.
    CHECK(Near(quad.pose.orientation.y, -std::sin(3.14159265358979 / 4.0), 1e-6));
    CHECK(tv::PlaceCue({0.0f, 1.0f, -20.0f}, {0.0f, 1.6f, 0.0f}, 2.6f, 4.0f, quad) && Near(quad.height, 0.20f, 1e-6));
    CHECK(tv::PlaceCue({0.0f, 1.6f, -0.3f}, {0.0f, 1.6f, 0.0f}, 2.6f, 4.0f, quad) && Near(quad.height, 0.04f, 1e-6));
    CHECK(!tv::PlaceCue({0.0f, 1.6f, 0.0f}, {0.0f, 1.6f, 0.0f}, 2.6f, 4.0f, quad));  // at the head
    // When it shows.
    tv::CueInput in;
    in.enabled = true;
    in.onFoot = true;
    in.eligible = true;
    in.distanceM = 1.2;
    CHECK(tv::CueShows(in));
    tv::CueInput off = in;
    off.enabled = false;
    CHECK(!tv::CueShows(off));
    tv::CueInput use = in;
    use.useFirst = true;
    CHECK(!tv::CueShows(use));
    tv::CueInput moving = in;
    moving.traversing = true;
    CHECK(!tv::CueShows(moving));
    tv::CueInput far = in;
    far.distanceM = 3.5;
    CHECK(!tv::CueShows(far));
    tv::CueInput menu = in;
    menu.menuOpen = true;
    CHECK(!tv::CueShows(menu));
    tv::CueInput refused = in;
    refused.eligible = false;
    CHECK(!tv::CueShows(refused));
    // Published, then stale.
    tv::Reset();
    CHECK(tv::Latest().size == 0);
    tv::Cue cue;
    cue.visible = true;
    cue.kind = tv::Kind::ClimbUp;
    tv::Publish(cue);
    tv::Cue const got = tv::Latest();
    CHECK(got.size == sizeof(tv::Cue) && got.visible && got.kind == tv::Kind::ClimbUp && got.sequence > 0);
    tv::Reset();
    CHECK(!tv::Latest().visible);
}

// The step to the vault (the owner's "C", 2026-11-19): who may step, the stick that walks there, and when the step ends.
void TestStepTo() {
    tv::StepSettings s;  // 1.5 m, 75 degrees (60 until 2026-12-21)
    tv::Vec3 const slot{100.0, 0.0, 0.0};
    // The owner's try: about 1 m from the slot, 55 degrees off its direction (the slot faces +X: yaw 0).
    tv::StepReach r = tv::MayStepTo({0.0, 0.0, 50.0}, 55.0, slot, 0.0, s);
    CHECK(r.ok && Near(r.distanceM, 1.0) && Near(r.offDeg, 55.0));
    r = tv::MayStepTo({-60.0, 0.0, 0.0}, 0.0, slot, 0.0, s);  // 1.6 m: too far
    CHECK(!r.ok && std::string(r.why) == "too far");
    r = tv::MayStepTo({0.0, 0.0, 0.0}, 70.0, slot, 0.0, s);   // facing 70 off: in since the widening
    CHECK(r.ok);
    r = tv::MayStepTo({0.0, 0.0, 0.0}, 80.0, slot, 0.0, s);   // facing 80 off
    CHECK(!r.ok && std::string(r.why) == "facing away");
    // Along the ledge: the slot at (100, 0) owns the stretch (100, -140)..(100, 140) (halfway to neighbours 2.8 m apart). Standing
    // 1 m before the ledge and 1.3 m to the side of the slot (1.64 m from it) steps; 2.8 m to the side is 1.72 m from its stretch.
    r = tv::MayStepAlong({0.0, 130.0, 0.0}, 0.0, slot, 0.0, {100.0, -140.0, 0.0}, {100.0, 140.0, 0.0}, s);
    CHECK(r.ok && Near(r.ledgeM, 1.0) && Near(r.distanceM, std::hypot(1.0, 1.3)));
    CHECK(!tv::MayStepTo({0.0, 130.0, 0.0}, 0.0, slot, 0.0, s).ok);  // the slot's point alone: too far
    r = tv::MayStepAlong({0.0, 280.0, 0.0}, 0.0, slot, 0.0, {100.0, -140.0, 0.0}, {100.0, 140.0, 0.0}, s);
    CHECK(!r.ok && std::string(r.why) == "too far");
    tv::StepSettings shortWalk = s;
    shortWalk.alongLedgeM = 0.0;  // the walk to the slot capped at the reach
    CHECK(!tv::MayStepAlong({0.0, 130.0, 0.0}, 0.0, slot, 0.0, {100.0, -140.0, 0.0}, {100.0, 140.0, 0.0}, shortWalk).ok);
    r = tv::MayStepTo({0.0, 0.0, 0.0}, -170.0, slot, 175.0, s);  // the wrap: 15 degrees off
    CHECK(r.ok && Near(r.offDeg, 15.0));
    tv::StepSettings off = s;
    off.enabled = false;
    CHECK(!tv::MayStepTo({0.0, 0.0, 0.0}, 0.0, slot, 0.0, off).ok);

    // The stick in the camera's frame (Unreal, Z up: yaw 0 looks along +X with +Y to its right; yaw 90 looks along +Y, -X to its right).
    tv::Stick k = tv::StickToward({0.0, 0.0, 0.0}, {200.0, 0.0, 0.0}, 0.0, s);
    CHECK(Near(k.up, 1.0, 1e-5) && Near(k.right, 0.0, 1e-5));          // straight ahead, full push
    k = tv::StickToward({0.0, 0.0, 0.0}, {0.0, 200.0, 0.0}, 0.0, s);
    CHECK(Near(k.up, 0.0, 1e-5) && Near(k.right, 1.0, 1e-5));          // +Y is to the right of a camera looking along +X
    k = tv::StickToward({0.0, 0.0, 0.0}, {200.0, 0.0, 0.0}, 90.0, s);
    CHECK(Near(k.up, 0.0, 1e-5) && Near(k.right, -1.0, 1e-5));         // looking along +Y, +X is to the left
    k = tv::StickToward({0.0, 0.0, 0.0}, {40.0, 0.0, 0.0}, 0.0, s);     // 0.4 m: half of 0.8, eased
    CHECK(Near(k.up, 0.5, 1e-5));
    k = tv::StickToward({0.0, 0.0, 0.0}, {10.0, 0.0, 0.0}, 0.0, s);     // never under the slowest push
    CHECK(Near(k.up, 0.35, 1e-5));
    k = tv::StickToward({0.0, 0.0, 0.0}, {0.0, 0.0, 10.0}, 0.0, s);     // straight above: nothing
    CHECK(k.up == 0.0f && k.right == 0.0f);

    // The walk: progress keeps it going; the game's admission ends it for the vault; a stall, the own stick and the time limit end it.
    tv::StepWalk w;
    CHECK(!w.Active());
    w.Start(10.0, 1.0);
    CHECK(w.Active());
    CHECK(w.Step(10.2, 0.8, false, 0.0, s) == tv::StepEnd::None);
    CHECK(w.Step(10.4, 0.6, false, 0.0, s) == tv::StepEnd::None);
    CHECK(w.Step(10.5, 0.55, true, 0.0, s) == tv::StepEnd::Admitted && !w.Active());
    CHECK(Near(w.Walked(), 0.4));
    w.Start(20.0, 1.0);
    CHECK(w.Step(20.5, 0.99, false, 0.0, s) == tv::StepEnd::None);    // 1 cm: not progress
    CHECK(w.Step(21.1, 0.99, false, 0.0, s) == tv::StepEnd::Stalled);
    w.Start(30.0, 1.0);
    CHECK(w.Step(30.1, 0.9, false, 0.5, s) == tv::StepEnd::OwnStick);
    w.Start(40.0, 1.4);
    double d = 1.4;
    tv::StepEnd e = tv::StepEnd::None;
    for (double t = 40.1; t < 46.0 && e == tv::StepEnd::None; t += 0.1) {
        d -= 0.031;  // slow but steady progress
        e = w.Step(t, d, false, 0.0, s);
    }
    CHECK(e == tv::StepEnd::TooLong);
    w.Start(50.0, 1.0);
    w.Cancel();
    CHECK(!w.Active() && w.Step(50.1, 0.5, true, 0.0, s) == tv::StepEnd::Cancelled);
    CHECK(std::string(tv::Name(tv::StepEnd::Admitted)) == "the game admits the vault from here");
}

// ME3's double A at cover (lane BETA7, research/81 section 9.5): the game's order, the slot it acts on, and what a double A does.
void TestCoverMoves() {
    // TryCoverAction's order: the climb before the mantle; unknown is no.
    CHECK(tv::ChooseCoverMove({}) == tv::Kind::None);
    CHECK(tv::ChooseCoverMove({true, true}) == tv::Kind::ClimbUp);
    CHECK(tv::ChooseCoverMove({false, true}) == tv::Kind::Vault);
    CHECK(tv::ChooseCoverMove({std::nullopt, true}) == tv::Kind::Vault);
    CHECK(tv::ChooseCoverMove({true, std::nullopt}) == tv::Kind::ClimbUp);
    CHECK(tv::ChooseCoverMove({false, false}) == tv::Kind::None);
    CHECK(tv::CoverSlotKind(true, true) == tv::Kind::ClimbUp);
    CHECK(tv::CoverSlotKind(true, false) == tv::Kind::Vault);
    CHECK(tv::CoverSlotKind(false, true) == tv::Kind::ClimbUp);
    CHECK(tv::CoverSlotKind(false, false) == tv::Kind::None);

    // The slot: the game's own (FindCover's) within reach before a nearer one of the list; else the nearest within reach.
    tv::Vec3 const pawn{0.0, 0.0, 0.0};
    std::vector<tv::SlotCandidate> c{
        {{80.0, 0.0, 0.0}, tv::Kind::Vault, true, false},
        {{120.0, 0.0, 10.0}, tv::Kind::ClimbUp, true, true},
    };
    CHECK(tv::PickSlot(pawn, c, 1.5) == 1);
    c[1].at = {160.0, 0.0, 0.0};  // the game's beyond 1.5 m: the list's
    CHECK(tv::PickSlot(pawn, c, 1.5) == 0);
    c[1].fromGame = false;
    c[1].at = {60.0, 0.0, 0.0};
    CHECK(tv::PickSlot(pawn, c, 1.5) == 1);  // the nearer
    c[1].enabled = false;
    CHECK(tv::PickSlot(pawn, c, 1.5) == 0);  // a disabled slot never
    c[0].at = {80.0, 0.0, 130.0};
    CHECK(tv::PickSlot(pawn, c, 1.5) == -1);  // too far up
    c[0].at = {80.0, 0.0, 0.0};
    c[0].kind = tv::Kind::None;
    CHECK(tv::PickSlot(pawn, c, 1.5) == -1);  // a slot that neither vaults nor climbs

    // The ledge between slots (2026-12-21): a slot 2 m to the side is out of reach by its point, in by its stretch of the ledge.
    std::vector<tv::SlotCandidate> ledge{{{100.0, 200.0, 0.0}, tv::Kind::ClimbUp, true, false}};
    CHECK(tv::PickSlot(pawn, ledge, 1.5) == -1);
    ledge[0].hasSpan = true;
    ledge[0].spanFrom = {100.0, 60.0, 0.0};
    ledge[0].spanTo = {100.0, 340.0, 0.0};
    CHECK(tv::PickSlot(pawn, ledge, 1.5) == 0);
    // Spans: neighbours of the same move join at the halfway point; another move, a corner, a gap, a step up or a disabled one don't.
    std::vector<tv::LedgeSlot> slots{
        {{0.0, 0.0, 0.0}, 0.0, tv::Kind::ClimbUp, true},
        {{0.0, 280.0, 0.0}, 0.0, tv::Kind::ClimbUp, true},
        {{0.0, 560.0, 0.0}, 0.0, tv::Kind::Vault, true},        // another move
        {{0.0, 840.0, 0.0}, 0.0, tv::Kind::Vault, true},
        {{-100.0, 900.0, 0.0}, 90.0, tv::Kind::Vault, true},    // round a corner
        {{-100.0, 1400.0, 0.0}, 90.0, tv::Kind::Vault, true},   // 5 m on: a gap
        {{-100.0, 1600.0, 80.0}, 90.0, tv::Kind::Vault, true},  // 0.8 m higher
        {{-100.0, 1800.0, 80.0}, 90.0, tv::Kind::Vault, false}, // disabled
    };
    auto const spans = tv::LedgeSpans(slots);
    CHECK(spans.size() == slots.size());
    CHECK(Near(spans[0].from.y, 0.0) && Near(spans[0].to.y, 140.0));
    CHECK(Near(spans[1].from.y, 140.0) && Near(spans[1].to.y, 280.0));
    CHECK(Near(spans[2].from.y, 560.0) && Near(spans[2].to.y, 700.0));
    CHECK(Near(spans[3].from.y, 700.0) && Near(spans[3].to.y, 840.0));
    CHECK(Near(spans[4].from.y, 900.0) && Near(spans[4].to.y, 900.0));
    CHECK(Near(spans[5].to.y, 1400.0) && Near(spans[6].from.y, 1600.0) && Near(spans[6].to.y, 1600.0));
    CHECK(Near(tv::DistanceToSpanXY({50.0, 100.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 280.0, 0.0}), 50.0));
    CHECK(Near(tv::DistanceToSpanXY({0.0, -30.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 280.0, 0.0}), 30.0));  // past its end
    CHECK(Near(tv::DistanceToSpanXY({30.0, 40.0, 0.0}, {0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}), 50.0));  // a point
    CHECK(tv::PickSlot(pawn, {}, 1.5) == -1);
    CHECK(tv::PickSlot({std::nan(""), 0.0, 0.0}, c, 1.5) == -1);

    // What a double A does: a ladder first (the grip's unless climb = use: never both), then the admitted move, then the step.
    tv::DoubleTapFacts f;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::Nothing);
    f.headTracked = true;
    f.stepOk = true;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::Step);
    f.admitted = tv::Kind::ClimbUp;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::CoverMove);
    f.ladderNear = true;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::LadderByGrip);
    for (tv::Climb climb : {tv::Climb::Dip, tv::Climb::Paced, tv::Climb::Ride}) {
        f.climb = climb;
        CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::LadderByGrip);
    }
    f.climb = tv::Climb::Use;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::Ladder);
    f.headTracked = false;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::Ladder);  // the ladder's request never needed the view (as before)
    f.ladderNear = false;
    CHECK(tv::DecideDoubleTap(f) == tv::DoubleTap::Nothing);  // a cover move or a step only with the head-tracked view
    CHECK(std::string(tv::Name(tv::DoubleTap::LadderByGrip)).find("grip") != std::string::npos);
}

// game/OneCallWrites (ME3's double A asks the game's CanPerformClimb with ME2's one-call writes): each word set for the call and put
// back after it, a bool's bit alone under its mask, and every word put back when the call faults.
struct OneCallProbe {
    std::uint32_t flags = 0x5u;
    float up = 0.25f;
    std::int32_t yaw = 100;
    std::uint32_t seenFlags = 0;
    float seenUp = 0.0f;
    std::int32_t seenYaw = 0;
};
void OneCallSee(void* context) {
    auto* const p = static_cast<OneCallProbe*>(context);
    p->seenFlags = p->flags;
    p->seenUp = p->up;
    p->seenYaw = p->yaw;
}
volatile int gOneCallZero = 0;
void OneCallFault(void* context) {
    OneCallSee(context);
    static_cast<OneCallProbe*>(context)->seenYaw += 1 / gOneCallZero;  // an integer division by zero: a structured exception
}
int OneCallFaulting(mevr::game::one_call::Writes& writes, OneCallProbe* probe) {
    __try {
        return mevr::game::one_call::Call(writes, &OneCallFault, probe);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
void TestOneCallWrites() {
    namespace oc = mevr::game::one_call;
    OneCallProbe p;
    oc::Writes w;
    CHECK(w.Add(&p.flags, 0x8u, 0x8u));  // a bool's bit
    CHECK(w.AddFloat(&p.up, 1.0f));
    CHECK(w.AddInt(&p.yaw, -16384));
    CHECK(oc::Call(w, &OneCallSee, &p) == 0);
    CHECK(p.seenFlags == 0xDu && p.seenUp == 1.0f && p.seenYaw == -16384);  // set for the call, the other bits kept
    CHECK(p.flags == 0x5u && p.up == 0.25f && p.yaw == 100);                 // and put back
    p.seenFlags = 0;
    CHECK(OneCallFaulting(w, &p) == -1);
    CHECK(p.seenFlags == 0xDu);                                              // the writes were made
    CHECK(p.flags == 0x5u && p.up == 0.25f && p.yaw == 100);                 // and put back by the __finally
    oc::Writes full;
    std::uint32_t words[9] = {};
    for (int i = 0; i < 8; ++i) CHECK(full.Add(&words[i], 1u));
    CHECK(!full.Add(&words[8], 1u) && full.count == 8);
    CHECK(!oc::Writes{}.Add(nullptr, 1u));
}

} // namespace

// ---- Climbing a ladder (research/81 section 3.3) ------------------------------------------------------------------------------------

// ME3's 3 m ladder at Firebase Dagger's (BioD_MPDish SFXNav_LadderNode_4 -> _5, nodes 0 units over their floors in this test).
tv::Route TestLadder(tv::ClimbSettings const& s, bool fromTop = false) {
    tv::Vec3 const bottom{-189.0, 535.0, -260.0}, top{-39.0, 536.0, 40.0};
    return fromTop ? tv::LadderRoute(top, bottom, s) : tv::LadderRoute(bottom, top, s);
}

void TestClimbRoute() {
    tv::ClimbSettings s;
    CHECK(tv::IsLadder(tv::Kind::LadderUp) && tv::IsLadder(tv::Kind::JumpDown) && !tv::IsLadder(tv::Kind::Vault));
    CHECK(std::string(tv::Label(tv::Kind::GapJump)) == "Jump" && std::string(tv::Name(tv::Kind::MountUp)) == "mount up");
    CHECK(tv::ParseClimb("dip") == tv::Climb::Dip && tv::ParseClimb("Paced") == tv::Climb::Paced && !tv::ParseClimb("x"));
    CHECK(tv::ParseLetGo("hang") == tv::LetGo::Hang && std::string(tv::Name(tv::Climb::Use)) == "use");
    CHECK(s.climb == tv::Climb::Dip);  // the owner's D1
    tv::Route const r = TestLadder(s);
    CHECK(r.Valid() && r.kind == tv::Kind::LadderUp && !r.fromTop);
    CHECK(Near(r.Height(), 300.0) && Near(r.toLadder.x, 1.0, 1e-3) && Near(r.faceDistance, 45.0));
    // 25 cm, then every 30 cm up to the landing: 25, 55, ... 295 -> 10 rungs.
    CHECK(tv::RungCount(r) == 10);
    tv::Segment const rung = tv::RungAt(r, 2);
    CHECK(Near(rung.a.z, -260.0 + 25.0 + 60.0) && Near(tv::Length(rung.b - rung.a), 45.0, 1e-6) && !rung.rail);
    CHECK(Near(rung.a.x, -189.0 + 45.0, 0.2));  // on the face
    tv::Segment const rail = tv::RailAt(r, 1);
    CHECK(rail.rail && Near(rail.a.z, -260.0) && Near(rail.b.z, 40.0) && rail.a.y > rung.a.y);
    // The nearest rung to a palm just off rung 3.
    tv::Vec3 const palm = tv::RungAt(r, 3).a + tv::Vec3{-4.0, 10.0, 2.0};
    tv::Nearest const n = tv::NearestSegment(r, palm);
    CHECK(n.found && !n.segment.rail && n.segment.index == 3 && n.distance < 5.0);
    CHECK(tv::Segments(r, palm, 10.0).size() == 1);
    // The grab zone from below: the pawn within 1 m of the bottom node, the palm 0.3..2.2 m over the floor and on a rung.
    tv::Vec3 const pawn{-230.0, 535.0, -260.0};
    tv::GrabZone z = tv::InGrabZone(r, palm, pawn, s);
    CHECK(z.inReach && z.onRung);
    z = tv::InGrabZone(r, palm + tv::Vec3{-20.0, 0.0, 0.0}, pawn, s);  // 20 cm in front of the face: in reach, not on it
    CHECK(z.inReach && !z.onRung && std::string(z.why) == "not on the ladder");
    // The face, not the guessed rungs (the owner, 2026-12-03): halfway between rungs 3 and 4, mid-face, 10 cm behind it (a hand
    // reaching through a real bar) grabs; the point is the palm on the face.
    tv::Vec3 const between = tv::RungAt(r, 3).a + (tv::RungAt(r, 3).b - tv::RungAt(r, 3).a) * 0.5 + tv::Vec3{10.0, 0.0, 15.0};
    z = tv::InGrabZone(r, between, pawn, s);
    CHECK(z.inReach && z.onRung && Near(z.nearest.closest.z, between.z) && Near(z.nearest.distance, 10.0, 0.01));  // the nodes 1 unit apart sideways: the face isn't quite along X
    // Just outside a rail (on it) counts; 20 cm outside does not.
    tv::Vec3 const side = tv::RungAt(r, 3).b + tv::Vec3{0.0, 8.0, 15.0};
    CHECK(tv::InGrabZone(r, side, pawn, s).onRung);
    CHECK(!tv::InGrabZone(r, side + tv::Vec3{0.0, 12.0, 0.0}, pawn, s).onRung);
    z = tv::InGrabZone(r, palm, pawn + tv::Vec3{-150.0, 0.0, 0.0}, s);
    CHECK(!z.inReach && std::string(z.why) == "too far from the ladder");
    z = tv::InGrabZone(r, tv::RungAt(r, 9).a, pawn, s);  // 2.95 m up: out of reach from below
    CHECK(!z.inReach);
    // From the top: the approach is the top node, the reach the face's top metre.
    tv::Route const down = TestLadder(s, true);
    CHECK(down.fromTop && down.kind == tv::Kind::LadderDown && Near(down.bottom.z, -260.0) && tv::RungCount(down) == 10);
    tv::GrabZone const top = tv::InGrabZone(down, tv::RungAt(down, 8).a, {-20.0, 536.0, 40.0}, s);
    CHECK(top.inReach && top.onRung);
    CHECK(!tv::InGrabZone(down, tv::RungAt(down, 2).a, {-20.0, 536.0, 40.0}, s).inReach);
}

// From the landing (the owner's "Both", 2026-11-27): the ladder's head and its rails continued railAboveM over the landing.
void TestClimbFromTop() {
    tv::ClimbSettings const s;
    tv::Route const down = tv::LadderRoute({-39.0, 536.0, 40.0}, {-189.0, 535.0, -260.0}, s);
    CHECK(down.fromTop && Near(s.railAboveM, 1.0));
    tv::Vec3 const pawn{-20.0, 536.0, 40.0};
    // A palm at waist height (0.8 m over the landing) on the right rail's line above it: a grab.
    tv::Segment const rail = tv::RailAbove(down, 1, s.railAboveM * 100.0);
    CHECK(rail.rail && Near(rail.a.z, 40.0) && Near(rail.b.z, 140.0));
    tv::Vec3 const waist{rail.a.x, rail.a.y, 40.0 + 80.0};
    tv::GrabZone z = tv::InGrabZone(down, waist, pawn, s);
    CHECK(z.inReach && z.onRung && z.nearest.segment.rail && z.nearest.segment.index == 1);
    // 20 cm off the rail: in reach, not on it.
    z = tv::InGrabZone(down, waist + tv::Vec3{-down.toLadder.y, down.toLadder.x, 0.0} * 20.0, pawn, s);
    CHECK(z.inReach && !z.onRung);
    // Above the extension: out of reach.
    CHECK(!tv::InGrabZone(down, tv::Vec3{rail.a.x, rail.a.y, 40.0 + 125.0}, pawn, s).inReach);
    // The head still counts (the top rung, just under the landing).
    CHECK(tv::InGrabZone(down, tv::RungAt(down, 9).a, pawn, s).onRung);
    // The extension is a grab only: never among the colliders (Segments), and not from below.
    for (tv::Segment const& seg : tv::Segments(down, waist, 0.0)) CHECK(seg.b.z <= 40.0 + 1e-6);
    tv::Route const up = tv::LadderRoute({-189.0, 535.0, -260.0}, {-39.0, 536.0, 40.0}, s);
    CHECK(!tv::InGrabZone(up, waist, tv::Vec3{-200.0, 535.0, -260.0}, s).inReach);
    tv::ClimbSettings noRails;
    noRails.railAboveM = 0.0;
    CHECK(!tv::InGrabZone(down, waist, pawn, noRails).inReach);
}

void TestClimbHands() {
    tv::ClimbSettings s;
    tv::Route const r = TestLadder(s);
    tv::Vec3 const pawn{-230.0, 535.0, -260.0};
    tv::ClimbHands hands;
    std::array<tv::ClimbHand, 2> in{};
    in[1].tracked = true;
    in[1].palm = tv::RungAt(r, 3).a + tv::Vec3{0.0, 10.0, 0.0};
    in[1].heightM = 1.2;
    // The palm arrives on the rung: the tick; the grip closes: the grab.
    tv::ClimbHandsResult res = hands.Step(in, r, pawn, true, 0.0, s);
    CHECK(res.entered[1] && !res.grabbed[1] && res.holding == -1);
    in[1].grip = 0.7f;
    res = hands.Step(in, r, pawn, true, 0.01, s);
    CHECK(res.grabbed[1] && res.holding == 1 && hands[1].holding && hands[1].segment.index == 3);
    // A pull of 0.3 m down.
    in[1].heightM = 0.9;
    res = hands.Step(in, r, pawn, true, 0.02, s);
    CHECK(Near(res.pullM, 0.3, 1e-9));
    // The grip half open stays closed (hysteresis), fully open lets go.
    in[1].grip = 0.5f;
    res = hands.Step(in, r, pawn, true, 0.03, s);
    CHECK(hands[1].holding && Near(res.pullM, 0.0, 1e-9));
    // The left hand takes over with no jump: its own pull counts from its grab.
    in[0].tracked = true;
    in[0].palm = tv::RungAt(r, 5).b + tv::Vec3{0.0, -8.0, 0.0};
    in[0].heightM = 1.5;
    in[0].grip = 0.9f;
    res = hands.Step(in, r, pawn, true, 0.04, s);
    CHECK(res.grabbed[0] && res.holding == 0 && hands.Holding());
    in[1].grip = 0.1f;
    in[0].heightM = 1.4;
    res = hands.Step(in, r, pawn, true, 0.05, s);
    CHECK(res.released[1] && res.holding == 0 && Near(res.pullM, 0.1, 1e-9));
    // A hand pushed up climbs down.
    in[0].heightM = 1.6;
    res = hands.Step(in, r, pawn, true, 0.06, s);
    CHECK(Near(res.pullM, -0.2, 1e-9));
    // A grip closing in reach but off every rung is refused, with the reason.
    tv::ClimbHands other;
    std::array<tv::ClimbHand, 2> off{};
    off[1].tracked = true;
    off[1].palm = tv::RungAt(r, 3).a + tv::Vec3{-20.0, 0.0, 0.0};
    off[1].grip = 0.9f;
    res = other.Step(off, r, pawn, true, 0.0, s);
    CHECK(res.refused[1] && !res.grabbed[1] && std::string(res.why) == "not on the ladder");
    // Not armed: nothing grabs.
    tv::ClimbHands idle;
    in[0].grip = 0.0f;
    res = idle.Step(in, r, pawn, false, 0.0, s);
    in[1].grip = 0.9f;
    res = idle.Step(in, r, pawn, false, 0.01, s);
    CHECK(!res.grabbed[1] && res.holding == -1);
}

void TestClimbPace() {
    tv::ClimbSettings s;
    s.climb = tv::Climb::Paced;
    double const speed = 1.0;  // the game's climb, m/s
    CHECK(Near(tv::ClimbPace(0.3, 0.3, speed, s), s.holdPace));          // caught up: hold
    CHECK(Near(tv::ClimbPace(0.0, 0.2, speed, s), s.holdPace));          // ahead: hold
    CHECK(Near(tv::ClimbPace(1.0, 0.0, speed, s), s.maxPace));           // far behind: the cap
    double const mid = tv::ClimbPace(0.06, 0.0, speed, s);               // 6 cm behind: 0.5 m/s at tau 0.12
    CHECK(Near(mid, 0.5, 1e-9));
    // A pull of 0.3 m climbs 0.3 m: the controller integrates to it and stops.
    double climbed = 0.0;
    for (int i = 0; i < 90; ++i) {  // a second at 90 Hz
        climbed += speed * tv::ClimbPace(0.3, climbed, speed, s) * (1.0 / 90.0);
    }
    CHECK(climbed > 0.29 && climbed < 0.31);
    s.climb = tv::Climb::Ride;
    CHECK(Near(tv::ClimbPace(0.0, 1.0, speed, s), 1.0));
    s.climb = tv::Climb::Dip;
    CHECK(Near(tv::ClimbPace(0.0, 0.0, speed, s), s.dipPace));
}

void TestClimbPhase() {
    using P = tv::ClimbPhase;
    tv::ClimbFacts f;
    CHECK(tv::Advance(P::Approach, f, tv::Climb::Dip) == P::Approach);
    f.actionRuns = true; f.stage = 0;
    CHECK(tv::Advance(P::Approach, f, tv::Climb::Dip) == P::Mounting);
    f.stage = 2;
    CHECK(tv::Advance(P::Mounting, f, tv::Climb::Dip) == P::Climbing);
    CHECK(tv::Advance(P::Mounting, f, tv::Climb::Paced) == P::Hanging);
    f.holding = true;
    CHECK(tv::Advance(P::Hanging, f, tv::Climb::Paced) == P::Climbing);
    f.stage = 3;
    CHECK(tv::Advance(P::Climbing, f, tv::Climb::Paced) == P::TopOut);
    f.actionRuns = false; f.ended = true;
    CHECK(tv::Advance(P::TopOut, f, tv::Climb::Paced) == P::Done);
    f.ended = false; f.settled = true;
    CHECK(tv::Advance(P::Done, f, tv::Climb::Paced) == P::Ended);
    tv::ClimbFacts g; g.ended = true; g.interrupted = true;
    CHECK(tv::Advance(P::Climbing, g, tv::Climb::Dip) == P::Ended);
    CHECK(std::string(tv::Name(P::TopOut)) == "top out");
}

void TestDip() {
    tv::ClimbSettings s;
    tv::Dip dip;
    CHECK(dip.Update(0.0, true, false, false, s) == 0.0f);  // not started
    dip.Start(10.0);
    CHECK(dip.Active() && dip.Update(10.0, true, false, false, s) == 0.0f);
    CHECK(Near(dip.Update(10.075, true, false, false, s), 0.5, 1e-6));
    CHECK(dip.Update(10.2, true, false, false, s) == 1.0f);
    CHECK(dip.Update(11.0, false, false, false, s) == 1.0f);  // ended, the view not settled: still black
    CHECK(dip.Update(11.2, false, true, false, s) == 1.0f);   // settled: the fade back begins
    CHECK(Near(dip.Update(11.275, false, true, false, s), 0.5, 1e-6));
    CHECK(dip.Update(11.36, false, true, false, s) == 0.0f && !dip.Active() && !dip.Capped());
    CHECK(Near(dip.BlackS(), 1.0, 1e-6));
    // The cap: black at most dipMaxS, then back with the climb still running.
    dip.Start(0.0);
    dip.Update(0.2, true, false, false, s);
    CHECK(dip.Update(2.6, true, false, false, s) == 1.0f);
    dip.Update(2.71, true, false, false, s);
    CHECK(dip.Capped());
    // An interruption half way into the fade: back at once, from where it was.
    dip.Start(0.0);
    dip.Update(0.075, true, false, false, s);
    float const a = dip.Update(0.08, false, false, true, s);
    CHECK(a > 0.4f && a < 0.6f);
    CHECK(dip.Update(0.25, false, false, true, s) == 0.0f && !dip.Active());
}

int RunTraversalTests() {
    gFailures = 0;
    TestNames();
    TestStepTo();
    TestCoverMoves();
    TestOneCallWrites();
    {
        tv::ActionLifecycle a;
        CHECK(a.Request(10, 1.0));
        CHECK(!a.Request(10, 1.1)); // one pending request
        a.Observe(10, 0, tv::Kind::None, 1.1);
        CHECK(a.phase == tv::ActionPhase::Requested); // dispatch isn't a start
        a.Observe(10, 42, tv::Kind::LadderUp, 1.2);
        CHECK(a.phase == tv::ActionPhase::Started && a.kind == tv::Kind::LadderUp);
        a.End(10, 43, false, 1.3);
        CHECK(a.phase == tv::ActionPhase::Started); // another action can't finish ours
        a.End(10, 42, false, 2.0);
        CHECK(a.phase == tv::ActionPhase::Completed);
        a.End(10, 42, true, 2.0); // native interrupt wraps common end
        CHECK(a.phase == tv::ActionPhase::Interrupted);
        a.End(10, 42, false, 2.0);
        CHECK(a.phase == tv::ActionPhase::Interrupted); // a later common callback cannot hide interruption
        CHECK(a.Request(10, 3.0) && a.serial == 2);
        a.Observe(10, 0, tv::Kind::None, 3.6);
        CHECK(a.phase == tv::ActionPhase::NoStartObserved);
        CHECK(a.Request(10, 4.0));
        a.Observe(10, 50, tv::Kind::Vault, 4.1);
        a.Observe(10, 0, tv::Kind::None, 4.3);
        CHECK(a.phase == tv::ActionPhase::EndedUnknown); // disappearing doesn't prove completion
        CHECK(a.Request(10, 5.0));
        a.Observe(10, 51, tv::Kind::Evade, 5.1);
        a.Observe(11, 51, tv::Kind::Evade, 5.2); // same pointer after load is a different context
        CHECK(a.phase == tv::ActionPhase::Cancelled && a.action == 0);
        a.End(10, 51, false, 5.3);
        CHECK(a.phase == tv::ActionPhase::Cancelled);
        CHECK(std::string(tv::Label(tv::Kind::Ladder)) == "Use ladder");
        CHECK(std::string(tv::Label(tv::Kind::LadderGrip)) == "Grip ladder" && !tv::IsLadder(tv::Kind::LadderGrip));
    }
    TestDoubleTap();
    // Scene entry on the second press cannot use the previous on-foot sample to authorize it.
    {
        tv::PressTracker p;
        p.Step(At(0.0, false));
        CHECK(p.Step(At(0.05, true)) == tv::Tap::First);
        p.Step(At(0.1, false));
        auto seated = At(0.15, true);
        seated.authoredSeated = true;
        CHECK(p.Step(seated) == tv::Tap::Other);
        CHECK(p.Last().why == tv::PressWhy::AuthoredSeated);
        CHECK(tv::Judge(p, 0.15).why == tv::CommitWhy::NotFresh);
        p.Step(At(0.2, false));
        CHECK(p.Step(At(0.25, true)) == tv::Tap::First);
    }
    // A menu/seat interruption between taps consumes the pending first tap even without a button edge.
    for (bool seat : {false, true}) {
        tv::PressTracker p;
        p.Step(At(0.0, false));
        p.Step(At(0.05, true));
        p.Step(At(0.1, false));
        auto interrupted = At(0.12, false);
        interrupted.authoredSeated = seat;
        interrupted.menuOpen = !seat;
        p.Step(interrupted);
        p.Step(At(0.14, false));
        CHECK(p.Step(At(0.16, true)) == tv::Tap::First);
    }
    {
        tv::PressTracker p;
        p.Step(At(0.0, false));
        p.Step(At(0.05, true));
        p.Step(At(0.1, false));
        CHECK(p.Step(At(0.15, true)) == tv::Tap::Double);
        auto seated = At(0.16, true);
        seated.authoredSeated = true;
        p.Step(seated); // no new button edge, but the pending double cannot survive the scene
        CHECK(tv::Judge(p, 0.16).why == tv::CommitWhy::NotFresh);
    }
    // A native 90-degree turn must not rotate the player's view at action end.
    // The accumulated basis survives recovery; later player turns remain one-for-one.
    {
        tv::AuthoredYaw yaw;
        yaw.Begin(20);
        CHECK(Near(yaw.Update(110, true), 20));
        CHECK(Near(yaw.Offset(), -90));
        CHECK(Near(yaw.Update(110, false), 20));
        CHECK(!yaw.Holding());
        CHECK(Near(yaw.Update(140, false), 50));
        yaw.Begin(140); // another authored action starts from the already corrected basis
        CHECK(Near(yaw.Update(50, true), 50));
        CHECK(Near(yaw.Update(50, false), 50));
        yaw.Reset(); // explicit new scene/reference space
        CHECK(Near(yaw.Update(75, false), 75));
    }
    {
        tv::AuthoredYaw yaw;
        yaw.Begin(170);
        CHECK(Near(yaw.Update(-175, true), 170));
        CHECK(Near(yaw.Offset(), -15));
        CHECK(Near(yaw.Update(-175, false), 170));
        CHECK(Near(yaw.Update(-165, false), 180));
    }
    {
        tv::Presentation p;
        p.flags = tv::kPresentationActive;
        p.sceneGeneration = 5; p.timeMs = 1000; p.sessions = 2; p.recenters = 7; p.yawOffsetUU = -16384;
        CHECK(tv::PresentationFresh(p, 1100, 7, 2));
        CHECK(!tv::PresentationFresh(p, 1101, 7, 2));
        CHECK(!tv::PresentationFresh(p, 999, 7, 2));
        CHECK(!tv::PresentationFresh(p, 1000, 8, 2));
        CHECK(!tv::PresentationFresh(p, 1000, 7, 3));
        p.flags |= 4;
        CHECK(!tv::PresentationFresh(p, 1000, 7, 2));
        p.flags = tv::kPresentationActive; p.yawOffsetUU = 32769;
        CHECK(!tv::PresentationFresh(p, 1000, 7, 2));
        p.yawOffsetUU = 0; p.version = 0;
        CHECK(!tv::PresentationFresh(p, 1000, 7, 2));
        p.version = tv::kPresentationVersion; --p.size;
        CHECK(!tv::PresentationFresh(p, 1000, 7, 2));
    }
    TestJudge();
    TestMoveRecord();
    TestLevelView();
    TestMask();
    TestCue();
    TestClimbRoute();
    TestClimbHands();
    TestClimbFromTop();
    TestClimbPace();
    TestClimbPhase();
    TestDip();
    std::printf("traversal tests: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
