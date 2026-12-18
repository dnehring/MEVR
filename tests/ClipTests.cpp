// SPDX-License-Identifier: MIT
// Offline tests for our generated clips (core/ik/Clip, tools/motion/README.md's mevr-clip format): loading by the retarget's
// map, frames slerped, the loop wrapping, the root's travel taken out (sway and height kept), malformed files refused.
// A made-up three-bone clip (no game data).

#include "core/Json.hpp"
#include "core/ik/Clip.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/ClipTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace ik = mevr::ik;
namespace clip = mevr::ik::clip;
namespace json = mevr::json;

constexpr double kPi = 3.14159265358979323846;

// Bones Root, Pelvis, Head; the map drives Pelvis and Head. Frame k: Pelvis turned k*10 degrees about Z, Head fixed, the root
// walking 10 units per frame along X with a sideways sway of 2 sin(k) and a height of 100 + k.
std::string MakeClip(int frames, int loopStart, int loopEnd) {
    std::string out = R"({"format": "mevr-clip", "version": 1, "name": "test", "fps": 20, "frames": )" + std::to_string(frames) +
                      R"(, "skeleton": {"bones": ["Root", "Pelvis", "Head"], "parents": [-1, 0, 1]}, "loop": {"start": )" +
                      std::to_string(loopStart) + R"(, "end": )" + std::to_string(loopEnd) +
                      R"(}, "retarget": {"map": [["Pelvis", "Hips", null, null], ["Head", "Head", null, null]]}, "clip": [)";
    for (int k = 0; k < frames; ++k) {
        double const half = k * 10.0 * kPi / 180.0 / 2.0;
        char frame[512];
        std::snprintf(frame, sizeof(frame), R"(%s{"root": [%.6f, %.6f, %.6f], "local": [[0,0,0,1], [0,0,%.9f,%.9f], [0,0,0,1]]})",
                      k == 0 ? "" : ", ", 10.0 * k, 2.0 * std::sin(static_cast<double>(k)), 100.0 + k, std::sin(half), std::cos(half));
        out += frame;
    }
    return out + "]}";
}

double YawDeg(ik::Quat q) {
    return 2.0 * std::atan2(q.z, q.w) * 180.0 / kPi;
}

void TestLoadAndSample() {
    std::string error;
    auto const parsed = json::Parse(MakeClip(10, 2, 8), &error);
    CHECK(parsed.has_value());
    auto const c = clip::Load(*parsed, &error);
    CHECK(c.has_value());
    if (!c) {
        std::printf("  %s\n", error.c_str());
        return;
    }
    CHECK(c->bones.size() == 2 && c->bones[0] == "Pelvis" && c->bones[1] == "Head");
    CHECK(c->frames == 10 && c->loopStart == 2 && c->loopEnd == 8);
    CHECK(std::abs(c->LoopSeconds() - 0.3) < 1e-9);
    CHECK(std::abs(c->TravelPerLoop() - std::hypot(60.0, 2.0 * std::sin(8.0) - 2.0 * std::sin(2.0))) < 1e-6);
    // Half way between frames 3 and 4 (1.5 frames into the loop, a quarter of it): the frames' 35 degrees, closed by a quarter
    // of the loop's mismatch (its last frame at 80 degrees, its first at 20: -60), so 20; the height 103.5 likewise by a quarter
    // of 102 - 108.
    clip::Sample const s = clip::At(*c, 1.5 / 20.0);
    CHECK(std::abs(YawDeg(s.locals[0]) - 20.0) < 1e-6);
    CHECK(std::abs(YawDeg(s.locals[1])) < 1e-9);
    CHECK(std::abs(s.root.z - 102.0) < 1e-6);
    // The travel is gone: x stays near 0 through the loop (the line is exactly the frames' straight travel here).
    for (int i = 0; i <= 12; ++i) {
        clip::Sample const t = clip::At(*c, i * 0.025);
        CHECK(std::abs(t.root.x) < 1e-6);
    }
    // Looping: one loop later the same pose.
    clip::Sample const again = clip::At(*c, 1.5 / 20.0 + c->LoopSeconds());
    CHECK(std::abs(YawDeg(again.locals[0]) - 20.0) < 1e-6);
    CHECK(std::abs(again.root.z - 102.0) < 1e-6);
    // The loop closed: just before the wrap the pose is the loop's first (no jump for the hair to feel).
    clip::Sample const end = clip::At(*c, c->LoopSeconds() - 1e-7);
    clip::Sample const begin = clip::At(*c, 0.0);
    CHECK(std::abs(YawDeg(end.locals[0]) - YawDeg(begin.locals[0])) < 1e-3);
    CHECK(std::abs(end.root.z - begin.root.z) < 1e-3 && std::abs(end.root.y - begin.root.y) < 1e-3);
    // The start of the loop: frame 2's sway relative to its own place on the line (0), its height.
    clip::Sample const start = clip::At(*c, 0.0);
    CHECK(std::abs(start.root.y) < 1e-9 && std::abs(start.root.z - 102.0) < 1e-9);
}

void TestRefusals() {
    std::string error;
    CHECK(!clip::Load(*json::Parse(R"({"format": "other"})"), &error).has_value());
    std::string bad = MakeClip(4, 0, 3);
    bad.replace(bad.find("\"Head\", \"Head\""), 14, "\"Neck\", \"Head\"");  // a mapped bone the skeleton lacks
    CHECK(!clip::Load(*json::Parse(bad), &error).has_value());
    CHECK(error.find("Neck") != std::string::npos);
    // A loop outside the clip falls back to the whole clip.
    auto const whole = clip::Load(*json::Parse(MakeClip(5, 3, 9)), &error);
    CHECK(whole.has_value() && whole->loopStart == 0 && whole->loopEnd == 4);
}

