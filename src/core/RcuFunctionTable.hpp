// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Immutable open-addressing pointer hash map designed for lock-free RCU hot-path dispatch
// (engine/ProcessEvent and engine/CallFunction). Built off-line under a writer mutex and
// published via std::atomic<Table const*> with memory_order_release; readers perform a single
// acquire load + O(1) linear probe with zero locks, zero allocations, and zero C++ destructors
// (safe inside MSVC SEH __try/__finally frames).
namespace mevr {

template <typename Bucket>
class PointerHashTable {
public:
    void Reserve(std::size_t keyCount) {
        std::size_t cap = 16;
        std::size_t const need = keyCount * 2u + 2u;
        while (cap < need) {
            cap <<= 1u;
        }
        if (cap <= slots_.size()) {
            return;
        }
        std::vector<Slot> next(cap);
        std::size_t const nextMask = cap - 1u;
        for (Slot& old : slots_) {
            if (old.key == nullptr) {
                continue;
            }
            std::size_t i = Hash(old.key) & nextMask;
            while (next[i].key != nullptr) {
                i = (i + 1u) & nextMask;
            }
            next[i] = std::move(old);
        }
        slots_ = std::move(next);
        mask_ = nextMask;
    }

    Bucket& EmplaceOrGet(void const* key) {
        if (key == nullptr) {
            return nullBucket_;
        }
        if (slots_.empty() || (size_ + 1u) * 2u >= slots_.size()) {
            std::size_t const growTo = slots_.empty() ? 8u : slots_.size();
            Reserve(growTo);
        }
        std::size_t i = Hash(key) & mask_;
        for (;;) {
            Slot& s = slots_[i];
            if (s.key == key) {
                return s.value;
            }
            if (s.key == nullptr) {
                s.key = key;
                ++size_;
                return s.value;
            }
            i = (i + 1u) & mask_;
        }
    }

    Bucket const* Find(void const* key) const noexcept {
        if (key == nullptr || size_ == 0u || slots_.empty()) {
            return nullptr;
        }
        std::size_t i = Hash(key) & mask_;
        for (;;) {
            Slot const& s = slots_[i];
            if (s.key == key) {
                return &s.value;
            }
            if (s.key == nullptr) {
                return nullptr;
            }
            i = (i + 1u) & mask_;
        }
    }

    bool Empty() const noexcept { return size_ == 0u; }
    std::size_t Size() const noexcept { return size_; }

private:
    struct Slot {
        void const* key = nullptr;
        Bucket value{};
    };

    static std::size_t Hash(void const* key) noexcept {
        std::uint64_t x = reinterpret_cast<std::uintptr_t>(key) >> 4;
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ull;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebull;
        x ^= x >> 31;
        return static_cast<std::size_t>(x);
    }

    std::vector<Slot> slots_;
    std::size_t mask_ = 0;
    std::size_t size_ = 0;
    Bucket nullBucket_{};
};

} // namespace mevr
