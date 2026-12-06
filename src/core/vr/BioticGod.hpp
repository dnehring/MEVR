// SPDX-License-Identifier: MIT
#pragma once

#include "core/Ini.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// "I am a biotic god" mode (research/120; off by default, the same on ME1, ME2 and ME3, the player only): the player's biotic
// cooldowns run faster, pistols and shotguns lose their aim error, a shotgun's pellet cone narrows, and Barrier protects more.
// These are the engine-free rules: the settings (every value a key of [BioticGod], clamped), which weapons and which powers
// count, the cooldown's step, the barrier's rule, the ledger that puts every changed value back, and the small interface every
// mechanic ("effect") implements. game/BioticGod holds the effects and each game's adapter (the fields it reads and writes).
// Unit-tested in tests/BioticGodTests.cpp.
namespace mevr::vr::biotic_god {

// ---- The settings ---------------------------------------------------------------------------------------------------------

// A numeric key: its name, range and default (the owner's choices, 2026-12-05).
struct NumberKey {
    char const* key;
    double lo;
    double hi;
    double def;
    char const* what;
};
inline constexpr NumberKey kCooldownSpeed{"cooldownSpeed", 1.0, 20.0, 4.0, "how many times faster the player's biotic cooldowns run"};
inline constexpr NumberKey kAimErrorScale{"aimErrorScale", 0.0, 1.0, 0.0, "the listed weapons' aim error times this (0: none)"};
inline constexpr NumberKey kPelletSpreadScale{"pelletSpreadScale", 0.0, 1.0, 0.5, "a shotgun's pellet cone times this"};
inline constexpr NumberKey kBarrierScale{"barrierScale", 1.0, 10.0, 3.0, "Barrier's protection times this"};
inline constexpr NumberKey kBarrierReductionMax{"barrierReductionMax", 0.15, 0.95, 0.9,
    "ME3: the most damage Barrier's scaled reduction may take away (0.9: never invulnerable)"};
inline constexpr std::array<NumberKey const*, 5> kNumberKeys{&kCooldownSpeed, &kAimErrorScale, &kPelletSpreadScale, &kBarrierScale,
    &kBarrierReductionMax};

// The weapon kinds, numbered as game::weapon::RangedType (ME1's GetRangedWeaponType; the sequels' base classes).
enum class WeaponKind : int { Pistol = 0, Shotgun = 1, AssaultRifle = 2, Sniper = 3, Smg = 4, Unknown = -1 };
inline constexpr int kWeaponKinds = 5;
// The key's word for a kind ("pistol", "shotgun", "rifle", "sniper", "smg"), or "unknown".
char const* WeaponWord(int kind);
// A word back to its kind (case-insensitive; "assaultrifle" and "ar" for the rifle, "submachinegun" for the SMG), or nullopt.
std::optional<int> WeaponFromWord(std::string_view word);

struct Settings {
    bool on = false;  // [BioticGod] on: the mode itself
    double cooldownSpeed = kCooldownSpeed.def;
    double aimErrorScale = kAimErrorScale.def;
    double pelletSpreadScale = kPelletSpreadScale.def;
    double barrierScale = kBarrierScale.def;
    double barrierReductionMax = kBarrierReductionMax.def;
    // [BioticGod] weapons: the kinds whose aim error is scaled; the pellet cone narrows when shotgun is one of them.
    std::array<bool, kWeaponKinds> weapons{true, true, false, false, false};
    // [BioticGod] extraPowers / excludePowers: power names (the game's PowerName or 2DA label, or its class name), lower-cased,
    // that count as biotic whatever the game says, or never do. Exclude wins.
    std::vector<std::string> extraPowers;
    std::vector<std::string> excludePowers;

