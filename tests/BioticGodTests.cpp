// SPDX-License-Identifier: MIT
// Offline tests for the "I am a biotic god" mode's rules (core/vr/BioticGod, research/120): the settings and their ranges, which
// weapons and powers count, the cooldown's step, the barrier's rule, the ledger that puts values back, and the runner's restore.

#include "core/vr/BioticGod.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/BioticGodTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check(static_cast<bool>(expr), #expr, __LINE__)

namespace bg = mevr::vr::biotic_god;

bool Near(double a, double b, double tolerance = 1e-5) {
    return std::abs(a - b) <= tolerance;
}

void TestDefaults() {
    bg::Settings const s = bg::Parse(nullptr);
    CHECK(!s.on);
    CHECK(s.cooldownSpeed == 4.0);
    CHECK(s.aimErrorScale == 0.0);
    CHECK(s.pelletSpreadScale == 0.5);
    CHECK(s.barrierScale == 3.0);
    CHECK(s.barrierReductionMax == 0.9);
    CHECK(bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Pistol)));
    CHECK(bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Shotgun)));
    CHECK(!bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::AssaultRifle)));
    CHECK(!bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Sniper)));
    CHECK(!bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Smg)));
    CHECK(!bg::WeaponApplies(s, -1));
    CHECK(bg::Describe(s) == "on 0, cooldownSpeed 4, aimErrorScale 0, pelletSpreadScale 0.5, barrierScale 3, barrierReductionMax 0.9, "
                             "weapons pistol,shotgun, extraPowers none, excludePowers none");
}

void TestParseAndClamp() {
    mevr::ini::File const file = mevr::ini::Parse("[BioticGod]\non = 1\ncooldownSpeed = 50\naimErrorScale = -2\npelletSpreadScale = 0.25\n"
                                                  "barrierScale = 0.5\nbarrierReductionMax = 2\nweapons = Pistol, SMG ; comment\n"
                                                  "extraPowers = SFXPower_Dominate Unity\nexcludePowers = Barrier\nbogus = 7\n");
    auto const it = file.find("BioticGod");
    CHECK(it != file.end());
    bg::Settings const s = bg::Parse(it != file.end() ? &it->second : nullptr);
    CHECK(s.on);
    CHECK(s.cooldownSpeed == 20.0);      // clamped to 1..20
    CHECK(s.aimErrorScale == 0.0);       // clamped to 0..1
    CHECK(s.pelletSpreadScale == 0.25);
    CHECK(s.barrierScale == 1.0);        // clamped to 1..10
    CHECK(s.barrierReductionMax == 0.95);
    CHECK(bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Pistol)));
    CHECK(!bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Shotgun)));
    CHECK(bg::WeaponApplies(s, static_cast<int>(bg::WeaponKind::Smg)));
    CHECK(s.extraPowers.size() == 2 && s.extraPowers[0] == "sfxpower_dominate" && s.extraPowers[1] == "unity");
    CHECK(s.excludePowers.size() == 1 && s.excludePowers[0] == "barrier");

    // A bad value keeps the default.
    mevr::ini::File const bad = mevr::ini::Parse("[BioticGod]\ncooldownSpeed = fast\nweapons = pistol, laser\n");
    bg::Settings const b = bg::Parse(&bad.find("BioticGod")->second);
    CHECK(b.cooldownSpeed == 4.0);
    CHECK(b.weapons[0] && b.weapons[1]);
}

void TestSet() {
    bg::Settings s;
    CHECK(bg::Set(s, "on", "on").empty() && s.on);
    CHECK(bg::Set(s, "ON", "0").empty() && !s.on);
    CHECK(bg::Set(s, "cooldownspeed", "8").empty() && s.cooldownSpeed == 8.0);
    CHECK(bg::Set(s, "aimErrorScale", "0.3").empty() && Near(s.aimErrorScale, 0.3));
    CHECK(bg::Set(s, "barrierScale", "100").empty() && s.barrierScale == 10.0);
    CHECK(bg::Set(s, "weapons", "none").empty() && !bg::WeaponApplies(s, 0) && !bg::WeaponApplies(s, 1));
    CHECK(bg::Set(s, "weapons", "ar sniper").empty() && bg::WeaponApplies(s, 2) && bg::WeaponApplies(s, 3));
    CHECK(!bg::Set(s, "cooldownSpeed", "x").empty());
    CHECK(s.cooldownSpeed == 8.0);
    CHECK(!bg::Set(s, "nope", "1").empty());
    CHECK(!bg::Set(s, "on", "maybe").empty());
    CHECK(bg::Help().find("cooldownSpeed (1..20, default 4") != std::string::npos);
}

