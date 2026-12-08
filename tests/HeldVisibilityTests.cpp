// SPDX-License-Identifier: MIT
// Offline tests for held visibility (core/vr/HeldVisibility, research/125 section 7d): an eye render that reports a
// flood of instances new to it marks only what it held plus a budget.

#include "core/vr/HeldVisibility.hpp"

#include <cstdint>
#include <cstdio>
#include <string_view>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/HeldVisibilityTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace hv = mevr::vr::held_visibility;

// Distinct fake primitive pointers: instance i is 0x1000 + 16 i.
void* Instance(int i) {
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x1000 + 16 * i));
}

hv::ViewPose Pose(float x, float fx = 1.0f, float fy = 0.0f) {
    hv::ViewPose p;
    p.origin[0] = x;
    p.forward[0] = fx;
    p.forward[1] = fy;
    p.valid = true;
    return p;
}

// One render reporting instances [from, to): how many were admitted.
int Render(hv::Eye& eye, hv::Rules const& rules, hv::ViewPose const& pose, double ms, bool hold, int from, int to) {
    eye.Begin(rules, pose, ms, hold);
    int admitted = 0;
    for (int i = from; i < to; ++i) {
        admitted += eye.Admit(Instance(i)) ? 1 : 0;
    }
    return admitted;
}

void TestBudget() {
    hv::Rules const rules;
    CHECK(hv::Budget(rules, 0) == 300);
    CHECK(hv::Budget(rules, 1000) == 300);
    CHECK(hv::Budget(rules, 2000) == 500);
}

// The menu's Draw burst limit reads the three keys back as one of its choices.
void TestMenuChoice() {
    hv::Rules const rules;
    CHECK(std::string_view(hv::MenuChoice(0, rules.newFloor, hv::kStandardSharePct)) == "off");
    CHECK(std::string_view(hv::MenuChoice(1, rules.newFloor, hv::kStandardSharePct)) == "off");   // counting only
    CHECK(std::string_view(hv::MenuChoice(2, rules.newFloor, hv::kStandardSharePct)) == "standard");
    CHECK(std::string_view(hv::MenuChoice(2, hv::kStrictFloor, hv::kStrictSharePct)) == "strict");
    CHECK(std::string_view(hv::MenuChoice(2, 50, 5)) == "strict");      // tighter than strict, by hand
    CHECK(std::string_view(hv::MenuChoice(2, 100, 25)) == "standard");  // a mix shows as standard
    CHECK(hv::Budget(hv::Rules{.newFloor = hv::kStrictFloor, .newShare = hv::kStrictSharePct / 100.0f}, 700) == 100);
}

void TestSet() {
    hv::PointerSet set(8);
    CHECK(set.Add(Instance(1)) && set.Add(Instance(2)) && set.Add(Instance(1)));
    CHECK(set.Count() == 2);
    CHECK(set.Has(Instance(2)) && !set.Has(Instance(3)) && !set.Has(nullptr));
    CHECK(set.Add(Instance(3)) && set.Add(Instance(4)));
    CHECK(!set.Add(Instance(5)));   // half of 8 full
    CHECK(set.Count() == 4);
    set.Clear();
    CHECK(set.Count() == 0 && !set.Has(Instance(1)));
}

// An ordinary sequence: the first render passes everything, then a render with a few changes passes untouched.
void TestOrdinary() {
    hv::Rules const rules;
    hv::Eye eye(1 << 14);
    CHECK(Render(eye, rules, Pose(0), 0.0, true, 0, 2000) == 2000);
    CHECK(!eye.Counts().holding);
    // 50 leave, 120 arrive: well inside the budget.
    CHECK(Render(eye, rules, Pose(1), 11.0, true, 50, 2120) == 2070);
    CHECK(eye.Counts().holding);
    CHECK(eye.Counts().held == 1950 && eye.Counts().fresh == 120 && eye.Counts().refused == 0);
}

