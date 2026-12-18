// SPDX-License-Identifier: MIT
#include "engine/KismetCoverCheck.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"
#include "engine/NativeHook.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace mevr::engine::kismet_cover_check {
namespace {

constexpr char const* kHookName = "USFXSeqAct_IsPawnInCover::Activated";
constexpr std::uint32_t kActivatedRva = addresses::kIsPawnInCoverActivated;

using tActivated = void(void* action);

NativeHook<tActivated> gHook;
std::atomic<After> gAfter{nullptr};

// The module's answer, guarded: a fault there keeps the game's own answer and stops asking for this load.
void Ask(After after, void* action) {
    __try {
        after(action);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gAfter.store(nullptr, std::memory_order_relaxed);
    }
}

void ActivatedHook(void* action) {
    gHook.Enter();
    __try {
        gHook.Orig()(action);
        if (After const after = gAfter.load(std::memory_order_relaxed); after != nullptr && action != nullptr) {
            Ask(after, action);
        }
    } __finally {
        gHook.Leave();
    }
}

} // namespace

bool Install(hook::Context& init) {
    if (gHook.Installed()) {
        return true;
    }
    if constexpr (kActivatedRva == 0) {
        return false;  // no such action on this game
    }
    if (!gHook.Install(init, kHookName, kActivatedRva, &ActivatedHook)) {
        return false;
    }
    log::Info("hooked {}", kHookName);
    return true;
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    gAfter.store(nullptr, std::memory_order_relaxed);
    if (!gHook.Installed()) {
        return true;
    }
    bool const drained = gHook.Uninstall(init, kHookName, waitForCalls);
    if (!gHook.Installed()) {
        log::Info("unhooked {}", kHookName);
    }
    return drained;
}

bool Installed() {
    return gHook.Installed();
}

void SetAfter(After after) {
    gAfter.store(after, std::memory_order_relaxed);
}

} // namespace mevr::engine::kismet_cover_check
