// SPDX-License-Identifier: MIT
#pragma once

// The second eye's borrowed Umbra occlusion answer (plugin/RenderLevers, [Performance] umbraShareResults).
//
// When the second eye's occlusion query result isn't ready, the first eye's result of the same frame at the same
// position stands in. Matching by position is only right while both eyes test the same occluders in the same order;
// when it isn't, a borrowed 0 ("no pixels passed": hidden) hides a mesh the second eye sees, and the black void behind
// it shows (the owner's report of 2026-11-29 at ME2's Biop_Procer). The rule: a borrowed answer may only make
// something drawn. A borrowed 0 becomes the largest result the first eye read this frame (a count Umbra took as
// visible); with none read, a large count.
//
// The same rule on every eye's own answers ([Performance] umbraNeverHide, research/102 section 5b): in stereo, Umbra's
// query pipeline runs across consecutive resolves regardless of eye, so an eye's "hidden" may be the other eye's
// occlusion; the owner saw the right eye draw a door leaf in an open doorway that the left eye dropped (ME2, 2026-11-30).
// With the lever, any 0 an Umbra read returns in a stereo frame is answered with Choose(0, the largest count seen):
// occlusion stops hiding anything, frustum and portal culling still do.

#include <cstdint>

namespace mevr::vr::borrowed_umbra {

// Stands in when the first eye read no visible result this frame: far above any threshold a pixel count is held to.
inline constexpr std::uint64_t kVisibleFallback = 1u << 20;

struct Answer {
    std::uint64_t value;
    bool raised;  // the first eye's answer was "hidden" and was answered "visible"
};

constexpr std::uint64_t Max(std::uint64_t a, std::uint64_t b) {
    return a > b ? a : b;
}

// first: the first eye's result at this position; firstMax: the largest result the first eye read this frame.
constexpr Answer Choose(std::uint64_t first, std::uint64_t firstMax) {
    if (first != 0) {
        return {first, false};
    }
    return {firstMax != 0 ? firstMax : kVisibleFallback, true};
}

static_assert(Choose(37, 900).value == 37 && !Choose(37, 900).raised);
static_assert(Choose(0, 900).value == 900 && Choose(0, 900).raised);
static_assert(Choose(0, 0).value == kVisibleFallback && Choose(0, 0).raised);
static_assert(Max(3, 9) == 9 && Max(9, 3) == 9);

}  // namespace mevr::vr::borrowed_umbra