// A burst: the render reports its 2,000 and 5,000 more; it marks its 2,000 and the budget's 500.
void TestBurst() {
    hv::Rules const rules;
    hv::Eye eye(1 << 15);
    Render(eye, rules, Pose(0), 0.0, true, 0, 2000);
    CHECK(Render(eye, rules, Pose(0), 11.0, true, 0, 7000) == 2500);
    CHECK(eye.Counts().held == 2000 && eye.Counts().fresh == 500 && eye.Counts().refused == 4500);
    // The burst lasts: the set grows by its budget each render (2,500 held, so 625 new).
    CHECK(Render(eye, rules, Pose(0), 22.0, true, 0, 7000) == 3125);
    // Umbra recovers: the render reports its 2,000 again, all held.
    CHECK(Render(eye, rules, Pose(0), 33.0, true, 0, 2000) == 2000);
    CHECK(eye.Counts().refused == 0);
    CHECK(eye.HeldCount() == 3125);
    // And the next render holds only those 2,000.
    Render(eye, rules, Pose(0), 44.0, true, 0, 2000);
    CHECK(eye.HeldCount() == 2000);
}

// Measuring only: the same burst refuses nothing but counts what it would have.
void TestMeasureOnly() {
    hv::Rules const rules;
    hv::Eye eye(1 << 15);
    Render(eye, rules, Pose(0), 0.0, false, 0, 2000);
    CHECK(Render(eye, rules, Pose(0), 11.0, false, 0, 7000) == 7000);
    CHECK(!eye.Counts().holding);
    CHECK(eye.Counts().held == 2000 && eye.Counts().fresh == 5000 && eye.Counts().refused == 0);
}

// Nothing is held after a stale gap, a move past the jump distance or a turn past the jump angle.
void TestNoHold() {
    hv::Rules const rules;
    hv::Eye eye(1 << 15);
    Render(eye, rules, Pose(0), 0.0, true, 0, 2000);
    CHECK(Render(eye, rules, Pose(0), 400.0, true, 0, 7000) == 7000);   // stale
    CHECK(!eye.Counts().holding);
    Render(eye, rules, Pose(0), 411.0, true, 0, 2000);
    CHECK(Render(eye, rules, Pose(500), 422.0, true, 0, 7000) == 7000);   // moved 500 UU
    Render(eye, rules, Pose(500), 433.0, true, 0, 2000);
    CHECK(Render(eye, rules, Pose(500, 0.0f, 1.0f), 444.0, true, 0, 7000) == 7000);   // turned 90 degrees
    Render(eye, rules, Pose(500, 0.0f, 1.0f), 455.0, true, 0, 2000);
    CHECK(Render(eye, rules, Pose(510, 0.0f, 1.0f), 466.0, true, 0, 7000) == 2500);   // a step: held
    hv::ViewPose invalid;
    CHECK(Render(eye, rules, invalid, 477.0, true, 0, 7000) == 7000);   // no pose read: held nothing
    eye.Reset();
    CHECK(Render(eye, rules, Pose(510), 488.0, true, 0, 7000) == 7000);   // after a reset
}

// Two eyes keep their own sets: one eye's burst doesn't touch the other's.
void TestTwoEyes() {
    hv::Rules const rules;
    hv::Eye left(1 << 15), right(1 << 15);
    Render(left, rules, Pose(0), 0.0, true, 0, 2000);
    Render(right, rules, Pose(6.4f), 0.5, true, 100, 2100);
    CHECK(Render(left, rules, Pose(0), 11.0, true, 0, 2000) == 2000);
    CHECK(Render(right, rules, Pose(6.4f), 11.5, true, 0, 7000) == 2500);
    CHECK(right.Counts().held == 2000 && right.Counts().fresh == 500);
}

}  // namespace

int RunHeldVisibilityTests() {
    gFailures = 0;
    TestBudget();
    TestMenuChoice();
    TestSet();
    TestOrdinary();
    TestBurst();
    TestMeasureOnly();
    TestNoHold();
    TestTwoEyes();
    std::printf("held visibility: %s\n", gFailures == 0 ? "ok" : "FAILED");
    return gFailures;
}
