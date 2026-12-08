// SPDX-License-Identifier: MIT
#pragma once

#include "install/Updates.hpp"

namespace mevr::install::neural {

inline constexpr char kContent[] = "neural-rendering";

bool EligibleGpu();
bool HasPayload(Payload const& payload);
bool HasInstalledFiles(Transaction const& tx);
bool NeedsInstall(Transaction const& tx, bool deep, Payload const* payload = nullptr);

class Bundle {
public:
    Bundle() = default;
    Bundle(Bundle const&) = delete;
    Bundle& operator=(Bundle const&) = delete;
    ~Bundle();

    std::string Prepare(Payload const& payload, updates::Progress const& progress, std::atomic<bool> const* cancel);
    bool Install(Transaction& tx, Payload const& payload);

private:
    std::filesystem::path workspace_;
    std::filesystem::path model_;
};

} // namespace mevr::install::neural
