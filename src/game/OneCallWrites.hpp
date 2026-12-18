// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <bit>
#include <cstdint>

// Writes into engine memory for the length of one call (the game's own test asked as the player stands: ME2's out-of-cover mantle,
// research/le2-traversal.md "The vault Freedom's Progress requires"): each a 32-bit word under a mask (a bool's bit, a float, an
// int), made right before the call and put back in a __finally whatever the call does. POD only, no unwinding objects. ME3's double
// A (game/Le3Traversal) uses it; ME2's game/Le2Traversal keeps its own copy of the same rule until it is touched (research/81
// section 9.5, the ledger's Forks 4). Each write is journalled by the caller (core/WriteJournal). Game thread.
namespace mevr::game::one_call {

struct Write {
    std::uint32_t* word = nullptr;
    std::uint32_t mask = ~0u;   // the bits written (a bool property's mask; all of a float or an int)
    std::uint32_t value = 0;    // the bits to write under the mask
    std::uint32_t was = 0;      // the word before the call (filled by Call)
};

struct Writes {
    std::array<Write, 8> list{};
    int count = 0;
    // False (nothing added) without a place or with the list full.
    bool Add(void* at, std::uint32_t value, std::uint32_t mask = ~0u) {
        if (at == nullptr || count >= static_cast<int>(list.size())) {
            return false;
        }
        list[static_cast<std::size_t>(count++)] = {static_cast<std::uint32_t*>(at), mask, value, 0u};
        return true;
    }
    bool AddFloat(float* at, float value) { return Add(at, std::bit_cast<std::uint32_t>(value)); }
    bool AddInt(std::int32_t* at, std::int32_t value) { return Add(at, static_cast<std::uint32_t>(value)); }
    bool AddFlag(void* object, std::int32_t offset, std::uint32_t mask, bool value) {
        if (object == nullptr || offset < 0 || mask == 0) {
            return false;
        }
        return Add(static_cast<std::uint8_t*>(object) + offset, value ? mask : 0u, mask);
    }
};

using Thunk = void (*)(void* context);

// The writes, `call(context)`, then every word put back under its mask (in reverse order). Returns how many words were not back to
// what they were afterwards (never expected: the __finally runs whatever the call does).
inline int Call(Writes& writes, Thunk call, void* context) {
    int const n = writes.count;
    int applied = 0;
    __try {
        for (int i = 0; i < n; ++i) {
            Write& w = writes.list[static_cast<std::size_t>(i)];
            w.was = *w.word;
            *w.word = (*w.word & ~w.mask) | (w.value & w.mask);
            applied = i + 1;
        }
        call(context);
    } __finally {
        for (int i = applied - 1; i >= 0; --i) {
            Write const& w = writes.list[static_cast<std::size_t>(i)];
            *w.word = (*w.word & ~w.mask) | (w.was & w.mask);
        }
    }
    int wrong = 0;
    for (int i = 0; i < applied; ++i) {
        Write const& w = writes.list[static_cast<std::size_t>(i)];
        wrong += ((*w.word ^ w.was) & w.mask) != 0 ? 1 : 0;
    }
    return wrong;
}

} // namespace mevr::game::one_call