void TestBiotic() {
    bg::Settings s;
    std::array<std::string_view, 2> const warp{"Warp", "SFXPower_Warp"};
    std::array<std::string_view, 1> const dominate{"Dominate"};
    std::array<std::string_view, 1> const unknown{"Mystery"};
    CHECK(bg::CountsAsBiotic(s, 1, std::nullopt, warp));          // BIOTICS
    CHECK(!bg::CountsAsBiotic(s, 2, 0, warp));                    // TECH wins over the table
    CHECK(!bg::CountsAsBiotic(s, 3, std::nullopt, dominate));     // ME2's Dominate is COMBAT
    CHECK(bg::CountsAsBiotic(s, 0, 0, warp));                     // WEAPON (unread): the table
    CHECK(bg::CountsAsBiotic(s, std::nullopt, 0, warp));
    CHECK(!bg::CountsAsBiotic(s, std::nullopt, 1, warp));
    CHECK(!bg::CountsAsBiotic(s, 5, std::nullopt, unknown));      // ERROR, no table row: no
    CHECK(bg::Set(s, "extraPowers", "dominate").empty());
    CHECK(bg::CountsAsBiotic(s, 3, std::nullopt, dominate));
    CHECK(bg::Set(s, "excludePowers", "sfxpower_warp").empty());
    CHECK(!bg::CountsAsBiotic(s, 1, 0, warp));                    // excluded by its class name
    CHECK(bg::Set(s, "extraPowers", "warp").empty());
    CHECK(!bg::CountsAsBiotic(s, 1, 0, warp));                    // exclude wins
}

void TestCooldownStep() {
    bg::CooldownTrack t;
    // A 12 s cooldown at 4x: the game takes 0.1 s a tick, the mode 0.3 more.
    CHECK(!bg::CooldownStep(t, 12.0f, 4.0));                      // the first look
    auto w = bg::CooldownStep(t, 11.9f, 4.0);
    CHECK(w && Near(*w, 11.6));
    w = bg::CooldownStep(t, 11.5f, 4.0);                          // the game took 0.1 from what the mode wrote
    CHECK(w && Near(*w, 11.2));
    float value = w ? *w : 11.2f;                                 // the game reads back what the mode wrote
    CHECK(!bg::CooldownStep(t, value, 4.0));                      // paused: nothing taken
    // Ticks until ready: the whole runs four times as fast (the game stops its timer at 0).
    int ticks = 2;
    while (value > 0.0f && ticks < 1000) {
        value = std::max(0.0f, value - 0.1f);
        if (auto const next = bg::CooldownStep(t, value, 4.0)) {
            value = *next;
        }
        ++ticks;
    }
    CHECK(ticks >= 29 && ticks <= 31);                            // 12 s / (0.1 s x 4) = 30 ticks
    CHECK(value == 0.0f);
    // A new cast: noted, not written.
    CHECK(!bg::CooldownStep(t, 9.0f, 4.0));
    w = bg::CooldownStep(t, 8.5f, 4.0);
    CHECK(w && Near(*w, 7.0));
    // The plain speed writes nothing.
    bg::CooldownTrack plain;
    CHECK(!bg::CooldownStep(plain, 5.0f, 1.0));
    CHECK(!bg::CooldownStep(plain, 4.0f, 1.0));
    // Never below zero.
    bg::CooldownTrack low;
    CHECK(!bg::CooldownStep(low, 0.2f, 20.0));
    w = bg::CooldownStep(low, 0.1f, 20.0);
    CHECK(w && *w == 0.0f);
}

