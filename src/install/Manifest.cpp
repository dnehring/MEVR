// SPDX-License-Identifier: MIT
#include "install/Manifest.hpp"

#include "install/Detect.hpp"
#include "install/Toc.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <format>
#include <fstream>
#include <sstream>
#include <system_error>

namespace mevr::install {
namespace {

namespace fs = std::filesystem;

std::string ToUtf8(std::wstring const& w) {
    if (w.empty()) {
        return {};
    }
    int const n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring FromUtf8(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    int const n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

json::Value EditsToJson(std::vector<ini::Edit> const& edits) {
    json::Value array = json::Value::Array();
    for (ini::Edit const& e : edits) {
        json::Value v = json::Value::Object();
        v["section"] = e.section;
        v["key"] = e.key;
        v["before"] = e.before ? json::Value(*e.before) : json::Value();
        v["after"] = e.after;
        if (e.occurrence != 0) {
            v["occurrence"] = e.occurrence;
        }
        array.Push(std::move(v));
    }
    return array;
}

std::string Hex(unsigned char const* bytes, std::size_t n) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    out.reserve(n * 2);
    for (std::size_t i = 0; i < n; ++i) {
        out += kDigits[bytes[i] >> 4];
        out += kDigits[bytes[i] & 15];
    }
    return out;
}

std::optional<toc::Digest> ParseDigest(std::string_view hex) {
    toc::Digest digest{};
    if (hex.size() != digest.size() * 2) return {};
    constexpr std::string_view digits = "0123456789abcdef";
    for (std::size_t i = 0; i < digest.size(); ++i) {
        auto high = digits.find(hex[2*i]), low = digits.find(hex[2*i+1]);
        if (high == digits.npos || low == digits.npos) return {};
        digest[i] = static_cast<std::uint8_t>(high * 16 + low);
    }
    return digest;
}

// SHA-256 over a stream of chunks (Windows CNG).
class Hasher {
public:
    Hasher() {
        if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
            ok_ = BCryptCreateHash(alg_, &hash_, nullptr, 0, nullptr, 0, 0) == 0;
        }
    }
    ~Hasher() {
        if (hash_ != nullptr) {
            BCryptDestroyHash(hash_);
        }
        if (alg_ != nullptr) {
            BCryptCloseAlgorithmProvider(alg_, 0);
        }
    }
    Hasher(Hasher const&) = delete;
    Hasher& operator=(Hasher const&) = delete;
    void Add(void const* data, std::size_t n) {
        ok_ = ok_ && BCryptHashData(hash_, static_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(n), 0) == 0;
    }
    std::string Finish() {
        unsigned char digest[32]{};
        if (!ok_ || BCryptFinishHash(hash_, digest, sizeof digest, 0) != 0) {
            return {};
        }
        return Hex(digest, sizeof digest);
    }

private:
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    bool ok_ = false;
};

// Why a write may have failed, for the message.
std::string WriteFailureHint(fs::path const& file) {
    if (detect::ReadOnlyFile(file)) {
        return " (it's read-only: untick Read-only in its Properties)";
    }
    return " (is the game running, or is the folder read-only?)";
}

// Antivirus (and the search indexer) opens a file for a moment right after it's written: a rename, replace, copy or delete
// of it in that moment fails with access denied or a sharing violation. So each file step is tried again for about 1.3 s
// before it's an error (2026-11-06: the tests' install right after an uninstall failed 3 runs in about 80 on the manifest's
// write, Windows error 5). A read-only `target` is refused with the same error, and no wait helps it: no retry then. On
// false, GetLastError() is the last try's error.
bool Busy(DWORD error) {
    return error == ERROR_ACCESS_DENIED || error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
}

template <typename Step>
bool Retrying(Step&& step, fs::path const* target = nullptr) {
    static constexpr DWORD kWaitsMs[] = {0, 10, 20, 40, 80, 160, 320, 640};
    DWORD error = ERROR_SUCCESS;
    for (DWORD const wait : kWaitsMs) {
        if (wait != 0) {
            Sleep(wait);
        }
        if (step()) {
            return true;
        }
        error = GetLastError();
        if (!Busy(error) || (error == ERROR_ACCESS_DENIED && target != nullptr && detect::ReadOnlyFile(*target))) {
            break;
        }
    }
    SetLastError(error);
    return false;
}

// fs::remove (which also deletes a read-only file) tried again while the file is busy: true once it's gone or never was.
bool RemoveFile(fs::path const& file, std::error_code& ec) {
    return Retrying([&] {
        ec.clear();
        fs::remove(file, ec);
        if (ec) {
            SetLastError(ec.category() == std::system_category() ? static_cast<DWORD>(ec.value()) : ERROR_GEN_FAILURE);
        }
        return !ec;
    });
}

} // namespace

std::string Sha256(std::string_view bytes) {
    Hasher h;
    h.Add(bytes.data(), bytes.size());
    return h.Finish();
}

std::string Sha256File(fs::path const& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return {};
    }
    Hasher h;
    std::vector<char> buffer(1 << 16);
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        std::streamsize const got = in.gcount();
        if (got > 0) {
            h.Add(buffer.data(), static_cast<std::size_t>(got));
        }
    }
    return h.Finish();
}

