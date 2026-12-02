// SPDX-License-Identifier: MIT
// Offline tests for ME3's narrowed SetSharedCooldown (core/vr/CooldownSharing, research/107): which powers' UsesSharedCooldown
// a call clears, and when a reset is the game's "every power ready" or one power's refund.

#include "core/vr/CooldownSharing.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/CooldownSharingTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace cs = mevr::vr::cooldown_sharing;

// Five shared powers (Throw, Warp, Pull, Singularity, Barrier) and a grenade that doesn't share.
struct Roster {
    std::array<int, 6> objects{};
    std::vector<cs::Member> members;
    Roster() {
        for (std::size_t i = 0; i < objects.size(); ++i) {
            members.push_back({&objects[i], i < 5});
        }
    }
    void const* Power(std::size_t i) const { return &objects[i]; }
};

void TestCallerAmongShared() {
    Roster roster;
    std::array<void const*, 128> out{};
    std::size_t const n = cs::Narrow(roster.members, roster.Power(0), true, false, out);
    CHECK(n == 4);
    bool callerCleared = false;
    bool grenadeCleared = false;
    for (std::size_t i = 0; i < n; ++i) {
        callerCleared = callerCleared || out[i] == roster.Power(0);
        grenadeCleared = grenadeCleared || out[i] == roster.Power(5);
    }
    CHECK(!callerCleared);   // the caller keeps its bit: the game's loop writes it
    CHECK(!grenadeCleared);  // a power that doesn't share isn't touched
    CHECK(out[0] == roster.Power(1) && out[3] == roster.Power(4));  // the game's order
}

void TestPassThrough() {
    Roster roster;
    std::array<void const*, 128> out{};
    int stranger = 0;
    CHECK(cs::Narrow(roster.members, &stranger, true, false, out) == 0);     // not a member: a controller's or an exec's call
    CHECK(cs::Narrow(roster.members, nullptr, true, false, out) == 0);       // no caller object read
    CHECK(cs::Narrow(roster.members, roster.Power(5), false, false, out) == 0);  // a grenade (never calls it in the game)
    CHECK(cs::Narrow(roster.members, roster.Power(0), true, true, out) == 0);    // SharedCooldownDisabled: the game returns at once
}

void TestOthersAlreadyClear() {
    Roster roster;
    for (auto& m : roster.members) m.shared = m.power == roster.Power(2);
    std::array<void const*, 128> out{};
    CHECK(cs::Narrow(roster.members, roster.Power(2), true, false, out) == 0);  // nothing else shares: nothing to clear
}

void TestRosterCap() {
    std::vector<int> objects(129);
    std::vector<cs::Member> members;
    for (int& o : objects) members.push_back({&o, true});
    std::array<void const*, 128> out{};
    CHECK(cs::Narrow(members, &objects[0], true, false, out) == 0);  // 129 > the 128 the bracket keeps: refused whole
    members.pop_back();
    CHECK(cs::Narrow(members, &objects[0], true, false, out) == 127);  // 128 fits: the other 127
    std::array<void const*, 64> small{};
    CHECK(cs::Narrow(members, &objects[0], true, false, small) == 0);  // more than ME2's 64: refused
}

void TestResets() {
    CHECK(!cs::IsReset(4.5f));        // a cooldown started
    CHECK(!cs::IsReset(1000.0f));     // Adrenaline Rush's and Marksman's lock during the effect
    CHECK(cs::IsReset(0.0f));         // SetSharedCooldown(0.0)
    CHECK(cs::IsReset(-0.01f));
    CHECK(cs::IsReset(std::nanf("")));
    CHECK(cs::ResetsEveryone(0.0f, false));   // Throw's evolution, the Sentinel passive: every power ready, as the game means
    CHECK(!cs::ResetsEveryone(0.0f, true));   // ResetPowerCooldown: the caller's own refund stays narrowed
    CHECK(!cs::ResetsEveryone(8.0f, false));  // a start never re-runs
}

} // namespace

int RunCooldownSharingTests() {
    gFailures = 0;
    TestCallerAmongShared();
    TestPassThrough();
    TestOthersAlreadyClear();
    TestRosterCap();
    TestResets();
    return gFailures;
}