void TestAimAndBarrier() {
    CHECK(bg::ScaleAimError(0.04f, 0.0) == 0.0f);
    CHECK(Near(bg::ScaleAimError(0.04f, 0.5), 0.02));
    CHECK(Near(bg::BarrierValue(bg::BarrierKind::Amount, 400.0f, 3.0, 0.9), 1200.0));
    CHECK(Near(bg::BarrierValue(bg::BarrierKind::Reduction, 0.15f, 3.0, 0.9), 0.45));
    CHECK(Near(bg::BarrierValue(bg::BarrierKind::Reduction, 0.35f, 3.0, 0.9), 0.9));   // capped
    CHECK(Near(bg::BarrierValue(bg::BarrierKind::Reduction, 0.95f, 3.0, 0.9), 0.95));  // the game's own value stays
}

void TestLedger() {
    bg::Ledger ledger;
    auto triple = [](float original) { return original * 3.0f; };
    auto w = ledger.Want(1, 0, 100.0f, triple);
    CHECK(w && *w == 300.0f);
    CHECK(!ledger.Want(1, 0, 300.0f, triple));                     // still ours: nothing to write
    // The setting changed: the original stays, the rule applies to it again.
    w = ledger.Want(1, 0, 300.0f, [](float original) { return original * 2.0f; });
    CHECK(w && *w == 200.0f);
    // The game recomputed it (a new rank): its value is the original now.
    w = ledger.Want(1, 0, 150.0f, triple);
    CHECK(w && *w == 450.0f);
    CHECK(ledger.Find(1, 0) && ledger.Find(1, 0)->original == 150.0f);
    // Restore: the original while the value is still ours.
    auto r = ledger.Restore(1, 0, 450.0f);
    CHECK(r && *r == 150.0f);
    CHECK(ledger.Entries().empty());
    // The game wrote its own since: left alone.
    CHECK(ledger.Want(2, 1, 10.0f, triple));
    CHECK(!ledger.Restore(2, 1, 11.0f));
    // Forget and Keys.
    CHECK(ledger.Want(3, 0, 1.0f, triple));
    CHECK(ledger.Want(3, 1, 2.0f, triple));
    CHECK(ledger.Want(4, 0, 1.0f, triple));
    CHECK(ledger.Keys().size() == 2);
    ledger.Forget(3);
    CHECK(ledger.Entries().size() == 1 && ledger.Keys()[0] == 4);
    // A full ledger writes nothing new.
    ledger.Clear();
    for (std::size_t i = 0; i < bg::Ledger::kMax; ++i) {
        CHECK(ledger.Want(100 + i, 0, 1.0f, triple));
    }
    CHECK(!ledger.Want(99, 0, 1.0f, triple));
}

// A fake effect: counts its applies and how many values it holds.
struct Fake : bg::Effect {
    int applied = 0;
    int held = 0;
    char const* Name() const override { return "fake"; }
    void Apply(bg::Settings const&) override {
        ++applied;
        held = 2;
    }
    int Restore() override {
        int const n = held;
        held = 0;
        return n;
    }
    std::string Status() const override { return "fake"; }
};

void TestRunner() {
    Fake a;
    Fake b;
    std::array<bg::Effect*, 2> const effects{&a, &b};
    bg::Runner runner(effects);
    bg::Settings s;
    CHECK(runner.Tick(s) == 0 && a.applied == 0);                   // off: nothing
    s.on = true;
    CHECK(runner.Tick(s) == 0 && a.applied == 1 && b.applied == 1 && runner.Active());
    runner.Tick(s);
    CHECK(a.applied == 2);
    s.on = false;
    CHECK(runner.Tick(s) == 4 && !runner.Active());                 // off: every value back
    CHECK(runner.Tick(s) == 0);
    s.on = true;
    runner.Tick(s);
    CHECK(runner.RestoreAll() == 4 && runner.Active());             // a level change: back, then applied again next tick
}

} // namespace

int RunBioticGodTests() {
    TestDefaults();
    TestParseAndClamp();
    TestSet();
    TestBiotic();
    TestCooldownStep();
    TestAimAndBarrier();
    TestLedger();
    TestRunner();
    return gFailures;
}
