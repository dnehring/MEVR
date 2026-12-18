// SPDX-License-Identifier: MIT
// "I am a biotic god" mode (game/BioticGod.hpp, research/120): the four effects and each game's adapter.
#include "game/BioticGod.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/BioticGod.hpp"
#include "core/vr/PowerWheel.hpp"
#include "core/vr/SettingsFile.hpp"
#include "engine/CallFunction.hpp"
#include "engine/ProcessEvent.hpp"
#include "engine/SettingsFile.hpp"
#include "game/Player.hpp"
#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "game/SequelCooldowns.hpp"
#include "game/SequelPowers.hpp"
#endif
#if defined(MEVR_GAME_LE3)
#include "game/Le3Powers.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace mevr::game::biotic_god {
namespace {

namespace bg = vr::biotic_god;
namespace pw = vr::power_wheel;

double NowS() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::string Fixed(double value) {
    return std::isfinite(value) ? std::format("{:.4g}", value) : std::string("nan");
}

std::string Quoted(std::string_view text) {
    std::string out = "\"";
    for (char const c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c == '\n' ? ' ' : c;
    }
    return out + "\"";
}

std::string ClassName(ue3::Object const* object) {
    if (!ue3::runtime::IsAlive(object)) {
        return {};
    }
    ue3::Reflection& r = ue3::runtime::Get();
    ue3::Class* const cls = r.ClassOf(object);
    return cls != nullptr ? ue3::runtime::NameText(r.NameOf(cls)) : std::string();
}

// A handle on a class that a level or the player's powers load (a content package): looked up again at most every 10 s while
// it isn't found (each look that fails says so in the log).
template <class Ref>
bool Resolved(Ref& ref, double& retryAt) {
    if (ref.Get() != nullptr) {
        return true;
    }
    if (NowS() < retryAt) {
        return false;
    }
    retryAt = NowS() + 10.0;
    ref.Reset();
    return ref.Get() != nullptr;
}

// ---- The settings ---------------------------------------------------------------------------------------------------------

bg::Settings gSettings;                                     // in effect: the file's, then this session's console overrides
std::vector<std::pair<std::string, std::string>> gOverrides;  // `mevr bioticgod on|off|set` (this session)
std::string gDescribed;
double gReadAtS = -1.0;

void Refresh(bool force) {
    double const now = NowS();
    if (!force && gReadAtS >= 0.0 && now - gReadAtS < 1.0) {
        return;
    }
    gReadAtS = now;
    ini::Loaded const loaded = vr::settings_file::Load(engine::SettingsFile());
    auto const it = loaded.file.find("BioticGod");
    bg::Settings s = bg::Parse(it != loaded.file.end() ? &it->second : nullptr);
    for (auto const& [key, value] : gOverrides) {
        (void)bg::Set(s, key, value);
    }
    gSettings = s;
    std::string const described = bg::Describe(s);
    if (described != gDescribed) {
        gDescribed = described;
        log::Info("biotic god: {}{}", described, gOverrides.empty() ? "" : " (this session's console overrides in it)");
    }
}

// ---- The player ------------------------------------------------------------------------------------------------------------

ue3::FieldRef gPawnWeapon{"Engine.Pawn", "Weapon", ue3::kEveryGame};

ue3::Object* PlayerPawn() {
    return player::BioPawn(player::Controller());
}

// One of the player's powers as each game's adapter reads it.
struct Power {
    ue3::Object* object = nullptr;
    std::string name;       // the game's own name (ME1's m_nmPower, the sequels' PowerName)
    std::string className;  // its class (SFXPower_Warp, SFXPowerCustomAction_Barrier...)
    std::optional<int> gameDiscipline;
    std::optional<int> tableDiscipline;
    bool biotic = false;
};

bool Biotic(Power& p) {
    std::array<std::string_view, 2> const names{p.name, p.className};
    p.biotic = bg::CountsAsBiotic(gSettings, p.gameDiscipline, p.tableDiscipline, names);
    return p.biotic;
}

std::optional<int> Discipline(ue3::FieldRef& field, ue3::Object* power) {
    auto const v = field.Read<std::uint8_t>(power);
    return v ? std::optional<int>(*v) : std::nullopt;
}

std::optional<int> Table(pw::PowerInfo const* info) {
    return info != nullptr ? std::optional<int>(info->discipline) : std::nullopt;
}

#if defined(MEVR_GAME_LE1)
// ME1: BioPawn.m_oBehavior's m_powers, each a BioPower with its own timer (research/107 section 1) and m_eDiscipline (loaded by
// BioPower.LoadDiscipline from the 2DA's Discipline column).
ue3::FieldRef gBehavior{"SFXGame.BioPawn", "m_oBehavior"};
ue3::FieldRef gPowers{"SFXGame.BioEpicPawnBehavior", "m_powers"};
ue3::FieldRef gPowerName{"SFXGame.BioPower", "m_nmPower"};
ue3::FieldRef gPowerDiscipline{"SFXGame.BioPower", "m_eDiscipline"};
ue3::FieldRef gCooldownRemaining{"SFXGame.BioPower", "m_fCooldownRemaining"};
constexpr int kMaxPowers = 64;

template <class F>
void ForEachPower(ue3::Object* pawn, F&& f) {
    ue3::Object* const behavior = pawn != nullptr ? gBehavior.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const list = ue3::runtime::IsAlive(behavior) ? gPowers.ElementsOf(behavior) : std::nullopt;
    if (!list) {
        return;
    }
    for (int i = 0; i < list->count && i < kMaxPowers; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const object = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(object)) {
            continue;
        }
        Power p;
        p.object = object;
        p.name = ue3::runtime::NameText(gPowerName.Read<ue3::Name>(object).value_or(ue3::Name{}));
        p.className = ClassName(object);
        p.gameDiscipline = Discipline(gPowerDiscipline, object);
        p.tableDiscipline = Table(pw::FindPower(p.name.c_str()));
        Biotic(p);
        f(p);
    }
}

