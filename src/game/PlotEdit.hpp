// SPDX-License-Identifier: MIT
#pragma once

#include <charconv>
#include <cstdint>
#include <format>
#include <istream>
#include <optional>
#include <string>

namespace mevr::plot_edit {
struct Edit {
    std::int32_t index, expected, desired;
};

inline std::optional<Edit> Parse(std::istream& words) {
    Edit e{};
    std::string token;
    for (auto* field : {&e.index, &e.expected, &e.desired}) {
        if (!(words >> token)) return {};
        auto const end = token.data() + token.size();
        auto const r = std::from_chars(token.data(), end, *field);
        if (r.ec != std::errc{} || r.ptr != end) return {};
    }
    if (e.index < 0 || words >> token) return {};
    return e;
}

// The callbacks operate on one resolved slot on the game thread. Never retry a failed write.
template<class Read, class Write>
std::string Apply(Edit const& edit, std::int32_t count, Read read, Write write) {
    if (edit.index < 0 || edit.index >= count) return "mevr plot: no such loaded int slot";
    auto const before = read();
    if (!before) return "mevr plot: initial read failed";
    if (*before != edit.expected)
        return std::format("mevr plot: refused int {} = {}, expected {}", edit.index, *before, edit.expected);
    if (*before == edit.desired) return "mevr plot: unchanged";
    if (!write() || read() != edit.desired) return "mevr plot: write unverified, stop and reload fixture";
    return std::format("mevr plot: verified int {} = {} (was {})", edit.index, edit.desired, *before);
}
} // namespace mevr::plot_edit