std::optional<std::string> ReadFile(fs::path const& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

bool WriteFileAtomic(fs::path const& file, std::string_view bytes) {
    fs::path temp = file;
    temp += L".mevr-writing";
    HANDLE h = INVALID_HANDLE_VALUE;
    if (!Retrying([&] {
            h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            return h != INVALID_HANDLE_VALUE;
        }, &temp)) {
        return false;  // GetLastError says why
    }
    DWORD written = 0;
    bool wrote = bytes.size() <= MAXDWORD &&
                 WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
    DWORD writeError = wrote ? ERROR_SUCCESS : GetLastError();
    // A failure at the close (a full disk) must not put a truncated file over the good one, the manifest or an ini (Codex
    // review 2026-11-06, install#6). And the size checked, for good measure.
    if (!CloseHandle(h) && wrote) {
        wrote = false;
        writeError = GetLastError();
    }
    std::error_code sizeError;
    if (wrote && (fs::file_size(temp, sizeError) != bytes.size() || sizeError)) {
        wrote = false;
        writeError = ERROR_WRITE_FAULT;
    }
    if (!wrote) {
        DeleteFileW(temp.c_str());
        SetLastError(writeError != ERROR_SUCCESS ? writeError : ERROR_WRITE_FAULT);
        return false;
    }
    if (!Retrying([&] { return MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE; }, &file)) {
        DWORD const moveError = GetLastError();
        DeleteFileW(temp.c_str());
        SetLastError(moveError);
        return false;
    }
    return true;
}

std::string NowIso() {
    std::time_t const t = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &t);
    char buffer[32];
    std::strftime(buffer, sizeof buffer, "%Y-%m-%dT%H:%M:%S", &local);
    return buffer;
}

bool IsSafeRelativePath(std::string_view relative) {
    if (relative.empty()) {
        return false;
    }
    if (relative.front() == '/' || relative.front() == '\\' || relative.back() == '/' || relative.back() == '\\') {
        return false;
    }
    std::size_t segStart = 0;
    for (std::size_t i = 0; i <= relative.size(); ++i) {
        bool const sep = (i == relative.size()) || relative[i] == '/' || relative[i] == '\\';
        if (!sep) {
            unsigned char const uc = static_cast<unsigned char>(relative[i]);
            if (uc < 0x20u || relative[i] == ':' || relative[i] == '<' || relative[i] == '>' ||
                relative[i] == '"' || relative[i] == '|' || relative[i] == '?' || relative[i] == '*') {
                return false;
            }
            continue;
        }
        std::string_view const seg = relative.substr(segStart, i - segStart);
        if (seg.empty() || seg == "." || seg == ".." || seg.back() == '.' || seg.back() == ' ') {
            return false;
        }
        segStart = i + 1;
    }
    fs::path const rel(FromUtf8(relative));
    if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) {
        return false;
    }
    for (fs::path const& part : rel) {
        if (part == L"." || part == L"..") {
            return false;
        }
    }
    return true;
}

// ---- Manifest ----------------------------------------------------------------------------------------------------

FileEntry* Manifest::Find(std::string_view path) {
    for (FileEntry& f : files) {
        if (_stricmp(f.path.c_str(), std::string(path).c_str()) == 0) {
            return &f;
        }
    }
    return nullptr;
}

FileEntry const* Manifest::Find(std::string_view path) const {
    return const_cast<Manifest*>(this)->Find(path);
}

json::Value Manifest::ToJson() const {
    json::Value v = json::Value::Object();
    v["schema"] = schema;
    v["game"] = game;
    v["modVersion"] = modVersion;
    v["setupVersion"] = setupVersion;
    v["installedAt"] = installedAt;
    v["loader"] = loader;
    v["gameSettings"] = gameSettings;
    if (dlss) v["dlss"] = true;
    if (dlssChangePending) v["dlssChangePending"] = true;
    if (neuralRendering) v["neuralRendering"] = true;
    v["eyeSizeAtFirstStart"] = eyeSizeAtFirstStart;
    if (pendingSettings) {
        json::Value p = json::Value::Object();
        p["width"] = pendingSettings->width;
        p["height"] = pendingSettings->height;
        p["vsyncOff"] = pendingSettings->vsyncOff;
        p["motionBlurOff"] = pendingSettings->motionBlurOff;
        p["filmGrainOff"] = pendingSettings->filmGrainOff;
        p["hdrOff"] = pendingSettings->hdrOff;
        p["eyeSizeAtFirstStart"] = pendingSettings->eyeSizeAtFirstStart;
        v["pendingSettings"] = std::move(p);
    }
    json::Value fileArray = json::Value::Array();
    for (FileEntry const& f : files) {
        json::Value e = json::Value::Object();
        e["path"] = f.path;
        e["action"] = f.action;
        if (!f.backup.empty()) {
            e["backup"] = f.backup;
        }
        if (!f.from.empty()) {
            e["from"] = f.from;
        }
        if (!f.sha256.empty()) {
            e["sha256"] = f.sha256;
        }
        if (f.userData) {
            e["userData"] = true;
        }
        if (!f.content.empty()) {
            e["content"] = f.content;
            e["size"] = static_cast<double>(f.size);
        }
        if (!f.edits.empty()) {
            e["edits"] = EditsToJson(f.edits);
        }
        if (!f.toc.empty()) {
            json::Value toc = json::Value::Array();
            for (TocEdit const& t : f.toc) {
                json::Value te = json::Value::Object();
                te["name"] = t.name;
                if (t.before) {
                    te["before"] = static_cast<double>(*t.before);
                }
                if (t.beforeDigest) te["beforeSha1"] = Hex(t.beforeDigest->data(), t.beforeDigest->size());
                if (t.afterDigest) te["afterSha1"] = Hex(t.afterDigest->data(), t.afterDigest->size());
                te["after"] = static_cast<double>(t.after);
                toc.Push(std::move(te));
            }
            e["toc"] = std::move(toc);
        }
        fileArray.Push(std::move(e));
    }
    v["files"] = std::move(fileArray);
    json::Value dirArray = json::Value::Array();
    for (std::string const& d : dirs) {
        dirArray.Push(d);
    }
    v["dirs"] = std::move(dirArray);
    json::Value packArray = json::Value::Array();
    for (PackRecord const& p : packs) {
        json::Value e = json::Value::Object();
        e["id"] = p.id;
        e["name"] = p.name;
        e["method"] = p.method;
        e["installedAt"] = p.installedAt;
        packArray.Push(std::move(e));
    }
    v["packs"] = std::move(packArray);
    if (!addOns.empty()) {
        json::Value addOnArray = json::Value::Array();
        for (AddOnRecord const& a : addOns) {
            json::Value e = json::Value::Object();
            e["id"] = a.id;
            e["tag"] = a.tag;
            e["name"] = a.name;
            e["sha256"] = a.sha256;
            addOnArray.Push(std::move(e));
        }
        v["addOns"] = std::move(addOnArray);
    }
    return v;
}

