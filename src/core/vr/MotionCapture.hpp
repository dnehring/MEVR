// SPDX-License-Identifier: MIT
#pragma once

#include "core/vr/ScreenMatrix.hpp"

#include <array>
#include <cstdint>
#include <type_traits>

namespace mevr::vr::motion_capture {

// The engine's row-vector translated view-projection as actually rendered, and its world origin offset.
struct View {
    screen_matrix::Mat4 tvp{};
    std::array<float, 3> preViewTranslation{};
};

// On disk (little endian): this header, then width*height float device depths and width*height float
// display-luma samples [0,1]. Rows run top to bottom. The source grid precedes the final eye blit.
struct Header {
    std::array<char, 8> magic{'M', 'E', 'V', 'R', 'M', 'V', '0', '1'};
    std::uint32_t width{}, height{}, eye{}, process{};
    std::uint64_t epoch{}, frame{};
    View view{};
    std::uint32_t reserved{};
};
static_assert(std::is_trivially_copyable_v<Header> && sizeof(Header) == 120);

} // namespace mevr::vr::motion_capture