bool PlayersPower(ue3::Object* power) {
    bool found = false;
    ForEachPower(PlayerPawn(), [&](Power const& p) { found = found || (p.object == power && p.biotic); });
    return found;
}
#elif defined(MEVR_GAME_LE2)
// ME2: the player's SFXPowerManager.Powers (learned ones), SFXPower.Discipline.
ue3::FieldRef gPowerDiscipline{"SFXGame.SFXPower", "Discipline", ue3::kEveryGame};
// With individual cooldowns (game/SequelCooldowns), each power's own BioPower (SFXPower.OldPower) counts down: the timer the
// game reads (research/107 section 2.1).
ue3::FieldRef gOldRemaining{"SFXGame.BioPower", "m_fCooldownRemaining", ue3::kEveryGame};

template <class F>
void ForEachPower(ue3::Object* pawn, F&& f) {
    ue3::Object* const manager = pawn != nullptr ? sequel_powers::ManagerOf(pawn) : nullptr;
    auto const list = ue3::runtime::IsAlive(manager) ? sequel_powers::powers.ElementsOf(manager) : std::nullopt;
    if (!list) {
        return;
    }
    for (int i = 0; i < list->count && i < sequel_powers::kMaxPowers; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const object = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(object) || !sequel_powers::Learned(object)) {
            continue;
        }
        Power p;
        p.object = object;
        p.name = ue3::runtime::NameText(sequel_powers::name.Read<ue3::Name>(object).value_or(ue3::Name{}));
        p.className = ClassName(object);
        p.gameDiscipline = Discipline(gPowerDiscipline, object);
        std::string const base = ue3::runtime::NameText(sequel_powers::baseName.Read<ue3::Name>(object).value_or(ue3::Name{}));
        pw::PowerInfo const* info = pw::FindLe2Power(base.c_str());
        p.tableDiscipline = Table(info != nullptr ? info : pw::FindLe2Power(p.name.c_str()));
        Biotic(p);
        f(p);
    }
}
#elif defined(MEVR_GAME_LE3)
// ME3: the player's SFXPowerManager.Powers (ranked ones), SFXPowerCustomAction.Discipline, CurrentCooldownTime.
ue3::FieldRef gPowerDiscipline{"SFXGame.SFXPowerCustomAction", "Discipline", ue3::kEveryGame};

template <class F>
void ForEachPower(ue3::Object* pawn, F&& f) {
    ue3::Object* const manager = pawn != nullptr ? le3_powers::manager.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    auto const list = ue3::runtime::IsAlive(manager) ? le3_powers::powers.ElementsOf(manager) : std::nullopt;
    if (!list || list->count > sequel_powers::kMaxPowers) {
        return;
    }
    for (int i = 0; i < list->count; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const object = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(object) || !(le3_powers::rank.Read<float>(object).value_or(0.0f) > 0.0f)) {
            continue;
        }
        Power p;
        p.object = object;
        p.name = ue3::runtime::NameText(le3_powers::name.Read<ue3::Name>(object).value_or(ue3::Name{}));
        p.className = ClassName(object);
        p.gameDiscipline = Discipline(gPowerDiscipline, object);
        p.tableDiscipline = Table(pw::FindLe2Power(p.name.c_str()));
        Biotic(p);
        f(p);
    }
}
#else
template <class F>
void ForEachPower(ue3::Object*, F&&) {}
#endif

// ---- The held weapon -------------------------------------------------------------------------------------------------------

#if defined(MEVR_GAME_LE1)
ue3::FunctionRef gRangedType{"SFXGame.BioWeaponRanged.GetRangedWeaponType"};
#elif defined(MEVR_GAME_LE2)
ue3::ClassRef gPistolClass{"SFXGame.SFXWeapon_HeavyPistol_Base", ue3::kEveryGame};
ue3::ClassRef gShotgunClass{"SFXGame.SFXWeapon_Shotgun_Base", ue3::kEveryGame};
ue3::ClassRef gRifleClass{"SFXGame.SFXWeapon_AssaultRifle_Base", ue3::kEveryGame};
ue3::ClassRef gSniperClass{"SFXGame.SFXWeapon_SniperRifle_Base", ue3::kEveryGame};
ue3::ClassRef gSmgClass{"SFXGame.SFXWeapon_AutoPistol_Base", ue3::kEveryGame};  // ME2's SMGs
#elif defined(MEVR_GAME_LE3)
ue3::ClassRef gPistolClass{"SFXGame.SFXWeapon_Pistol_Base", ue3::kEveryGame};
ue3::ClassRef gShotgunClass{"SFXGame.SFXWeapon_Shotgun_Base", ue3::kEveryGame};
ue3::ClassRef gRifleClass{"SFXGame.SFXWeapon_AssaultRifle_Base", ue3::kEveryGame};
ue3::ClassRef gSniperClass{"SFXGame.SFXWeapon_SniperRifle_Base", ue3::kEveryGame};
ue3::ClassRef gSmgClass{"SFXGame.SFXWeapon_SMG_Base", ue3::kEveryGame};
#endif

