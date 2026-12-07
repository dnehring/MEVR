// SPDX-License-Identifier: MIT
#include "core/Version.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <format>
#include <vector>

namespace mevr {
namespace {

struct KnownImage {
    std::string_view game;
    std::uint32_t size;
    std::uint32_t checksumOffset;
    std::uint32_t fixedVersionOffset;
    std::string_view sha256;
};

// Fingerprints from the retail Steam trilogy. Hash the entire file after zeroing the PE checksum and the four
// version numbers (file MS/LS and product MS/LS) inside VS_FIXEDFILEINFO. Offsets and lengths are pinned to the
// reviewed files. Code, data, resource layout and the DRM sections all remain covered by the hash.
constexpr KnownImage kKnownImages[] = {
    {"LE1", 25751328, 0x1e0, 0x17e0f58, "3f8320c3e533d4c0358ca24ad1aa1a49536dcb52cba4cd084083daa82e6bb058"},
    {"LE2", 25461024, 0x1e0, 0x17a4610, "07da6c3817fe2108075a6f7aaa214b294a17fda19b9fad2832a2658994af2e08"},
    {"LE3", 26896672, 0x1e8, 0x18f5c38, "021648e7bcaf55a4eec664e0072c3d472486a19eb77c7a0eaee8799ac2a0fe1d"},
};

bool MatchesImage(std::filesystem::path const& file, KnownImage const& image) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() != static_cast<std::streamoff>(image.size)) return false;
    std::vector<unsigned char> bytes(image.size);
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), image.size) || input.peek() != std::char_traits<char>::eof())
        return false;
    constexpr unsigned char zero = 0;
    std::fill_n(bytes.data() + image.checksumOffset, sizeof(DWORD), zero);
    std::fill_n(bytes.data() + image.fixedVersionOffset + offsetof(VS_FIXEDFILEINFO, dwFileVersionMS), 4 * sizeof(DWORD), zero);
    std::array<unsigned char, 32> digest{};
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes.data(), image.size,
                   digest.data(), static_cast<ULONG>(digest.size())) != 0) return false;
    constexpr std::string_view hex = "0123456789abcdef";
    for (std::size_t i = 0; i < digest.size(); ++i) {
        if (image.sha256[2*i] != hex[digest[i] >> 4] || image.sha256[2*i+1] != hex[digest[i] & 15]) return false;
    }
    return true;
}

} // namespace

std::string ModuleVersion::ToString() const {
    return std::format("{}.{}.{}.{}", major, minor, build, revision);
}

std::filesystem::path HostExecutablePath() {
    std::wstring path(32768, L'\0');
    DWORD const size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (size == 0 || size >= path.size()) return {};
    path.resize(size);
    return path;
}

std::optional<ModuleVersion> ReadModuleVersion(std::filesystem::path const& file) {
    DWORD handle = 0;
    DWORD const size = GetFileVersionInfoSizeW(file.c_str(), &handle);
    if (size == 0) {
        return std::nullopt;
    }
    std::vector<std::byte> data(size);
    if (!GetFileVersionInfoW(file.c_str(), 0, size, data.data())) {
        return std::nullopt;
    }

    VS_FIXEDFILEINFO* info = nullptr;
    UINT infoSize = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &infoSize) ||
        info == nullptr || infoSize < sizeof(VS_FIXEDFILEINFO)) {
        return std::nullopt;
    }

    return ModuleVersion{
        HIWORD(info->dwFileVersionMS),
        LOWORD(info->dwFileVersionMS),
        HIWORD(info->dwFileVersionLS),
        LOWORD(info->dwFileVersionLS),
    };
}

GameBuild CheckGameBuild(std::filesystem::path const& file, std::string_view game,
                         std::optional<ModuleVersion> version) {
    if (version == kSupportedGameVersion) return GameBuild::SupportedVersion;
    for (auto const& image : kKnownImages) {
        if (image.game == game && MatchesImage(file, image)) return GameBuild::VerifiedFingerprint;
    }
    return GameBuild::Unknown;
}

} // namespace mevr
