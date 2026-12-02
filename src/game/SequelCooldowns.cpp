// SPDX-License-Identifier: MIT
// Individual power cooldowns on ME2 and ME3 (game/SequelCooldowns.hpp, research/107).
#include "game/SequelCooldowns.hpp"

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "core/vr/CooldownSharing.hpp"
#include "engine/CallFunction.hpp"
#include "game/Player.hpp"
#include "game/SequelPowers.hpp"
#if defined(MEVR_GAME_LE3)
#include "game/Le3Powers.hpp"
#endif
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>
#include <vector>
#endif

namespace mevr::game::sequel_cooldowns {

#if defined(MEVR_GAME_LE2) || defined(MEVR_GAME_LE3)
namespace {

enum class Force { Auto, On, Off };
Force gForce = Force::Auto;  // `mevr cooldowns on|off|auto` (this session only)
bool gSetting = true;        // [PowerWheel] individualCooldowns
bool gConfigured = false;
bool gStarted = false;
bool gTried = false;

bool Wanted() {
    return gStarted && (gForce == Force::On || (gForce == Force::Auto && gSetting));
}

std::string Seconds(std::optional<float> value) {
    return value && std::isfinite(*value) ? std::format("{:.2f} s", *value) : std::string("unread");
}

#if defined(MEVR_GAME_LE2)
// ---- ME2: the player's power instances' UsesSharedCooldown, cleared each tick (research/107 sections 2 and 5) ----------------
ue3::FieldRef gShared{"SFXGame.SFXPower", "UsesSharedCooldown", ue3::kEveryGame};
// For `mevr cooldowns status` only: the BioPower's own timer and the manager's shared one (research/107 section 2.1).
ue3::FieldRef gOldRemaining{"SFXGame.BioPower", "m_fCooldownRemaining", ue3::kEveryGame};
ue3::FieldRef gOldTotal{"SFXGame.BioPower", "m_fTotalCooldownTime", ue3::kEveryGame};
ue3::FieldRef gSharedRemaining{"SFXGame.SFXPowerManager", "m_fSharedCooldownRemaining", ue3::kEveryGame};
ue3::FieldRef gSharedTotal{"SFXGame.SFXPowerManager", "m_fSharedCooldownTotal", ue3::kEveryGame};

constexpr std::size_t kKeep = 128;
std::vector<ue3::Kept> gCleared;  // the instances whose bit this module cleared: set back when turned off or unloaded
unsigned gClearedTotal = 0;

std::string PowerName(ue3::Object* power) {
    auto const name = sequel_powers::name.Read<ue3::Name>(power);
    return name ? ue3::runtime::NameText(*name) : ue3::runtime::FullName(power);
}

void Remember(ue3::Object* power) {
    for (ue3::Kept& kept : gCleared) {
        if (kept.Raw() == power) {
            kept = ue3::Kept(power);  // the same object, or another one a load put at its address
            return;
        }
    }
    if (gCleared.size() >= kKeep) {
        std::erase_if(gCleared, [](ue3::Kept const& kept) { return kept.Live() == nullptr; });
    }
    if (gCleared.size() < kKeep) {
        gCleared.emplace_back(power);
    }
}

int Restore() {
    int restored = 0;
    for (ue3::Kept const& kept : gCleared) {
        if (ue3::Object* const power = kept.Live(); power != nullptr && gShared.WriteBool(power, true)) {
            ++restored;
        }
    }
    gCleared.clear();
    return restored;
}

void TickLe2(ue3::Object* pawn) {
    if (!Wanted()) {
        if (!gCleared.empty()) {
            int const restored = Restore();
            log::Info("cooldowns: off: the player's powers share their cooldown again (SFXPower.UsesSharedCooldown set back on {})",
                restored);
        }
        return;
    }
    ue3::Object* const manager = pawn != nullptr ? sequel_powers::ManagerOf(pawn) : nullptr;
    if (!ue3::runtime::IsAlive(manager)) {
        return;
    }
    auto const list = sequel_powers::powers.ElementsOf(manager);
    if (!list) {
        return;
    }
    // Every instance on the manager's list, the evolved ones too (the game keeps them there: SFXPowerManager.HasPowerBeenEvolved
    // finds them in Powers by class), whatever it shows: one bool read each, a write only for one still shared.
    std::string names;
    int cleared = 0;
    for (int i = 0; i < list->count && i < sequel_powers::kMaxPowers; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const power = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(power) || !gShared.ReadBool(power).value_or(false)) {
            continue;
        }
        if (!gShared.WriteBool(power, false)) {
            continue;
        }
        Remember(power);
        ++cleared;
        names += std::format("{}{}", names.empty() ? "" : ", ", PowerName(power));
    }
    if (cleared > 0) {
        gClearedTotal += static_cast<unsigned>(cleared);
        log::Info("cooldowns: each recharges on its own (SFXPower.UsesSharedCooldown cleared on {} of the player's powers): {}", cleared,
            names);
    }
}

std::string StatusLe2() {
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const manager = pawn != nullptr ? sequel_powers::ManagerOf(pawn) : nullptr;
    if (!ue3::runtime::IsAlive(manager)) {
        return "; no player power manager (not on foot?)";
    }
    std::string out = std::format("; the manager's shared timer {} of {}", Seconds(gSharedRemaining.Read<float>(manager)),
        Seconds(gSharedTotal.Read<float>(manager)));
    auto const list = sequel_powers::powers.ElementsOf(manager);
    if (!list) {
        return out + "; no powers";
    }
    bool const individual = Individual();
    for (int i = 0; i < list->count && i < sequel_powers::kMaxPowers; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const power = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(power) || !sequel_powers::Learned(power)) {
            continue;
        }
        auto const shared = gShared.ReadBool(power);
        ue3::Object* const old = sequel_powers::oldPower.Read<ue3::Object*>(power).value_or(nullptr);
        bool const oldAlive = ue3::runtime::IsAlive(old);
        out += std::format("\n  {}{}: shared {}; remaining {} of {}; its BioPower {} of {}", PowerName(power),
            sequel_powers::visible.ReadBool(power).value_or(false) ? "" : " (not on the HUD)",
            shared ? (*shared ? "true" : "false") : "unread", Seconds(sequel_powers::Seconds(power, sequel_powers::cooldownRemaining)),
            Seconds(sequel_powers::TotalSeconds(power, individual)), Seconds(oldAlive ? gOldRemaining.Read<float>(old) : std::nullopt),
            Seconds(oldAlive ? gOldTotal.Read<float>(old) : std::nullopt));
    }
    return out;
}
#endif  // ME2

