// SPDX-License-Identifier: MIT
#include "engine/ShadowOptions.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"
#include "engine/NativeHook.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>

namespace mevr::engine::shadow_options {
namespace {

constexpr char const* kHookName = "BioGamerProfile::ApplyGraphicsOptions";
// research/62: the options it is given are the profile's GameOptions (0xB0 bytes); the flag word at +0xAC holds the shadow
// option in bit 3, which the body turns into both live switches and the engine client's copy.
constexpr std::size_t kOptionsBytes = 0xB0;
constexpr std::size_t kFlagsOffset = 0xAC;
constexpr std::uint32_t kShadowBit = 1u << 3;

#if defined(MEVR_GAME_LE1)
constexpr std::uint32_t kApplyRva = addresses::kApplyGraphicsOptions;
#else
constexpr std::uint32_t kApplyRva = 0;  // ME2 has no such path, ME3 another one (research/62)
#endif

using tApply = void(void* profile, void* options);
NativeHook<tApply> gHook;
std::atomic<unsigned> gCalls{0};
std::atomic<unsigned> gCleared{0};

// The copy is read the same way the original options would be; the player's own stay as they are. The copy needs no
// write journal entry: it is our stack, not engine memory.
bool Prepare(void const* options, unsigned char (&copy)[kOptionsBytes]) {
    __try {
        std::memcpy(copy, options, kOptionsBytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ApplyHook(void* profile, void* options) {
    gHook.Enter();
    gCalls.fetch_add(1, std::memory_order_relaxed);
    __try {
        if (options == nullptr) {
            gHook.Orig()(profile, options);
        } else {
            unsigned char copy[kOptionsBytes];
            if (!Prepare(options, copy)) {
                gHook.Orig()(profile, options);  // unreadable: fall back to original without touching it outside SEH
            } else {
                std::uint32_t flags = 0;
                std::memcpy(&flags, copy + kFlagsOffset, sizeof flags);
                if ((flags & kShadowBit) != 0) gCleared.fetch_add(1, std::memory_order_relaxed);
                flags &= ~kShadowBit;
                std::memcpy(copy + kFlagsOffset, &flags, sizeof flags);
                gHook.Orig()(profile, copy);
            }
        }
    } __finally {
        gHook.Leave();
    }
}

}  // namespace

bool Install(hook::Context& init) {
    if (gHook.Installed()) return true;
    void* target = nullptr;
    if (!gHook.Install(init, kHookName, kApplyRva, &ApplyHook, &target)) return false;
    log::Info("shadow options: hooked {} at {}: every re-apply of the graphics options keeps shadows off (the saved profile untouched)",
        kHookName, target);
    return true;
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    if (!gHook.Installed()) return true;
    bool const drained = gHook.Uninstall(init, kHookName, waitForCalls);
    if (!gHook.Installed()) {
        log::Info("shadow options: unhooked {} ({} re-applies, {} with the player's shadows on)", kHookName, gCalls.load(), gCleared.load());
    }
    return drained;
}

bool Installed() { return gHook.Installed(); }
unsigned Cleared() { return gCleared.load(std::memory_order_relaxed); }
unsigned Calls() { return gCalls.load(std::memory_order_relaxed); }

}  // namespace mevr::engine::shadow_options
