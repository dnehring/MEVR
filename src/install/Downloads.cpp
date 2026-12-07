// SPDX-License-Identifier: MIT
#include "install/Downloads.hpp"

#include "core/Json.hpp"
#include "install/Manifest.hpp"
#include "install/Updates.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace mevr::install::downloads {
namespace {
namespace fs = std::filesystem;

constexpr std::uint64_t kMaxAsset = 1ull << 30;  // 1 GiB: the voice model is 640 MB, a squadmate pack under 100 MB

bool Plain(std::string_view text) {
    return !text.empty() && text.size() <= 100 && text.front() != '.' &&
        std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
}

bool Hex64(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// {"size", "sha256"[, "name"]} with the section's tag; `name` given when the entry has none of its own (DLSS's names follow
// from the version).
std::optional<Asset> ReadAsset(json::Value const& v, std::string const& tag, std::string const& name = {}) {
    if (!v.IsObject()) return std::nullopt;
    Asset a;
    a.tag = tag;
    a.name = name.empty() ? v.String("name") : name;
    double const size = v.Number("size", -1.0);
    if (!std::isfinite(size) || size <= 0 || std::floor(size) != size || size > static_cast<double>(kMaxAsset)) return std::nullopt;
    a.size = static_cast<std::uint64_t>(size);
    a.sha256 = v.String("sha256");
    if (!a.Valid()) return std::nullopt;
    return a;
}
} // namespace

bool Asset::Valid() const {
    return Plain(tag) && Plain(name) && size > 0 && size <= kMaxAsset && Hex64(sha256);
}

std::optional<Manifest> Parse(std::string_view text) {
    auto const v = json::Parse(text, json::ParseOptions{.rejectDuplicateKeys = true, .integerNumbersOnly = true});
    if (!v || !v->IsObject() || v->Number("schema") != 1) return std::nullopt;
    Manifest m;
    m.version = v->String("version");
    m.productVersion = v->String("productVersion");
    if (m.version.empty() || m.version != updates::PackageVersion("v" + m.version) || !m.productVersion.starts_with(m.version + "+"))
        return std::nullopt;

    if (json::Value const& d = v->Get("dlss"); !d.IsNull()) {
        Dlss dlss;
        dlss.tag = d.String("tag");
        // DLSS is built with the code: its release is this version's own (or, before 0.5.2, the code's tag).
        if (dlss.tag != "dlss-v" + m.version && dlss.tag != "v" + m.version) return std::nullopt;
        std::string const stem = "MEVR-" + m.version + "-DLSS-";
        auto runtime = ReadAsset(d.Get("runtime"), dlss.tag, stem + "Runtime.zip");
        if (!runtime) return std::nullopt;
        dlss.runtime = *runtime;
        for (auto const& [key, entry] : d.Get("games").Members()) {
            auto const game = ParseGame(key);
            auto asset = ReadAsset(entry, dlss.tag, stem + key + ".zip");
            if (!game || !asset) return std::nullopt;
            dlss.games[*game] = *asset;
        }
        if (dlss.games.empty()) return std::nullopt;
        m.dlss = std::move(dlss);
    }
    if (json::Value const& s = v->Get("squadmates"); !s.IsNull()) {
        std::string const tag = s.String("tag");
        if (!Plain(tag)) return std::nullopt;
        for (auto const& [key, entry] : s.Get("games").Members()) {
            auto const game = ParseGame(key);
            auto asset = ReadAsset(entry, tag);
            if (!game || !asset || asset->name != std::string("MEVR-Squadmates-") + key + ".zip") return std::nullopt;
            m.squadmates[*game] = *asset;
        }
        if (m.squadmates.empty()) return std::nullopt;
        m.squadmatesTag = tag;
    }
    if (json::Value const& model = v->Get("voiceModel"); !model.IsNull()) {
        auto asset = ReadAsset(model, model.String("tag"));
        if (!asset) return std::nullopt;
        m.voiceModel = *asset;
    }
    return m;
}

std::optional<Manifest> Read(fs::path const& payloadDir) {
    auto const file = payloadDir / kFile;
    std::error_code ec;
    if (fs::file_size(file, ec) > 64 * 1024 || ec) return std::nullopt;
    auto const text = ReadFile(file);
    return text ? Parse(*text) : std::nullopt;
}

std::optional<Manifest> ForSetup(fs::path const& exeDir) {
    if (auto m = Read(exeDir / L"payload")) return m;
    return Read(exeDir);
}

std::optional<Asset> SquadmatePin(fs::path const& exeDir, GameId game) {
    auto const m = ForSetup(exeDir);
    if (!m) return std::nullopt;
    auto const it = m->squadmates.find(game);
    if (it == m->squadmates.end()) return std::nullopt;
    return it->second;
}

std::string Url(std::string_view repoUrl, Asset const& asset) {
    auto api = updates::LatestReleaseApi(repoUrl);  // validates the owner and repository names
    constexpr std::string_view kApi = "https://api.github.com/repos/";
    constexpr std::string_view kLatest = "/releases/latest";
    if (api.empty() || !asset.Valid() || !api.starts_with(kApi) || !api.ends_with(kLatest)) return {};
    auto const repoPath = api.substr(kApi.size(), api.size() - kApi.size() - kLatest.size());
    return "https://github.com/" + repoPath + "/releases/download/" + asset.tag + "/" + asset.name;
}

} // namespace mevr::install::downloads