#if defined(MEVR_GAME_LE3)
// ---- ME3: SFXPowerManager.SetSharedCooldown narrowed to the power that calls it (research/107 sections 3 and 5) ---------------
namespace cs = vr::cooldown_sharing;

ue3::FunctionRef gSetShared{"SFXGame.SFXPowerManager.SetSharedCooldown", ue3::kEveryGame};
ue3::FunctionRef gResetPowerCooldown{"SFXGame.SFXPowerCustomAction.ResetPowerCooldown", ue3::kEveryGame};
ue3::FieldRef gShared{"SFXGame.SFXPowerCustomActionBase", "UsesSharedCooldown", ue3::kEveryGame};
ue3::FieldRef gMyPawn{"SFXGame.SFXPowerManager", "MyPawn", ue3::kEveryGame};
ue3::FieldRef gDisabled{"SFXGame.SFXPowerManager", "SharedCooldownDisabled", ue3::kEveryGame};
ue3::Function* gSetSharedFn = nullptr;
ue3::Name gResetName{};  // ResetPowerCooldown's name: the refund, by the calling frame's function
bool gHaveResetName = false;
std::int32_t gOffset = -1;
std::uint32_t gMask = 0;

constexpr std::size_t kMax = static_cast<std::size_t>(sequel_powers::kMaxPowers);  // 128: the roster's cap
std::array<cs::Member, kMax> gMembers{};
std::array<void const*, kMax> gClearOut{};

