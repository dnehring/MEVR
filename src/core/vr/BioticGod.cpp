// SPDX-License-Identifier: MIT
// "I am a biotic god" mode's engine-free rules (core/vr/BioticGod.hpp, research/120).
#include "core/vr/BioticGod.hpp"

#include <algorithm>
#include <format>

namespace mevr::vr::biotic_god {
namespace {

constexpr std::array<char const*, kWeaponKinds> kWeaponWords{"pistol", "shotgun", "rifle", "sniper", "smg"};

std::string Number(double value) {
    std::string text = ini::Fixed(value, 3);
    while (!text.empty() && text.back() == '0') {
        text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    return text;
}

double* Field(Settings& s, NumberKey const& key) {
    if (&key == &kCooldownSpeed) return &s.cooldownSpeed;
    if (&key == &kAimErrorScale) return &s.aimErrorScale;
    if (&key == &kPelletSpreadScale) return &s.pelletSpreadScale;
    if (&key == &kBarrierScale) return &s.barrierScale;
    if (&key == &kBarrierReductionMax) return &s.barrierReductionMax;
    return nullptr;
}

double Value(Settings const& s, NumberKey const& key) {
    return *Field(const_cast<Settings&>(s), key);
}

// Comma- or space-separated words, trimmed and lower-cased; empty ones skipped.
std::vector<std::string> Words(std::string_view text) {
    std::vector<std::string> out;
    std::string word;
    auto flush = [&] {
        if (!word.empty()) {
            out.push_back(ini::Lower(word));
            word.clear();
        }
    };
    for (char const c : text) {
        if (c == ',' || c == ' ' || c == '\t' || c == ';') {
            if (c == ';') {
                break;  // a comment
            }
            flush();
        } else {
            word += c;
        }
    }
    flush();
    return out;
}

std::string Joined(std::vector<std::string> const& words) {
    std::string out;
    for (std::string const& w : words) {
        out += (out.empty() ? "" : ",") + w;
    }
    return out.empty() ? std::string("none") : out;
}

bool Listed(std::vector<std::string> const& list, std::span<std::string_view const> names) {
    for (std::string_view const name : names) {
        if (name.empty()) {
            continue;
        }
        std::string const lower = ini::Lower(name);
        if (std::find(list.begin(), list.end(), lower) != list.end()) {
            return true;
        }
    }
    return false;
}

} // namespace

char const* WeaponWord(int kind) {
    return kind >= 0 && kind < kWeaponKinds ? kWeaponWords[static_cast<std::size_t>(kind)] : "unknown";
}

std::optional<int> WeaponFromWord(std::string_view word) {
    std::string const w = ini::Lower(ini::Trim(word));
    for (int i = 0; i < kWeaponKinds; ++i) {
        if (w == kWeaponWords[static_cast<std::size_t>(i)]) {
            return i;
        }
    }
    if (w == "assaultrifle" || w == "ar") return static_cast<int>(WeaponKind::AssaultRifle);
    if (w == "sniperrifle") return static_cast<int>(WeaponKind::Sniper);
    if (w == "submachinegun") return static_cast<int>(WeaponKind::Smg);
    return std::nullopt;
}

Settings Parse(ini::Section const* section) {
    Settings s;
    if (section == nullptr) {
        return s;
    }
    for (auto const& [key, value] : *section) {
        (void)Set(s, key, value);  // an unknown key or a bad value keeps the default
    }
    return s;
}

std::string Set(Settings& s, std::string_view key, std::string_view value) {
    std::string const k = ini::Lower(ini::Trim(key));
    if (k == "on") {
        std::string const v = ini::Lower(ini::Trim(value));
        if (v == "on" || v == "true" || v == "yes") {
            s.on = true;
            return {};
        }
        if (v == "off" || v == "false" || v == "no") {
            s.on = false;
            return {};
        }
        auto const n = ini::Number(value);
        if (!n) {
            return std::format("on: '{}' isn't 0 or 1", value);
        }
        s.on = *n != 0.0;
        return {};
    }
    for (NumberKey const* const nk : kNumberKeys) {
        if (k == ini::Lower(nk->key)) {
            auto const n = ini::Number(value);
            if (!n) {
                return std::format("{}: '{}' isn't a number", nk->key, value);
            }
            *Field(s, *nk) = std::clamp(*n, nk->lo, nk->hi);
            return {};
        }
    }
    if (k == "weapons") {
        std::array<bool, kWeaponKinds> kinds{};
        for (std::string const& word : Words(value)) {
            if (word == "none") {
                continue;
            }
            auto const kind = WeaponFromWord(word);
            if (!kind) {
                return std::format("weapons: '{}' isn't one of pistol, shotgun, rifle, sniper, smg, none", word);
            }
            kinds[static_cast<std::size_t>(*kind)] = true;
        }
        s.weapons = kinds;
        return {};
    }
    if (k == "extrapowers") {
        s.extraPowers = Words(value);
        std::erase(s.extraPowers, std::string("none"));
        return {};
    }
    if (k == "excludepowers") {
        s.excludePowers = Words(value);
        std::erase(s.excludePowers, std::string("none"));
        return {};
    }
    return std::format("no key '{}' in [BioticGod] (on, {}, {}, {}, {}, {}, weapons, extraPowers, excludePowers)", key, kCooldownSpeed.key,
        kAimErrorScale.key, kPelletSpreadScale.key, kBarrierScale.key, kBarrierReductionMax.key);
}

std::string Describe(Settings const& s) {
    std::string out = std::format("on {}", s.on ? 1 : 0);
    for (NumberKey const* const nk : kNumberKeys) {
        out += std::format(", {} {}", nk->key, Number(Value(s, *nk)));
    }
    std::vector<std::string> weapons;
    for (int i = 0; i < kWeaponKinds; ++i) {
        if (s.weapons[static_cast<std::size_t>(i)]) {
            weapons.emplace_back(kWeaponWords[static_cast<std::size_t>(i)]);
        }
    }
    out += std::format(", weapons {}, extraPowers {}, excludePowers {}", Joined(weapons), Joined(s.extraPowers), Joined(s.excludePowers));
    return out;
}

std::string Help() {
    std::string out = "[BioticGod] keys: on (0|1, default 0)";
    for (NumberKey const* const nk : kNumberKeys) {
        out += std::format("; {} ({}..{}, default {}: {})", nk->key, Number(nk->lo), Number(nk->hi), Number(nk->def), nk->what);
    }
    out += "; weapons (pistol, shotgun, rifle, sniper, smg or none; default pistol,shotgun); extraPowers and excludePowers (power "
           "names, default none)";
    return out;
}

bool WeaponApplies(Settings const& s, int kind) {
    return kind >= 0 && kind < kWeaponKinds && s.weapons[static_cast<std::size_t>(kind)];
}

bool CountsAsBiotic(Settings const& s, std::optional<int> gameDiscipline, std::optional<int> tableDiscipline,
    std::span<std::string_view const> names) {
    if (Listed(s.excludePowers, names)) {
        return false;
    }
    if (Listed(s.extraPowers, names)) {
        return true;
    }
    if (gameDiscipline && *gameDiscipline >= 1 && *gameDiscipline <= 4) {
        return *gameDiscipline == kCapBiotics;
    }
    return tableDiscipline && *tableDiscipline == kTableBiotic;
}

std::optional<float> CooldownStep(CooldownTrack& track, float observed, double speed) {
    if (!std::isfinite(observed)) {
        track.known = false;
        return std::nullopt;
    }
    if (!track.known || observed > track.last) {
        track.known = true;
        track.last = observed;  // the first look, or a new cast
        return std::nullopt;
    }
    float const taken = track.last - observed;
    track.last = observed;
    if (!(taken > 0.0f) || !(speed > 1.0) || !(observed > 0.0f)) {
        return std::nullopt;  // paused, the plain speed, or ready already
    }
    float const wanted = std::max(0.0f, static_cast<float>(observed - (speed - 1.0) * taken));
    track.last = wanted;
    return wanted;
}

float BarrierValue(BarrierKind kind, float original, double scale, double reductionMax) {
    if (!std::isfinite(original)) {
        return original;
    }
    double const scaled = original * scale;
    if (kind == BarrierKind::Amount) {
        return static_cast<float>(scaled);
    }
    return static_cast<float>(std::min(scaled, std::max(static_cast<double>(original), reductionMax)));
}

std::optional<float> Ledger::Restore(std::uintptr_t key, std::int32_t slot, float current) {
    auto const it = std::find_if(entries_.begin(), entries_.end(), [&](Entry const& e) { return e.key == key && e.slot == slot; });
    if (it == entries_.end()) {
        return std::nullopt;
    }
    Entry const entry = *it;
    entries_.erase(it);
    if (!Same(current, entry.written) || Same(current, entry.original)) {
        return std::nullopt;
    }
    return entry.original;
}

void Ledger::Forget(std::uintptr_t key) {
    std::erase_if(entries_, [&](Entry const& e) { return e.key == key; });
}

std::vector<std::uintptr_t> Ledger::Keys() const {
    std::vector<std::uintptr_t> out;
    for (Entry const& e : entries_) {
        if (std::find(out.begin(), out.end(), e.key) == out.end()) {
            out.push_back(e.key);
        }
    }
    return out;
}

Entry const* Ledger::Find(std::uintptr_t key, std::int32_t slot) const {
    for (Entry const& e : entries_) {
        if (e.key == key && e.slot == slot) {
            return &e;
        }
    }
    return nullptr;
}

Entry* Ledger::FindMutable(std::uintptr_t key, std::int32_t slot) {
    return const_cast<Entry*>(static_cast<Ledger const*>(this)->Find(key, slot));
}

int Runner::Tick(Settings const& settings) {
    if (settings.on) {
        active_ = true;
        for (Effect* const effect : effects_) {
            effect->Apply(settings);
        }
        return 0;
    }
    if (!active_) {
        return 0;
    }
    active_ = false;
    return RestoreAll();
}

int Runner::RestoreAll() {
    int restored = 0;
    for (Effect* const effect : effects_) {
        restored += effect->Restore();
    }
    return restored;
}

} // namespace mevr::vr::biotic_god
