// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <type_traits>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

// 64-bit pad policy published across the host/mod boundary (HostServices v58) and lock-free
// seqlock latch shared by plugin/PadMerge and game/SupportGrip so XInput polling threads never
// observe torn combinations of support-grip geometry, flags, and timestamps.
namespace mevr::vr::pad_policy {

struct Policy {
    std::uint32_t size = sizeof(Policy);
    float supportDistance = -1.0f;
    float supportAcquire = 0.12f;
    float supportRelease = 0.22f;
    std::uint64_t flags = 0;  // bits 0..31 match gamepad::kFlag*, bits 32..63 widened policy flags
};

struct Snapshot {
    Policy policy{};
    std::uint64_t inputMs = 0;
};

static_assert(std::is_trivially_copyable_v<Snapshot>, "Snapshot must be trivially copyable for atomic word transport");

// Single-writer-serialized (mutex on Store/Forget/Reset), lock-free multi-reader even/odd seqlock.
// Payload words are stored as std::atomic<std::uint64_t> (relaxed loads/stores bracketed by
// release/acquire sequence operations) to avoid C++20 formal data-race UB on concurrent readers.
class PolicyLatch {
public:
    explicit PolicyLatch(std::uint64_t defaultFlags = 0) noexcept {
        Policy p{};
        p.flags = defaultFlags;
        WriteUnlocked(p, 0);
    }

    void Store(Policy const& policy, std::uint64_t nowMs) noexcept {
        std::lock_guard<std::mutex> lock(writeMutex_);
        WriteUnlocked(policy, nowMs);
    }

    void Forget() noexcept {
        std::lock_guard<std::mutex> lock(writeMutex_);
        WriteUnlocked(lastPolicy_, 0);
    }

    void Reset(std::uint64_t defaultFlags) noexcept {
        std::lock_guard<std::mutex> lock(writeMutex_);
        Policy p{};
        p.flags = defaultFlags;
        WriteUnlocked(p, 0);
    }

    Snapshot Load() const noexcept {
        std::uint64_t buf[kWords]{};
        for (;;) {
            std::uint32_t const s1 = seq_.load(std::memory_order_acquire);
            if ((s1 & 1u) != 0u) {
                Pause();
                continue;
            }
            for (std::size_t i = 0; i < kWords; ++i) {
                buf[i] = words_[i].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            std::uint32_t const s2 = seq_.load(std::memory_order_relaxed);
            if (s1 == s2) {
                Snapshot copy{};
                std::memcpy(&copy, buf, sizeof(copy));
                return copy;
            }
            Pause();
        }
    }

private:
    static constexpr std::size_t kWords = (sizeof(Snapshot) + sizeof(std::uint64_t) - 1) / sizeof(std::uint64_t);

    static void Pause() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
        _mm_pause();
#endif
    }

    void WriteUnlocked(Policy const& policy, std::uint64_t inputMs) noexcept {
        Snapshot snap{};
        snap.policy = policy;
        snap.policy.size = sizeof(Policy);
        snap.inputMs = inputMs;
        lastPolicy_ = snap.policy;
        std::uint64_t buf[kWords]{};
        std::memcpy(buf, &snap, sizeof(snap));

        std::uint32_t const s = seq_.load(std::memory_order_relaxed);
        seq_.store(s + 1u, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (std::size_t i = 0; i < kWords; ++i) {
            words_[i].store(buf[i], std::memory_order_relaxed);
        }
        seq_.store(s + 2u, std::memory_order_release);
    }

    mutable std::mutex writeMutex_;
    std::atomic<std::uint32_t> seq_{0};
    std::atomic<std::uint64_t> words_[kWords]{};
    Policy lastPolicy_{};  // writer-only (guarded by writeMutex_)
};

} // namespace mevr::vr::pad_policy
