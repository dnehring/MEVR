// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <span>

// Individual power cooldowns on ME2 and ME3, as ME1 has them (research/107; the owner, 2026-12-02: "fully adopt the idea of
// individual cooldowns like Mass Effect 1 has", the player only). ME3's whole sharing is one script function,
// SFXPowerManager.SetSharedCooldown(fCooldown), writing the cast power's length into every power of the manager whose
// UsesSharedCooldown is set. game/SequelCooldowns brackets that call: for the call only, the other powers' bits are cleared,
// so the game's own loop writes the calling power alone. These are the bracket's rules, without engine types (unit-tested in
// tests/CooldownSharingTests.cpp). No state; header-only.
namespace mevr::vr::cooldown_sharing {

// One power of the manager's Powers list as the bracket reads it: the object (compared only, never read through) and its
// UsesSharedCooldown bit now.
struct Member {
    void const* power = nullptr;
    bool shared = false;
};

// The powers to clear for one SetSharedCooldown call made by `caller`: every other member whose bit is set. None when the
// manager has sharing switched off (SharedCooldownDisabled: the game returns at once), when the caller doesn't share (a
// grenade, an ammo power, Unity: they never call it) or isn't one of the members (an exec or a controller calling: the game's
// own call), or when the list is longer than `outClear` (a roster we don't know: refused whole, as the power wheel's read).
// Returns how many were written to outClear.
inline std::size_t Narrow(std::span<Member const> powers, void const* caller, bool callerShared, bool managerDisabled,
    std::span<void const*> outClear) {
    if (managerDisabled || !callerShared || caller == nullptr || powers.size() > outClear.size()) {
        return 0;
    }
    bool member = false;
    for (Member const& m : powers) {
        member = member || m.power == caller;
    }
    if (!member) {
        return 0;
    }
    std::size_t count = 0;
    for (Member const& m : powers) {
        if (m.power != caller && m.power != nullptr && m.shared) {
            outClear[count++] = m.power;
        }
    }
    return count;
}

// After the narrowed call: the caller's CurrentCooldownTime as the game left it. Nothing left to run means the call was a
// reset (SetSharedCooldown(0.0)), not the start of a cooldown.
inline bool IsReset(float callerAfter) {
    return !(callerAfter > 0.0f);  // NaN counts as a reset: the game's own call then decides
}

// Whether a reset is the game's "every power ready" (ME3's Throw evolution 3 on impact, the Sentinel passive's chance on a
// release: the game's own SetSharedCooldown(0.0) is made again with every bit as the game has it), or the refund of the
// caller's own cooldown (SFXPowerCustomAction.ResetPowerCooldown: a Biotic Charge that couldn't move the caster, ME3's
// "no cooldown" evolutions; it stays narrowed, the caller alone ready, as ME1 refunds one power).
inline bool ResetsEveryone(float callerAfter, bool refund) {
    return IsReset(callerAfter) && !refund;
}

} // namespace mevr::vr::cooldown_sharing
