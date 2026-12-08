// SPDX-License-Identifier: MIT
// Offline tests for squad placement by an arc (core/vr/SquadPlace): the flight, its segments and reach, the floor test, the
// right B's hold (a blip, a floor, a wall, "on me", held too long, a press held through where it couldn't start), the host's
// latest view.

#include "core/vr/SquadPlace.hpp"
#include "core/vr/SquadMenu.hpp"
#include "core/vr/Calibration.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SquadPlaceTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace sp = mevr::vr::squad_place;

bool Close(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

void TestArc() {
    sp::ArcSettings const s;
    sp::Vec3 const origin{0.0f, 0.0f, 1.3f};
    // Level: it falls 1.3 m in sqrt(2 * 1.3 / g) and has gone speed times that.
    sp::Vec3 const level{1.0f, 0.0f, 0.0f};
    float const fall = std::sqrt(2.0f * 1.3f / s.gravityMS2);
    sp::Vec3 const at = sp::ArcAt(origin, level, fall, s);
    CHECK(Close(at.z, 0.0f));
    CHECK(Close(at.x, s.speedMS * fall));
    CHECK(Close(at.y, 0.0f));
    // The segments start at the origin, are stepS apart in time and stop at maxS.
    sp::ArcSettings wide = s;
    wide.rangeM = 1000.0f;  // the range doesn't cut it short
    std::vector<sp::Vec3> const segments = sp::ArcSegments(origin, level, wide);
    CHECK(Close(segments.front().x, 0.0f) && Close(segments.front().z, 1.3f));
    CHECK(static_cast<int>(segments.size()) == static_cast<int>(std::ceil(s.maxS / s.stepS)) + 1);
    CHECK(Close(segments[1].x, s.speedMS * s.stepS));
    // Aimed up at 45 degrees it flies farther than the range: the segments end just past it.
    float const r = std::sqrt(0.5f);
    sp::ArcSettings shortReach = s;
    shortReach.rangeM = 10.0f;
    std::vector<sp::Vec3> const far = sp::ArcSegments(origin, {r, 0.0f, r}, shortReach);
    float const lastFlat = std::hypot(far.back().x, far.back().y);
    float const beforeFlat = std::hypot(far[far.size() - 2].x, far[far.size() - 2].y);
    CHECK(lastFlat > 10.0f && beforeFlat <= 10.0f);
    // Samples for drawing: the ends are the origin and the time asked for.
    std::vector<sp::Vec3> const samples = sp::ArcSamples(origin, level, fall, 9, s);
    CHECK(samples.size() == 9);
    CHECK(Close(samples.back().x, at.x) && Close(samples.back().z, at.z));
    CHECK(sp::ArcSamples(origin, level, fall, 1, s).size() == 2);
    // Floor: level ground and a gentle slope are floor; a wall, a steep slope and a ceiling aren't.
    CHECK(sp::IsFloor({0.0f, 0.0f, 1.0f}, s));
    CHECK(sp::IsFloor({0.3f, 0.0f, 0.95f}, s));
    CHECK(!sp::IsFloor({1.0f, 0.0f, 0.0f}, s));
    CHECK(!sp::IsFloor({0.8f, 0.0f, 0.6f}, s));
    CHECK(!sp::IsFloor({0.0f, 0.0f, -1.0f}, s));
    // A wall or a ceiling: the drop starts off the surface toward the thrower (2026-12-08: the gate's step riser at 12.85 m).
    std::optional<sp::Vec3> const wall = sp::DropStart({10.0f, 0.0f, 0.2f}, {0.0f, 2.0f, 0.0f});  // an unnormalised normal
    CHECK(wall.has_value());
    CHECK(std::abs(wall->x - 10.0f) < 1e-5f && std::abs(wall->y - 0.3f) < 1e-5f && std::abs(wall->z - 0.2f) < 1e-5f);
    std::optional<sp::Vec3> const ceiling = sp::DropStart({0.0f, 5.0f, 3.0f}, {0.0f, 0.0f, -1.0f}, 0.5f);
    CHECK(ceiling.has_value() && std::abs(ceiling->z - 2.5f) < 1e-5f);
    CHECK(!sp::DropStart({1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}).has_value());
    CHECK(!sp::IsFloor({0.0f, 0.0f, 0.0f}, s));
    CHECK(sp::IsFloor({0.0f, 0.0f, 5.0f}, s));  // not unit: still floor
}

// The arc leaves along the hand's calibrated pointing line: the left hand's is the pistol stance mirrored (2026-12-08, the
// owner's PS VR2: the runtime's aim pose 10 degrees over and 19 to the side of where he points).
void TestPointingLine() {
    namespace cal = mevr::vr::calibration;
    cal::Stance stance;
    stance.valid = true;
    stance.trim = cal::Normalize({-0.471991f, -0.048179f, 0.116533f, 0.872538f});  // the owner's PS VR2 pistol trim
    stance.line = {-0.0382f, 0.0531f, -0.0919f};
    XrPosef right{cal::Normalize({0.30f, 0.20f, -0.10f, 0.92f}), {0.20f, -0.40f, -0.30f}};
    // Its mirror image across the body's YZ plane: the left hand held the same way.
    XrPosef left{{right.orientation.x, -right.orientation.y, -right.orientation.z, right.orientation.w}, {-0.20f, -0.40f, -0.30f}};
    cal::Line const r = cal::PointingLine(right, stance, false);
    cal::Line const l = cal::PointingLine(left, stance, true);
    cal::Line const sight = cal::SightLine(right, stance);
    CHECK(Close(r.direction.x, sight.direction.x) && Close(r.direction.y, sight.direction.y) && Close(r.direction.z, sight.direction.z));
    CHECK(Close(l.direction.x, -r.direction.x) && Close(l.direction.y, r.direction.y) && Close(l.direction.z, r.direction.z));
    CHECK(Close(l.point.x, -r.point.x) && Close(l.point.y, r.point.y) && Close(l.point.z, r.point.z));
    // The grip's identity: the trim's forward itself, 54 degrees under the grip's forward.
    cal::Line const flat = cal::PointingLine({{0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f}}, stance, true);
    CHECK(std::abs(std::asin(flat.direction.y) * 57.29578f + 54.3f) < 0.5f);
}

// One squadmate by default: no wheel, the arc at once (the wheel's tests pass two and a hand offset).
sp::Step Tick(sp::Machine& m, bool button, sp::Landing landing = sp::Landing::Floor, float fromPlayerM = 8.0f, float handX = 0.0f,
    bool usable = true, float dt = 0.05f, int members = 1, float handY = 0.0f) {
    sp::Input in;
    in.dt = dt;
    in.usable = usable;
    in.button = button;
    in.members = members;
    in.handValid = true;
    in.hand = {handX, handY};
    in.landing = landing;
    in.landingFromPlayerM = fromPlayerM;
    return m.Advance(in, sp::Settings{});
}

void TestHold() {
    {  // Held and let go on floor far off: a move, for everyone.
        sp::Machine m;
        CHECK(!Tick(m, false).started);
        sp::Step s = Tick(m, true);
        CHECK(s.started && m.Holding() && s.member == -1);
        for (int i = 0; i < 10; ++i) CHECK(!Tick(m, true).given);
        s = Tick(m, false);
        CHECK(s.given && s.order == sp::Order::Move && s.member == -1 && !m.Holding());
    }
    {  // The squad wheel with two squadmates: nothing lit at first; the hand's travel lights the tile it moves toward (left the
       // first squadmate, up the squad, right the second) and, past commitM, picks it: the wheel closes, the arc takes over and
       // the hand moves freely after; let go places the picked one.
        auto wheel = [](sp::Machine& m, bool button, float x, float y) {
            return Tick(m, button, sp::Landing::Floor, 8.0f, x, true, 0.05f, 2, y);
        };
        sp::Machine m;
        sp::Step s = wheel(m, true, 0.0f, 0.0f);
        CHECK(s.started && m.Picking() && m.Tile() == -1);
        CHECK(!wheel(m, true, -0.01f, 0.0f).highlightChanged);           // inside the dead zone: nothing
        s = wheel(m, true, -0.04f, 0.005f);
        CHECK(s.highlightChanged && m.Tile() == 0 && m.Picking());       // lit, not picked
        s = wheel(m, true, 0.0f, 0.04f);
        CHECK(s.highlightChanged && m.Tile() == 1);                      // up: the squad
        s = wheel(m, true, 0.08f, 0.0f);
        CHECK(s.picked && m.Tile() == 2 && m.Member() == 1 && !m.Picking());  // far right: the second, picked
        CHECK(!wheel(m, true, -0.3f, 0.2f).highlightChanged && m.Member() == 1);  // the arm free after the pick
        s = wheel(m, false, 0.0f, 0.0f);
        CHECK(s.given && s.member == 1);
    }
    {  // Straight down lights nothing; let go while still picking calls it off; a border doesn't flicker.
        auto wheel = [](sp::Machine& m, bool button, float x, float y) {
            return Tick(m, button, sp::Landing::Floor, 8.0f, x, true, 0.05f, 2, y);
        };
        sp::Machine m;
        wheel(m, true, 0.0f, 0.0f);
        CHECK(!wheel(m, true, 0.0f, -0.09f).picked && m.Tile() == -1 && m.Picking());
        for (int i = 0; i < 5; ++i) wheel(m, true, 0.0f, -0.09f);
        sp::Step s = wheel(m, false, 0.0f, -0.09f);
        CHECK(s.cancelled && !s.given);
        sp::Machine n;
        wheel(n, true, 0.0f, 0.0f);
        wheel(n, true, -0.03f, 0.03f);  // 135 degrees: between the first (180) and the squad (90), 45 from each
        int const lit = n.Tile();
        CHECK(lit == 0 || lit == 1);
        float const a = (lit == 0 ? 133.5f : 136.5f) * 3.14159265f / 180.0f;  // 1.5 degrees past the middle: kept
        CHECK(!wheel(n, true, 0.03f * std::cos(a) * 1.414f, 0.03f * std::sin(a) * 1.414f).highlightChanged && n.Tile() == lit);
    }
    {  // One squadmate: no wheel, the arc at once for the squad.
        sp::Machine m;
        sp::Step const s = Tick(m, true);
        CHECK(s.started && !m.Picking() && m.Member() == sp::kSquadTile);
        CHECK(sp::TileCount(1) == 0 && sp::TileCount(2) == 3 && sp::TileCount(0) == 0);
        CHECK(sp::MemberOfTile(0, 2) == 0 && sp::MemberOfTile(1, 2) == sp::kSquadTile && sp::MemberOfTile(2, 2) == 1);
        CHECK(sp::MemberOfTile(0, 1) == sp::kSquadTile);
        CHECK(sp::WheelAngles() == (std::vector<float>{180.0f, 90.0f, 0.0f}));
    }
    {  // Double tap: two quick presses bring the whole squad back; a slow second press is a new hold instead.
        sp::Machine m;
        Tick(m, true);
        CHECK(Tick(m, false).cancelled);         // the first tap, a blip
        Tick(m, false);
        sp::Step s = Tick(m, true);
        CHECK(s.regroup && s.order == sp::Order::Follow && s.member == sp::kSquadTile && !m.Holding());
        CHECK(!Tick(m, true).started);           // the second press, held on, never becomes a hold
        Tick(m, false);
        sp::Machine n;
        Tick(n, true);
        Tick(n, false);
        for (int i = 0; i < 10; ++i) Tick(n, false);  // 0.5 s later
        s = Tick(n, true);
        CHECK(s.started && !s.regroup);
        // A held placement let go, then a quick press: not a double tap (only a blip arms it).
        sp::Machine o;
        Tick(o, true);
        for (int i = 0; i < 10; ++i) Tick(o, true);
        CHECK(Tick(o, false).given);
        CHECK(Tick(o, true).started);
    }
    {  // Near Shepard: on me (a follow).
        sp::Machine m;
        Tick(m, true);
        for (int i = 0; i < 10; ++i) Tick(m, true, sp::Landing::Floor, 1.0f);
        sp::Step const s = Tick(m, false, sp::Landing::Floor, 1.0f);
        CHECK(s.given && s.order == sp::Order::Follow);
    }
    {  // A blip: nothing given.
        sp::Machine m;
        Tick(m, true);
        sp::Step const s = Tick(m, false);
        CHECK(s.cancelled && !s.given);
    }
    {  // Let go on a wall or on nothing: called off; the landing's change ticks.
        sp::Machine m;
        Tick(m, true);
        for (int i = 0; i < 5; ++i) Tick(m, true);
        CHECK(Tick(m, true, sp::Landing::Wall).landingChanged);
        CHECK(!Tick(m, true, sp::Landing::Wall).landingChanged);
        sp::Step s = Tick(m, false, sp::Landing::Wall);
        CHECK(s.cancelled && !s.given);
        Tick(m, true);
        for (int i = 0; i < 5; ++i) Tick(m, true, sp::Landing::None);
        s = Tick(m, false, sp::Landing::None);
        CHECK(s.cancelled && !s.given);
    }
    {  // Held too long: called off, and the same press never starts again.
        sp::Machine m;
        Tick(m, true);
        sp::Step s;
        for (int i = 0; i < 400 && !s.cancelled; ++i) s = Tick(m, true);
        CHECK(s.cancelled && !m.Holding());
        CHECK(!Tick(m, true).started);
        CHECK(!Tick(m, false).given);
        CHECK(Tick(m, true).started);  // a new press does
    }
    {  // No longer usable while holding (a menu opened): called off; pressed where it can't start: that press never does.
        sp::Machine m;
        Tick(m, true);
        CHECK(Tick(m, true, sp::Landing::Floor, 8.0f, 0.0f, false).cancelled);
        CHECK(!Tick(m, true).started);
        sp::Machine n;
        CHECK(!Tick(n, true, sp::Landing::Floor, 8.0f, 0.0f, false).started);
        CHECK(!Tick(n, true).started);  // usable now, but B was already down
        Tick(n, false);
        CHECK(Tick(n, true).started);
    }
}

void TestLatest() {
    sp::View v;
    v.active = 1;
    v.count = 3;
    v.landing = static_cast<std::uint8_t>(sp::Landing::Floor);
    sp::Publish(v);
    sp::View const got = sp::Latest();
    CHECK(got.active == 1 && got.count == 3 && got.size == sizeof(sp::View));
    CHECK(sp::Latest(0).active == 0 || sp::Latest(0).active == 1);  // age 0 may or may not have passed: no crash
}

}  // namespace

int RunSquadPlaceTests() {
    TestArc();
    TestPointingLine();
    TestHold();
    TestLatest();
    return gFailures;
}