ue3::Kept gHeld;     // the player's Pawn.Weapon, read each tick
int gHeldKind = -1;  // its kind (vr::biotic_god::WeaponKind), read once per weapon

int KindOf(ue3::Object* weapon) {
#if defined(MEVR_GAME_LE1)
    ue3::Function* const fn = gRangedType.Get();
    if (fn == nullptr) {
        return -1;
    }
    ue3::Params parms(ue3::runtime::Get(), fn);
    parms.Set("ReturnValue", std::uint8_t{0xFF});
    if (!ue3::runtime::Call(weapon, fn, parms)) {  // directly: never a generated wrapper
        return -1;
    }
    std::uint8_t const type = parms.Return<std::uint8_t>().value_or(0xFF);
    return type <= 3 ? static_cast<int>(type) : -1;
#elif defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
    if (ue3::IsA(weapon, gPistolClass)) return static_cast<int>(bg::WeaponKind::Pistol);
    if (ue3::IsA(weapon, gShotgunClass)) return static_cast<int>(bg::WeaponKind::Shotgun);
    if (ue3::IsA(weapon, gRifleClass)) return static_cast<int>(bg::WeaponKind::AssaultRifle);
    if (ue3::IsA(weapon, gSniperClass)) return static_cast<int>(bg::WeaponKind::Sniper);
    if (ue3::IsA(weapon, gSmgClass)) return static_cast<int>(bg::WeaponKind::Smg);
    return -1;
#else
    (void)weapon;
    return -1;
#endif
}

void ReadHeld(ue3::Object* pawn) {
    ue3::Object* const weapon = pawn != nullptr ? gPawnWeapon.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (!ue3::runtime::IsAlive(weapon)) {
        gHeld = {};
        gHeldKind = -1;
        return;
    }
    if (gHeld.Raw() == weapon && gHeld.Live() == weapon) {
        return;
    }
    gHeld = ue3::Kept(weapon);
    gHeldKind = KindOf(weapon);
    log::Info("biotic god: the player holds {} ({})", ue3::runtime::FullName(weapon), bg::WeaponWord(gHeldKind));
}

// ---- Values written, so they can be put back -------------------------------------------------------------------------------

// An effect whose values are floats on engine objects: each written through the ledger (the game's own value kept) and put back
// on the same object (ue3::Kept) when the effect restores.
class LedgerEffect : public bg::Effect {
public:
    int Restore() override {
        int restored = 0;
        for (ue3::Kept const& kept : objects_) {
            auto const key = reinterpret_cast<std::uintptr_t>(kept.Raw());
            ue3::Object* const object = kept.Live();
            if (object == nullptr) {
                ledger_.Forget(key);  // gone with its level: nothing to put back
                continue;
            }
            std::vector<std::int32_t> slots;
            for (bg::Entry const& e : ledger_.Entries()) {
                if (e.key == key) {
                    slots.push_back(e.slot);
                }
            }
            for (std::int32_t const slot : slots) {
                float* const p = Slot(object, slot);
                auto const back = p != nullptr ? ledger_.Restore(key, slot, *p) : std::nullopt;
                if (p == nullptr) {
                    ledger_.Forget(key);
                    break;
                }
                if (back) {
                    *p = *back;
                    write_journal::Wrote(Tag(), p, sizeof(float));
                    ++restored;
                }
            }
        }
        objects_.clear();
        ledger_.Clear();
        return restored;
    }

protected:
    // The float at `slot` of the object, or nullptr (no such slot, the field unresolved).
    virtual float* Slot(ue3::Object* object, std::int32_t slot) = 0;
    // The write journal's tag.
    virtual char const* Tag() const = 0;

    // The value at `slot` as `rule` wants it from the game's own; true if written.
    template <class Rule>
    bool Write(ue3::Object* object, std::int32_t slot, Rule&& rule) {
        float* const p = Slot(object, slot);
        if (p == nullptr) {
            return false;
        }
        float const before = *p;
        auto const key = reinterpret_cast<std::uintptr_t>(object);
        auto const wanted = ledger_.Want(key, slot, before, rule);
        if (!wanted) {
            return false;
        }
        Keep(object);
        *p = *wanted;
        write_journal::Wrote(Tag(), p, sizeof(float));
        ++writes_;
        bg::Entry const* const entry = ledger_.Find(key, slot);
        lastBefore_ = entry != nullptr ? entry->original : before;
        lastAfter_ = *wanted;
        return true;
    }