    friend bool operator==(Settings const&, Settings const&) = default;
};

// The [BioticGod] section read (nullptr: no section, the defaults). Numbers clamped to their range; an unreadable value keeps
// the default.
Settings Parse(ini::Section const* section);
// One key changed (`mevr bioticgod set <key> <value>`, and Parse's own route): "" when done, else why not (an unknown key, a
// value that isn't one). Numbers are clamped; lists are comma- or space-separated.
std::string Set(Settings& settings, std::string_view key, std::string_view value);
// Every key with its value, for the one status line ("on 1, cooldownSpeed 4, aimErrorScale 0, ...").
std::string Describe(Settings const& settings);
// Every key, its range and default, for the console's help.
std::string Help();

// ---- Which weapons and powers count --------------------------------------------------------------------------------------

// The aim error rule's weapons (and the pellets' shotgun): a kind the settings list.
bool WeaponApplies(Settings const& settings, int kind);

// EBioCapMode, the same in the three games (BioPower.m_eDiscipline on ME1, SFXPower.Discipline on ME2,
// SFXPowerCustomAction.Discipline on ME3; research/120 section 2).
inline constexpr int kCapBiotics = 1;
// The mod's own table (vr::power_wheel PowerInfo.discipline): 0 biotic, 1 tech, 2 combat.
inline constexpr int kTableBiotic = 0;

// Whether a power counts as biotic: one of `names` in excludePowers: no; in extraPowers: yes; the game's own category when it
// names one (BIOTICS: yes; TECH, COMBAT, GRENADES: no); else (WEAPON or ERROR, unread: ME1's discipline before its 2DA load)
// the mod's table (biotic: yes); else no.
bool CountsAsBiotic(Settings const& settings, std::optional<int> gameDiscipline, std::optional<int> tableDiscipline,
    std::span<std::string_view const> names);

// ---- The cooldown ---------------------------------------------------------------------------------------------------------

// One power's countdown as the mode follows it. The game counts its own timer down (with its own pauses, slow motion and
// bonuses); each tick the mode takes (speed - 1) more of whatever the game took since the last look, so the whole runs `speed`
// times as fast. A timer that rose is a new cast: noted, not written.
struct CooldownTrack {
    bool known = false;
    float last = 0.0f;  // the value after the last look (the game's, or what the mode wrote)
};
// The value to write now, or nullopt (the first look, a new cast, a pause, speed 1, nothing left).
std::optional<float> CooldownStep(CooldownTrack& track, float observed, double speed);

// ---- The aim error and the barrier ----------------------------------------------------------------------------------------

inline float ScaleAimError(float error, double scale) {
    return std::isfinite(error) ? static_cast<float>(error * scale) : error;
}

// How a game's Barrier protects: an amount of shield (ME1's m_fShieldMax, ME2's ShieldValue) or a fraction of damage taken
// away (ME3's DamageReduction). An amount is times the scale; a reduction too, but never past `reductionMax` (or the game's
// own value, if that is higher already).
enum class BarrierKind { Amount, Reduction };
float BarrierValue(BarrierKind kind, float original, double scale, double reductionMax);

// ---- The ledger: every value changed, so it can be put back ---------------------------------------------------------------

// One value the mode wrote: where (an object's identity and a slot in it), the game's own value and what was written.
struct Entry {
    std::uintptr_t key = 0;
    std::int32_t slot = 0;
    float original = 0.0f;
    float written = 0.0f;
};

class Ledger {
public:
    static constexpr std::size_t kMax = 512;  // a full ledger refuses new values: never write what can't be put back

    // The game's value at (key, slot) now and the rule from the game's own value to the wanted one. Returns what to write, or
    // nullopt (already as wanted, or the ledger is full). A value that is still what the mode wrote keeps its original (the rule
    // is applied to it again: a setting changed); any other value is the game's own now (a new rank, a recompute) and becomes
    // the original.
    template <class Rule>
    std::optional<float> Want(std::uintptr_t key, std::int32_t slot, float current, Rule&& rule) {
        Entry* entry = FindMutable(key, slot);
        if (entry == nullptr) {
            if (entries_.size() >= kMax) {
                return std::nullopt;
            }
            entries_.push_back({key, slot, current, current});
            entry = &entries_.back();
        } else if (!Same(current, entry->written)) {
            entry->original = current;
            entry->written = current;
        }
        float const wanted = static_cast<float>(rule(entry->original));
        if (Same(wanted, current)) {
            entry->written = current;
            return std::nullopt;
        }
        entry->written = wanted;
        return wanted;
    }
    // What to put back at (key, slot) given its value now: the original while the value is still what the mode wrote (else
    // the game has written its own since: left alone). The entry is forgotten either way.
    std::optional<float> Restore(std::uintptr_t key, std::int32_t slot, float current);
    // Forgets every entry of an object (it's gone: nothing to put back).
    void Forget(std::uintptr_t key);
    void Clear() { entries_.clear(); }
    std::span<Entry const> Entries() const { return entries_; }
    // The objects with entries, each once, in the order first seen.
    std::vector<std::uintptr_t> Keys() const;
    Entry const* Find(std::uintptr_t key, std::int32_t slot) const;

    static bool Same(float a, float b) { return a == b || (std::isnan(a) && std::isnan(b)); }

private:
    Entry* FindMutable(std::uintptr_t key, std::int32_t slot);
    std::vector<Entry> entries_;
};

// ---- The effects ----------------------------------------------------------------------------------------------------------

// One mechanic of the mode (the cooldowns, the aim error, the pellets, the barrier). Apply runs each tick while the mode is
// on (game thread), Restore puts every value it changed back (the mode off, a level change, the mod's unload) and says how
// many, Status is one line for the console and the snapshot. A new mechanic is one more Effect and its row in each game's
// adapter (research/120 section 6).
class Effect {
public:
    virtual ~Effect() = default;
    virtual char const* Name() const = 0;
    virtual void Apply(Settings const& settings) = 0;
    virtual int Restore() = 0;
    virtual std::string Status() const = 0;
};

// The effects together: on while the settings say so; turned off (or a level change, or the unload), every effect's Restore.
class Runner {
public:
    explicit Runner(std::span<Effect* const> effects) : effects_(effects) {}
    // Each tick. Returns the values put back this tick (the mode just went off), else 0.
    int Tick(Settings const& settings);
    // Every effect's values back (the mode stays as the settings say: on next tick, it applies again).
    int RestoreAll();
    bool Active() const { return active_; }
    std::span<Effect* const> Effects() const { return effects_; }

private:
    std::span<Effect* const> effects_;
    bool active_ = false;
};

} // namespace mevr::vr::biotic_god
