// SPDX-License-Identifier: MIT
#pragma once

#include <compare>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mevr {

struct ModuleVersion {
    std::uint16_t major = 0;
    std::uint16_t minor = 0;
    std::uint16_t build = 0;
    std::uint16_t revision = 0;

    auto operator<=>(ModuleVersion const&) const = default;
    std::string ToString() const;
};

// The established numeric version for all three games.
inline constexpr ModuleVersion kSupportedGameVersion{2, 0, 0, 48602};

// Numeric file version of an exe. The version resource's FileVersion *string* reads
// "2.0.0.0"; the build number only appears in the fixed numeric fields.
std::optional<ModuleVersion> ReadModuleVersion(std::filesystem::path const& file);
std::filesystem::path HostExecutablePath();

enum class GameBuild { Unknown, SupportedVersion, VerifiedFingerprint };
GameBuild CheckGameBuild(std::filesystem::path const& file, std::string_view game,
                         std::optional<ModuleVersion> version);

} // namespace mevr