    // Every value of one object put back (a weapon put away).
    int RestoreObject(ue3::Object* object) {
        auto const key = reinterpret_cast<std::uintptr_t>(object);
        int restored = 0;
        std::vector<std::int32_t> slots;
        for (bg::Entry const& e : ledger_.Entries()) {
            if (e.key == key) {
                slots.push_back(e.slot);
            }
        }
        bool const alive = std::any_of(objects_.begin(), objects_.end(), [&](ue3::Kept const& k) { return k.Raw() == object && k.Live() == object; });
        for (std::int32_t const slot : slots) {
            float* const p = alive ? Slot(object, slot) : nullptr;
            auto const back = p != nullptr ? ledger_.Restore(key, slot, *p) : std::nullopt;
            if (back) {
                *p = *back;
                write_journal::Wrote(Tag(), p, sizeof(float));
                ++restored;
            }
        }
        ledger_.Forget(key);
        std::erase_if(objects_, [&](ue3::Kept const& k) { return k.Raw() == object; });
        return restored;
    }

    std::string Counts() const {
        return std::format("{} values held on {} objects, {} writes, the last {} -> {}", ledger_.Entries().size(), objects_.size(), writes_,
            Fixed(lastBefore_), Fixed(lastAfter_));
    }

    bg::Ledger ledger_;
    std::vector<ue3::Kept> objects_;
    unsigned writes_ = 0;
    float lastBefore_ = 0.0f;
    float lastAfter_ = 0.0f;

private:
    void Keep(ue3::Object* object) {
        for (ue3::Kept& kept : objects_) {
            if (kept.Raw() == object) {
                kept = ue3::Kept(object);
                return;
            }
        }
        objects_.emplace_back(object);
    }
};

// ---- Effect 1: the player's biotic cooldowns, cooldownSpeed times as fast --------------------------------------------------

class CooldownEffect final : public bg::Effect {
public:
    char const* Name() const override { return "cooldowns"; }

    void Apply(bg::Settings const& s) override {
        ue3::Object* const pawn = PlayerPawn();
        if (pawn == nullptr) {
            return;
        }
        biotic_ = 0;
        ForEachPower(pawn, [&](Power const& p) {
            if (!p.biotic) {
                return;
            }
            ++biotic_;
            ue3::Object* timer = nullptr;
            float* const remaining = Timer(p.object, timer);
            if (remaining == nullptr) {
                return;
            }
            Track& track = TrackOf(timer);
            auto const wanted = bg::CooldownStep(track.step, *remaining, s.cooldownSpeed);
            if (!wanted) {
                return;
            }
            *remaining = *wanted;
            write_journal::Wrote("BioticGod.cooldown", remaining, sizeof(float));
            ++writes_;
            last_ = p.name;
            lastValue_ = *wanted;
        });
    }

    int Restore() override {
        tracks_.clear();  // a countdown only shortened: nothing to put back
        return 0;
    }

    std::string Status() const override {
#if defined(MEVR_GAME_LE2)
        if (!sequel_cooldowns::Individual()) {
            return std::format("{} biotic powers; waits for individual cooldowns ([PowerWheel] individualCooldowns = 1: the shared timer "
                               "isn't sped)", biotic_);
        }
#endif
        return std::format("{} biotic powers followed, {} timers, {} writes, the last {} at {} s", biotic_, tracks_.size(), writes_,
            last_.empty() ? std::string("none") : last_, Fixed(lastValue_));
    }

    // The countdown the game decides readiness from (research/120 section 3), and the object it lives on.
    static float* Timer(ue3::Object* power, ue3::Object*& on) {
#if defined(MEVR_GAME_LE1)
        on = power;
        return gCooldownRemaining.In<float>(power);
#elif defined(MEVR_GAME_LE2)
        if (!sequel_cooldowns::Individual()) {
            return nullptr;
        }
        ue3::Object* const old = sequel_powers::oldPower.Read<ue3::Object*>(power).value_or(nullptr);
        if (!ue3::runtime::IsAlive(old)) {
            return nullptr;
        }
        on = old;
        return gOldRemaining.In<float>(old);
#elif defined(MEVR_GAME_LE3)
        on = power;
        return le3_powers::remaining.In<float>(power);
#else
        (void)power;
        (void)on;
        return nullptr;
#endif
    }

private:
    struct Track {
        ue3::Kept object;
        bg::CooldownTrack step;
    };

    Track& TrackOf(ue3::Object* object) {
        for (Track& t : tracks_) {
            if (t.object.Raw() == object) {
                if (t.object.Live() != object) {
                    t = Track{ue3::Kept(object), {}};  // another object at the same address
                }
                return t;
            }
        }
        if (tracks_.size() >= 128) {
            std::erase_if(tracks_, [](Track const& t) { return t.object.Live() == nullptr; });
        }
        tracks_.push_back(Track{ue3::Kept(object), {}});
        return tracks_.back();
    }

    std::vector<Track> tracks_;
    int biotic_ = 0;
    unsigned writes_ = 0;
    std::string last_;
    float lastValue_ = 0.0f;
};

