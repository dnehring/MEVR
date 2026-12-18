// SPDX-License-Identifier: MIT
#pragma once
// The hot-reload host's kept mod generations (development builds only: plugin/ModLoader's shadow copies; the players'
// monolithic build has no hot reload and never includes this). docs/le2-skycar-research.md "Two crashes of 2026-11-26":
// a crash's frames in the mod DLL could not be resolved because the shadow copy had no PDB beside it and the next build
// rebuilt the build folder's PDB over the matching one, and the next launch deleted the shadow copy. So each generation
// gets a folder of its own, `<GAME>MEVR_mod.<launch stamp>.g<N>\`, holding the image `<same name>.dll` (the name a crash
// report's module column shows) and the PDB under the name the image's CodeView record gives (with /PDBALTPATH a bare
// file name, so a symbol loader started in that folder, or llvm-symbolizer through tools/resolve-native-symbols.py, finds
// it), plus generation.txt. The newest kKeepGenerations of a game stay, and every one a crash report names.
// Header-only and game-independent: tests/ModReloadTests.cpp checks it.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace mevr::shadow {

inline constexpr std::size_t kKeepGenerations = 3;  // per game; a mod PDB is about 160 MB

// The debug directory's CodeView record of a PE image (the file's bytes, not a mapped image).
struct CodeView {
    std::array<std::uint8_t, 16> guid{};
    std::uint32_t age = 0;
    std::string pdb;  // as the linker wrote it: a bare name with /PDBALTPATH, else a path
};

namespace detail {
inline bool Read(std::span<std::uint8_t const> b, std::size_t at, void* out, std::size_t size) {
    if (at > b.size() || size > b.size() - at) {
        return false;
    }
    std::memcpy(out, b.data() + at, size);
    return true;
}
template <class T>
inline std::optional<T> Get(std::span<std::uint8_t const> b, std::size_t at) {
    T value{};
    if (!Read(b, at, &value, sizeof value)) {
        return std::nullopt;
    }
    return value;
}
}  // namespace detail

inline std::optional<CodeView> ReadCodeView(std::span<std::uint8_t const> image) {
    using detail::Get;
    if (image.size() < 0x40 || image[0] != 'M' || image[1] != 'Z') {
        return std::nullopt;
    }
    auto const pe = Get<std::uint32_t>(image, 0x3C);
    if (!pe || Get<std::uint32_t>(image, *pe) != 0x00004550u) {  // "PE\0\0"
        return std::nullopt;
    }
    auto const sections = Get<std::uint16_t>(image, *pe + 6);
    auto const optionalSize = Get<std::uint16_t>(image, *pe + 20);
    std::size_t const optional = std::size_t{*pe} + 24;
    auto const magic = Get<std::uint16_t>(image, optional);
    if (!sections || !optionalSize || !magic || (*magic != 0x20B && *magic != 0x10B)) {
        return std::nullopt;
    }
    std::size_t const count = optional + (*magic == 0x20B ? 108 : 92);
    std::size_t const directories = optional + (*magic == 0x20B ? 112 : 96);
    auto const directoryCount = Get<std::uint32_t>(image, count);
    if (!directoryCount || *directoryCount <= 6) {
        return std::nullopt;
    }
    auto const debugRva = Get<std::uint32_t>(image, directories + 6 * 8);
    auto const debugSize = Get<std::uint32_t>(image, directories + 6 * 8 + 4);
    if (!debugRva || !debugSize || *debugRva == 0) {
        return std::nullopt;
    }
    // The debug directory's RVA to a file offset, through the section table.
    std::size_t const table = optional + *optionalSize;
    std::optional<std::size_t> debugAt;
    for (std::uint16_t i = 0; i < *sections && !debugAt; ++i) {
        std::size_t const s = table + std::size_t{i} * 40;
        auto const virtualSize = Get<std::uint32_t>(image, s + 8);
        auto const virtualAddress = Get<std::uint32_t>(image, s + 12);
        auto const rawSize = Get<std::uint32_t>(image, s + 16);
        auto const rawAt = Get<std::uint32_t>(image, s + 20);
        if (!virtualSize || !virtualAddress || !rawSize || !rawAt) {
            return std::nullopt;
        }
        std::uint32_t const span = std::max(*virtualSize, *rawSize);
        if (*debugRva >= *virtualAddress && *debugRva - *virtualAddress < span) {
            debugAt = std::size_t{*rawAt} + (*debugRva - *virtualAddress);
        }
    }
    if (!debugAt) {
        return std::nullopt;
    }
    for (std::size_t entry = 0; entry <= *debugSize && *debugSize - entry >= 28; entry += 28) {
        std::size_t const e = *debugAt + entry;
        auto const type = Get<std::uint32_t>(image, e + 12);
        auto const dataSize = Get<std::uint32_t>(image, e + 16);
        auto const dataAt = Get<std::uint32_t>(image, e + 24);
        if (!type || !dataSize || !dataAt) {
            return std::nullopt;
        }
        if (*type != 2 || *dataSize < 25 || Get<std::uint32_t>(image, *dataAt) != 0x53445352u) {  // CODEVIEW, "RSDS"
            continue;
        }
        CodeView cv;
        if (!detail::Read(image, std::size_t{*dataAt} + 4, cv.guid.data(), cv.guid.size())) {
            return std::nullopt;
        }
        auto const age = Get<std::uint32_t>(image, std::size_t{*dataAt} + 20);
        if (!age) {
            return std::nullopt;
        }
        cv.age = *age;
        std::size_t const nameAt = std::size_t{*dataAt} + 24;
        std::size_t const nameEnd = std::min(image.size(), std::size_t{*dataAt} + *dataSize);
        for (std::size_t i = nameAt; i < nameEnd && image[i] != 0; ++i) {
            cv.pdb.push_back(static_cast<char>(image[i]));
        }
        if (cv.pdb.empty()) {
            return std::nullopt;
        }
        return cv;
    }
    return std::nullopt;
}

