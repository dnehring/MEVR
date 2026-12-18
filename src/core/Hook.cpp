// SPDX-License-Identifier: MIT
#include "core/Hook.hpp"

#include "core/Log.hpp"

// core/Hook's own MinHook instance (mevr-minhook-private): the renamed names first, then MinHook's header.
#include "core/MinHookPrivate.h"
#include <MinHook.h>

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

namespace mevr::hook {
namespace {

// Our MinHook's hooks by full name (MinHook keys them by target). One instance per DLL (host, mod), apart from the
// mevr-minhook instance Halcyon's renderer uses in the host, so a target Halcyon hooked can be hooked here as well.
struct Owned {
    std::string name;
    void* target = nullptr;
};
std::mutex gLock;
std::vector<Owned> gOwned;
bool gMinHookReady = false;

bool InstallMinHook(std::string const& fullName, void* target, void* detour, void** original) {
    std::lock_guard const lock(gLock);
    for (Owned const& owned : gOwned) {
        if (owned.name == fullName) {
            log::Error("hook {}: already installed", fullName);
            return false;
        }
    }
    if (!gMinHookReady) {
        MH_STATUS const init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
            log::Error("hook {}: MinHook didn't start ({})", fullName, MH_StatusToString(init));
            return false;
        }
        gMinHookReady = true;
    }
    auto const start = std::chrono::steady_clock::now();
    MH_STATUS status = MH_CreateHook(target, detour, original);  // writes the trampoline before anything is live
    if (status != MH_OK) {
        log::Error("hook {}: MinHook refused it ({})", fullName, MH_StatusToString(status));
        return false;
    }
    if (*original == nullptr) {
        log::Error("hook {}: MinHook created a hook without an original; removing before enable", fullName);
        MH_RemoveHook(target);
        return false;
    }
    status = MH_EnableHook(target);  // freezes this process's threads only (third_party/minhook: NtGetNextThread)
    if (status != MH_OK) {
        log::Error("hook {}: MinHook couldn't enable it ({})", fullName, MH_StatusToString(status));
        MH_RemoveHook(target);
        return false;
    }
    gOwned.push_back({fullName, target});
    auto const us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    log::Info("hook {} at {} ({}.{:01} ms)", fullName, target, us / 1000, (us % 1000) / 100);
    return true;
}

bool UninstallMinHook(std::string const& fullName) {
    std::lock_guard const lock(gLock);
    for (auto it = gOwned.begin(); it != gOwned.end(); ++it) {
        if (it->name != fullName) {
            continue;
        }
        MH_STATUS status = MH_DisableHook(it->target);
        if (status == MH_OK) {
            status = MH_RemoveHook(it->target);
        }
        if (status != MH_OK) {
            log::Error("hook {}: could not be removed ({}); it stays live", fullName, MH_StatusToString(status));
            return false;
        }
        gOwned.erase(it);
        // Do not call MH_Uninitialize() here: callers drain gInFlight after Uninstall(), and freeing
        // MinHook's trampoline pages early would unmap code still executing on another thread.
        // Call hook::Finalize() after all hooks have drained.
        return true;
    }
    log::Error("hook {}: not installed", fullName);
    return false;
}

} // namespace

bool Install(Context& context, char const* name, void* target, void* detour, void** original) {
    *original = nullptr;
    if (target == nullptr || detour == nullptr) {
        log::Error("hook {}: nothing to hook (target {}, detour {})", name, target, detour);
        return false;
    }
    std::string const fullName = context.FullName(name);
    if (!InstallMinHook(fullName, target, detour, original)) {
        *original = nullptr;
        return false;
    }
    if (*original == nullptr) {  // live with nothing to call: take it out again
        log::Error("hook {}: installed without an original; removing it", fullName);
        Uninstall(context, name);
        return false;
    }
    return true;
}

bool Uninstall(Context& context, char const* name) {
    return UninstallMinHook(context.FullName(name));
}

void Finalize() {
    std::lock_guard const lock(gLock);
    if (gMinHookReady && gOwned.empty() && MH_Uninitialize() == MH_OK) {
        gMinHookReady = false;
    }
}

} // namespace mevr::hook