// The one open bracket (SetSharedCooldown makes no calls of its own: it never nests).
struct Bracket {
    bool open = false;
    ue3::Object* manager = nullptr;
    ue3::Object* caller = nullptr;
    bool refund = false;
    std::size_t count = 0;
    std::array<ue3::Object*, kMax> cleared{};
};
Bracket gBracket;

struct Counts {
    unsigned calls = 0;     // the player's manager's SetSharedCooldown calls seen
    unsigned narrowed = 0;  // ...made for the calling power alone
    unsigned passed = 0;    // ...left as the game makes them (a caller that isn't one of its powers, sharing off, nothing to keep)
    unsigned resets = 0;    // ...a reset made again for every power (the game's "every power ready")
    unsigned refunds = 0;   // ...a reset of the caller's own (ResetPowerCooldown), kept narrowed
};
Counts gCounts;
ue3::Name gLastCaller{};
bool gHaveLastCaller = false;
float gLastSeconds = 0.0f;
std::size_t gLastKept = 0;
bool gToldFirst = false;

std::uint32_t* Word(ue3::Object* power) {
    return reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::uint8_t*>(power) + gOffset);
}

std::string PowerName(ue3::Object* power) {
    auto const name = le3_powers::name.Read<ue3::Name>(power);
    return name ? ue3::runtime::NameText(*name) : ue3::runtime::FullName(power);
}

// The bracket's way in (inside the CallFunction hook, before the game's call): with individual cooldowns on and the call the
// player's manager's, made by one of its own shared powers, every other shared power's bit cleared for this call. The token is
// 1 (0: nothing written, the game's own call).
std::uint64_t Enter(ue3::Object* manager, ue3::Function* function) {
    if (function != gSetSharedFn || gBracket.open || !Individual()) {
        return 0;
    }
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    if (pawn == nullptr || gMyPawn.Read<ue3::Object*>(manager).value_or(nullptr) != pawn) {
        return 0;  // a squadmate's or an enemy's manager: the game's own (the owner: Shepard only)
    }
    ++gCounts.calls;
    ue3::Object* const caller = engine::call_function::ScopedCallerObject();
    if (!ue3::runtime::IsAlive(caller) || !ue3::IsA(caller, le3_powers::powerClass) || gDisabled.ReadBool(manager).value_or(true)) {
        ++gCounts.passed;
        return 0;
    }
    auto const list = le3_powers::powers.ElementsOf(manager);
    if (!list || list->count > sequel_powers::kMaxPowers) {
        ++gCounts.passed;
        return 0;
    }
    std::size_t members = 0;
    for (int i = 0; i < list->count; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const power = slot != nullptr ? *slot : nullptr;
        if (ue3::runtime::IsAlive(power)) {
            gMembers[members++] = {power, (*Word(power) & gMask) != 0};
        }
    }
    bool const callerShared = (*Word(caller) & gMask) != 0;
    std::size_t const count = cs::Narrow(std::span<cs::Member const>(gMembers.data(), members), caller, callerShared, false, gClearOut);
    if (count == 0) {
        ++gCounts.passed;
        return 0;
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto* const power = static_cast<ue3::Object*>(const_cast<void*>(gClearOut[i]));
        std::uint32_t* const word = Word(power);
        *word &= ~gMask;
        write_journal::Wrote("SequelCooldowns.UsesSharedCooldown (one call)", word, sizeof(std::uint32_t));
        gBracket.cleared[i] = power;
    }
    bool refund = false;
    if (ue3::Function* const node = engine::call_function::ScopedCallerFunction();
        gHaveResetName && node != nullptr && ue3::runtime::IsAlive(node)) {
        refund = ue3::runtime::Get().NameOf(node) == gResetName;
    }
    gBracket.open = true;
    gBracket.manager = manager;
    gBracket.caller = caller;
    gBracket.refund = refund;
    gBracket.count = count;
    ++gCounts.narrowed;
    return 1;
}