void Manifest::RecordAddOn(AddOnRecord a) {
    ForgetAddOn(a.id);
    addOns.push_back(std::move(a));
}

void Manifest::ForgetAddOn(std::string_view id) {
    std::erase_if(addOns, [&](AddOnRecord const& a) { return a.id == id; });
}

std::optional<Manifest> Manifest::FromJson(json::Value const& v) {
    if (!v.IsObject() || v.Number("schema", 0) < 1) {
        return std::nullopt;
    }
    Manifest m;
    m.schema = static_cast<int>(v.Number("schema", 1));
    m.game = v.String("game", "LE1");
    m.modVersion = v.String("modVersion");
    m.setupVersion = v.String("setupVersion");
    m.installedAt = v.String("installedAt");
    m.loader = v.String("loader");
    m.gameSettings = v.Bool("gameSettings");
    m.dlss = v.Bool("dlss");
    m.dlssChangePending = v.Bool("dlssChangePending");
    m.neuralRendering = v.Bool("neuralRendering");
    m.eyeSizeAtFirstStart = v.Bool("eyeSizeAtFirstStart");
    for (json::Value const& e : v.Get("addOns").Items()) {
        AddOnRecord a{e.String("id"), e.String("tag"), e.String("name"), e.String("sha256")};
        if (!a.id.empty()) m.RecordAddOn(std::move(a));
    }
    if (json::Value const& p = v.Get("pendingSettings"); p.IsObject()) {
        PendingSettings s;
        s.width = static_cast<int>(p.Number("width", 0));
        s.height = static_cast<int>(p.Number("height", 0));
        s.vsyncOff = p.Bool("vsyncOff", true);
        s.motionBlurOff = p.Bool("motionBlurOff", true);
        s.filmGrainOff = p.Bool("filmGrainOff", true);
        s.hdrOff = p.Bool("hdrOff", true);
        s.eyeSizeAtFirstStart = p.Bool("eyeSizeAtFirstStart");
        m.pendingSettings = s;
    }
    for (json::Value const& e : v.Get("files").Items()) {
        FileEntry f;
        f.path = e.String("path");
        f.action = e.String("action");
        f.backup = e.String("backup");
        f.from = e.String("from");
        f.sha256 = e.String("sha256");
        f.userData = e.Bool("userData");
        f.content = e.String("content");
        f.size = static_cast<std::uint64_t>(e.Number("size", 0));
        for (json::Value const& ed : e.Get("edits").Items()) {
            ini::Edit edit;
            edit.section = ed.String("section");
            edit.key = ed.String("key");
            if (ed.Get("before").IsString()) {
                edit.before = ed.Get("before").AsString();
            }
            edit.after = ed.String("after");
            edit.occurrence = static_cast<int>(ed.Number("occurrence", 0));
            f.edits.push_back(std::move(edit));
        }
        for (json::Value const& te : e.Get("toc").Items()) {
            TocEdit t;
            t.name = te.String("name");
            if (te.Get("before").GetKind() == json::Value::Kind::Number) {
                t.before = static_cast<std::uint32_t>(te.Number("before", 0));
            }
            t.beforeDigest = ParseDigest(te.String("beforeSha1"));
            t.afterDigest = ParseDigest(te.String("afterSha1"));
            if ((te.Get("beforeSha1").IsString() && !t.beforeDigest) || (te.Get("afterSha1").IsString() && !t.afterDigest)) return {};
            t.after = static_cast<std::uint32_t>(te.Number("after", 0));
            if (!t.name.empty()) {
                f.toc.push_back(std::move(t));
            }
        }
        if (f.path.empty() || f.action.empty() || !IsSafeRelativePath(f.path)) {
            return std::nullopt;
        }
        if (!f.backup.empty() && !IsSafeRelativePath(f.backup)) {
            return std::nullopt;
        }
        if (!f.from.empty() && !IsSafeRelativePath(f.from)) {
            return std::nullopt;
        }
        m.files.push_back(std::move(f));
    }
    for (json::Value const& d : v.Get("dirs").Items()) {
        std::string dir = d.AsString();
        if (!IsSafeRelativePath(dir)) {
            return std::nullopt;
        }
        m.dirs.push_back(std::move(dir));
    }
    for (json::Value const& p : v.Get("packs").Items()) {
        m.packs.push_back({p.String("id"), p.String("name"), p.String("method"), p.String("installedAt")});
    }
    return m;
}

// ---- Layout --------------------------------------------------------------------------------------------------------

std::string Layout::Relative(fs::path const& full) const {
    return ToUtf8(full.lexically_normal().lexically_relative(root.lexically_normal()).generic_wstring());
}

fs::path Layout::Full(std::string_view relative) const {
    if (!IsSafeRelativePath(relative)) {
        return {};
    }
    fs::path const base = root.lexically_normal();
    fs::path const resolved = (base / fs::path(FromUtf8(relative))).lexically_normal();
    fs::path const rel = resolved.lexically_relative(base);
    if (rel.empty() || rel == L"." || rel.is_absolute() || resolved == base) {
        return {};
    }
    for (fs::path const& part : rel) {
        if (part == L"." || part == L"..") {
            return {};
        }
    }
    return resolved;
}

// ---- Transaction ---------------------------------------------------------------------------------------------------

Transaction::Transaction(Layout layout) : layout_(std::move(layout)) {
    manifest_.game = layout_.sharedContent ? "shared" : layout_.Game().key;
}

void Transaction::Fail(std::string message) {
    errors_.push_back(message);
    log_.push_back("error: " + message);
}

void Transaction::Note(std::string message) {
    log_.push_back(std::move(message));
}