// The last component of a path written with either separator.
inline std::string FileNameOf(std::string_view path) {
    std::size_t const cut = path.find_last_of("\\/");
    return std::string(cut == std::string_view::npos ? path : path.substr(cut + 1));
}

// As a symbol store keys a PDB: the GUID's three integers and eight bytes in upper-case hex, then the age in hex.
inline std::string StoreKey(CodeView const& cv) {
    auto const& g = cv.guid;
    char text[64]{};
    std::snprintf(text, sizeof text, "%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%X", g[3], g[2],
        g[1], g[0], g[5], g[4], g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15], cv.age);
    return text;
}

// "<game>MEVR_mod.<stamp>.g<n>": a generation's folder; with ".dll" its image. stamp: the host's launch, YYYYMMDD-HHMMSS.
inline std::string GenerationName(std::string_view game, std::string_view stamp, unsigned generation) {
    return std::string(game) + "MEVR_mod." + std::string(stamp) + ".g" + std::to_string(generation);
}

// A generation folder's sort key, if the name is one of this game's: (stamp, generation).
inline std::optional<std::tuple<std::string, unsigned>> ParseGeneration(std::string_view name, std::string_view game) {
    std::string const prefix = std::string(game) + "MEVR_mod.";
    if (name.substr(0, prefix.size()) != prefix) {
        return std::nullopt;
    }
    std::string_view rest = name.substr(prefix.size());
    std::size_t const dot = rest.find(".g");
    if (dot != 15 || rest.size() <= dot + 2) {  // YYYYMMDD-HHMMSS is 15 characters
        return std::nullopt;
    }
    std::string_view const stamp = rest.substr(0, dot);
    for (std::size_t i = 0; i < stamp.size(); ++i) {
        bool const digit = stamp[i] >= '0' && stamp[i] <= '9';
        if (i == 8 ? stamp[i] != '-' : !digit) {
            return std::nullopt;
        }
    }
    unsigned generation = 0;
    for (char const c : rest.substr(dot + 2)) {
        if (c < '0' || c > '9' || generation > 100000000u) {
            return std::nullopt;
        }
        generation = generation * 10 + static_cast<unsigned>(c - '0');
    }
    return std::tuple<std::string, unsigned>{std::string(stamp), generation};
}

// Which of this game's generation folders go: all but the newest `keep`, except any a crash report names (the report's
// module column is the image's file name, the folder's name plus ".dll"). Other games' folders and other names are never
// listed.
inline std::vector<std::string> ToRemove(std::vector<std::string> const& names, std::string_view game, std::string_view crashText,
    std::size_t keep = kKeepGenerations) {
    std::vector<std::pair<std::tuple<std::string, unsigned>, std::string>> ours;
    for (auto const& name : names) {
        if (auto const key = ParseGeneration(name, game)) {
            ours.emplace_back(*key, name);
        }
    }
    std::sort(ours.begin(), ours.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    std::vector<std::string> out;
    for (std::size_t i = keep; i < ours.size(); ++i) {
        std::string const& name = ours[i].second;
        if (crashText.find(name + ".dll") == std::string_view::npos) {
            out.push_back(name);
        }
    }
    return out;
}

}  // namespace mevr::shadow