// The bits put back (each object still alive): the way out, and a reset's before the game's call again.
void CloseBracket() noexcept {
    if (!gBracket.open) {
        return;
    }
    for (std::size_t i = 0; i < gBracket.count; ++i) {
        ue3::Object* const power = gBracket.cleared[i];
        if (ue3::runtime::IsAlive(power)) {
            *Word(power) |= gMask;
        }
    }
    gBracket.open = false;
    gBracket.count = 0;
}

// In the hook's __finally (no logging, no allocation: the CallScope contract).
void Leave(ue3::Object* /*manager*/, ue3::Function* /*function*/, std::uint64_t token) noexcept {
    if (token != 0) {
        CloseBracket();
    }
}

// After the game's loop, still inside the bracket: what the caller got. Nothing left to run is a reset: the game's "every power
// ready" (Throw's evolution, the Sentinel passive) is made again with every bit as the game has it; the caller's own refund
// (ResetPowerCooldown: a Biotic Charge that couldn't move) stays its own.
void After(ue3::Object* manager, ue3::Function* /*function*/, void* /*result*/) {
    if (!gBracket.open || manager != gBracket.manager) {
        return;
    }
    ue3::Object* const caller = gBracket.caller;
    float const after = ue3::runtime::IsAlive(caller) ? le3_powers::remaining.Read<float>(caller).value_or(0.0f) : 0.0f;
    if (auto const name = le3_powers::name.Read<ue3::Name>(caller)) {
        gLastCaller = *name;
        gHaveLastCaller = true;
    }
    gLastSeconds = after;
    gLastKept = gBracket.count;
    std::string const name = PowerName(caller);
    if (!cs::ResetsEveryone(after, gBracket.refund)) {
        if (cs::IsReset(after)) {
            ++gCounts.refunds;
            log::Info("cooldowns: {} ready again on its own (ResetPowerCooldown: the {} other powers keep theirs)", name, gBracket.count);
        } else {
            log::Info("cooldowns: {} recharges on its own: {:.2f} s (SFXPowerManager.SetSharedCooldown narrowed: {} other powers kept{})",
                name, after, gBracket.count, gToldFirst ? "" : "; the first, by the power's own call");
            gToldFirst = true;
        }
        return;
    }
    CloseBracket();
    ++gCounts.resets;
    ue3::Params args(ue3::runtime::Get(), gSetSharedFn);
    bool const ok = args.Set("fCooldown", 0.0f) && ue3::runtime::Call(manager, gSetSharedFn, args);
    log::Info("cooldowns: {} reset every power{} (SetSharedCooldown(0.0) made again with the game's own bits)", name,
        ok ? "" : ": the call failed, only its own reset");
}