void Transaction::DemoteErrors(std::size_t from) {
    for (std::size_t n = from; n < errors_.size(); ++n) {
        std::string const line = "error: " + errors_[n];
        for (std::string& l : log_) {
            if (l == line) {
                l = "warning: " + errors_[n];
                break;
            }
        }
    }
    if (from < errors_.size()) {
        errors_.resize(from);
    }
}

bool RemoveFileRetrying(fs::path const& file) {
    std::error_code ec;
    return RemoveFile(file, ec);
}

bool MoveFileRetrying(fs::path const& from, fs::path const& to) {
    return Retrying([&] { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != FALSE; }, &to);
}

bool Transaction::Load() {
    std::error_code ec;
    fs::path const file = layout_.ManifestFile();
    if (!fs::exists(file, ec)) {
        exists_ = false;
        return true;
    }
    auto const text = ReadFile(file);
    std::string error;
    auto const value = text ? json::Parse(*text, &error) : std::nullopt;
    auto const manifest = value ? Manifest::FromJson(*value) : std::nullopt;
    if (!manifest) {
        Fail("the install record " + ToUtf8(file.wstring()) + " can't be read (" + error + ")");
        return false;
    }
    manifest_ = *manifest;
    exists_ = true;
    return true;
}

bool Transaction::Save() {
    if (!EnsureParent(layout_.ManifestFile())) {
        return false;
    }
    if (!WriteFileAtomic(layout_.ManifestFile(), json::Write(manifest_.ToJson()))) {
        DWORD const error = GetLastError();
        Fail("couldn't write " + ToUtf8(layout_.ManifestFile().wstring()) + " (error " + std::to_string(error) + ")");
        return false;
    }
    exists_ = true;
    return true;
}

bool Transaction::EnsureParent(fs::path const& file) {
    std::vector<fs::path> missing;
    for (fs::path dir = file.parent_path(); !dir.empty(); dir = dir.parent_path()) {
        std::error_code ec;
        if (fs::exists(dir, ec)) {
            break;
        }
        missing.push_back(dir);
        if (dir == dir.parent_path()) {
            break;
        }
    }
    for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
        std::error_code ec;
        if (!fs::create_directory(*it, ec) && ec) {
            Fail("couldn't create " + ToUtf8(it->wstring()) + ": " + ec.message());
            return false;
        }
        std::string const rel = layout_.Relative(*it);
        // The backup folder goes with the manifest; it isn't the player's.
        if (!layout_.sharedContent || (!rel.starts_with("..") && rel != ".")) {
            manifest_.dirs.push_back(rel);
        }
    }
    return true;
}

bool Transaction::Backup(std::string_view relative, std::string& backupRelative) {
    std::string candidate(relative);
    std::error_code ec;
    for (int n = 1; fs::exists(layout_.BackupDir() / fs::path(FromUtf8(candidate)), ec); ++n) {
        candidate = std::string(relative) + "." + std::to_string(n);
    }
    fs::path const target = layout_.BackupDir() / fs::path(FromUtf8(candidate));
    fs::create_directories(target.parent_path(), ec);
    if (!Retrying([&] { return CopyFileW(layout_.Full(relative).c_str(), target.c_str(), TRUE) != FALSE; })) {
        Fail("couldn't back up " + std::string(relative) + " (error " + std::to_string(GetLastError()) + ")");
        return false;
    }
    backupRelative = candidate;
    return true;
}

bool Transaction::WriteIn(std::string_view relative, std::string_view bytes, bool userData, std::string_view content) {
    fs::path const target = layout_.Full(relative);
    std::error_code ec;
    FileEntry* entry = manifest_.Find(relative);
    FileEntry fresh;
    if (entry == nullptr) {
        fresh.path = std::string(relative);
        fresh.userData = userData;
        if (fs::exists(target, ec)) {
            fresh.action = "replaced";
            if (!Backup(relative, fresh.backup)) {
                return false;
            }
        } else {
            fresh.action = "added";
            if (!EnsureParent(target)) {
                return false;
            }
        }
    }
    if (!WriteFileAtomic(target, bytes)) {
        DWORD const error = GetLastError();
        Fail("couldn't write " + std::string(relative) + " (error " + std::to_string(error) + ")" + WriteFailureHint(target));
        if (entry == nullptr) {
            // Nothing changed, but a backup may have been taken: keep it on record so it's cleaned up.
            if (!fresh.backup.empty()) {
                fs::remove(layout_.BackupDir() / fs::path(FromUtf8(fresh.backup)), ec);
            }
        }
        return false;
    }
    if (entry == nullptr) {
        manifest_.files.push_back(fresh);
        entry = &manifest_.files.back();
        Note(fresh.action + " " + std::string(relative));
    } else {
        Note("updated " + std::string(relative));
        entry->edits.clear();  // the whole file is ours now: key edits recorded on an earlier one no longer apply
    }
    entry->sha256 = Sha256(bytes);
    if (!content.empty()) {
        entry->content = content;
        entry->size = bytes.size();
    }
    return Save();
}

bool Transaction::CopyIn(fs::path const& source, std::string_view relative, bool userData, std::string_view content) {
    auto const bytes = ReadFile(source);
    if (!bytes) {
        Fail("missing from the download: " + ToUtf8(source.wstring()));
        return false;
    }
    return WriteIn(relative, *bytes, userData, content);
}

bool Transaction::PlaceIn(fs::path const& source, std::string_view relative, std::string const& sha256, std::string_view content) {
    fs::path const target = layout_.Full(relative);
    std::error_code ec;
    std::uintmax_t const size = fs::file_size(source, ec);
    if (ec) {
        Fail("missing from the download: " + ToUtf8(source.wstring()));
        return false;
    }
    FileEntry* entry = manifest_.Find(relative);
    FileEntry fresh;
    if (entry == nullptr) {
        fresh.path = std::string(relative);
        if (fs::exists(target, ec)) {
            fresh.action = "replaced";
            if (!Backup(relative, fresh.backup)) {
                return false;
            }
        } else {
            fresh.action = "added";
            if (!EnsureParent(target)) {
                return false;
            }
        }
    }
    if (!Retrying([&] {
            return MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH) != FALSE;
        }, &target)) {
        DWORD const error = GetLastError();
        Fail("couldn't put " + std::string(relative) + " in place (error " + std::to_string(error) + ")" + WriteFailureHint(target));
        if (entry == nullptr && !fresh.backup.empty()) {
            fs::remove(layout_.BackupDir() / fs::path(FromUtf8(fresh.backup)), ec);
        }
        return false;
    }
    if (entry == nullptr) {
        manifest_.files.push_back(fresh);
        entry = &manifest_.files.back();
        Note(fresh.action + " " + std::string(relative));
    } else {
        Note("updated " + std::string(relative));
        entry->edits.clear();
    }
    entry->sha256 = sha256;
    entry->content = std::string(content);
    entry->size = size;
    return Save();
}

