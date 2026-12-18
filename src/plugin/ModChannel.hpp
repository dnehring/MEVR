// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

// Host-side mod-to-host channel registry (Batch 4): every stateful channel populated by the hot-reloadable mod
// registers its reset callback alongside its HostServices wiring so ForgetModState() resets every channel across
// LE1, LE2, and LE3 automatically with zero #if drift on unload or startup failure.
namespace mevr::host {

class ModChannelRegistry {
public:
    using ResetFn = void (*)();

    static void Register(ResetFn fn) {
        if (fn == nullptr) {
            return;
        }
        std::lock_guard const lock(Mutex());
        auto& list = List();
        for (ResetFn existing : list) {
            if (existing == fn) {
                return;
            }
        }
        list.push_back(fn);
    }

    static void ResetAll() {
        std::vector<ResetFn> snapshot;
        {
            std::lock_guard const lock(Mutex());
            snapshot = List();
        }
        for (ResetFn fn : snapshot) {
            if (fn != nullptr) {
                fn();
            }
        }
    }

private:
    static std::mutex& Mutex() {
        static auto* m = new std::mutex();
        return *m;
    }
    static std::vector<ResetFn>& List() {
        static auto* v = new std::vector<ResetFn>();
        return *v;
    }
};

inline void RegisterModReset(ModChannelRegistry::ResetFn fn) {
    ModChannelRegistry::Register(fn);
}

// Generic thread-safe latest-value channel published by the mod and read by the host, with automatic freshness
// checks and self-registration into ModChannelRegistry.
template <typename T>
class ModChannel {
public:
    void Publish(T const* value, std::uint64_t nowMs) {
        std::lock_guard const lock(mutex_);
        if (value != nullptr) {
            value_ = *value;
            hasValue_ = true;
            stampMs_ = nowMs;
        } else {
            value_ = T{};
            hasValue_ = false;
            stampMs_ = 0;
        }
    }

    std::optional<T> Latest(std::uint64_t nowMs, std::uint64_t freshMs) const {
        std::lock_guard const lock(mutex_);
        if (!hasValue_ || stampMs_ == 0 || nowMs < stampMs_ || nowMs - stampMs_ > freshMs) {
            return std::nullopt;
        }
        return value_;
    }

    void Reset() {
        std::lock_guard const lock(mutex_);
        value_ = T{};
        hasValue_ = false;
        stampMs_ = 0;
    }

private:
    mutable std::mutex mutex_;
    T value_{};
    bool hasValue_ = false;
    std::uint64_t stampMs_ = 0;
};

} // namespace mevr::host