std::string StatusLe3() {
    std::string out = std::format("; the bracket: {} calls of the player's manager, {} narrowed, {} as the game makes them, {} resets of every "
                                  "power, {} refunds kept narrowed; the last caller {} ({:.2f} s, {} others kept); the hook {}",
        gCounts.calls, gCounts.narrowed, gCounts.passed, gCounts.resets, gCounts.refunds,
        gHaveLastCaller ? ue3::runtime::NameText(gLastCaller) : std::string("none"), gLastSeconds, gLastKept,
        engine::call_function::Installed() ? "in" : "not in yet");
    ue3::Object* const pawn = player::BioPawn(player::Controller());
    ue3::Object* const manager = pawn != nullptr ? le3_powers::manager.Read<ue3::Object*>(pawn).value_or(nullptr) : nullptr;
    if (!ue3::runtime::IsAlive(manager)) {
        return out + "; no player power manager (not on foot?)";
    }
    out += std::format("; SharedCooldownDisabled {}", gDisabled.ReadBool(manager).value_or(false));
    auto const list = le3_powers::powers.ElementsOf(manager);
    if (!list || list->count > sequel_powers::kMaxPowers) {
        return out + "; no powers";
    }
    for (int i = 0; i < list->count; ++i) {
        auto** const slot = static_cast<ue3::Object**>(list->At(i));
        ue3::Object* const power = slot != nullptr ? *slot : nullptr;
        if (!ue3::runtime::IsAlive(power) || !(le3_powers::rank.Read<float>(power).value_or(0.0f) > 0.0f)) {
            continue;
        }
        auto const shared = gShared.ReadBool(power);
        out += std::format("\n  {}{}: shared {}; remaining {} of {}", PowerName(power),
            le3_powers::visible.ReadBool(power).value_or(false) ? "" : " (not on the HUD)",
            shared ? (*shared ? "true" : "false") : "unread", Seconds(le3_powers::remaining.Read<float>(power)),
            Seconds(le3_powers::total.Read<float>(power)));
    }
    return out;
}
#endif  // ME3

}  // namespace

bool TryStartup() {
    if (gStarted || gTried) {
        return gStarted;
    }
    if (!ue3::runtime::Up()) {
        return false;
    }
    gTried = true;
#if defined(MEVR_GAME_LE2)
    ue3::PropertyInfo const* const flag = gShared.Get();
    if (flag == nullptr || flag->kind != ue3::Kind::Bool || flag->boolMask == 0 || sequel_powers::manager.Get() == nullptr ||
        sequel_powers::powers.Get() == nullptr) {
        log::Warn("cooldowns: SFXPower.UsesSharedCooldown, BioPawn.PowerManager or SFXPowerManager.Powers not found: ME2's powers keep "
                  "their shared cooldown");
        return false;
    }
    gStarted = true;
    log::Info("cooldowns: ME2: the player's powers recharge each on its own while [PowerWheel] individualCooldowns = 1 "
              "(SFXPower.UsesSharedCooldown cleared on the player's instances; the squad keeps the game's shared cooldown)");
#else
    gSetSharedFn = gSetShared.Get();
    ue3::PropertyInfo const* const flag = gShared.Get();
    if (gSetSharedFn == nullptr || flag == nullptr || flag->kind != ue3::Kind::Bool || flag->boolMask == 0 || gMyPawn.Get() == nullptr ||
        gDisabled.Get() == nullptr || le3_powers::powers.Get() == nullptr || le3_powers::powerClass.Get() == nullptr ||
        le3_powers::remaining.Get() == nullptr) {
        log::Warn("cooldowns: SFXPowerManager.SetSharedCooldown, MyPawn, SharedCooldownDisabled, SFXPowerCustomActionBase."
                  "UsesSharedCooldown or Powers not found: ME3's powers keep their shared cooldown");
        gSetSharedFn = nullptr;
        return false;
    }
    gOffset = flag->offset;
    gMask = flag->boolMask;
    if (ue3::Function* const reset = gResetPowerCooldown.Get()) {
        gResetName = ue3::runtime::Get().NameOf(reset);
        gHaveResetName = true;
    } else {
        log::Warn("cooldowns: SFXPowerCustomAction.ResetPowerCooldown not found: a power's own refund resets every power");
    }
    if (!engine::call_function::AddScopedHandler(gSetSharedFn, &Enter, &Leave)) {
        log::Warn("cooldowns: the CallFunction hook refused a bracket on SFXPowerManager.SetSharedCooldown: ME3's powers keep their "
                  "shared cooldown");
        gSetSharedFn = nullptr;
        return false;
    }
    engine::call_function::AddPostHandler(gSetSharedFn, &After);
    gStarted = true;
    log::Info("cooldowns: ME3: the player's powers recharge each on its own while [PowerWheel] individualCooldowns = 1 "
              "(SFXPowerManager.SetSharedCooldown narrowed to the calling power, each call only; the squad keeps the game's)");
#endif
    return true;
}