namespace {
bool ContentMatches(std::string_view entry, std::string_view content) {
    return !entry.empty() && !content.empty() &&
        (entry == content || (entry.size() > content.size() && entry.substr(0, content.size()) == content && entry[content.size()] == '/'));
}

bool Under(std::string_view path, std::string_view dir) {
    return path.size() > dir.size() && _strnicmp(path.data(), dir.data(), dir.size()) == 0 && path[dir.size()] == '/';
}
} // namespace

bool Transaction::RemoveContent(std::string_view content) {
    std::error_code ec;
    bool ok = true;
    for (std::size_t n = manifest_.files.size(); n-- > 0;) {
        FileEntry const f = manifest_.files[n];
        if (!ContentMatches(f.content, content)) {
            continue;
        }
        fs::path const target = layout_.Full(f.path);
        if (f.action == "replaced") {
            fs::path const backup = layout_.BackupDir() / fs::path(FromUtf8(f.backup));
            if (!Retrying([&] { return CopyFileW(backup.c_str(), target.c_str(), FALSE) != FALSE; }, &target)) {
                Fail("couldn't restore " + f.path + " (error " + std::to_string(GetLastError()) + ")");
                ok = false;
                continue;
            }
            fs::remove(backup, ec);
            Note("restored " + f.path);
        } else {
            if (fs::exists(target, ec) && !RemoveFile(target, ec)) {
                Fail("couldn't remove " + f.path + ": " + ec.message());
                ok = false;
                continue;
            }
            Note("removed " + f.path);
        }
        manifest_.files.erase(manifest_.files.begin() + static_cast<std::ptrdiff_t>(n));
    }
    // The folders we created that held only those files (ASI\voice\models\tiny-streaming-en, ...): gone once empty, and off
    // the record. One with a recorded file still under it (ASI\voice, with MEVR-Voice.dll) stays.
    for (std::size_t n = manifest_.dirs.size(); n-- > 0;) {
        std::string const dir = manifest_.dirs[n];
        bool const used = std::any_of(manifest_.files.begin(), manifest_.files.end(), [&](FileEntry const& f) { return Under(f.path, dir); });
        fs::path const full = layout_.Full(dir);
        if (!used && fs::is_directory(full, ec) && fs::is_empty(full, ec) && fs::remove(full, ec)) {
            manifest_.dirs.erase(manifest_.dirs.begin() + static_cast<std::ptrdiff_t>(n));
        }
    }
    return Save() && ok;
}

std::vector<std::string> Transaction::VerifyContent(std::string_view content, bool deep) const {
    std::vector<std::string> bad;
    for (FileEntry const& f : manifest_.files) {
        if (!ContentMatches(f.content, content)) {
            continue;
        }
        std::error_code ec;
        fs::path const target = layout_.Full(f.path);
        std::uintmax_t const size = fs::file_size(target, ec);
        if (ec || (f.size != 0 && size != f.size) || (deep && !f.sha256.empty() && Sha256File(target) != f.sha256)) {
            bad.push_back(f.path);
        }
    }
    return bad;
}

bool Transaction::WriteIfMissing(std::string_view relative, std::string_view bytes, bool userData) {
    std::error_code ec;
    if (fs::exists(layout_.Full(relative), ec)) {
        Note("kept the existing " + std::string(relative));
        return true;
    }
    return WriteIn(relative, bytes, userData);
}

bool Transaction::Rename(std::string_view from, std::string_view to) {
    fs::path const source = layout_.Full(from);
    fs::path const target = layout_.Full(to);
    if (source.empty() || target.empty()) {
        Fail("refused unsafe rename path: " + std::string(from) + " -> " + std::string(to));
        return false;
    }
    std::error_code ec;
    if (!fs::exists(source, ec)) {
        Fail("nothing to rename: " + std::string(from));
        return false;
    }
    FileEntry entry;
    entry.path = std::string(to);
    entry.action = "renamed";
    entry.from = std::string(from);
    bool removedTarget = false;
    if (fs::exists(target, ec)) {
        if (!Backup(to, entry.backup)) {
            return false;
        }
        if (!RemoveFile(target, ec)) {
            Fail("couldn't remove existing " + std::string(to) + ": " + ec.message());
            return false;
        }
        removedTarget = true;
    }
    if (!Retrying([&] { return MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE; })) {
        DWORD const moveErr = GetLastError();
        if (removedTarget && !entry.backup.empty()) {
            fs::path const backup = layout_.BackupDir() / fs::path(FromUtf8(entry.backup));
            (void)Retrying([&] { return CopyFileW(backup.c_str(), target.c_str(), FALSE) != FALSE; }, &target);
        }
        Fail("couldn't rename " + std::string(from) + " (error " + std::to_string(moveErr) + ")");
        return false;
    }
    manifest_.files.push_back(entry);
    Note("renamed " + std::string(from) + " to " + std::string(to));
    return Save();
}

