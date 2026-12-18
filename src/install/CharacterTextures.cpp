// SPDX-License-Identifier: MIT
#include "install/CharacterTextures.hpp"
#include "install/Http.hpp"
#include "install/Updates.hpp"

#include <Windows.h>
#include <objbase.h>
#include <msdelta.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <ranges>
#include <set>

namespace mevr::install::character_textures {
namespace {
namespace fs = std::filesystem;
constexpr char kContent[] = "character-textures";
constexpr std::string_view kPackageMagic("\xC1\x83\x2A\x9E", 4);
constexpr std::string_view kReleaseTag = "squadmates-v1";
constexpr std::string_view kSharedReleaseTag = "squadmates-v2";
constexpr std::string_view kStockReleaseTag = "squadmates-v3";
constexpr std::string_view kReleaseTags[] = {kStockReleaseTag, kSharedReleaseTag, kReleaseTag};
constexpr std::uint64_t kMaxDownload = 512ull << 20;
constexpr std::string_view kSharedRecipe = "MEVRSH2\n";
constexpr wchar_t kSourceFile[] = L"source.json";  // a downloaded pack's release, tag and SHA-256 (since 0.5.3)

struct PackagePath {
    bool dlc = false;
    std::string dlcName;
    std::string filename;
    std::string target;
    std::string table;
};

struct Package {
    std::string relative, target, table, entry, before, after;
    fs::path staged;
    fs::path assembled;
    std::string delta;
    std::uint32_t size = 0;
};

struct CachedToc {
    std::optional<toc::File> file;
    std::string error;
};
using TocCache = std::map<std::string, CachedToc>;

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

bool Component(std::string const& value) {
    return !value.empty() && value.front() != '.' && value.back() != '.' &&
        std::all_of(value.begin(), value.end(), [](unsigned char ch) {
            return ch < 128 && (std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.');
        });
}

std::vector<std::string> Parts(std::string_view relative) {
    std::vector<std::string> parts;
    while (!relative.empty()) {
        auto const end = relative.find('/');
        auto part = std::string(relative.substr(0, end));
        if (!Component(part)) return {};
        parts.push_back(std::move(part));
        if (end == std::string_view::npos) break;
        relative.remove_prefix(end + 1);
    }
    return parts;
}

bool Hash(std::string const& value) {
    return value.size() == 64 && std::all_of(value.begin(), value.end(), [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

template <typename Fn>
bool RetryingFs(Fn&& fn) {
    for (int attempt = 0; attempt < 25; ++attempt) {
        if (fn()) return true;
        DWORD const err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION) return false;
        Sleep(40);
    }
    return fn();
}

void RemoveTreeRetrying(fs::path const& root) {
    std::error_code ec;
    if (!fs::exists(root, ec)) return;
    for (auto const& e : fs::recursive_directory_iterator(root, ec)) {
        if (e.is_regular_file(ec)) {
            RemoveFileRetrying(e.path());
        }
    }
    RetryingFs([&] {
        std::error_code removeError;
        fs::remove_all(root, removeError);
        if (!removeError) return true;
        SetLastError(removeError.category() == std::system_category() ? static_cast<DWORD>(removeError.value()) : ERROR_ACCESS_DENIED);
        return false;
    });
}

bool MoveDirRetrying(fs::path const& from, fs::path const& to) {
    return RetryingFs([&] {
        return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
    });
}

std::optional<std::wstring> CreateGuidName() {
    GUID id{};
    wchar_t guid[40]{};
    if (FAILED(CoCreateGuid(&id)) || StringFromGUID2(id, guid, 40) == 0) return std::nullopt;
    return std::wstring(guid);
}

struct ScopedDirCleanup {
    fs::path root;
    ~ScopedDirCleanup() {
        if (!root.empty()) RemoveTreeRetrying(root);
    }
};

std::optional<json::Value> ReadPreview(fs::path const& path) {
    std::error_code ec;
    if (fs::file_size(path, ec) > 1024 * 1024 || ec) return std::nullopt;
    auto const file = ReadFile(path);
    if (!file || file->size() > 1024 * 1024) return std::nullopt;
    std::string_view data = *file;
    if (data.starts_with("\xEF\xBB\xBF")) data.remove_prefix(3);
    return json::Parse(data, json::ParseOptions{.rejectDuplicateKeys=true});
}

fs::path DownloadedPreview(GameId game, std::string_view tag) {
    auto const local = LocalDataDir();
    if (local.empty()) return {};
    auto path = PreviewDirectory(local, game);
    if (tag == kSharedReleaseTag) path += L"-v2";
    if (tag == kStockReleaseTag) path += L"-v3";
    return path;
}

fs::path PreviousPreview(fs::path path) {
    return path += L".previous";
}

bool MatchesPin(fs::path const& folder, downloads::Asset const& pin) {
    auto const text = ReadFile(folder / kSourceFile);
    if (!text) return false;
    auto const source = json::Parse(*text, json::ParseOptions{.rejectDuplicateKeys = true});
    return source && source->IsObject() &&
        source->String("tag") == pin.tag &&
        source->String("name") == pin.name &&
        Lower(source->String("sha256")) == Lower(pin.sha256);
}

std::optional<std::string> ExpandPackage(std::string const& source, std::string const& delta, std::uint32_t size) {
    auto input = [](std::string_view bytes) -> DELTA_INPUT { return {{bytes.data()}, bytes.size(), FALSE}; };
    auto expand = [&](std::string_view stock, std::string_view patch, char* output, std::size_t length) {
        DELTA_HEADER_INFO header{};
        return GetDeltaInfoB(input(patch), &header) && header.TargetSize == length &&
            ApplyDeltaProvidedB(DELTA_FLAG_NONE, input(stock), input(patch), output, length) != FALSE;
    };
    std::string result(size, '\0');
    constexpr std::string_view segmented = "MEVRDL1\n";
    if (!std::string_view(delta).starts_with(segmented))
        return expand(source, delta, result.data(), result.size()) ? std::optional(std::move(result)) : std::nullopt;
    constexpr std::size_t blockSize = 1u << 20;
    std::string_view remaining(delta);
    remaining.remove_prefix(segmented.size());
    for (std::size_t offset = 0; offset < size; offset += blockSize) {
        if (remaining.size() < 4) return std::nullopt;
        std::uint32_t count = 0;
        for (unsigned i = 0; i < 4; ++i) count |= static_cast<std::uint32_t>(static_cast<unsigned char>(remaining[i])) << (8 * i);
        remaining.remove_prefix(4);
        if (count > remaining.size()) return std::nullopt;
        auto const stock = std::string_view(source).substr((std::min)(offset, source.size()), blockSize);
        auto const length = (std::min)(blockSize, result.size() - offset);
        auto* output = result.data() + offset;
        if (count == 0) {
            if (stock.size() != length) return std::nullopt;
            std::copy(stock.begin(), stock.end(), output);
        } else if (!expand(stock, remaining.substr(0, count), output, length)) {
            return std::nullopt;
        }
        remaining.remove_prefix(count);
    }
    if (!remaining.empty()) return std::nullopt;
    return result;
}

std::optional<std::string> ExpandShared(std::string_view stock, std::string_view shared, std::string_view recipe, std::uint32_t size) {
    if (!recipe.starts_with(kSharedRecipe)) return std::nullopt;
    recipe.remove_prefix(kSharedRecipe.size());
    auto field = [](std::string_view record, std::size_t start) {
        std::uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i)
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(record[start + i])) << (8 * i);
        return value;
    };
    std::string result;
    result.reserve(size);
    while (!recipe.empty()) {
        if (recipe.size() < 9 || (recipe[0] != 0 && recipe[0] != 1)) return std::nullopt;
        auto const from = recipe[0] == 0 ? stock : shared;
        auto const offset = field(recipe, 1);
        auto const count = field(recipe, 5);
        if (!count || offset > from.size() || count > from.size() - offset || count > size - result.size()) return std::nullopt;
        result.append(from.substr(offset, count));
        recipe.remove_prefix(9);
    }
    return result.size() == size ? std::optional(std::move(result)) : std::nullopt;
}

bool Below(fs::path const& root, fs::path const& path) {
    std::error_code ec;
    auto const base = fs::canonical(root, ec);
    if (ec) return false;
    auto const file = fs::canonical(path, ec);
    if (ec) return false;
    auto r = base.begin();
    auto p = file.begin();
    for (; r != base.end() && p != file.end(); ++r, ++p) {
        if (_wcsicmp(r->c_str(), p->c_str()) != 0) return false;
    }
    return r == base.end() && p != file.end();
}

std::optional<fs::path> SharedPath(fs::path const& root, std::string const& digest) {
    auto const path = root / L"shared.bin";
    std::error_code ec;
    if (!Hash(digest) || !Below(root, path) || fs::file_size(path, ec) > kMaxDownload || ec) return std::nullopt;
    return path;
}

std::string NormalizeTocPath(std::string_view name) {
    std::string key = Lower(std::string(name));
    std::replace(key.begin(), key.end(), '/', '\\');
    while (key.starts_with(".\\")) key.erase(0, 2);
    while (key.starts_with("\\")) key.erase(0, 1);
    return key;
}

std::string BareTocName(std::string_view name) {
    auto const key = NormalizeTocPath(name);
    auto const slash = key.find_last_of('\\');
    return slash == std::string::npos ? key : key.substr(slash + 1);
}

bool ValidManifestPackagePath(std::string_view relative) {
    auto const parts = Parts(relative);
    bool const dlc = parts.size() == 4 && Lower(parts[0]) == "dlc" && Lower(parts[1]).starts_with("dlc_");
    return (dlc || parts.size() == 2) && Lower(parts[parts.size() - 2]) == "cookedpcconsole" &&
        Lower(parts.back()).ends_with(".pcc");
}

std::optional<PackagePath> ParsePackagePath(Layout const& layout, std::string_view relative) {
    auto const parts = Parts(relative);
    bool const dlc = parts.size() == 4 && Lower(parts[0]) == "dlc" && Lower(parts[1]).starts_with("dlc_");
    if ((!dlc && parts.size() != 2) || Lower(parts[parts.size() - 2]) != "cookedpcconsole" ||
        !Lower(parts.back()).ends_with(".pcc")) return std::nullopt;
    auto const prefix = std::string("Game/") + detect::Utf8(layout.Game().folderW) + "/BioGame/";
    auto const table = dlc ? "DLC/" + parts[1] + "/" : std::string();
    PackagePath spec;
    spec.dlc = dlc;
    spec.dlcName = dlc ? parts[1] : std::string();
    spec.filename = parts.back();
    spec.target = prefix + std::string(relative);
    spec.table = prefix + table + "PCConsoleTOC.bin";
    return spec;
}

bool MatchesTocEntry(PackagePath const& spec, std::string_view entryName) {
    auto const key = NormalizeTocPath(entryName);
    auto const file = Lower(spec.filename);
    if (!spec.dlc) {
        return key == "biogame\\cookedpcconsole\\" + file || key == "cookedpcconsole\\" + file;
    }
    auto const dlc = Lower(spec.dlcName);
    return key == "cookedpcconsole\\" + file ||
        key == "dlc\\" + dlc + "\\cookedpcconsole\\" + file ||
        key == "biogame\\dlc\\" + dlc + "\\cookedpcconsole\\" + file;
}

CachedToc const& LoadToc(Layout const& layout, std::string const& table, TocCache& cache) {
    auto const cacheKey = Lower(table);
    if (auto const it = cache.find(cacheKey); it != cache.end()) return it->second;
    CachedToc result;
    auto const full = layout.Full(table);
    std::error_code ec;
    if (!fs::exists(full, ec)) {
        result.error = "The game's file table is missing: " + table +
            ". Verify the game's files in Steam or the EA app, then try again.";
    } else if (!Below(layout.root, full)) {
        result.error = "The game's file table points outside the game folder: " + table + ".";
    } else {
        auto const bytes = ReadFile(full);
        auto parsed = bytes ? toc::Parse(*bytes) : std::nullopt;
        if (!parsed) {
            result.error = "The game's file table couldn't be read: " + table +
                ". Verify the game's files in Steam or the EA app, then try again.";
        } else if (!toc::Consistent(*parsed)) {
            result.error = "The game's file table (" + table +
                ") isn't laid out as Setup expects. Verify the game's files in Steam or the EA app, then try again.";
        } else {
            result.file = std::move(*parsed);
        }
    }
    return cache.emplace(cacheKey, std::move(result)).first->second;
}

std::optional<Package> ResolvePackage(Layout const& layout, std::string const& relative, TocCache& cache, std::string& error) {
    auto const spec = ParsePackagePath(layout, relative);
    if (!spec) {
        error = "The squadmate pack lists an invalid package path: " + relative;
        return std::nullopt;
    }
    auto const fullTarget = layout.Full(spec->target);
    std::error_code ec;
    if (!fs::exists(fullTarget, ec)) {
        error = "The game file is missing: " + relative +
            ". Verify the game's files in Steam or the EA app, then try again.";
        return std::nullopt;
    }
    if (!Below(layout.root, fullTarget)) {
        error = "The game file points outside the game folder: " + relative +
            ". Verify the game's files in Steam or the EA app, then try again.";
        return std::nullopt;
    }
    auto const& toc = LoadToc(layout, spec->table, cache);
    if (!toc.file) {
        error = toc.error;
        return std::nullopt;
    }
    auto const bareTarget = Lower(spec->filename);
    std::string matched;
    std::string otherEntry;
    for (auto const& bucket : toc.file->buckets) {
        for (auto const& entry : bucket) {
            if (MatchesTocEntry(*spec, entry.name)) {
                if (!matched.empty()) {
                    error = "The game's file table (" + spec->table + ") has duplicate entries for " + relative +
                        ". Verify the game's files in Steam or the EA app, then try again.";
                    return std::nullopt;
                }
                matched = entry.name;
            } else if (otherEntry.empty() && BareTocName(entry.name) == bareTarget) {
                otherEntry = entry.name;
            }
        }
    }
    if (matched.empty()) {
        if (!otherEntry.empty()) {
            error = "Another mod overrides " + relative + " in " + spec->table + " (" + otherEntry +
                "). Enhanced squadmates requires unmodded game packages; disable that mod override or verify game files in Steam or the EA app.";
        } else {
            error = "The game's file table (" + spec->table + ") has no entry for " + relative +
                ". Verify the game's files in Steam or the EA app, then try again.";
        }
        return std::nullopt;
    }
    Package p;
    p.relative = relative;
    p.target = spec->target;
    p.table = spec->table;
    p.entry = std::move(matched);
    return p;
}

std::string Relative(Layout const& layout, std::string const& path) {
    auto const prefix = std::string("Game/") + detect::Utf8(layout.Game().folderW) + "/BioGame/";
    return Lower(path).starts_with(Lower(prefix)) ? path.substr(prefix.size()) : std::string();
}

struct Lock {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\MEVR_CharacterTextureInstall");
    DWORD state = mutex ? WaitForSingleObject(mutex, 0) : WAIT_FAILED;
    explicit operator bool() const { return state == WAIT_OBJECT_0 || state == WAIT_ABANDONED; }
    ~Lock() { if (*this) ReleaseMutex(mutex); if (mutex) CloseHandle(mutex); }
};

Outcome Error(std::string message) { return {false, {"error: " + message}, {std::move(message)}}; }
Outcome Result(Transaction& tx, bool ok) { return {ok, tx.Log(), tx.Errors()}; }

std::vector<FileEntry> Owned(Manifest const& manifest) {
    std::vector<FileEntry> files;
    for (auto const& file : manifest.files) if (file.content == kContent) files.push_back(file);
    return files;
}

bool GameReady(Layout const& layout) {
    return !detect::TitleRunningIn(layout.root, layout.game);
}

// Preflight all backups and TOC entries before restore. The package is tagged separately so
// only its own table entry is removed. Other optional components may share that same TOC.
bool Undo(Transaction& tx, bool verify, ProgressFn const& progress = {}) {
    auto const& layout = tx.Where();
    auto const owned = Owned(tx.Data());
    struct TocTarget {
        std::string table;
        std::string entry;
    };
    std::vector<TocTarget> tocItems;
    TocCache tocCache;
    for (std::size_t i = 0; i < owned.size(); ++i) {
        auto const& file = owned[i];
        if (verify && progress) {
            progress("Checking installed squadmate packages", static_cast<int>(i * 40 / (std::max)(owned.size(), std::size_t{1})));
        }
        auto const rel = Relative(layout, file.path);
        auto const spec = ParsePackagePath(layout, rel);
        auto const backup = layout.BackupDir() / detect::Wide(file.backup);
        std::error_code ec;
        if (verify) {
            if (!spec || file.action != "replaced" || file.backup.empty() || !Below(layout.BackupDir(), backup) ||
                !fs::is_regular_file(backup, ec) || Sha256File(layout.Full(file.path)) != file.sha256) {
                tx.Fail("The installed preview or its backup changed. Check " + file.path + ".");
                return false;
            }
        }
        TocEdit const* recordedEdit = nullptr;
        std::string entryName;
        if (spec) {
            if (auto const* table = tx.Data().Find(spec->table); table && table->action == "toc") {
                for (auto const& edit : table->toc) {
                    if (MatchesTocEntry(*spec, edit.name)) {
                        recordedEdit = &edit;
                        entryName = edit.name;
                        break;
                    }
                }
                if (!recordedEdit) {
                    auto const bare = Lower(spec->filename);
                    for (auto const& edit : table->toc) {
                        if (BareTocName(edit.name) == bare) {
                            recordedEdit = &edit;
                            entryName = edit.name;
                            break;
                        }
                    }
                }
            }
            if (entryName.empty() && verify) {
                std::string ignored;
                if (auto resolved = ResolvePackage(layout, rel, tocCache, ignored)) {
                    entryName = resolved->entry;
                }
            }
        }
        if (verify && recordedEdit != nullptr) {
            auto const& toc = LoadToc(layout, spec->table, tocCache);
            auto const* record = toc.file ? toc::FindEntry(*toc.file, recordedEdit->name) : nullptr;
            if (!record || record->size != recordedEdit->after || (recordedEdit->afterDigest && record->sha1 != *recordedEdit->afterDigest)) {
                tx.Fail("The preview's file table entry changed. Check " + spec->table + ".");
                return false;
            }
        }
        if (spec && !entryName.empty()) {
            tocItems.push_back({spec->table, std::move(entryName)});
        }
    }
    bool ok = true;
    for (std::size_t i = 0; i < tocItems.size(); ++i) {
        if (verify && progress) {
            progress("Restoring game file table", 40 + static_cast<int>(i * 25 / (std::max)(tocItems.size(), std::size_t{1})));
        }
        if (!tx.RemoveTocEntry(tocItems[i].table, tocItems[i].entry)) {
            if (verify) return false;
            ok = false;
        }
    }
    if (verify && progress) progress("Restoring original game packages", 70);
    if (!tx.RemoveContent(kContent)) {
        if (verify) return false;
        ok = false;
    }
    if (Owned(tx.Data()).empty()) {
        std::erase_if(tx.Data().packs, [](PackRecord const& p) { return p.id == kContent; });
        tx.Data().ForgetAddOn("squadmates");
    }
    ok = tx.Save() && ok;
    if (verify && ok && progress) progress("Original squadmate textures restored", 100);
    return ok;
}
} // namespace

Status Inspect(Layout const& layout) {
    Transaction tx(layout);
    if (!tx.Load() || !tx.Exists()) return {};
    Status state;
    state.packages = Owned(tx.Data()).size();
    if (state.packages) {
        auto const& packs = tx.Data().packs;
        auto const it = std::find_if(packs.begin(), packs.end(), [](PackRecord const& p) { return p.id == kContent; });
        state.name = it == packs.end() ? "An incomplete preview" : it->name;
    }
    return state;
}

fs::path PreviewDirectory(fs::path const& root, GameId game) {
    return root / L"character-textures" / Spec(game).key;
}

std::optional<fs::path> FindPreview(Layout const& layout, fs::path const& setupDir) {
    std::error_code ec;
    for (auto const& root : {setupDir / L"payload", setupDir, layout.Asi()}) {
        auto manifest = PreviewDirectory(root, layout.game) / L"manifest.json";
        if (fs::is_regular_file(manifest, ec)) return manifest;
    }
    auto pin = downloads::SquadmatePin(setupDir, layout.game);
    if (!pin) pin = downloads::SquadmatePin(layout.Asi(), layout.game);
    auto validManifest = [&](fs::path const& folder) -> std::optional<fs::path> {
        auto manifest = folder / L"manifest.json";
        auto const profile = ReadPreview(manifest);
        if (!profile || profile->String("game") != layout.Game().key || !profile->Bool("preview_only") ||
            profile->Bool("staging_only") || profile->Get("packages").Items().empty()) return std::nullopt;
        if (pin && !MatchesPin(folder, *pin)) return std::nullopt;
        return manifest;
    };
    if (pin) {
        if (std::ranges::find(kReleaseTags, pin->tag) == std::ranges::end(kReleaseTags)) return std::nullopt;
        auto const downloaded = DownloadedPreview(layout.game, pin->tag);
        if (downloaded.empty()) return std::nullopt;
        for (auto const& folder : {downloaded, PreviousPreview(downloaded)}) {
            if (auto found = validManifest(folder)) return found;
        }
        return std::nullopt;
    }
    for (auto const tag : kReleaseTags) {
        auto const downloaded = DownloadedPreview(layout.game, tag);
        if (downloaded.empty()) break;
        for (auto const& folder : {downloaded, PreviousPreview(downloaded)}) {
            if (auto found = validManifest(folder)) return found;
        }
    }
    return std::nullopt;
}

Outcome Download(GameId game, std::string_view repo, ProgressFn const& progress,
    std::atomic<bool> const* cancel, std::optional<downloads::Asset> const& pinned) {
    auto api = updates::LatestReleaseApi(repo);
    if (api.empty()) return Error("Set the MEVR release repository in Setup before downloading squadmates.");
    api.replace(api.size() - 6, 6, "tags/");
    if (progress) progress("Checking for the squadmate pack", 0);
    std::string const name = std::string("MEVR-Squadmates-") + Spec(game).key + ".zip";
    // LatestReleaseApi has already validated the owner and repository name.
    auto const path = api.substr(std::string("https://api.github.com/repos/").size());
    auto const repoPath = path.substr(0, path.find("/releases/"));
    http::Expect expect;
    std::string url;
    bool published = false;
    std::string_view selectedTag;
    // The release's pin (payload\downloads.json): no listing asked; its tag says the format.
    if (pinned) {
        std::string_view const tag = pinned->tag;
        if (pinned->name != name || std::ranges::find(kReleaseTags, tag) == std::ranges::end(kReleaseTags) || pinned->size > kMaxDownload)
            return Error("This release's squadmate pin is for another pack or format.");
        url = downloads::Url(repo, *pinned);
        if (url.empty()) return Error("This release's squadmate pin isn't a valid download.");
        expect = {pinned->size, pinned->sha256};
        selectedTag = tag;
        published = true;
    }
    for (auto const tag : kReleaseTags) {
        if (pinned) break;
        auto const response = http::Get(api + std::string(tag));
        if (response.status == 404) continue;
        if (response.status != 200) return Error("Couldn't check for squadmate downloads. " + response.error);
        auto const release = json::Parse(response.body, json::ParseOptions{.rejectDuplicateKeys=true});
        if (!release || release->Bool("draft") || release->String("tag_name") != tag)
            return Error("The squadmate release metadata is invalid.");
        published = true;
        url = "https://github.com/" + repoPath + "/releases/download/" + std::string(tag) + "/" + name;
        for (auto const& item : release->Get("assets").Items()) {
            if (item.String("name") != name) continue;
            double const size = item.Number("size");
            auto const digest = Lower(item.String("digest"));
            if (expect.size || item.String("browser_download_url") != url || size <= 0 || size > kMaxDownload || std::floor(size) != size ||
                !digest.starts_with("sha256:") || !Hash(digest.substr(7))) return Error("The squadmate download has invalid size or checksum metadata.");
            expect = {static_cast<std::uint64_t>(size), digest.substr(7)};
        }
        if (expect.size) {
            selectedTag = tag;
            break;
        }
    }
    if (!published) return Error("The squadmate pack has not been published for this build yet.");
    if (!expect.size) return Error("The release has no squadmate pack for this game yet.");

    bool const shared = selectedTag != kReleaseTag;
    auto const target = DownloadedPreview(game, selectedTag);
    if (target.empty()) return Error("Couldn't locate the squadmate download cache.");
    auto const guid = CreateGuidName();
    if (!guid) return Error("Couldn't prepare the squadmate download.");
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    auto const attempt = target.parent_path() / *guid;
    if (ec || !fs::create_directory(attempt, ec)) return Error("Couldn't create a squadmate download folder.");
    ScopedDirCleanup const cleanup{attempt};
    try {
        auto const archive = attempt / L"squadmates.zip";
        auto const error = http::Download(url, archive, [&](http::Progress const& p) {
            if (progress) progress("Downloading squadmates", static_cast<int>((std::min)(80ull, p.received * 80 / expect.size)));
        }, cancel, expect);
        if (!error.empty()) return Error(error);
        if (progress) progress("Verifying the squadmate pack", 85);
        auto const unpack = attempt / L"pack";
        auto const extraction = updates::ExtractVerifiedZip(archive, unpack, cancel);
        if (cancel && cancel->load()) return Error("Squadmate download cancelled.");
        if (!extraction.empty()) return Error(extraction);
        auto const profile = ReadPreview(unpack / L"manifest.json");
        if (!profile || profile->String("game") != Spec(game).key || !profile->Bool("preview_only") || profile->Bool("staging_only"))
            return Error("The downloaded squadmate pack is for a different game or is invalid.");
        auto const sharedHash = Lower(profile->String("shared_sha256"));
        if (shared) {
            auto const data = SharedPath(unpack, sharedHash);
            if (!data || Sha256File(*data) != sharedHash)
                return Error("The downloaded squadmate pack contains missing or damaged shared data.");
        } else if (!sharedHash.empty()) {
            return Error("The squadmate pack uses a different release format.");
        }
        auto const& packages = profile->Get("packages").Items();
        if (packages.empty() || packages.size() > 128) return Error("The downloaded squadmate pack has an invalid package list.");
        std::set<std::string> seenTargets;
        for (auto const& item : packages) {
            auto const pkgPath = item.String("package");
            if (!ValidManifestPackagePath(pkgPath) || !seenTargets.insert(Lower(pkgPath)).second)
                return Error("The downloaded squadmate pack has an invalid or duplicate package entry: " + pkgPath);
            auto const before = Lower(item.String("sha256"));
            auto const after = Lower(item.String("staged_sha256"));
            double const resultSize = item.Number("result_size");
            if (!Hash(before) || !Hash(after) || resultSize < kPackageMagic.size() ||
                resultSize > static_cast<double>(512u << 20) || std::floor(resultSize) != resultSize)
                return Error("The downloaded squadmate pack has invalid package metadata for " + pkgPath + ".");
            auto const patchName = item.String("staged_package");
            auto const delta = unpack / detect::Wide(patchName);
            auto const hash = Lower(item.String("delta_sha256"));
            if (Parts(patchName).size() != 1 || !Lower(patchName).ends_with(".delta") || !Hash(hash) ||
                !Below(unpack, delta) || Sha256File(delta) != hash)
                return Error("The downloaded squadmate pack contains a missing or damaged patch.");
        }
        if (cancel && cancel->load()) return Error("Squadmate download cancelled.");
        // Which release file this cache came from (kSourceFile): Apply records it in the install record's addOns.
        {
            json::Value source = json::Value::Object();
            source["tag"] = std::string(selectedTag);
            source["name"] = name;
            source["sha256"] = expect.sha256;
            if (!WriteFileAtomic(unpack / kSourceFile, json::Write(source))) return Error("Couldn't save the squadmate pack.");
        }
        // Keep the old generation readable during a failed refresh or a process interruption. Lock the swap against
        // another download and against Enable, which reads the cached manifest and the patch files together.
        Lock const lock;
        if (!lock) return Error("A character-texture change is already running. Try the download again when it finishes.");
        auto const previous = PreviousPreview(target);
        bool movedPrevious = false;
        if (fs::exists(target, ec)) {
            RemoveTreeRetrying(previous);
            if (!MoveDirRetrying(target, previous))
                return Error("Couldn't replace the cached squadmate pack (folder in use). Try again in a moment.");
            movedPrevious = true;
        }
        if (!MoveDirRetrying(unpack, target)) {
            if (movedPrevious && !fs::exists(target, ec)) MoveDirRetrying(previous, target);
            return Error("Couldn't save the squadmate pack. The previous download is still available if one was cached.");
        }
        RemoveTreeRetrying(previous);
        if (progress) progress("Squadmate pack ready", 100);
        return {true, {"Squadmate pack downloaded. Turn on Enhanced squadmates to apply it."}, {}};
    } catch (std::exception const& e) {
        return Error("Couldn't prepare the squadmate pack. " + std::string(e.what()));
    }
}

Outcome Enable(Layout const& layout, fs::path const& setupDir, ProgressFn const& progress) {
    Lock const lock;  // Apply can acquire this Windows mutex again on the same thread.
    if (!lock) return Error("A character-texture change is already running.");
    auto const manifest = FindPreview(layout, setupDir);
    if (!manifest) return Error("Enhanced squadmates are unavailable for this game in this build.");
    return Apply(layout, *manifest, progress);
}

Outcome Apply(Layout const& layout, fs::path const& manifest, ProgressFn const& progress) {
    Lock const lock;
    if (!lock) return Error("A character-texture change is already running.");
    if (!GameReady(layout)) return Error("Close the game before applying character textures.");
    if (!detect::CanWrite(layout.Asi())) return Error("Windows blocked changes to the game folder. Restart MEVR Setup as administrator.");
    if (progress) progress("Checking squadmate pack and game files", 0);
    Transaction tx(layout);
    if (!tx.Load() || !tx.Exists()) return Error("Install MEVR for this game first.");
    if (!Owned(tx.Data()).empty()) return Error("Restore the current character-texture preview before applying another.");
    std::error_code manifestError;
    auto const manifestPath = fs::canonical(manifest, manifestError);
    auto const profile = !manifestError ? ReadPreview(manifestPath) : std::nullopt;
    if (!profile || profile->String("game") != layout.Game().key || !profile->Bool("preview_only"))
        return Error("This preview is for a different game or its manifest is invalid.");
    if (profile->Bool("staging_only")) return Error("This preview stages a portrait scene. Choose the native gameplay manifest.");
    std::optional<std::string> shared;
    auto const sharedHash = Lower(profile->String("shared_sha256"));
    if (!sharedHash.empty()) {
        auto const path = SharedPath(manifestPath.parent_path(), sharedHash);
        if (path) shared = ReadFile(*path);
        if (!shared || Sha256(*shared) != sharedHash)
            return Error("The squadmate pack contains missing or damaged shared data. Use Download again to refresh the pack.");
    }
    auto const& list = profile->Get("packages").Items();
    if (list.empty() || list.size() > 128) return Error("This preview has an invalid package list.");
    std::vector<Package> packages;
    std::set<std::string> unique;
    TocCache tocCache;
    for (auto const& value : list) {
        auto path = value.String("package");
        std::string resolveError;
        auto p = ResolvePackage(layout, path, tocCache, resolveError);
        if (!p) return Error(resolveError);
        if (!unique.insert(Lower(p->target)).second)
            return Error("The squadmate pack lists a duplicate package: " + path);
        if (tx.Data().Find(p->target))
            return Error("Another Setup component owns this game file: " + path);
        if (auto const* table = tx.Data().Find(p->table); table && (table->action != "toc" ||
            std::any_of(table->toc.begin(), table->toc.end(), [&](TocEdit const& edit) {
                return Lower(edit.name) == Lower(p->entry);
            }))) return Error("Another Setup component owns this file table entry: " + path);
        auto const staged = value.String("staged_package");
        p->staged = manifestPath.parent_path() / detect::Wide(staged);
        p->before = Lower(value.String("sha256"));
        p->after = Lower(value.String("staged_sha256"));
        p->delta = Lower(value.String("delta_sha256"));
        std::error_code ec;
        auto const size = fs::file_size(p->staged, ec);
        if (Parts(staged).empty() || !Below(manifestPath.parent_path(), p->staged) || ec ||
            size < kPackageMagic.size() || size > std::numeric_limits<std::uint32_t>::max() ||
            !Hash(p->after) || ((shared || !p->delta.empty()) && !Hash(p->delta)) ||
            Sha256File(p->staged) != (p->delta.empty() ? p->after : p->delta))
            return Error("Preview package is missing or changed: " + staged + ". Use Download again to refresh the pack.");
        auto const current = Sha256File(layout.Full(p->target));
        if (!Hash(p->before) || current != p->before) {
            auto outcome = Error("The installed game file differs from the bake's baseline: " + path +
                ". Use Download again to refresh the pack. If the error persists, compare the file and pack hashes in the Setup log.");
            outcome.log.push_back("Expected SHA-256: " + p->before + "; installed SHA-256: " + (current.empty() ? "unreadable" : current));
            outcome.log.push_back("Squadmate manifest: " + detect::Utf8(manifestPath.wstring()));
            return outcome;
        }
        double const outputSize = p->delta.empty() ? static_cast<double>(size) : value.Number("result_size");
        if (outputSize < kPackageMagic.size() || outputSize > (512u << 20) ||
            std::floor(outputSize) != outputSize) return Error("Invalid squadmate package size: " + staged);
        p->size = static_cast<std::uint32_t>(outputSize);
        packages.push_back(std::move(*p));
    }

    // Assemble and verify every package in a same-volume staging folder before modifying any game file or TOC.
    auto const stageGuid = CreateGuidName();
    if (!stageGuid) return Error("Couldn't prepare a staging folder for squadmate packages.");
    auto const stageDir = layout.Asi() / (L"character-textures-stage-" + *stageGuid);
    std::error_code stageError;
    if (!fs::create_directories(stageDir, stageError))
        return Error("Couldn't create a staging folder for squadmate packages.");
    ScopedDirCleanup const stageCleanup{stageDir};

    for (std::size_t i = 0; i < packages.size(); ++i) {
        auto& p = packages[i];
        if (progress) {
            progress("Preparing squadmate packages (" + std::to_string(i + 1) + "/" + std::to_string(packages.size()) + ")",
                5 + static_cast<int>(i * 55 / packages.size()));
        }
        if (!GameReady(layout))
            return Error("Mass Effect started while preparing character textures. Close it and try again.");
        auto bytes = ReadFile(p.staged);
        if (!p.delta.empty()) {
            auto const stock = ReadFile(layout.Full(p.target));
            bool const baselineMatches = stock && Sha256(*stock) == p.before;
            if (!baselineMatches)
                return Error("The game file changed while preparing character textures: " + p.relative);
            if (bytes && Sha256(*bytes) == p.delta)
                bytes = shared ? ExpandShared(*stock, *shared, *bytes, p.size) : ExpandPackage(*stock, *bytes, p.size);
            else
                bytes.reset();
        }
        if (!bytes || bytes->size() != p.size || !bytes->starts_with(kPackageMagic) || Sha256(*bytes) != p.after)
            return Error("Couldn't assemble squadmate package " + p.relative + ". Use Download again to refresh the pack.");
        auto const stagedFile = stageDir / (std::to_wstring(i) + L".pcc");
        if (!WriteFileAtomic(stagedFile, *bytes))
            return Error("Couldn't stage squadmate package " + p.relative + " (check free disk space).");
        p.assembled = stagedFile;
    }
    shared.reset();

    for (std::size_t i = 0; i < packages.size(); ++i) {
        auto const& p = packages[i];
        if (progress) {
            progress("Installing squadmate packages (" + std::to_string(i + 1) + "/" + std::to_string(packages.size()) + ")",
                60 + static_cast<int>(i * 35 / packages.size()));
        }
        if (!GameReady(layout)) {
            tx.Fail("Mass Effect started during the update. Close it and restore the incomplete preview.");
            Undo(tx, false);
            return Result(tx, false);
        }
        if (Sha256File(layout.Full(p.target)) != p.before) {
            tx.Fail("The game file changed during installation: " + p.target);
            Undo(tx, false);
            return Result(tx, false);
        }
        if (!tx.PlaceIn(p.assembled, p.target, p.after, kContent) || !tx.SetTocEntry(p.table, p.entry, p.size)) {
            Undo(tx, false);
            return Result(tx, false);
        }
    }
    auto name = profile->String("name", "Local character-texture preview");
    if (name.size() > 120 || name.empty()) name = "Local character-texture preview";
    tx.Data().packs.push_back({kContent, name, "preview", NowIso()});
    // A downloaded pack: which release file it came from (a local preview has no source.json).
    if (auto const text = ReadFile(manifestPath.parent_path() / kSourceFile)) {
        if (auto const source = json::Parse(*text); source && source->IsObject() && Hash(Lower(source->String("sha256"))))
            tx.Data().RecordAddOn({"squadmates", source->String("tag"), source->String("name"), Lower(source->String("sha256"))});
    }
    if (!tx.Save()) {
        Undo(tx, false);
        return Result(tx, false);
    }
    tx.Note("Applied " + name + ".");
    if (progress) progress("Enhanced squadmates enabled", 100);
    return Result(tx, true);
}

Outcome Restore(Layout const& layout, ProgressFn const& progress) {
    Lock const lock;
    if (!lock) return Error("A character-texture change is already running.");
    if (!GameReady(layout)) return Error("Close the game before restoring character textures.");
    if (!detect::CanWrite(layout.Asi())) return Error("Windows blocked changes to the game folder. Restart MEVR Setup as administrator.");
    Transaction tx(layout);
    if (!tx.Load() || !tx.Exists()) return Error("No MEVR install record for this game.");
    return Result(tx, Undo(tx, true, progress));
}
} // namespace mevr::install::character_textures