// ---- Effect 2: the listed weapons' aim error, times aimErrorScale ------------------------------------------------------------

// The function game/Sights rewrites for a scoped shot (each game's own): this handler is registered after it, so it scales the
// answer Sights leaves.
#if defined(MEVR_GAME_LE1)
ue3::FunctionRef gAimErrorRef{"SFXGame.BioWeaponRanged.GetPlayerAimError"};
#elif defined(MEVR_GAME_LE3)
ue3::FunctionRef gAimErrorRef{"SFXGame.SFXWeapon.GetPlayerAimError", ue3::kEveryGame};
#else
ue3::FunctionRef gAimErrorRef{"SFXGame.SFXWeapon.GetAimError", ue3::kEveryGame};
#endif
bool gAimOn = false;
double gAimScale = 0.0;
unsigned gAimCalls = 0;
unsigned gAimScaled = 0;
float gAimBefore = 0.0f;
float gAimAfter = 0.0f;

void OnAimError(ue3::Object* context, ue3::Function* /*function*/, void* result) {
    if (!gAimOn || result == nullptr || context == nullptr || context != gHeld.Raw()) {
        return;
    }
    ++gAimCalls;
    if (!bg::WeaponApplies(gSettings, gHeldKind) || gHeld.Live() != context) {
        return;
    }
    float& error = *static_cast<float*>(result);
    float const before = error;
    error = bg::ScaleAimError(error, gAimScale);
    write_journal::Wrote("BioticGod.aim error (CF result)", &error);
    if (gAimScaled++ == 0) {
        log::Info("biotic god: the first shot's aim error {} -> {} ({})", Fixed(before), Fixed(error), bg::WeaponWord(gHeldKind));
    }
    gAimBefore = before;
    gAimAfter = error;
}

class AimEffect final : public bg::Effect {
public:
    char const* Name() const override { return "aim"; }
    void Apply(bg::Settings const& s) override {
        gAimOn = hooked_;
        gAimScale = s.aimErrorScale;
    }
    int Restore() override {
        gAimOn = false;  // only a return value is changed: nothing left in the game
        return 0;
    }
    std::string Status() const override {
        return std::format("{}; {} calls for the held weapon, {} scaled, the last {} -> {}",
            hooked_ ? "on the aim error" : "the aim error function wasn't found", gAimCalls, gAimScaled, Fixed(gAimBefore), Fixed(gAimAfter));
    }
    bool hooked_ = false;
};

// ---- Effect 3: a held shotgun's pellet cone, times pelletSpreadScale --------------------------------------------------------

#if defined(MEVR_GAME_LE1)
// ME1: the weapon's stats object (BioWeaponRanged.Stats), SFXWeaponStatsBase.PelletSpread (FVector2D each pellet).
ue3::FieldRef gStats{"SFXGame.BioWeaponRanged", "Stats"};
ue3::FieldRef gPellets{"SFXGame.SFXWeaponStatsBase", "PelletSpread"};
#elif defined(MEVR_GAME_LE2)
// ME2: the shotgun's own PelletSpread, on its content class (SFXWeapon_Shotgun.FirePellets reads it).
ue3::FieldRef gPellets{"SFXGameContent_Inventory.SFXWeapon_Shotgun", "PelletSpread", ue3::kEveryGame};
#elif defined(MEVR_GAME_LE3)
// ME3: SFXWeapon_Shotgun_Base.PelletSpread (PollLatentFire reads it for each pellet).
ue3::FieldRef gPellets{"SFXGame.SFXWeapon_Shotgun_Base", "PelletSpread", ue3::kEveryGame};
#endif

class PelletEffect final : public LedgerEffect {
public:
    char const* Name() const override { return "pellets"; }

    void Apply(bg::Settings const& s) override {
        ue3::Object* const weapon = gHeld.Live();
        ue3::Object* const object = weapon != nullptr && gHeldKind == static_cast<int>(bg::WeaponKind::Shotgun) &&
                                            bg::WeaponApplies(s, gHeldKind)
                                        ? PelletsOn(weapon)
                                        : nullptr;
        if (current_.Raw() != nullptr && current_.Raw() != object) {
            int const back = RestoreObject(current_.Raw());
            if (back > 0) {
                log::Info("biotic god: pellets: the last shotgun's cone back ({} values)", back);
            }
            current_ = {};
        }
        if (object == nullptr) {
            return;
        }
        if (current_.Raw() != object) {
            current_ = ue3::Kept(object);
            log::Info("biotic god: pellets: the cone of {} times {} (on {})", ue3::runtime::FullName(weapon), Fixed(s.pelletSpreadScale),
                ue3::runtime::FullName(object));
        }
        auto const list = gPellets.ElementsOf(object, 64);
        pellets_ = list ? list->count : 0;
        if (!list || list->stride != 8) {
            return;
        }
        double const scale = s.pelletSpreadScale;
        for (std::int32_t i = 0; i < list->count * 2; ++i) {
            Write(object, i, [scale](float original) { return original * scale; });
        }
    }

    int Restore() override {
        current_ = {};
        return LedgerEffect::Restore();
    }