bool Transaction::EditIni(std::string_view relative, std::function<std::string(std::string_view, std::vector<ini::Edit>*)> const& edit) {
    fs::path const target = layout_.Full(relative);
    auto const text = ReadFile(target);
    if (!text) {
        Fail("not found: " + std::string(relative));
        return false;
    }
    FileEntry* entry = manifest_.Find(relative);
    bool const ours = entry != nullptr && (entry->action == "added" || entry->action == "replaced");
    // A file of the player's that was there before us and is kept on record as their data (Halcyon's MELEVR.ini, from an
    // earlier install or copied from upstream's MELE-VR; RecordRuntimeFile: no hash, as we never wrote it): every value we
    // change in it is recorded too, so an uninstall that keeps it puts back each one still as we set it. It keeps no hash.
    bool const preexisting = ours && entry->userData && entry->sha256.empty();
    bool const record = !ours || preexisting;
    std::vector<ini::Edit> edits;
    std::string const changed = edit(*text, record ? &edits : nullptr);
    bool const textChanged = changed != *text;
    if (!textChanged && edits.empty()) {
        return true;
    }
    // Edits without a change are values recorded as they are (ini::Record: keys the mod may write later): on record,
    // nothing written.
    if (textChanged && !WriteFileAtomic(target, changed)) {
        Fail("couldn't write " + std::string(relative) + WriteFailureHint(target));
        return false;
    }
    if (preexisting) {
        for (ini::Edit const& e : edits) {
            ini::Merge(entry->edits, e);
        }
    } else if (ours) {
        entry->sha256 = Sha256(changed);
    } else {
        if (entry == nullptr) {
            FileEntry fresh;
            fresh.path = std::string(relative);
            fresh.action = "edited";
            manifest_.files.push_back(fresh);
            entry = &manifest_.files.back();
        }
        for (ini::Edit const& e : edits) {
            ini::Merge(entry->edits, e);
        }
    }
    if (textChanged) {
        auto const values = std::count_if(edits.begin(), edits.end(), [](ini::Edit const& e) { return e.before != std::optional<std::string>(e.after); });
        Note("edited " + std::string(relative) + " (" + std::to_string(values) + " values)");
    }
    return Save();
}

bool Transaction::SetTocEntry(std::string_view relative, std::string_view name, std::uint32_t size, std::optional<toc::Digest> digest) {
    fs::path const target = layout_.Full(relative);
    auto const bytes = ReadFile(target);
    auto file = bytes ? toc::Parse(*bytes) : std::nullopt;
    if (!file) {
        Fail(std::string(relative) + " is missing or not a TOC: verify the game's files in Steam or the EA app");
        return false;
    }
    if (!toc::Consistent(*file)) {
        Fail(std::string(relative) + " isn't laid out as this setup expects: left as it is (the cockpit won't load)");
        return false;
    }
    auto const* prior = toc::FindEntry(*file, name);
    auto const beforeDigest = prior && digest ? std::optional(prior->sha1) : std::nullopt;
    auto const before = toc::Set(*file, name, size, digest);
    if (before && *before == size && (!digest || beforeDigest == digest)) {
        Note(std::string(name) + " is already in " + std::string(relative));
    } else if (!WriteFileAtomic(target, toc::Serialize(*file))) {
        Fail("couldn't write " + std::string(relative) + WriteFailureHint(target));
        return false;
    } else {
        Note((before ? "updated " : "added ") + std::string(name) + " in " + std::string(relative));
    }
    FileEntry* entry = manifest_.Find(relative);
    if (entry == nullptr) {
        FileEntry fresh;
        fresh.path = std::string(relative);
        fresh.action = "toc";
        manifest_.files.push_back(fresh);
        entry = &manifest_.files.back();
    }
    auto const it = std::find_if(entry->toc.begin(), entry->toc.end(), [&](TocEdit const& t) { return t.name == name; });
    if (it == entry->toc.end()) {
        entry->toc.push_back(TocEdit{std::string(name), before, size, beforeDigest, digest});  // the first `before` is the game's own
    } else {
        if (digest && !it->afterDigest) it->beforeDigest = beforeDigest;
        it->afterDigest = digest;
        it->after = size;
    }
    return Save();
}

bool Transaction::RemoveTocEntry(std::string_view relative, std::string_view name) {
    FileEntry* entry = manifest_.Find(relative);
    if (entry == nullptr || entry->action != "toc") {
        return true;
    }
    auto const it = std::find_if(entry->toc.begin(), entry->toc.end(), [&](TocEdit const& t) { return _stricmp(t.name.c_str(), std::string(name).c_str()) == 0; });
    if (it == entry->toc.end()) {
        return true;
    }
    fs::path const target = layout_.Full(relative);
    auto const bytes = ReadFile(target);
    auto file = bytes ? toc::Parse(*bytes) : std::nullopt;
    if (file) {
        auto const* current = toc::FindEntry(*file, it->name);
        bool const digestChanged = current && it->beforeDigest && current->sha1 != *it->beforeDigest;
        bool const changed = it->before ? (toc::Set(*file, it->name, *it->before, it->beforeDigest) != it->before || digestChanged)
                                        : toc::Remove(*file, it->name);
        if (changed && !WriteFileAtomic(target, toc::Serialize(*file))) {
            Fail("couldn't take " + it->name + " out of " + std::string(relative) + WriteFailureHint(target));
            return false;
        }
        Note("took " + it->name + " out of " + std::string(relative));
    }
    entry->toc.erase(it);
    if (entry->toc.empty()) {
        Forget(relative);
    }
    return Save();
}

bool Transaction::AdoptTocEntry(std::string_view relative, std::string_view name) {
    FileEntry* entry = manifest_.Find(relative);
    if (entry != nullptr && std::any_of(entry->toc.begin(), entry->toc.end(), [&](TocEdit const& t) { return t.name == name; })) {
        return true;
    }
    auto const bytes = ReadFile(layout_.Full(relative));
    auto const file = bytes ? toc::Parse(*bytes) : std::nullopt;
    std::optional<std::uint32_t> const size = file ? toc::Find(*file, name) : std::nullopt;
    if (!size) {
        return true;  // not there: nothing to adopt
    }
    if (entry == nullptr) {
        FileEntry fresh;
        fresh.path = std::string(relative);
        fresh.action = "toc";
        manifest_.files.push_back(fresh);
        entry = &manifest_.files.back();
    }
    entry->toc.push_back(TocEdit{std::string(name), std::nullopt, *size});
    Note("recorded " + std::string(name) + " in " + std::string(relative) + " as ours (no install record was left)");
    return Save();
}