// A straightened arc (generate --curve): loop.turn's radius signed by its side, and the yaw it turns per unit run (UE's yaw
// turns toward her right, so a left arc turns it negative); a straight clip, or a turn too small to mean one, has none.
void TestArcTurn() {
    std::string error;
    auto withTurn = [](char const* turn) {
        std::string text = MakeClip(10, 2, 8);
        std::size_t const at = text.find("}, \"retarget\"");
        return text.insert(at, std::string(", \"turn\": ") + turn);
    };
    auto const left = clip::Load(*json::Parse(withTurn(R"({"radiusUnits": 300, "degPerS": 57, "side": "left"})")), &error);
    CHECK(left.has_value() && std::abs(left->turnRadiusUnits - 300.0) < 1e-9);
    CHECK(left.has_value() && std::abs(left->YawPerUnit() + 1.0 / 300.0) < 1e-12);
    auto const right = clip::Load(*json::Parse(withTurn(R"({"radiusUnits": 189.5, "side": "right"})")), &error);
    CHECK(right.has_value() && std::abs(right->turnRadiusUnits + 189.5) < 1e-9 && right->YawPerUnit() > 0.0);
    // Run a quarter circle on the left arc in small steps the way the driver does (midpoint heading): back on the circle,
    // the heading turned by -90 degrees.
    if (left) {
        double yaw = 0.0, x = 0.0, y = 0.0;
        double const quarter = kPi / 2.0 * 300.0;
        int const steps = 200;
        for (int i = 0; i < steps; ++i) {
            double const units = quarter / steps;
            yaw += left->YawPerUnit() * units * 0.5;
            x += std::cos(yaw) * units;
            y += std::sin(yaw) * units;
            yaw += left->YawPerUnit() * units * 0.5;
        }
        CHECK(std::abs(yaw + kPi / 2.0) < 1e-9);
        CHECK(std::abs(x - 300.0) < 0.1 && std::abs(y + 300.0) < 0.1);  // the left circle's centre is at (0, -300)
    }
    auto const straight = clip::Load(*json::Parse(MakeClip(10, 2, 8)), &error);
    CHECK(straight.has_value() && straight->turnRadiusUnits == 0.0 && straight->YawPerUnit() == 0.0);
    auto const tiny = clip::Load(*json::Parse(withTurn(R"({"radiusUnits": 0.5, "side": "left"})")), &error);
    CHECK(tiny.has_value() && tiny->turnRadiusUnits == 0.0);
}

// The stride's phase (loop.footfall): 0 at the left foot's mid-stance, one cycle per `cycles` of the loop, and back.
void TestGaitPhase() {
    std::string error;
    auto withFeet = [](char const* feet) {
        std::string text = MakeClip(10, 2, 8);  // a loop of 6 frames at 20 fps: 0.3 s
        std::size_t const at = text.find("}, \"retarget\"");
        return text.insert(at, std::string(", \"footfall\": ") + feet);
    };
    auto const one = clip::Load(*json::Parse(withFeet(R"({"left": 1.5, "right": 4.5, "cycles": 1})")), &error);
    CHECK(one.has_value() && one->HasPhase() && one->cycles == 1);
    if (one) {
        CHECK(std::abs(clip::GaitPhase(*one, 1.5 / 20.0)) < 1e-9);
        CHECK(std::abs(clip::GaitPhase(*one, 4.5 / 20.0) - 0.5) < 1e-9);
        CHECK(std::abs(clip::GaitPhase(*one, 0.0) - 0.75) < 1e-9);               // before the footfall: the cycle's end
        CHECK(std::abs(clip::GaitPhase(*one, 1.5 / 20.0 + 0.3) ) < 1e-9);         // a loop later
        CHECK(std::abs(clip::SecondsAtPhase(*one, 0.5) - 4.5 / 20.0) < 1e-9);
        CHECK(std::abs(clip::SecondsAtPhase(*one, 0.75) - 0.0) < 1e-9);          // wrapped into the loop
        for (double p : {0.0, 0.1, 0.49, 0.9}) CHECK(std::abs(clip::GaitPhase(*one, clip::SecondsAtPhase(*one, p)) - p) < 1e-9);
    }
    auto const two = clip::Load(*json::Parse(withFeet(R"({"left": 0.5, "cycles": 2})")), &error);
    CHECK(two.has_value() && two->cycles == 2);
    if (two) {
        CHECK(std::abs(clip::GaitPhase(*two, 3.5 / 20.0)) < 1e-9);  // a cycle is 3 frames
        CHECK(std::abs(clip::SecondsAtPhase(*two, 0.5) - 2.0 / 20.0) < 1e-9);
    }
    auto const none = clip::Load(*json::Parse(MakeClip(10, 2, 8)), &error);
    CHECK(none.has_value() && !none->HasPhase() && clip::GaitPhase(*none, 0.1) == 0.0 && clip::SecondsAtPhase(*none, 0.5) == 0.0);
    // Empty/degenerate clip and negative/NaN sample times must never crash or index out of bounds.
    clip::Clip empty;
    CHECK(clip::At(empty, 0.0).locals.empty());
    CHECK(clip::At(empty, -1.0).locals.empty());
    if (none) {
        auto const neg = clip::At(*none, -5.0);
        auto const nan = clip::At(*none, std::numeric_limits<double>::quiet_NaN());
        CHECK(neg.locals.size() == none->bones.size() && nan.locals.size() == none->bones.size());
    }
}

} // namespace

int RunClipTests() {
    TestLoadAndSample();
    TestRefusals();
    TestArcTurn();
    TestGaitPhase();
    std::printf("clip tests: %d failure(s)\n", gFailures);
    return gFailures;
}