    std::string Status() const override {
        return std::format("{} pellets on the held shotgun; {}", pellets_, Counts());
    }

protected:
    float* Slot(ue3::Object* object, std::int32_t slot) override {
        auto const list = gPellets.ElementsOf(object, 64);
        if (!list || list->stride != 8 || slot < 0 || slot / 2 >= list->count) {
            return nullptr;
        }
        return static_cast<float*>(list->At(slot / 2)) + slot % 2;
    }
    char const* Tag() const override { return "BioticGod.PelletSpread"; }

private:
    // The object whose PelletSpread the held shotgun fires with, or nullptr.
    ue3::Object* PelletsOn(ue3::Object* weapon) {
#if defined(MEVR_GAME_LE1)
        ue3::Object* const stats = gStats.Read<ue3::Object*>(weapon).value_or(nullptr);
        return ue3::runtime::IsAlive(stats) && gPellets.Fits(stats) ? stats : nullptr;
#elif defined(MEVR_GAME_LE2)
        if (!Resolved(gPellets, retryAt_)) {
            return nullptr;
        }
        return gPellets.Fits(weapon) ? weapon : nullptr;
#elif defined(MEVR_GAME_LE3)
        return gPellets.Fits(weapon) ? weapon : nullptr;
#else
        (void)weapon;
        return nullptr;
#endif
    }

    ue3::Kept current_;
    std::int32_t pellets_ = 0;
    double retryAt_ = 0.0;
};

// ---- Effect 4: Barrier's protection, times barrierScale ----------------------------------------------------------------------

#if defined(MEVR_GAME_LE1)
// ME1: KF_Barrier's script, SFXGameContent_Powers.BioShieldEntrenchScript: StartPhase(RELEASE) sets m_fShieldMax from the power's
// m_ShieldBonus, which OnImpact gives the caster (EffectEntrenchShield). The value scaled after each StartPhase (an event the
// power's native code sends, and a script call), for a script whose power (BioPowerScript.m_oPower) is the player's own biotic one.
ue3::FunctionRef gEntrenchStartPhase{"SFXGameContent_Powers.BioShieldEntrenchScript.StartPhase"};
ue3::FieldRef gShieldMax{"SFXGameContent_Powers.BioShieldEntrenchScript", "m_fShieldMax"};
ue3::FieldRef gScriptPower{"SFXGame.BioPowerScript", "m_oPower"};
#elif defined(MEVR_GAME_LE2)
// ME2: the player's Barrier (SFXPower_Barrier and its evolutions, on SFXPower_DefensiveShieldBase: ShieldBoost is the same base
// and TECH, so the biotic test leaves it out): ShieldValue per rank, which the impact multiplies into the pawn's shields.
ue3::ClassRef gShieldBase{"SFXGameContent_Powers.SFXPower_DefensiveShieldBase", ue3::kEveryGame};
ue3::FieldRef gShieldValue{"SFXGameContent_Powers.SFXPower_DefensiveShieldBase", "ShieldValue", ue3::kEveryGame};
#elif defined(MEVR_GAME_LE3)
// ME3: the player's Barrier (SFXPowerCustomAction_DefensiveShield; Fortification is the same base and COMBAT):
// DamageReduction.CurrentValue, which ApplyArmor turns into the armour effect.
ue3::ClassRef gShieldBase{"SFXGameContent.SFXPowerCustomAction_DefensiveShield", ue3::kEveryGame};
ue3::FieldRef gDamageReduction{"SFXGameContent.SFXPowerCustomAction_DefensiveShield", "DamageReduction", ue3::kEveryGame};
ue3::FieldRef gReductionValue{gDamageReduction, "CurrentValue"};
#endif

class BarrierEffect;
BarrierEffect* gBarrier = nullptr;

class BarrierEffect final : public LedgerEffect {
public:
    char const* Name() const override { return "barrier"; }

    void Apply(bg::Settings const& s) override {
        scale_ = s.barrierScale;
        reductionMax_ = s.barrierReductionMax;
        on_ = true;
#if defined(MEVR_GAME_LE1)
        if (NowS() >= hookAt_) {
            hookAt_ = NowS() + 10.0;
            Hook();
        }
#elif defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
        ue3::Object* const pawn = PlayerPawn();
        if (pawn == nullptr) {
            return;
        }
        ForEachPower(pawn, [&](Power const& p) {
            if (!p.biotic || p.className.find("Barrier") == std::string::npos || !Resolved(gShieldBase, retryAt_) ||
                !ue3::IsA(p.object, gShieldBase)) {
                return;
            }
            found_ = p.name;
#if defined(MEVR_GAME_LE2)
            if (!Resolved(gShieldValue, retryAt_)) {
                return;
            }
            auto const list = gShieldValue.ElementsOf(p.object, 16);
            if (!list || list->stride != 4) {
                return;
            }
            double const scale = scale_;
            for (std::int32_t i = 0; i < list->count; ++i) {
                Write(p.object, i, [scale](float original) { return bg::BarrierValue(bg::BarrierKind::Amount, original, scale, 0.0); });
            }
#else
            if (!Resolved(gReductionValue, retryAt_)) {
                gDamageReduction.Reset();
                return;
            }
            double const scale = scale_;
            double const cap = reductionMax_;
            Write(p.object, 0, [scale, cap](float original) { return bg::BarrierValue(bg::BarrierKind::Reduction, original, scale, cap); });
#endif
        });
#endif
    }