bool Transaction::RevertIni(std::string_view relative) {
    FileEntry* entry = manifest_.Find(relative);
    if (entry == nullptr || entry->action != "edited") {
        return true;
    }
    fs::path const target = layout_.Full(relative);
    if (auto const text = ReadFile(target)) {
        std::string const reverted = ini::Revert(*text, entry->edits, modWrites_);
        if (reverted != *text && !WriteFileAtomic(target, reverted)) {
            Fail("couldn't write " + std::string(relative));
            return false;
        }
    }
    Note("restored " + std::string(relative));
    for (auto it = manifest_.files.begin(); it != manifest_.files.end(); ++it) {
        if (&*it == entry) {
            manifest_.files.erase(it);
            break;
        }
    }
    return Save();
}

bool Transaction::ReassertIni(std::string_view relative, std::string_view before) {
    FileEntry* entry = manifest_.Find(relative);
    if (entry == nullptr || entry->action != "edited") {
        return true;
    }
    fs::path const target = layout_.Full(relative);
    auto const text = ReadFile(target);
    if (!text) {
        return true;
    }
    std::string out = *text;
    int changed = 0;
    std::vector<ini::Edit> const recorded = entry->edits;
    for (ini::Edit const& e : recorded) {
        std::optional<std::string> const ours(e.after);
        if (ini::Get(before, e.section, e.key) == ours && ini::Get(out, e.section, e.key) != ours) {
            out = ini::Set(out, e.section, e.key, e.after, &entry->edits);
            ++changed;
        }
    }
    if (changed == 0) {
        Note(std::string(relative) + ": none of our values changed");
        return true;
    }
    if (!WriteFileAtomic(target, out)) {
        Fail("couldn't write " + std::string(relative));
        return false;
    }
    Note(std::format("{}: {} of our values set again (written over meanwhile)", relative, changed));
    return Save();
}

bool Transaction::RecordRuntimeFile(std::string_view relative) {
    if (manifest_.Find(relative) != nullptr) {
        return true;
    }
    FileEntry entry;
    entry.path = std::string(relative);
    entry.action = "added";
    entry.userData = true;
    manifest_.files.push_back(entry);
    Note("recorded " + std::string(relative) + " (the mod's own settings or log)");
    return Save();
}

void Transaction::RecordDir(std::string_view relative) {
    for (std::string const& d : manifest_.dirs) {
        if (_stricmp(d.c_str(), std::string(relative).c_str()) == 0) {
            return;
        }
    }
    manifest_.dirs.push_back(std::string(relative));
}

bool Transaction::AdoptRenamed(std::string_view from, std::string_view to) {
    std::error_code ec;
    if (!fs::exists(layout_.Full(to), ec)) {
        Fail("nothing to adopt: " + std::string(to));
        return false;
    }
    FileEntry entry;
    entry.path = std::string(to);
    entry.action = "renamed";
    entry.from = std::string(from);
    manifest_.files.push_back(entry);
    Note("recorded " + std::string(to) + " as renamed from " + std::string(from) + " (no install record was left)");
    return Save();
}

bool Transaction::AdoptAdded(std::string_view relative) {
    if (manifest_.Find(relative) != nullptr) {
        return true;
    }
    FileEntry entry;
    entry.path = std::string(relative);
    entry.action = "added";
    entry.sha256 = Sha256File(layout_.Full(relative));
    manifest_.files.push_back(entry);
    Note("recorded " + std::string(relative) + " as ours");
    return Save();
}

void Transaction::Forget(std::string_view relative) {
    std::erase_if(manifest_.files, [&](FileEntry const& f) { return _stricmp(f.path.c_str(), std::string(relative).c_str()) == 0; });
}

