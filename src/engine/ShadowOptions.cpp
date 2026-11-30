// SPDX-License-Identifier: MIT
#include "engine/ShadowOptions.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"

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
tApply* gOrig = nullptr;
bool gInstalled = false;
std::atomic<int> gInFlight{0};
std::atomic<unsigned> gCalls{0};
std::atomic<unsigned> gCleared{0};

bool IsFunctionStart(void* address) {
    DWORD64 imageBase = 0;
    auto const* const entry = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(address), &imageBase, nullptr);
    return entry != nullptr && imageBase + entry->BeginAddress == reinterpret_cast<DWORD64>(address);
}

// The copy is read the same way the original options would be; the player's own stay as they are. The copy needs no
// write journal entry: it is our stack, not engine memory.
void Prepare(void const* options, unsigned char (&copy)[kOptionsBytes]) {
    __try {
        std::memcpy(copy, options, kOptionsBytes);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        std::memset(copy, 0, kOptionsBytes);  // unreadable: the caller falls back to the original
    }
}

void ApplyHook(void* profile, void* options) {
    gInFlight.fetch_add(1, std::memory_order_acquire);
    gCalls.fetch_add(1, std::memory_order_relaxed);
    __try {
        if (options == nullptr) {
            gOrig(profile, options);
        } else {
            unsigned char copy[kOptionsBytes];
            Prepare(options, copy);
            std::uint32_t flags = 0;
            std::memcpy(&flags, copy + kFlagsOffset, sizeof flags);
            std::uint32_t original = 0;
            std::memcpy(&original, static_cast<unsigned char const*>(options) + kFlagsOffset, sizeof original);
            if (flags != original) {
                gOrig(profile, options);  // the copy failed: the game's own as it was
            } else {
                if ((flags & kShadowBit) != 0) gCleared.fetch_add(1, std::memory_order_relaxed);
                flags &= ~kShadowBit;
                std::memcpy(copy + kFlagsOffset, &flags, sizeof flags);
                gOrig(profile, copy);
            }
        }
    } __finally {
        gInFlight.fetch_sub(1, std::memory_order_release);
    }
}

}  // namespace

bool Install(hook::Context& init) {
    if (gInstalled) return true;
    if (kApplyRva == 0) return false;
    void* const target = init.Resolve(kApplyRva);
    if (target == nullptr || !IsFunctionStart(target)) {
        log::Error("shadow options: ApplyGraphicsOptions at {} is not a function start; shadows stay switched off after each return only",
            target);
        return false;
    }
    if (!hook::Install(init, kHookName, reinterpret_cast<tApply*>(target), &ApplyHook, gOrig)) {
        log::Error("shadow options: the ApplyGraphicsOptions hook failed");
        return false;
    }
    gInstalled = true;
    log::Info("shadow options: hooked {} at {}: every re-apply of the graphics options keeps shadows off (the saved profile untouched)",
        kHookName, target);
    return true;
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    if (!gInstalled) return true;
    if (!hook::Uninstall(init, kHookName)) return false;
    gInstalled = false;
    for (int i = 0; waitForCalls && i < 200 && gInFlight.load() > 0; ++i) Sleep(1);
    log::Info("shadow options: unhooked {} ({} re-applies, {} with the player's shadows on)", kHookName, gCalls.load(), gCleared.load());
    return gInFlight.load() == 0;
}

bool Installed() { return gInstalled; }
unsigned Cleared() { return gCleared.load(std::memory_order_relaxed); }
unsigned Calls() { return gCalls.load(std::memory_order_relaxed); }

}  // namespace mevr::engine::shadow_options