    int Restore() override {
        on_ = false;
        return LedgerEffect::Restore();
    }

    std::string Status() const override {
#if defined(MEVR_GAME_LE1)
        return std::format("{}; {} casts seen; {}", hooked_ != nullptr ? "watching KF_Barrier's script" : "KF_Barrier's script not found yet",
            casts_, Counts());
#else
        return std::format("the player's Barrier {}; {}", found_.empty() ? std::string("not found") : found_, Counts());
#endif
    }

#if defined(MEVR_GAME_LE1)
    // After a StartPhase of a Barrier script: the shield it gives scaled, if the power is the player's own biotic one.
    void AfterStartPhase(ue3::Object* script) {
        if (!on_ || !ue3::runtime::IsAlive(script)) {
            return;
        }
        ue3::Object* const power = gScriptPower.Read<ue3::Object*>(script).value_or(nullptr);
        if (!ue3::runtime::IsAlive(power) || !PlayersPower(power)) {
            return;
        }
        ++casts_;
        double const scale = scale_;
        if (Write(script, 0, [scale](float original) { return bg::BarrierValue(bg::BarrierKind::Amount, original, scale, 0.0); })) {
            log::Info("biotic god: barrier: KF_Barrier's shield {} -> {}", Fixed(lastBefore_), Fixed(lastAfter_));
        }
    }
#endif

protected:
    float* Slot(ue3::Object* object, std::int32_t slot) override {
#if defined(MEVR_GAME_LE1)
        return slot == 0 ? gShieldMax.In<float>(object) : nullptr;
#elif defined(MEVR_GAME_LE2)
        auto const list = gShieldValue.ElementsOf(object, 16);
        return list && list->stride == 4 && slot >= 0 && slot < list->count ? static_cast<float*>(list->At(slot)) : nullptr;
#elif defined(MEVR_GAME_LE3)
        void* const data = gDamageReduction.Address(object);
        return slot == 0 && data != nullptr ? gReductionValue.In<float>(data) : nullptr;
#else
        (void)object;
        (void)slot;
        return nullptr;
#endif
    }
    char const* Tag() const override { return "BioticGod.barrier"; }

private:
#if defined(MEVR_GAME_LE1)
    static void OnScriptCall(ue3::Object* context, ue3::Function*, void*) {
        if (gBarrier != nullptr) {
            gBarrier->AfterStartPhase(context);
        }
    }
    static void OnEvent(ue3::Object* context, ue3::Function*, void*, void*) {
        if (gBarrier != nullptr) {
            gBarrier->AfterStartPhase(context);
        }
    }
    // The handlers on the script's own StartPhase once its class is in memory; re-attached whenever the
    // handle epoch advances (world change -> PruneDead() may have evicted an unloaded streamed function
    // whose reloaded copy later reuses the same heap address).
    void Hook() {
        std::uint32_t const epoch = ue3::detail::HandleEpoch();
        if (hookEpoch_ != epoch) {
            hookEpoch_ = epoch;
            hooked_ = nullptr;
        }
        gEntrenchStartPhase.Reset();
        ue3::Function* const fn = gEntrenchStartPhase.Get();
        if (fn == nullptr || fn == hooked_) {
            return;
        }
        gShieldMax.Reset();
        engine::call_function::AddPostHandler(fn, &OnScriptCall);
        engine::process_event::AddPostHandler(fn, &OnEvent);
        hooked_ = fn;
        log::Info("biotic god: barrier: watching {}", gEntrenchStartPhase.Path());
    }
    std::uint32_t hookEpoch_ = 0;
    ue3::Function* hooked_ = nullptr;
    double hookAt_ = 0.0;
    unsigned casts_ = 0;
#endif
    bool on_ = false;
    double scale_ = 1.0;
    double reductionMax_ = 0.9;
    double retryAt_ = 0.0;
    std::string found_;
};

// ---- The mode ----------------------------------------------------------------------------------------------------------------

CooldownEffect gCooldowns;
AimEffect gAim;
PelletEffect gPelletEffect;
BarrierEffect gBarrierEffect;
std::array<bg::Effect*, 4> const gEffects{&gCooldowns, &gAim, &gPelletEffect, &gBarrierEffect};
bg::Runner gRunner{gEffects};

bool gStarted = false;
bool gTried = false;
std::uintptr_t gPawnKey = 0;
unsigned gRestores = 0;

void LogRestore(int restored, char const* why) {
    ++gRestores;
    log::Info("biotic god: {}: every value back ({} restored)", why, restored);
}

} // namespace

