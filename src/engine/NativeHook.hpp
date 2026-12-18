// SPDX-License-Identifier: MIT
#pragma once

#include "core/Exe.hpp"
#include "core/Hook.hpp"
#include "core/Log.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace mevr::engine {

// Reusable lifecycle & in-flight drain wrapper for native RVA hooks:
// - validates RVA and function entry via mevr::exe::IsFunctionStart (replacing local copies),
// - installs via mevr::hook::Install,
// - drains inFlight_ (up to maxWaitMs) after hook::Uninstall before allowing hot-reload unload.
// Call Enter() before __try and Leave() inside __finally (no C++ RAII object inside SEH frames).
template <typename Fn>
class NativeHook {
public:
    bool Install(hook::Context& init, char const* name, std::uint32_t rva, Fn* detour, void** outTarget = nullptr) {
        if (installed_) {
            return true;
        }
        if (rva == 0) {
            return false;
        }
        void* const target = init.Resolve(rva);
        if (target == nullptr || !exe::IsFunctionStart(target)) {
            log::Error("{}: RVA 0x{:X} ({}) is not a function start; not hooking", name, rva, target);
            return false;
        }
        if (!hook::Install(init, name, reinterpret_cast<Fn*>(target), detour, orig_)) {
            log::Error("{}: hook install failed", name);
            return false;
        }
        installed_ = true;
        if (outTarget != nullptr) {
            *outTarget = target;
        }
        return true;
    }

    bool Uninstall(hook::Context& init, char const* name, bool waitForCalls, int maxWaitMs = 200) {
        if (!installed_) {
            return true;
        }
        if (!hook::Uninstall(init, name)) {
            return false;
        }
        installed_ = false;
        for (int i = 0; waitForCalls && i < maxWaitMs && inFlight_.load(std::memory_order_acquire) > 0; ++i) {
            Sleep(1);
        }
        bool const drained = inFlight_.load(std::memory_order_acquire) == 0;
        if (!drained && waitForCalls) {
            log::Error("{}: {} call(s) still in flight {} ms after unhooking", name,
                inFlight_.load(std::memory_order_relaxed), maxWaitMs);
        }
        return drained;
    }

    void Enter() noexcept { inFlight_.fetch_add(1, std::memory_order_acquire); }
    void Leave() noexcept { inFlight_.fetch_sub(1, std::memory_order_release); }
    Fn* Orig() const noexcept { return orig_; }
    bool Installed() const noexcept { return installed_; }
    int InFlight() const noexcept { return inFlight_.load(std::memory_order_acquire); }
    void SetOrigForTest(Fn* orig) noexcept { orig_ = orig; }

private:
    Fn* orig_ = nullptr;
    bool installed_ = false;
    std::atomic<int> inFlight_{0};
};

} // namespace mevr::engine
