// SPDX-License-Identifier: MIT
#include "engine/KismetCoverCheck.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace mevr::engine::kismet_cover_check {
namespace {

constexpr char const* kHookName = "USFXSeqAct_IsPawnInCover::Activated";
constexpr std::uint32_t kActivatedRva = addresses::kIsPawnInCoverActivated;

using tActivated = void(void* action);

tActivated* gOrig = nullptr;  // written before the hook goes live (core/Hook)
bool gInstalled = false;
std::atomic<int> gInFlight{0};
std::atomic<After> gAfter{nullptr};

bool IsFunctionStart(void* address) {
    DWORD64 imageBase = 0;
    auto const* const entry = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(address), &imageBase, nullptr);
    return entry != nullptr && imageBase + entry->BeginAddress == reinterpret_cast<DWORD64>(address);
}

// The module's answer, guarded: a fault there keeps the game's own answer and stops asking for this load.
void Ask(After after, void* action) {
    __try {
        after(action);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gAfter.store(nullptr, std::memory_order_relaxed);
    }
}

void ActivatedHook(void* action) {
    gInFlight.fetch_add(1, std::memory_order_acquire);
    __try {
        gOrig(action);
        if (After const after = gAfter.load(std::memory_order_relaxed); after != nullptr && action != nullptr) {
            Ask(after, action);
        }
    } __finally {
        gInFlight.fetch_sub(1, std::memory_order_release);
    }
}

} // namespace

bool Install(hook::Context& init) {
    if (gInstalled) {
        return true;
    }
    if constexpr (kActivatedRva == 0) {
        return false;  // no such action on this game
    }
    void* const target = init.Resolve(kActivatedRva);
    if (target == nullptr || !IsFunctionStart(target)) {
        log::Error("scripted cover: the native cover check at {} is not a function start; not hooking", target);
        return false;
    }
    if (!hook::Install(init, kHookName, reinterpret_cast<tActivated*>(target), &ActivatedHook, gOrig)) {
        log::Error("scripted cover: the native cover check's hook failed: its scripts keep the game's answer");
        return false;
    }
    gInstalled = true;
    log::Info("hooked {}", kHookName);
    return true;
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    gAfter.store(nullptr, std::memory_order_relaxed);
    if (!gInstalled) {
        return true;
    }
    if (!hook::Uninstall(init, kHookName)) {
        return false;
    }
    gInstalled = false;
    for (int i = 0; waitForCalls && i < 200 && gInFlight.load() > 0; ++i) {
        Sleep(1);
    }
    bool const drained = gInFlight.load() == 0;
    if (!drained && waitForCalls) {
        log::Error("scripted cover: {} native cover check call(s) still in the hook 200 ms after unhooking", gInFlight.load());
    }
    log::Info("unhooked {}", kHookName);
    return drained;
}

bool Installed() {
    return gInstalled;
}

void SetAfter(After after) {
    gAfter.store(after, std::memory_order_relaxed);
}

} // namespace mevr::engine::kismet_cover_check