bool TryStartup() {
    if (gStarted || gTried) {
        return gStarted;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
    gTried = true;
    gBarrier = &gBarrierEffect;
    if (ue3::Function* const aim = gAimErrorRef.Get()) {
        engine::call_function::AddPostHandler(aim, &OnAimError);
        gAim.hooked_ = true;
    } else {
        log::Warn("biotic god: {} not found: the aim error stays the game's", gAimErrorRef.Path());
    }
    gStarted = true;
    Refresh(true);
    log::Info("biotic god: ready ({}; the player only; research/120)", gSettings.on ? "on" : "off: [BioticGod] on = 1 turns it on");
    return true;
}

void Tick() {
    if (!gStarted) {
        return;
    }
    Refresh(false);
    ue3::Object* const pawn = PlayerPawn();
    auto const key = reinterpret_cast<std::uintptr_t>(pawn);
    if (pawn != nullptr && key != gPawnKey) {
        if (gPawnKey != 0 && gRunner.Active()) {
            LogRestore(gRunner.RestoreAll(), "a new level or pawn");
        }
        gPawnKey = key;
    }
    if (gSettings.on) {
        ReadHeld(pawn);
    }
    bool const wasActive = gRunner.Active();
    int const restored = gRunner.Tick(gSettings);
    if (wasActive && !gRunner.Active()) {
        LogRestore(restored, "off");
    }
}

bool WantsScriptHook() {
    return gStarted && gSettings.on;
}

std::string Console(std::string_view args) {
    std::istringstream words{std::string(args)};
    std::string verb;
    words >> verb;
    verb = ini::Lower(verb);
    if (verb == "on" || verb == "off") {
        std::erase_if(gOverrides, [](auto const& o) { return ini::Lower(o.first) == "on"; });
        gOverrides.emplace_back("on", verb == "on" ? "1" : "0");
    } else if (verb == "set") {
        std::string key;
        std::string value;
        words >> key;
        std::getline(words, value);
        bg::Settings probe = gSettings;
        if (std::string const error = bg::Set(probe, key, ini::Trim(value)); !error.empty()) {
            return "biotic god: " + error;
        }
        std::erase_if(gOverrides, [&](auto const& o) { return ini::Lower(o.first) == ini::Lower(key); });
        gOverrides.emplace_back(key, ini::Trim(value));
    } else if (verb == "clear") {
        gOverrides.clear();
    } else if (verb == "help") {
        return "mevr bioticgod [status|on|off|set <key> <value>|clear]: on, off and set hold for this session over the settings file "
               "(clear drops them). " +
               bg::Help();
    } else if (!verb.empty() && verb != "status") {
        return "mevr bioticgod [status|on|off|set <key> <value>|clear|help]";
    }
    if (!verb.empty() && verb != "status") {
        Refresh(true);
        Tick();  // the change at once, before the status reads it
    }
    std::string out = std::format("biotic god: {} ({}); {}{}", gRunner.Active() ? "on" : "off", gStarted ? "started" : "not started",
        gDescribed, gOverrides.empty() ? "" : std::format(" ({} console overrides)", gOverrides.size()));
    out += std::format("; held {} ({})", gHeld.Live() != nullptr ? ue3::runtime::FullName(gHeld.Raw()) : std::string("nothing"),
        bg::WeaponWord(gHeldKind));
    for (bg::Effect const* const effect : gEffects) {
        out += std::format("\n  {}: {}", effect->Name(), effect->Status());
    }
    if (verb == "status" || verb.empty()) {
        // Each of the player's powers and whether it counts (the biotic test's inputs).
        ForEachPower(PlayerPawn(), [&](Power const& p) {
            ue3::Object* on = nullptr;
            float const* const remaining = CooldownEffect::Timer(p.object, on);
            out += std::format("\n  power {} ({}): game discipline {}, table {}: {}; cooldown {} s", p.name, p.className,
                p.gameDiscipline ? std::to_string(*p.gameDiscipline) : std::string("unread"),
                p.tableDiscipline ? std::to_string(*p.tableDiscipline) : std::string("none"), p.biotic ? "biotic" : "not biotic",
                remaining != nullptr ? Fixed(*remaining) : std::string("unread"));
        });
    }
    return out;
}

std::string StatusJson() {
    std::string out = std::format("{{\"started\": {}, \"on\": {}, \"active\": {}, \"settings\": {}, \"overrides\": {}, \"held\": {}, "
                                  "\"heldKind\": {}, \"restores\": {}",
        gStarted, gSettings.on, gRunner.Active(), Quoted(gDescribed), gOverrides.size(),
        Quoted(gHeld.Live() != nullptr ? ue3::runtime::FullName(gHeld.Raw()) : std::string()), Quoted(bg::WeaponWord(gHeldKind)), gRestores);
    for (bg::Effect const* const effect : gEffects) {
        out += std::format(", {}: {}", Quoted(effect->Name()), Quoted(effect->Status()));
    }
    return out + "}";
}

void Shutdown(bool exiting) {
    if (!exiting && gStarted) {
        int const restored = gRunner.RestoreAll();
        log::Info("biotic god: the mod unloads: every value back ({} restored)", restored);
    }
    gAimOn = false;
    gBarrier = nullptr;
    gHeld = {};
    gHeldKind = -1;
    gPawnKey = 0;
    gStarted = false;
    gTried = false;
    gReadAtS = -1.0;
    gDescribed.clear();
    gOverrides.clear();
    gRunner = bg::Runner{gEffects};
    gAim.hooked_ = false;
}

} // namespace mevr::game::biotic_god