bool Transaction::Uninstall(bool keepUserData) {
    std::error_code ec;
    bool ok = true;
    // What has been undone: dropped from the record if something else fails, so another try never undoes it twice
    // (removing bink2w64.dll a second time would delete RAD's DLL, renamed back by the first try).
    std::vector<bool> undone(manifest_.files.size(), false);
    // Files of ours this run couldn't remove: a rename back onto one of their names hasn't happened, whatever is there
    // (the walk is in reverse, so an added file comes before the rename it replaced).
    std::vector<std::string> stillOurs;
    for (std::size_t n = manifest_.files.size(); n-- > 0;) {
        FileEntry const& f = manifest_.files[n];
        fs::path const target = layout_.Full(f.path);
        if (target.empty()) {
            Fail("refused unsafe manifest path: " + f.path);
            ok = false;
            continue;
        }
        if (f.action == "added") {
            if (f.userData && keepUserData) {
                // Kept, with what we changed in it put back (each value still as we set it; the player's since stay).
                if (!f.edits.empty()) {
                    if (auto const text = ReadFile(target)) {
                        std::string const reverted = ini::Revert(*text, f.edits, modWrites_);
                        if (reverted != *text && !WriteFileAtomic(target, reverted)) {
                            Fail("couldn't restore the values in " + f.path);
                            ok = false;
                            continue;
                        }
                    }
                    Note("kept " + f.path + " (the values the setup changed in it put back)");
                } else {
                    Note("kept " + f.path);
                }
                continue;  // still on record if something else fails (a retry may be a full uninstall); Revert is idempotent
            }
            if (fs::exists(target, ec) && !RemoveFile(target, ec)) {
                Fail("couldn't remove " + f.path + ": " + ec.message());
                ok = false;
                stillOurs.push_back(f.path);
                continue;
            }
            Note("removed " + f.path);
        } else if (f.action == "replaced") {
            if (f.userData && keepUserData) {
                Note("kept " + f.path);
                continue;
            }
            if (f.backup.empty() || !IsSafeRelativePath(f.backup)) {
                Fail("refused unsafe backup path for " + f.path);
                ok = false;
                continue;
            }
            fs::path const backup = layout_.BackupDir() / fs::path(FromUtf8(f.backup));
            if (!Retrying([&] { return CopyFileW(backup.c_str(), target.c_str(), FALSE) != FALSE; }, &target)) {
                Fail("couldn't restore " + f.path + " (error " + std::to_string(GetLastError()) + ")");
                ok = false;
                continue;
            }
            Note("restored " + f.path);
        } else if (f.action == "renamed") {
            fs::path const original = layout_.Full(f.from);
            if (original.empty()) {
                Fail("refused unsafe rename source path: " + f.from);
                ok = false;
                continue;
            }
            bool const ourFileThere = std::any_of(stillOurs.begin(), stillOurs.end(),
                [&](std::string const& p) { return _stricmp(p.c_str(), f.from.c_str()) == 0; });
            if (ourFileThere) {
                // Our loader is still in RAD's place: "already back" would drop this record, and the retry would then
                // remove the loader and never rename RAD's DLL back (Codex review 2026-11-06, install#3).
                Fail("left " + f.path + " for another try: our " + f.from + " is still in its place");
                ok = false;
                continue;
            }
            if (fs::exists(original, ec)) {
                Note(f.from + " is already back; left " + f.path);
            } else if (f.path != layout_.Paths().binkOriginal && !fs::exists(target, ec)) {
                Note(f.path + " is gone: nothing to rename back to " + f.from);
            } else if (!Retrying([&] { return MoveFileExW(target.c_str(), original.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE; })) {
                Fail("couldn't rename " + f.path + " back to " + f.from + " (error " + std::to_string(GetLastError()) + ")");
                ok = false;
                continue;
            } else {
                Note("renamed " + f.path + " back to " + f.from);
            }
            if (!f.backup.empty()) {
                if (!IsSafeRelativePath(f.backup)) {
                    Fail("refused unsafe backup path for " + f.path);
                    ok = false;
                    continue;
                }
                fs::path const backup = layout_.BackupDir() / fs::path(FromUtf8(f.backup));
                if (!Retrying([&] { return CopyFileW(backup.c_str(), target.c_str(), FALSE) != FALSE; }, &target)) {
                    Fail("couldn't restore " + f.path);
                    ok = false;
                    continue;
                }
            }
        } else if (f.action == "toc") {
            auto const bytes = ReadFile(target);
            auto file = bytes ? toc::Parse(*bytes) : std::nullopt;
            if (!file) {
                Note(f.path + " is missing or unreadable: no entries to take out");
            } else {
                for (TocEdit const& t : f.toc) {
                    if (t.before) {
                        toc::Set(*file, t.name, *t.before, t.beforeDigest);
                    } else {
                        toc::Remove(*file, t.name);
                    }
                }
                if (!WriteFileAtomic(target, toc::Serialize(*file))) {
                    Fail("couldn't take our entries out of " + f.path);
                    ok = false;
                    continue;
                }
                Note("took our entries out of " + f.path);
            }
        } else if (f.action == "edited") {
            if (auto const text = ReadFile(target)) {
                std::string const reverted = ini::Revert(*text, f.edits, modWrites_);
                if (reverted != *text && !WriteFileAtomic(target, reverted)) {
                    Fail("couldn't restore the values in " + f.path);
                    ok = false;
                    continue;
                }
                Note("restored the values in " + f.path);
            }
        }
        undone[n] = true;
    }
    if (!ok) {
        // What's left stays on record for another try.
        std::vector<FileEntry> left;
        for (std::size_t n = 0; n < manifest_.files.size(); ++n) {
            if (!undone[n]) {
                left.push_back(manifest_.files[n]);
            }
        }
        manifest_.files = std::move(left);
        Save();
        return false;
    }
    (void)Retrying([&] {
        ec.clear();
        fs::remove_all(layout_.BackupDir(), ec);
        if (ec) {
            SetLastError(static_cast<DWORD>(ec.value()));
            return !fs::exists(layout_.BackupDir(), ec);
        }
        return true;
    });
    RemoveFile(layout_.ManifestFile(), ec);
    for (auto it = manifest_.dirs.rbegin(); it != manifest_.dirs.rend(); ++it) {
        fs::path const dir = layout_.Full(*it);
        if (!dir.empty() && fs::is_directory(dir, ec) && fs::is_empty(dir, ec)) {
            (void)Retrying([&] {
                ec.clear();
                fs::remove(dir, ec);
                if (ec) {
                    SetLastError(static_cast<DWORD>(ec.value()));
                    return !fs::exists(dir, ec);
                }
                return true;
            });
        }
    }
    manifest_ = Manifest{};
    exists_ = false;
    Note("uninstalled");
    return true;
}

std::vector<std::string> Transaction::Verify() const {
    std::vector<std::string> bad;
    std::error_code ec;
    for (FileEntry const& f : manifest_.files) {
        fs::path const target = layout_.Full(f.path);
        if (f.action == "renamed") {
            // The game's own Bink DLL behind our loader; a file moved aside (Halcyon's upstream DLLs) isn't needed.
            if (f.path == layout_.Paths().binkOriginal && !fs::exists(target, ec)) {
                bad.push_back(f.path);
            }
        } else if (f.action == "toc") {
            auto const bytes = ReadFile(target);
            auto const file = bytes ? toc::Parse(*bytes) : std::nullopt;
            for (TocEdit const& t : f.toc) {
                auto const* current = file ? toc::FindEntry(*file, t.name) : nullptr;
                if (!current || current->size != t.after || (t.afterDigest && current->sha1 != *t.afterDigest)) {
                    bad.push_back(f.path);
                    break;
                }
            }
        } else if ((f.action == "added" || f.action == "replaced") && !f.userData && !f.sha256.empty() &&
                   (f.content.empty() || f.content == "dlss")) {
            if (Sha256File(target) != f.sha256) {
                bad.push_back(f.path);
            }
        }
    }
    return bad;
}

} // namespace mevr::install