void Configure(bool individual) {
    if (gConfigured && individual == gSetting) {
        return;
    }
    gConfigured = true;
    gSetting = individual;
    log::Info("cooldowns: [PowerWheel] individualCooldowns = {}: {}", individual ? 1 : 0,
        individual ? "each of the player's powers recharges on its own (ME1's rule)" : "the game's shared cooldown");
}

void Tick(ue3::Object* playerPawn) {
#if defined(MEVR_GAME_LE2)
    TickLe2(playerPawn);
#else
    (void)playerPawn;
#endif
}

bool Individual() {
#if defined(MEVR_GAME_LE3)
    return Wanted() && engine::call_function::Installed();
#else
    return Wanted();
#endif
}

bool WantsScriptHook() {
#if defined(MEVR_GAME_LE3)
    return Wanted();
#else
    return false;
#endif
}

std::string Console(std::string_view args) {
    std::string verb(args);
    verb.erase(0, verb.find_first_not_of(' '));
    verb.erase(verb.find_last_not_of(' ') + 1);
    if (verb == "on") {
        gForce = Force::On;
    } else if (verb == "off") {
        gForce = Force::Off;
    } else if (verb == "auto") {
        gForce = Force::Auto;
    } else if (!verb.empty() && verb != "status") {
        return "mevr cooldowns [status|on|off|auto]: on makes each of the player's powers recharge on its own, off gives them the "
               "game's shared cooldown, auto the setting ([PowerWheel] individualCooldowns); this session only";
    }
#if defined(MEVR_GAME_LE2)
    if (gForce != Force::Auto || !verb.empty()) {
        TickLe2(player::BioPawn(player::Controller()));  // the bits as asked, before the status reads them
    }
#endif
    std::string out = std::format("cooldowns: {} ({}; [PowerWheel] individualCooldowns = {}; {})",
        Individual() ? "individual" : "shared", gForce == Force::On ? "forced on" : gForce == Force::Off ? "forced off" : "auto",
        gSetting ? 1 : 0, gStarted ? "started" : "not started: a name is missing (see the log)");
#if defined(MEVR_GAME_LE2)
    out += std::format("; {} bits cleared so far, {} kept to set back", gClearedTotal, gCleared.size());
    out += StatusLe2();
#else
    out += StatusLe3();
#endif
    return out;
}

void Shutdown(bool exiting) {
#if defined(MEVR_GAME_LE2)
    if (!exiting && !gCleared.empty()) {
        int const restored = Restore();
        log::Info("cooldowns: the mod unloads: SFXPower.UsesSharedCooldown set back on {} of the player's powers", restored);
    }
    gCleared.clear();
    gClearedTotal = 0;
#else
    (void)exiting;
    // The handlers go with the CallFunction hook (ClearHandlers); a call in flight has put its bits back in its __finally.
    gSetSharedFn = nullptr;
    gBracket = {};
    gCounts = {};
    gHaveLastCaller = false;
    gToldFirst = false;
#endif
    gStarted = false;
    gTried = false;
    gConfigured = false;
    gForce = Force::Auto;
}
#else
// ME1: its cooldowns are individual by nature (BioPower's own timers); nothing here.
bool TryStartup() {
    return false;
}
void Configure(bool) {}
void Tick(ue3::Object*) {}
bool Individual() {
    return false;
}
bool WantsScriptHook() {
    return false;
}
std::string Console(std::string_view) {
    return "cooldowns: ME1's powers recharge each on its own by nature (research/107)";
}
void Shutdown(bool) {}
#endif

}  // namespace mevr::game::sequel_cooldowns
