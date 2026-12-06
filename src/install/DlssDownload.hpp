// SPDX-License-Identifier: MIT
#pragma once

#include "install/Updates.hpp"

namespace mevr::install {

// Keeps verified, extracted files alive for the transaction that will install them.
class DlssDownload {
public:
    DlssDownload() = default;
    ~DlssDownload();
    DlssDownload(DlssDownload const&) = delete;
    DlssDownload& operator=(DlssDownload const&) = delete;

    std::string Prepare(Payload& payload, GameId game, updates::Progress const& progress, std::atomic<bool> const* cancel);

private:
    std::filesystem::path workspace_;
};

} // namespace mevr::install
