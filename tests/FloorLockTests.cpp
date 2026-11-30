// SPDX-License-Identifier: MIT
#include "core/vr/FloorLock.hpp"
#include "core/vr/CombatStance.hpp"
#include "core/vr/HostView.hpp"
#include "core/vr/Calibration.hpp"
#include "core/ik/BodyScale.hpp"
#include "engine/XrToUnreal.hpp"

#include <Windows.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>

namespace {
namespace fl = mevr::vr::floor_lock;
namespace floor = mevr::vr::floor;
int gFailures = 0;
void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/FloorLockTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)
bool Close(double a, double b) { return std::abs(a - b) < 1e-8; }
fl::Context Ordinary() {
    fl::Context c;
    c.world = c.firstPerson = true;
    c.pawn = {true, true, false, true, true, 1234.0, 1000};
    return c;
}
floor::State Sample(float height = 1.845f) {
    floor::State s;
    s.valid = true;
    s.eyeHeight = height;
    s.source = floor::Source::Stage;
    s.timeMs = 1000;
    return s;
}
}

int RunFloorLockTests() {
    namespace cal = mevr::vr::calibration;
    using Position = cal::PlayPosition;
    CHECK(cal::ParsePosition("") == Position::Standing); // old calibration
    CHECK(cal::ParsePosition("future-value") == Position::Standing);
    CHECK(cal::ParsePosition(" SeAtEd ") == Position::Seated);
    CHECK(cal::PhysicalCrouch(Position::Standing, true));
    CHECK(!cal::PhysicalCrouch(Position::Standing, false));
    CHECK(!cal::PhysicalCrouch(Position::Seated, true));
    CHECK(!cal::PhysicalCrouch(Position::Seated, false));
    CHECK(!cal::CrouchFromHeights(1.84, 1.05, 0.5, 0.35, Position::Seated));
    CHECK(cal::CrouchFromHeights(1.84, 1.05).has_value()); // standing thresholds unchanged
    CHECK(cal::StandingEye(Position::Seated, 1.84, 1.67) == 1.84); // earlier standing/entered value wins
    CHECK(cal::StandingEye(Position::Seated, std::nullopt, 1.67) == 1.67); // no shrinking to the chair
    CHECK(cal::StandingEye(Position::Seated, NAN, 1.67) == 1.67);
    CHECK(cal::StandingEye(Position::Seated, -1.0, 1.67) == 1.67);
    CHECK(!cal::StandingEye(Position::Seated, std::nullopt, NAN)); // wait for actual Shepard, no guessed height
    CHECK(!cal::StandingEye(Position::Standing, std::nullopt, 1.67)); // standing still learns its own STAGE ref
    CHECK(cal::StandingEye(Position::Standing, 1.84, 1.67) == 1.84);
    // A saved Shepard answers at once; this run still measures and its value replaces the seed; another skeleton drops it.
    fl::StandingReference seededReference;
    seededReference.Seed(7, 1.70);
    CHECK(seededReference.Seeded() && seededReference.Shepard() && Close(*seededReference.Shepard(), 1.70));
    CHECK(!seededReference.Measured());
    seededReference.Feed(7, false, false, true, 1.80, 1.66, 0.05);
    CHECK(seededReference.Shepard() && Close(*seededReference.Shepard(), 1.70)); // the seed stands while measuring
    for (int i = 0; i < 24; ++i) seededReference.Feed(7, false, false, true, 1.80, 1.66, 0.05);
    CHECK(seededReference.Measured() && Close(*seededReference.Measured(), 1.66));
    CHECK(Close(*seededReference.Shepard(), 1.66) && seededReference.Player() && Close(*seededReference.Player(), 1.80));
    seededReference.Seed(7, 1.90);
    CHECK(Close(*seededReference.Shepard(), 1.66)); // a seed never overrides this run's measurement
    seededReference.Feed(8, false, false, true, 1.80, 1.66, 0.05);
    CHECK(!seededReference.Shepard() && !seededReference.Seeded()); // a new skeleton starts over
    fl::StandingReference badSeed;
    badSeed.Seed(7, 3.0);
    CHECK(!badSeed.Shepard() && !badSeed.Seeded());
    fl::StandingReference seatedSeed; // seated: the seed is used and replaced the same way, the player never learned
    seatedSeed.Seed(9, 1.70);
    for (int i = 0; i < 24; ++i) seatedSeed.Feed(9, false, false, true, 0.65, 1.67, 0.05, true);
    CHECK(seatedSeed.Measured() && Close(*seatedSeed.Shepard(), 1.67) && !seatedSeed.Player());

    fl::StandingReference seatedReference;
    for (int i = 0; i < 24; ++i) seatedReference.Feed(1, false, false, true, 0.65, 1.67, 0.05, true);
    CHECK(!seatedReference.Player()); // seated-only players never supply a standing STAGE height
    CHECK(seatedReference.Shepard() && Close(*seatedReference.Shepard(), 1.67));
    auto const seatedHeight = cal::StandingEye(Position::Seated, std::nullopt, seatedReference.Shepard());
    CHECK(mevr::ik::body_scale::Factor(*seatedHeight, *seatedReference.Shepard(), 1.0) == 1.0);

    cal::SeatedMotion motion;
    CHECK(motion.Eye(Position::Seated, 1.67, 1.1, 0.0, 1, 0) == 1.67);
    auto const lowered = motion.Eye(Position::Seated, 1.67, 0.9, -0.2, 1, 0);
    CHECK(lowered && Close(*lowered, 1.47)); // live lowering stays 1:1, never a new body scale
    auto seated = Ordinary();
    seated.pawn.seated = true;
    auto const translated = fl::Correct(seated, Sample(0.9f), 1000, 1355, -74.5, 100, lowered);
    CHECK(translated.active && Close(translated.centreZ, seated.pawn.floorZ + 147.0));
    seated.heightOffsetM = 0.12;
    auto const raised = fl::Correct(seated, Sample(0.9f), 1000, 1355, -74.5, 100, lowered);
    CHECK(raised.active && Close(raised.centreZ - translated.centreZ, 12.0));
    CHECK(Close(raised.correction - translated.correction, 12.0));
    // A manual delta is reapplied, never accumulated; no-floor seated tracking uses the same delta.
    CHECK(Close(fl::Correct(seated, {}, 1000, 1355, -74.5, 100, lowered).centreZ, raised.centreZ));
    CHECK(Close(fl::Correct(seated, {}, 1000, 1355, -74.5, 100, lowered).centreZ, raised.centreZ));
    seated.heightOffsetM = 0.0;
    CHECK(Close(fl::Correct(seated, {}, 1000, 1355, -74.5, 100, lowered).centreZ, translated.centreZ));
    auto trimmedStanding = Ordinary();
    auto const standingBase = fl::Correct(trimmedStanding, Sample(), 1000, 1300, 0, 100);
    trimmedStanding.heightOffsetM = -0.08;
    CHECK(Close(fl::Correct(trimmedStanding, Sample(), 1000, 1300, 0, 100).centreZ, standingBase.centreZ - 8));
    trimmedStanding.heightOffsetM = NAN;
    CHECK(Close(fl::Correct(trimmedStanding, Sample(), 1000, 1300, 0, 100).centreZ, standingBase.centreZ));
    trimmedStanding.heightOffsetM = 50;
    CHECK(Close(fl::Correct(trimmedStanding, Sample(), 1000, 1300, 0, 100).centreZ, standingBase.centreZ + 50));
    trimmedStanding.menu = true;
    CHECK(!fl::Correct(trimmedStanding, Sample(), 1000, 1300, 0, 100).active);
    CHECK(!fl::Correct(seated, Sample(0.9f), 1000, 1355, -74.5, 100).active); // never use low floor as standing
    CHECK(motion.Eye(Position::Seated, 1.67, 0.9, 0.0, 1, 1) == 1.67); // recenter seated neutral
    CHECK(motion.Eye(Position::Seated, 1.67, 1.2, 0.0, 2, 1) == 1.67); // new session
    CHECK(motion.Eye(Position::Seated, 1.84, std::nullopt, 0.0, 2, 1) == 1.84); // no-floor fallback
    auto const noFloor = motion.Eye(Position::Seated, 1.84, std::nullopt, 0.1, 2, 1);
    CHECK(noFloor && Close(*noFloor, 1.94));
    CHECK(fl::Correct(seated, {}, 1000, 1400, -4.1, 100, noFloor).active);
    seated.menu = true;
    CHECK(!fl::Correct(seated, {}, 1000, 1400, -4.1, 100, noFloor).active);
    CHECK(!motion.Eye(Position::Standing, 1.84, 1.2, 0.0, 2, 1));
    CHECK(motion.Eye(Position::Seated, 1.67, 1.0, 0.0, 2, 1) == 1.67); // position change resets neutral
    motion.Reset();
    CHECK(!motion.Eye(Position::Seated, std::nullopt, 1.1, 0.0, 1, 0)); // neutral before Shepard reference ready
    CHECK(motion.Eye(Position::Seated, 1.67, 1.0, -0.1, 1, 0) &&
        Close(*motion.Eye(Position::Seated, 1.67, 1.0, -0.1, 1, 0), 1.57));

    // Review context#1: rebuilding a corrected view cannot renew the source XR sample's age.
    namespace hv = mevr::vr::host_view;
    hv::State view;
    view.valid = true;
    std::uint64_t const sampledAt = GetTickCount64() - 1000;
    for (int i = 0; i < 10; ++i) {
        hv::Publish(view, sampledAt);
        CHECK(!hv::Latest().valid);
        CHECK(hv::Latest().timeMs == sampledAt);
    }
    hv::Publish(view);
    CHECK(hv::Latest().valid);
    hv::Reset();
    CHECK(!hv::Latest().valid && hv::Latest().timeMs == 0);
    // Regression: mode 7 renders the held camera without a fresh floor correction. Its base must carry the
    // on-foot centre, while IK still maps the captured frame there. Include pitch/roll and a changed capture rotation.
    for (auto const rotation : {mevr::engine::UnrealRotation{}, {5200, 16000, -2400}, {-7000, -10000, 3300}}) {
        auto const basis = mevr::engine::ToBasis(rotation);
        hv::State foot;
        foot.valid = foot.centreValid = foot.floorLocked = true;
        foot.pawnFloorZ = 1000;
        foot.centreZ = 1187.9;
        foot.offsetForward = -33.7f;
        foot.offsetRight = 1.7f;
        foot.offsetUp = -4.1f;
        double const raw = 1160;
        double const common = basis.right.z * foot.offsetRight + basis.up.z * foot.offsetUp + basis.forward.z * foot.offsetForward;
        double const heldBase = hv::HoldBaseZ(foot, raw, basis.right.z, basis.up.z, basis.forward.z);
        auto menu = Ordinary();
        menu.pawn.onFoot = false; // FloorLockSample in mode 7
        auto const held = fl::Correct(menu, Sample(), 1000, heldBase, common, 100);
        CHECK(!held.active && held.correction == 0);
        CHECK(Close(held.centreZ, foot.centreZ)); // render eye == captured IK eye; no doubled correction
        auto const old = fl::Correct(menu, Sample(), 1000, raw, common, 100);
        CHECK(std::abs(old.centreZ - foot.centreZ) > 1.0); // the reported high arms, relative to the lower camera
        foot.floorLocked = false;
        CHECK(Close(hv::HoldBaseZ(foot, raw, basis.right.z, basis.up.z, basis.forward.z), raw));
        foot.floorLocked = true;
        foot.valid = false;
        CHECK(Close(hv::HoldBaseZ(foot, raw, basis.right.z, basis.up.z, basis.forward.z), raw));
    }
    auto c = Ordinary();
    auto s = Sample();
    // The real camera chain: animated hook bone + mode hook - rotated mode offset, then Halcyon's framing + recentered lean.
    // Shipped framing: up -0.082 * 50 = -4.1 uu, not -8.2. Pitch can project forward framing into vertical motion.
    for (double units : {50.0, 100.0, 120.0}) {
        for (double recenterHeight : {0.8, 1.3, 1.845, 2.05}) {
            for (double boneZ : {c.pawn.floorZ + 55.0, c.pawn.floorZ + 78.0, c.pawn.floorZ + 97.0}) {
                for (double pitch : {-0.7, 0.0, 0.5}) {
                    for (double modeUp : {25.1, 51.0, 96.0}) {
                        double const raw = boneZ + 120.0 - (-50.1 * std::sin(pitch) + modeUp * std::cos(pitch));
                        double const common = (-50.0 * 0.674) * std::sin(pitch) +
                            (-4.1 + units * (s.eyeHeight - recenterHeight)) * std::cos(pitch);
                        auto const result = fl::Correct(c, s, 1000, raw, common, units);
                        CHECK(result.active);
                        CHECK(Close((raw + common + result.correction - c.pawn.floorZ) / units, s.eyeHeight));
                        // A pitched/rolled eye pair's vertical offsets may be nonzero; common correction preserves the full separation.
                        double const eyeL = raw + common - 1.2;
                        double const eyeR = raw + common + 1.2;
                        CHECK(Close((eyeR + result.correction) - (eyeL + result.correction), eyeR - eyeL));
                        CHECK(Close(((eyeL + result.correction + eyeR + result.correction) * 0.5 - c.pawn.floorZ) / units, s.eyeHeight));
                        double const separationBefore = std::hypot(6.4, eyeR - eyeL);
                        CHECK(Close(std::hypot(6.4, (eyeR + result.correction) - (eyeL + result.correction)), separationBefore));
                        // Held world cameras carry the centre minus common framing; adding framing once recovers the same eye.
                        double const heldBase = result.centreZ - common;
                        CHECK(Close(heldBase + common, result.centreZ));
                    }
                }
            }
        }
    }
    auto off = [&](fl::Context const& gated) {
        auto const result = fl::Correct(gated, s, 1000, 1400.0, -4.1, 100.0);
        CHECK(!result.active && result.correction == 0.0 && result.centreZ == 1395.9);
    };
    c.enabled = false; off(c); c = Ordinary(); // setting 0: old behaviour, including framing
    c.pawn.onFoot = false; off(c); c = Ordinary(); // Mako and every non-on-foot mode
    c.pawn.pawn = false; off(c); c = Ordinary();
    c.pawn.cover = true; off(c); c = Ordinary();
    c.firstPerson = false; off(c); c = Ordinary(); // K
    c.cutscene = true; off(c); c = Ordinary();
    c.screen = true; off(c); c = Ordinary(); // 3D screen
    c.frontEnd = true; off(c); c = Ordinary();
    c.galaxyCamera = true; off(c); c = Ordinary(); // galaxy's own scene camera
    c.menu = true; off(c); c = Ordinary();
    c.world = false; off(c); c = Ordinary(); // flat screens, missing tracking
    c.pawn.cameraOwned = false; off(c); c = Ordinary(); // scope, director, unknown mode
    c.pawn.floorValid = false; off(c); c = Ordinary();
    c.pawn.timeMs = 749; off(c); c = Ordinary();
    c.pawn.floorZ = std::numeric_limits<double>::quiet_NaN(); off(c); c = Ordinary();
    for (auto source : {floor::Source::None, static_cast<floor::Source>(99)}) {
        s.source = source;
        CHECK(!fl::Correct(c, s, 1000, 1400, 0, 100).active);
    }
    s = Sample(); s.valid = false; CHECK(!fl::Correct(c, s, 1000, 1400, 0, 100).active);
    s = Sample(); s.timeMs = 749; CHECK(!fl::Correct(c, s, 1000, 1400, 0, 100).active);
    s = Sample(); s.timeMs = 1001; CHECK(!fl::Correct(c, s, 1000, 1400, 0, 100).active);
    for (float bad : {0.0f, -1.0f, 4.0f, std::numeric_limits<float>::quiet_NaN()}) {
        s = Sample(bad); CHECK(!fl::Correct(c, s, 1000, 1400, 0, 100).active);
    }
    s = Sample(); s.source = floor::Source::LocalFloor;
    CHECK(fl::Correct(c, s, 1250, 1400, 0, 100).active);
    CHECK(!fl::Correct(c, s, 1251, 1400, 0, 100).active);
    CHECK(!fl::Correct(c, s, 1000, 1400, 0, 0).active);
    CHECK(!fl::Correct(c, s, 1000, NAN, 0, 100).active);

    // constantEye's horizontal position is unaffected: the lock returns only a world Z correction.
    namespace cs = mevr::vr::combat_stance;
    auto const eye = cs::ExploreEye({0, 0, 120}, {-50.1, 0, 25.1});
    CHECK(Close(eye.x, 50.1) && Close(eye.y, 0.0));
    CHECK(cs::ConstantEyeApplies("SFXCameraMode_CombatCrouch", "Crouch", true));

    fl::StandingReference standing;
    for (int i = 0; i < 20; ++i) {
        standing.Feed(1, true, false, true, 1.1, 1.2, 0.05);
        standing.Feed(1, false, true, true, 1.845, 1.2, 0.05);
        standing.Feed(1, false, false, false, 1.845, 1.5, 0.05);
    }
    CHECK(!standing.Player() && !standing.Shepard());
    for (int i = 0; i < 24; ++i) standing.Feed(1, false, false, true, 1.845, 1.665, 0.05);
    CHECK(standing.Player() && Close(*standing.Player(), 1.845));
    CHECK(standing.Shepard() && Close(*standing.Shepard(), 1.665));
    auto const target = mevr::ik::body_scale::Factor(*standing.Player(), *standing.Shepard(), 1.0);
    CHECK(target && Close(*target, 1.845 / 1.665));
    auto const tall = fl::Correct(c, Sample(), 1000, 1400, -4.1, 100);
    auto const low = fl::Correct(c, Sample(1.1f), 1000, 1355, -74.5, 100); // physical crouch AND synthetic game drop
    CHECK(Close((tall.centreZ - low.centreZ) / 100.0, static_cast<double>(Sample().eyeHeight) - Sample(1.1f).eyeHeight));
    auto const button = fl::Correct(c, Sample(), 1000, 1355, -4.1, 100);
    CHECK(Close(button.centreZ, tall.centreZ)); // button state retained; real head alone controls the view
    for (int i = 0; i < 100; ++i) {
        standing.Feed(1, true, false, true, 1.1, 1.2, 0.05);
        standing.Feed(1, false, true, true, 1.845, 1.2, 0.05);
        standing.Feed(1, false, false, true, 2.0, 1.75, 0.05); // idle animation/recenter never chases a settled target
    }
    CHECK(mevr::ik::body_scale::Factor(*standing.Player(), *standing.Shepard(), 1.0) == target);
    standing.Feed(2, true, true, true, 1.1, 1.2, 0.05);
    CHECK(!standing.Shepard()); // another skeleton needs its own standing sample

    // A traversal move (ME2's vault): the pawn's floor is held where it stood below the game's camera on the tick before the
    // move began, so the eye follows the camera, not the pawn's steps, and the headset's eye height still counts; after the
    // move the hold lasts until the camera has settled back over the pawn (within 2 cm), past 1.5 s it eases at 0.5 m/s.
    // No move: every result passes through untouched.
    {
        std::uint64_t now = 1000;
        auto Near = [](double a, double b) { return std::abs(a - b) < 1e-4; };  // float eye heights
        auto at = [&](double floorZ, double rawZ, double commonZ = 0.0, float eyeM = 1.845f) {
            fl::Context k = Ordinary();
            k.pawn.floorZ = floorZ;
            k.pawn.timeMs = now;
            auto s = Sample(eyeM);
            s.timeMs = now;
            return fl::Correct(k, s, now, rawZ, commonZ, 100);
        };
        auto in = [&](fl::Result const& fresh, bool moving, double floorZ, double rawZ, double commonZ = 0.0, bool eligible = true) {
            fl::MoveInput m;
            m.fresh = fresh;
            m.moving = moving;
            m.eligible = eligible;
            m.rawCameraZ = rawZ;
            m.commonWorldZ = commonZ;
            m.floorZ = floorZ;
            m.unitsPerMeter = 100.0;
            m.nowMs = now;
            return m;
        };
        fl::MoveHold hold;
        auto const standingFresh = at(1000.0, 1172.0);  // the game's eye 1.72 m up, the player's 1.845: +12.5
        auto const before = hold.Step(in(standingFresh, false, 1000.0, 1172.0));
        CHECK(before.active && Near(before.correction, standingFresh.correction) && Near(before.centreZ, standingFresh.centreZ));
        CHECK(!hold.Holding());
        // The move begins; the pawn steps up 90 units at once while the game's camera rises 20.
        now += 100;
        auto const stepFresh = at(1090.0, 1192.0);
        CHECK(Near(stepFresh.centreZ - standingFresh.centreZ, 90.0));  // what the eye did without the hold
        auto const held = hold.Step(in(stepFresh, true, 1090.0, 1192.0));
        CHECK(hold.State() == fl::MoveHold::Phase::Moving && held.active);
        CHECK(Near(held.centreZ - before.centreZ, 20.0));  // the eye rides the camera
        CHECK(Near(held.correction, standingFresh.correction));
        CHECK(Near(hold.FloorGap(), -172.0));
        // The player ducks 0.3 m mid-move: the live eye height still counts.
        now += 10;
        auto const ducked = hold.Step(in(at(1090.0, 1192.0, 0.0, 1.545f), true, 1090.0, 1192.0));
        CHECK(Near(ducked.centreZ, held.centreZ - 30.0));
        now += 10;
        hold.Step(in(stepFresh, true, 1090.0, 1192.0));
        // Mid-move the fresh solve may fail (cover, camera mode): the hold stands, with the last eye height.
        now += 10;
        auto const blind = hold.Step(in(fl::Result{false, 0.0, 1210.0}, true, 1090.0, 1210.0));
        CHECK(blind.active && Near(blind.centreZ, 1210.0 - 172.0 + 184.5));
        // The common framing term moves with the view; the eye's centre doesn't take it (as in Correct), the correction does.
        now += 10;
        auto const framed = hold.Step(in(at(1090.0, 1192.0, -4.1), true, 1090.0, 1192.0, -4.1));
        CHECK(Near(framed.centreZ, held.centreZ) && Near(framed.correction, held.correction + 4.1));
        // The move ends with the pawn level again and the game's camera still 52 units high: held while it settles.
        now += 10;
        auto const ended = hold.Step(in(at(1000.0, 1224.0), false, 1000.0, 1224.0));
        CHECK(hold.State() == fl::MoveHold::Phase::Settling && ended.active);
        CHECK(Near(ended.centreZ, 1224.0 - 172.0 + 184.5) && Near(hold.SettleGap(), -52.0));
        now += 200;
        auto const settling = hold.Step(in(at(1000.0, 1180.0), false, 1000.0, 1180.0));
        CHECK(hold.Holding() && Near(settling.centreZ, 1180.0 - 172.0 + 184.5));
        // Within 2 cm of its place over the pawn: released, the eye's step 1.5 units.
        now += 200;
        auto const landedFresh = at(1000.0, 1173.5);
        auto const landed = hold.Step(in(landedFresh, false, 1000.0, 1173.5));
        CHECK(!hold.Holding() && !hold.Eased() && Near(landed.centreZ, landedFresh.centreZ));
        CHECK(std::abs(landed.centreZ - (1173.5 - 172.0 + 184.5)) <= 2.0);  // the release's step
        // A camera that never comes back (30 units high): held for 1.5 s, then eased at 0.5 m/s, 5 units a 0.1 s tick.
        now += 100;
        hold.Step(in(at(1000.0, 1172.0), false, 1000.0, 1172.0));
        now += 100;
        hold.Step(in(at(1090.0, 1192.0), true, 1090.0, 1192.0));
        now += 100;
        auto const high = at(1000.0, 1202.0);
        auto last = hold.Step(in(high, false, 1000.0, 1202.0));
        CHECK(hold.State() == fl::MoveHold::Phase::Settling && Near(last.centreZ, 1202.0 - 172.0 + 184.5));
        for (int i = 0; i < 14; ++i) {
            now += 100;
            auto const r = hold.Step(in(high, false, 1000.0, 1202.0));
            CHECK(hold.Holding() && Near(r.centreZ, last.centreZ));  // 1.4 s: still waiting
            last = r;
        }
        bool released = false;
        for (int i = 0; i < 10 && !released; ++i) {
            now += 100;
            auto const r = hold.Step(in(high, false, 1000.0, 1202.0));
            CHECK(std::abs(r.centreZ - last.centreZ) <= 5.0 + 1e-9);
            released = !hold.Holding();
            last = r;
        }
        CHECK(released && Near(last.centreZ, high.centreZ));
        // Not eligible (the lock off, a menu): released at once, nothing held over.
        now += 100;
        hold.Step(in(standingFresh, false, 1000.0, 1172.0));
        now += 100;
        hold.Step(in(stepFresh, true, 1090.0, 1192.0));
        CHECK(hold.Holding());
        now += 100;
        auto const ineligible = hold.Step(in(fl::Result{false, 0.0, 1172.0}, true, 1000.0, 1172.0, 0.0, false));
        CHECK(!hold.Holding() && !ineligible.active);
        // A move that begins while the lock was not on has nothing to hold, not even once the lock comes on mid-move.
        fl::MoveHold cold;
        now += 100;
        auto const none = cold.Step(in(fl::Result{false, 0.0, 1172.0}, true, 1000.0, 1172.0));
        CHECK(!cold.Holding() && !none.active);
        now += 10;
        auto const late = cold.Step(in(stepFresh, true, 1090.0, 1192.0));
        CHECK(!cold.Holding() && Near(late.centreZ, stepFresh.centreZ));
        now += 10;
        cold.Step(in(standingFresh, false, 1000.0, 1172.0));
        now += 10;
        cold.Step(in(stepFresh, true, 1090.0, 1192.0));
        CHECK(cold.Holding());  // the next move does
    }

    // A held world view's height is the floor lock's on foot (research/69 item 50, the owner's rule of 2026-11-30): the floor under
    // Shepard plus the live STAGE eye every frame, whatever the held place's own height (an opening from his head bone, a cut's
    // re-hold, a ride); seated, it is the seat's; the broken run's (no lock) is the held place plus the head's offsets.
    {
        auto heldAt = [](double floorZ, fl::HeldStand stand = fl::HeldStand::Shepard, bool lock = true) {
            fl::Context k;
            k.world = false;  // a conversation (mode 5) or a moment (mode 6): never the ordinary on-foot world
            k.view = true;
            k.firstPerson = true;
            k.pawn.pawn = true;
            k.pawn.onFoot = false;
            k.pawn.floorValid = true;
            k.pawn.floorZ = floorZ;
            k.pawn.timeMs = 1000;
            k.pawn.heldStand = static_cast<std::uint8_t>(stand);
            k.pawn.heldLock = lock;
            return k;
        };
        auto Near = [](double a, double b) { return std::abs(a - b) < 1e-3; };  // float eye heights
        // The stands, in one place: shown and standing at him, apart while the view walks alone, nothing seated or not shown.
        CHECK(fl::StandFor({true, false, false}) == fl::HeldStand::Shepard);
        CHECK(fl::StandFor({true, false, true}) == fl::HeldStand::Apart);
        CHECK(fl::StandFor({true, true, false}) == fl::HeldStand::None);
        CHECK(fl::StandFor({true, true, true}) == fl::HeldStand::None);
        CHECK(fl::StandFor({false, false, false}) == fl::HeldStand::None);
        // The replayed heights (the owner's calibrated 1.973 m, a 1.60 m player, the null driver's 1.7526): the eyes there over his
        // floor at every held place's height (his head bone 0.7 m high or low, the hearing's pose) and with the head's offsets.
        for (float eyeM : {1.973f, 1.60f, 1.7526f}) {
            for (double units : {50.0, 100.0}) {
                for (double raw : {1000.0 + units * 1.0, 1000.0 + units * 1.9, 1000.0 + units * 2.6}) {
                    for (double common : {-4.1, 0.0, 22.5}) {
                        auto const r = fl::Correct(heldAt(1000.0), Sample(eyeM), 1000, raw, common, units);
                        CHECK(r.active && r.held);
                        CHECK(Near((r.centreZ - 1000.0) / units, eyeM));
                        CHECK(Close(raw + common + r.correction, r.centreZ));
                        // The mod's half: the held place at HeldBaseZ draws the same eyes with no correction to make.
                        auto const base = fl::HeldBaseZ(1000.0, eyeM, units, common);
                        CHECK(base && Near(*base + common, r.centreZ));
                        CHECK(Near(fl::Correct(heldAt(1000.0), Sample(eyeM), 1000, *base, common, units).correction, 0.0));
                    }
                }
            }
        }
        // A physical crouch (a 0.45 m squat from 1.60 m): the eyes go down 0.45 m with the head, as on foot.
        auto const upright = fl::Correct(heldAt(1000.0), Sample(1.60f), 1000, 1180.0, 0.0, 100.0);
        auto const squat = fl::Correct(heldAt(1000.0), Sample(1.15f), 1000, 1180.0, -45.0, 100.0);
        CHECK(Near(upright.centreZ - squat.centreZ, 45.0));
        CHECK(Near((squat.centreZ - 1000.0) / 100.0, 1.15));
        // A ride of 2.33 m (the council chamber's): the floor under him rises tick by tick and the eyes keep their height over it
        // whatever the held place does (carried along, or left behind).
        for (int i = 0; i <= 30; ++i) {
            double const floorZ = 1000.0 + 233.0 * i / 30.0;
            for (double raw : {1180.0, 1180.0 + 233.0 * i / 30.0}) {
                auto const r = fl::Correct(heldAt(floorZ), Sample(1.60f), 1000, raw, 0.0, 100.0);
                CHECK(r.active && Near(r.centreZ, floorZ + 160.0));
            }
        }
        // A cut that re-holds (the follower's jump of his head bone, 0.88 m and 0.4 m up): the eyes don't move.
        auto const beforeCut = fl::Correct(heldAt(1000.0), Sample(1.60f), 1000, 1170.0, 3.0, 100.0);
        auto const afterCut = fl::Correct(heldAt(1000.0), Sample(1.60f), 1000, 1210.0, 3.0, 100.0);
        CHECK(Near(beforeCut.centreZ, afterCut.centreZ));
        // Apart from him (the view walking to his mark): the floor given is the player's own place's.
        auto const apart = fl::Correct(heldAt(1040.0, fl::HeldStand::Apart), Sample(1.60f), 1000, 1300.0, 0.0, 100.0);
        CHECK(apart.active && apart.held && Near(apart.centreZ, 1200.0));
        // The seat untouched: no stand while seated, so the held place and the head's offsets as before (the seat's eye).
        auto const seat = fl::Correct(heldAt(1000.0, fl::HeldStand::None), Sample(1.60f), 1000, 1105.0, 2.0, 100.0);
        CHECK(!seat.active && !seat.held && seat.correction == 0.0 && Close(seat.centreZ, 1107.0));
        // The broken run (`mevr convo eyeheight old`): the stand is said, the lock off: nothing corrected.
        auto const old = fl::Correct(heldAt(1000.0, fl::HeldStand::Shepard, false), Sample(1.60f), 1000, 1230.0, 2.0, 100.0);
        CHECK(!old.active && Close(old.centreZ, 1232.0));
        // Gates: no drawn world view, a menu, the lock disabled, a stale pawn sample, no floor, no STAGE eye: nothing.
        auto gate = [&](fl::Context const& k, floor::State const& s2 = Sample(1.60f)) {
            return !fl::Correct(k, s2, 1000, 1230.0, 0.0, 100.0).active;
        };
        auto k = heldAt(1000.0); k.view = false; CHECK(gate(k));
        k = heldAt(1000.0); k.menu = true; CHECK(gate(k));
        k = heldAt(1000.0); k.enabled = false; CHECK(gate(k));
        k = heldAt(1000.0); k.pawn.timeMs = 700; CHECK(gate(k));
        k = heldAt(1000.0); k.pawn.floorValid = false; CHECK(gate(k));
        k = heldAt(1000.0); k.pawn.heldStand = 7; CHECK(gate(k));
        floor::State none = Sample(1.60f); none.valid = false; CHECK(gate(heldAt(1000.0), none));
        // The held word wins over the on-foot gates (a moment under a matinee's camera on foot): the held floor, Result::held.
        auto both = Ordinary();
        both.view = true;
        both.pawn.heldStand = static_cast<std::uint8_t>(fl::HeldStand::Apart);
        both.pawn.heldLock = true;
        both.pawn.floorZ = 900.0;
        auto const wins = fl::Correct(both, Sample(1.60f), 1000, 1400.0, 0.0, 100.0);
        CHECK(wins.active && wins.held && Near(wins.centreZ, 1060.0));
        CHECK(!fl::Correct(Ordinary(), Sample(1.60f), 1000, 1400.0, 0.0, 100.0).held);  // on foot is not held
        // HeldBaseZ refuses what the lock would.
        CHECK(!fl::HeldBaseZ(1000.0, 0.1, 100.0, 0.0) && !fl::HeldBaseZ(1000.0, 2.8, 100.0, 0.0));
        CHECK(!fl::HeldBaseZ(NAN, 1.6, 100.0, 0.0) && !fl::HeldBaseZ(1000.0, 1.6, 0.0, 0.0) && !fl::HeldBaseZ(1000.0, 1.6, 100.0, NAN));

        // The measure: a stretch of held frames, its largest error, the error's steps over 3 cm and the floor's steps apart.
        fl::HeldWatch watch;
        auto frame = [](double centreZ, double floorZ, double eyeM, std::uint64_t ms, fl::HeldStand stand = fl::HeldStand::Shepard) {
            fl::HeldFrame f;
            f.stand = stand;
            f.lock = true;
            f.centreZ = centreZ;
            f.floorZ = floorZ;
            f.eyeM = eyeM;
            f.unitsPerMeter = 100.0;
            f.ms = ms;
            return f;
        };
        auto n = watch.Feed(frame(1190.0, 1000.0, 1.60, 100));  // 0.30 m high: the old opening's head bone
        CHECK(n.began && Near(n.errorM, 0.30) && Near(n.overFloorM, 1.90) && watch.On());
        n = watch.Feed(frame(1188.0, 1000.0, 1.60, 111));       // eased 2 cm: not over 3 cm
        CHECK(!n.jump && Near(n.stepM, -0.02));
        n = watch.Feed(frame(1160.0, 1000.0, 1.60, 122));       // a cut re-held 28 cm lower: a jump
        CHECK(n.jump && Near(n.stepM, -0.28) && !n.floorStep);
        n = watch.Feed(frame(1393.0, 1233.0, 1.60, 133));       // the floor rose 2.33 m and the eyes with it: a floor step, no jump
        CHECK(!n.jump && n.floorStep && Near(n.floorStepM, 2.33) && Near(n.errorM, 0.0));
        n = watch.Feed(frame(1348.0, 1233.0, 1.15, 144));       // a squat: the eye and the view down together
        CHECK(!n.jump && Near(n.errorM, 0.0) && n.eyeStep && Near(n.overStepM, -0.45));  // the view's own step, with the eye
        n = watch.Feed(frame(1348.0, 1233.0, 1.15, 155, fl::HeldStand::Apart));
        CHECK(n.standChanged && !n.jump);
        fl::HeldFrame gone;
        n = watch.Feed(gone);
        CHECK(n.ended && !watch.On());
        CHECK(watch.Stretch().frames == 6 && watch.Stretch().lockedFrames == 6 && watch.Stretch().jumps == 1);
        CHECK(Near(watch.Stretch().maxErrorM, 0.30) && watch.Stretch().maxAtMs == 100 && Near(watch.Stretch().maxStepM, -0.28));
        CHECK(watch.Stretch().floorSteps == 1 && Near(watch.Stretch().maxFloorStepM, 2.33));
        CHECK(watch.Stretch().eyeSteps == 2 && Near(watch.Stretch().maxEyeStepM, -0.45));  // the cut's -0.28 and the squat's
        CHECK(!watch.Feed(gone).ended);  // ended once
        CHECK(watch.Feed(frame(1160.0, 1000.0, 1.60, 200)).began && watch.Stretch().frames == 1);  // a new stretch starts clean
    }
    return gFailures;
}
