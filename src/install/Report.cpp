// SPDX-License-Identifier: MIT
#include "install/Report.hpp"

#include "core/Json.hpp"
#include "install/Detect.hpp"
#include "install/Ini.hpp"
#include "install/Installer.hpp"
#include "install/Manifest.hpp"
#include "install/ReportMarks.hpp"
#include "install/Updates.hpp"
#include "install/Zip.hpp"
#include "mevr/BuildInfo.hpp"

#include <Windows.h>
#include <ShlObj.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <format>
#include <fstream>
#include <map>
#include <system_error>
#include <unordered_map>

namespace mevr::install::report {
namespace {

namespace fs = std::filesystem;

// ---- Text helpers ---------------------------------------------------------------------------------------------------
char Lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool WordChar(char c) {
    auto const u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_' || u >= 0x80;
}

// ASCII case-insensitive find.
std::size_t IFind(std::string_view text, std::string_view needle, std::size_t from = 0) {
    if (needle.empty() || needle.size() > text.size()) {
        return std::string_view::npos;
    }
    char const first = Lower(needle[0]);
    for (std::size_t i = from; i + needle.size() <= text.size(); ++i) {
        if (Lower(text[i]) != first) {
            continue;
        }
        std::size_t k = 1;
        while (k < needle.size() && Lower(text[i + k]) == Lower(needle[k])) {
            ++k;
        }
        if (k == needle.size()) {
            return i;
        }
    }
    return std::string_view::npos;
}

bool IEquals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && (a.empty() || IFind(a, b) == 0);
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

// Calls `f` with each line (without its line ending).
template <class F>
void Lines(std::string_view text, F&& f) {
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        f(line);
        start = end + 1;
    }
}

// At most `max` bytes, cut on a UTF-8 character boundary, with an ellipsis when cut.
std::string Cut(std::string_view s, std::size_t max) {
    if (s.size() <= max) {
        return std::string(s);
    }
    std::size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) {
        --n;
    }
    return std::string(s.substr(0, n)) + "...";
}

// Between `open` and `close` after `from` in `line`; "" if not there.
std::string Between(std::string_view line, std::string_view open, std::string_view close, std::size_t from = 0) {
    std::size_t const a = line.find(open, from);
    if (a == std::string_view::npos) {
        return {};
    }
    std::size_t const b = line.find(close, a + open.size());
    if (b == std::string_view::npos) {
        return {};
    }
    return std::string(line.substr(a + open.size(), b - a - open.size()));
}

// Replaces `needle` (ASCII case-insensitively) where it doesn't continue a word on either side.
std::string ReplaceWord(std::string_view text, std::string_view needle, std::string_view with, bool checkStart, int& count) {
    std::string out;
    std::size_t at = 0;
    for (;;) {
        std::size_t const hit = IFind(text, needle, at);
        if (hit == std::string_view::npos) {
            break;
        }
        std::size_t const end = hit + needle.size();
        bool const startOk = !checkStart || hit == 0 || !WordChar(text[hit - 1]);
        bool const endOk = end == text.size() || !WordChar(text[end]);
        if (startOk && endOk) {
            if (out.empty()) {
                out.reserve(text.size());
            }
            out.append(text.substr(at, hit - at));
            out.append(with);
            ++count;
        } else {
            out.append(text.substr(at, end - at));
        }
        at = end;
    }
    if (at == 0) {
        return std::string(text);
    }
    out.append(text.substr(at));
    return out;
}

bool LocalPartChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == '%' || c == '+' || c == '-';
}

bool DomainChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '-';
}

std::string RedactEmails(std::string_view text, int& count) {
    std::string out;
    std::size_t copied = 0;
    for (std::size_t i = text.find('@'); i != std::string_view::npos; i = text.find('@', i + 1)) {
        if (i < copied) {
            continue;
        }
        std::size_t l = i;
        while (l > copied && LocalPartChar(text[l - 1])) {
            --l;
        }
        while (l < i && (text[l] == '.' || text[l] == '-')) {
            ++l;
        }
        std::size_t r = i + 1;
        while (r < text.size() && DomainChar(text[r])) {
            ++r;
        }
        while (r > i + 1 && (text[r - 1] == '.' || text[r - 1] == '-')) {
            --r;
        }
        std::string_view const local = text.substr(l, i - l);
        std::string_view const domain = text.substr(i + 1, r - i - 1);
        std::size_t const dot = domain.rfind('.');
        bool valid = !local.empty() && dot != std::string_view::npos && dot > 0 && domain.size() - dot - 1 >= 2;
        if (valid) {
            for (char c : domain.substr(dot + 1)) {
                valid = valid && std::isalpha(static_cast<unsigned char>(c)) != 0;
            }
        }
        if (!valid) {
            continue;
        }
        out.append(text.substr(copied, l - copied));
        out.append("<email>");
        copied = r;
        ++count;
        i = r - 1;
    }
    if (copied == 0) {
        return std::string(text);
    }
    out.append(text.substr(copied));
    return out;
}

std::string EnvUtf8(wchar_t const* name) {
    wchar_t buffer[1024]{};
    DWORD const n = GetEnvironmentVariableW(name, buffer, 1024);
    return n == 0 || n >= 1024 ? std::string() : detect::Utf8(buffer);
}

// ---- Reading files ------------------------------------------------------------------------------------------------
struct Excerpt {
    bool found = false;
    bool locked = false;
    std::uint64_t size = 0;
    std::string text;
    std::string note;
};

// Opens shared with a writer (the game's logs are open while it runs).
HANDLE OpenShared(fs::path const& file) {
    return CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool ReadAt(HANDLE h, std::uint64_t offset, std::size_t count, std::string& out) {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(h, position, nullptr, FILE_BEGIN)) {
        return false;
    }
    out.resize(count);
    std::size_t done = 0;
    while (done < count) {
        DWORD got = 0;
        DWORD const ask = static_cast<DWORD>(std::min<std::size_t>(count - done, 1u << 24));
        if (!::ReadFile(h, out.data() + done, ask, &got, nullptr) || got == 0) {
            break;
        }
        done += got;
    }
    out.resize(done);
    return true;
}

std::string MbText(std::uint64_t bytes) {
    return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
}

// The first `head` and the last `tail` bytes of `text`, cut at line ends, with a line saying what was left out.
std::string CutMiddle(std::string_view text, std::size_t head, std::size_t tail, std::string* note) {
    if (text.size() <= head + tail) {
        return std::string(text);
    }
    std::size_t h = text.rfind('\n', head);
    h = h == std::string_view::npos ? head : h + 1;
    std::size_t t = text.find('\n', text.size() - tail);
    t = t == std::string_view::npos ? text.size() - tail : t + 1;
    if (t <= h) {
        return std::string(text);
    }
    std::string out(text.substr(0, h));
    out += std::format("[... MEVR report: {} of this log left out here ...]\n", MbText(t - h));
    out.append(text.substr(t));
    if (note != nullptr) {
        *note = std::format("the first {} and the last {} of {}", MbText(h), MbText(text.size() - t), MbText(text.size()));
    }
    return out;
}

// The whole file, or only its last `tailOnly` bytes when it's bigger (starting at a line).
Excerpt ReadText(fs::path const& file, std::uint64_t tailOnly = 0) {
    Excerpt e;
    HANDLE const h = OpenShared(file);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD const error = GetLastError();
        e.locked = error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
        e.found = e.locked;
        if (e.locked) {
            e.note = "locked by the running game: not included";
        }
        return e;
    }
    e.found = true;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    e.size = static_cast<std::uint64_t>(size.QuadPart);
    std::uint64_t from = 0;
    if (tailOnly != 0 && e.size > tailOnly) {
        from = e.size - tailOnly;
    }
    ReadAt(h, from, static_cast<std::size_t>(e.size - from), e.text);
    CloseHandle(h);
    if (from > 0) {
        std::size_t const nl = e.text.find('\n');
        if (nl != std::string::npos) {
            e.text.erase(0, nl + 1);
        }
    }
    return e;
}

std::string FileTimeText(fs::path const& file) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data)) {
        return {};
    }
    FILETIME local{};
    SYSTEMTIME st{};
    FileTimeToLocalFileTime(&data.ftLastWriteTime, &local);
    FileTimeToSystemTime(&local, &st);
    return std::format("{:04}-{:02}-{:02} {:02}:{:02}", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
}

// ---- The machine --------------------------------------------------------------------------------------------------
std::wstring RegString(HKEY root, wchar_t const* key, wchar_t const* value) {
    wchar_t buffer[512]{};
    DWORD size = sizeof buffer;
    if (RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS) {
        return {};
    }
    return buffer;
}

DWORD RegDword(HKEY root, wchar_t const* key, wchar_t const* value) {
    DWORD data = 0;
    DWORD size = sizeof data;
    if (RegGetValueW(root, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size) != ERROR_SUCCESS) {
        return 0;
    }
    return data;
}

std::string WindowsVersion() {
    wchar_t const* const key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::string product = detect::Utf8(RegString(HKEY_LOCAL_MACHINE, key, L"ProductName"));
    std::string const display = detect::Utf8(RegString(HKEY_LOCAL_MACHINE, key, L"DisplayVersion"));
    std::string const build = detect::Utf8(RegString(HKEY_LOCAL_MACHINE, key, L"CurrentBuildNumber"));
    DWORD const ubr = RegDword(HKEY_LOCAL_MACHINE, key, L"UBR");
    // Windows 11 still says "Windows 10" in ProductName.
    if (std::atoi(build.c_str()) >= 22000 && product.rfind("Windows 10", 0) == 0) {
        product.replace(0, 10, "Windows 11");
    }
    std::string out = product.empty() ? std::string("Windows") : product;
    if (!display.empty()) {
        out += " " + display;
    }
    if (!build.empty()) {
        out += " (build " + build + (ubr != 0 ? "." + std::to_string(ubr) : std::string()) + ")";
    }
    return out;
}

void Gpu(System& s) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
        s.gpu = "unknown (DXGI unavailable)";
        return;
    }
    std::string names;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(i, adapter.GetAddressOf()) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            continue;
        }
        std::string const name = std::format("{} ({:.0f} GB)", detect::Utf8(desc.Description),
            static_cast<double>(desc.DedicatedVideoMemory) / (1024.0 * 1024.0 * 1024.0));
        if (s.gpu.empty()) {
            // The first hardware adapter is the one the game uses unless Windows' graphics settings say otherwise.
            s.gpu = name;
            LARGE_INTEGER umd{};
            if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd))) {
                unsigned const a = HIWORD(umd.HighPart), b = LOWORD(umd.HighPart), c = HIWORD(umd.LowPart), d = LOWORD(umd.LowPart);
                s.gpuDriver = std::format("{}.{}.{}.{}", a, b, c, d);
                if (desc.VendorId == 0x10DE) {
                    unsigned const nv = (c % 10) * 10000 + d;
                    s.gpuDriver += std::format(" (NVIDIA {}.{:02})", nv / 100, nv % 100);
                }
            }
        } else if (name != s.gpu && names.find(name) == std::string::npos) {
            names += (names.empty() ? "" : ", ") + name;  // another GPU (the same one listed again isn't)
        }
    }
    if (!names.empty()) {
        s.gpu += "; also " + names;
    }
    if (s.gpu.empty()) {
        s.gpu = "unknown";
    }
}

std::optional<fs::path> KnownFolder(KNOWNFOLDERID const& id) {
    PWSTR path = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)) || path == nullptr) {
        return std::nullopt;
    }
    fs::path const out(path);
    CoTaskMemFree(path);
    return out;
}

std::string Listing(Layout const& layout) {
    std::string out;
    std::error_code ec;
    auto add = [&](fs::path const& dir, bool recursive, std::string const& title) {
        out += title + "\n";
        if (!fs::is_directory(dir, ec)) {
            out += "  (not there)\n";
            return;
        }
        std::vector<std::pair<std::string, std::string>> rows;  // name, "size  modified"
        auto take = [&](fs::directory_entry const& entry) {
            if (rows.size() >= 400) {
                return;
            }
            std::string name = detect::Utf8(fs::relative(entry.path(), dir, ec).wstring());
            if (entry.is_directory(ec)) {
                rows.emplace_back(name + "\\", std::string());
            } else {
                rows.emplace_back(name, std::format("{:>12}  {}", entry.file_size(ec), FileTimeText(entry.path())));
            }
        };
        if (recursive) {
            for (auto const& entry : fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
                take(entry);
            }
        } else {
            for (auto const& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
                take(entry);
            }
        }
        std::sort(rows.begin(), rows.end());
        for (auto const& [name, sizeAndTime] : rows) {
            out += name.back() == '\\' ? std::format("  {}\n", name) : std::format("  {:<56} {}\n", name, sizeAndTime);
        }
        if (rows.size() >= 400) {
            out += "  (more not listed)\n";
        }
    };
    std::string const folder = layout.Game().folder;
    out += "File names, sizes and modified times (local) only: no other mod's contents are in this report.\n\n";
    add(layout.Win64(), false, "Game\\" + folder + "\\Binaries\\Win64 (top level):");
    out += "\n";
    add(layout.Asi(), true, "Game\\" + folder + "\\Binaries\\Win64\\ASI (everything):");
    return out;
}

std::string Fenced(std::string_view text) {
    std::string s(text);
    // A fence inside would end ours.
    for (std::size_t at = s.find("```"); at != std::string::npos; at = s.find("```", at)) {
        s.replace(at, 3, "'''");
    }
    return s;
}

bool SameValue(std::string_view a, std::string_view b) {
    a = Trim(a);
    b = Trim(b);
    if (IEquals(a, b)) {
        return true;
    }
    if (!a.empty() && a.front() == '+') a.remove_prefix(1);
    if (!b.empty() && b.front() == '+') b.remove_prefix(1);
    double x = 0.0, y = 0.0;
    auto const [endA, ecA] = std::from_chars(a.data(), a.data() + a.size(), x);
    auto const [endB, ecB] = std::from_chars(b.data(), b.data() + b.size(), y);
    return ecA == std::errc() && ecB == std::errc() && endA == a.data() + a.size() && endB == b.data() + b.size() &&
        std::isfinite(x) && std::isfinite(y) && std::fabs(x - y) < 1e-6;
}

} // namespace

// ---- Redaction ----------------------------------------------------------------------------------------------------
Redactions& Redactions::operator+=(Redactions const& o) {
    userName += o.userName;
    computerName += o.computerName;
    profilePath += o.profilePath;
    email += o.email;
    return *this;
}

Redactor::Redactor(std::vector<std::string> userNames, std::vector<std::string> computerNames, std::vector<std::string> profileDirs) {
    auto keep = [](std::vector<std::string>& into, std::string name) {
        name = std::string(Trim(name));
        if (name.size() >= 3 && std::none_of(into.begin(), into.end(), [&](std::string const& n) { return IEquals(n, name); })) {
            into.push_back(std::move(name));
        }
    };
    for (std::string& n : userNames) {
        keep(users_, std::move(n));
    }
    for (std::string& n : computerNames) {
        keep(computers_, std::move(n));
    }
    for (std::string dir : profileDirs) {
        while (!dir.empty() && (dir.back() == '\\' || dir.back() == '/')) {
            dir.pop_back();
        }
        std::size_t const slash = dir.find_last_of("\\/");
        if (dir.size() < 4 || slash == std::string::npos) {
            continue;
        }
        std::string const parent = dir.substr(0, slash);
        std::size_t const parentSlash = parent.find_last_of("\\/");
        std::string const parentName = parentSlash == std::string::npos ? parent : parent.substr(parentSlash + 1);
        bool const underUsers = IEquals(parentName, "Users");
        std::string const leaf = dir.substr(slash + 1);
        keep(users_, leaf);
        // Its spellings: as is, with forward slashes, JSON-escaped.
        std::string forward = dir;
        std::replace(forward.begin(), forward.end(), '\\', '/');
        std::string escaped;
        for (char c : dir) {
            escaped += c == '\\' ? std::string("\\\\") : std::string(1, c);
        }
        for (std::string const& spelling : {dir, forward, escaped}) {
            std::string replacement = "<profile>";
            if (underUsers) {
                replacement = spelling.substr(0, spelling.size() - leaf.size()) + "<user>";
            }
            if (std::none_of(paths_.begin(), paths_.end(), [&](auto const& p) { return p.first == spelling; })) {
                paths_.emplace_back(spelling, replacement);
            }
        }
    }
    // Longest first, so a longer spelling isn't half-replaced by a shorter one.
    std::sort(paths_.begin(), paths_.end(), [](auto const& a, auto const& b) { return a.first.size() > b.first.size(); });
    std::sort(users_.begin(), users_.end(), [](auto const& a, auto const& b) { return a.size() > b.size(); });
}

Redactor Redactor::ForThisMachine() {
    std::vector<std::string> computers{EnvUtf8(L"COMPUTERNAME")};
    wchar_t host[256]{};
    DWORD size = 256;
    if (GetComputerNameExW(ComputerNameDnsHostname, host, &size)) {
        computers.push_back(detect::Utf8(host));
    }
    std::vector<std::string> profiles{EnvUtf8(L"USERPROFILE")};
    if (auto const profile = KnownFolder(FOLDERID_Profile)) {
        profiles.push_back(detect::Utf8(profile->wstring()));
    }
    return Redactor({EnvUtf8(L"USERNAME")}, computers, profiles);
}

std::string Redactor::Apply(std::string_view text, Redactions* counts) const {
    Redactions local;
    std::string out(text);
    for (auto const& [spelling, replacement] : paths_) {
        out = ReplaceWord(out, spelling, replacement, false, local.profilePath);
    }
    for (std::string const& user : users_) {
        out = ReplaceWord(out, user, "<user>", true, local.userName);
    }
    for (std::string const& computer : computers_) {
        out = ReplaceWord(out, computer, "<computer>", true, local.computerName);
    }
    out = RedactEmails(out, local.email);
    if (counts != nullptr) {
        *counts += local;
    }
    return out;
}

// ---- What went wrong ----------------------------------------------------------------------------------------------
std::string ProblemKey(std::string_view text) {
    std::string key;
    key.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        char const c = text[i];
        bool const hex = c == '0' && i + 1 < text.size() && (text[i + 1] == 'x' || text[i + 1] == 'X');
        if (hex) {
            std::size_t j = i + 2;
            while (j < text.size() && std::isxdigit(static_cast<unsigned char>(text[j])) != 0) {
                ++j;
            }
            if (i > 0 && text[i - 1] == '+') {
                key.append(text.substr(i, j - i));  // a module offset: where it happened
            } else {
                key += "0x#";
            }
            i = j;
        } else if (std::isdigit(static_cast<unsigned char>(c)) != 0) {
            while (i < text.size() && (std::isdigit(static_cast<unsigned char>(text[i])) != 0 || text[i] == '.')) {
                ++i;
            }
            key += '#';
        } else {
            key += c;
            ++i;
        }
    }
    return key;
}

namespace {

struct Collector {
    std::vector<Problem> items;
    std::unordered_map<std::string, std::size_t> index;
    void Add(std::string_view level, std::string_view time, std::string_view text) {
        std::string key = std::string(level) + '\x1f' + ProblemKey(text);
        auto const it = index.find(key);
        if (it != index.end()) {
            ++items[it->second].count;
            return;
        }
        index.emplace(std::move(key), items.size());
        items.push_back({std::string(level), std::string(time), Cut(Trim(text), 300), 1});
    }
    Problems Finish(std::size_t maxPerLevel) {
        Problems p;
        p.distinct = static_cast<int>(items.size());
        std::stable_sort(items.begin(), items.end(), [](Problem const& a, Problem const& b) {
            if (a.level != b.level) {
                return a.level == "error";
            }
            return a.count > b.count;
        });
        std::size_t errors = 0, warnings = 0;
        for (Problem& item : items) {
            std::size_t& n = item.level == "error" ? errors : warnings;
            if (n < maxPerLevel) {
                p.items.push_back(std::move(item));
            } else {
                p.capped = true;
            }
            ++n;
        }
        return p;
    }
};

bool HasWord(std::string_view line, std::string_view word) {
    for (std::size_t at = IFind(line, word); at != std::string_view::npos; at = IFind(line, word, at + 1)) {
        std::size_t const end = at + word.size();
        if ((at == 0 || !std::isalpha(static_cast<unsigned char>(line[at - 1]))) &&
            (end == line.size() || !std::isalpha(static_cast<unsigned char>(line[end])))) {
            return true;
        }
    }
    return false;
}

} // namespace

Problems ExtractProblems(std::string_view modLog, std::size_t maxPerLevel) {
    Collector c;
    int errors = 0, warnings = 0;
    Lines(modLog, [&](std::string_view line) {
        if (line.size() < 4 || line[0] != '[') {
            return;
        }
        std::size_t const close = line.find(']');
        if (close == std::string_view::npos || close + 2 >= line.size() || line.substr(close + 1, 2) != " [") {
            return;
        }
        std::size_t const levelEnd = line.find(']', close + 3);
        if (levelEnd == std::string_view::npos) {
            return;
        }
        std::string_view const level = line.substr(close + 3, levelEnd - close - 3);
        bool const error = level == "error";
        bool const warn = level == "warn" || level == "warning";
        if (!error && !warn) {
            return;
        }
        (error ? errors : warnings)++;
        std::string_view const text = levelEnd + 1 < line.size() ? line.substr(levelEnd + 1) : std::string_view();
        c.Add(error ? "error" : "warn", line.substr(1, close - 1), text);
    });
    Problems p = c.Finish(maxPerLevel);
    p.errors = errors;
    p.warnings = warnings;
    return p;
}

Problems ExtractRendererProblems(std::string_view halcyonLog, std::size_t max) {
    Collector c;
    int count = 0;
    Lines(halcyonLog, [&](std::string_view line) {
        std::size_t const bar = line.find(" | ");
        if (bar == std::string_view::npos || bar > 30) {
            return;
        }
        std::string_view const text = line.substr(bar + 3);
        if (!HasWord(text, "error") && !HasWord(text, "failed") && !HasWord(text, "exception")) {
            return;
        }
        ++count;
        std::string_view const stamp = line.substr(0, bar);
        c.Add("error", stamp.size() > 11 ? stamp.substr(11) : stamp, text);
    });
    Problems p = c.Finish(max);
    p.errors = count;
    return p;
}

std::string_view LastHalcyonSession(std::string_view log) {
    std::size_t const banner = log.rfind("(Halcyon) inside");
    if (banner == std::string_view::npos) {
        // No start banner in what was read: from the last VR session's start.
        std::size_t const session = log.rfind("[XR] starting OpenXR session thread");
        if (session == std::string_view::npos) {
            return log;
        }
        std::size_t const lineStart = log.rfind('\n', session);
        return log.substr(lineStart == std::string_view::npos ? 0 : lineStart + 1);
    }
    // Back to the "=====" line before the banner's line.
    std::size_t lineStart = log.rfind('\n', banner);
    lineStart = lineStart == std::string_view::npos ? 0 : lineStart;
    if (lineStart > 0) {
        std::size_t const previous = log.rfind('\n', lineStart - 1);
        std::size_t const start = previous == std::string_view::npos ? 0 : previous + 1;
        if (log.substr(start, lineStart - start).find("=====") != std::string_view::npos) {
            return log.substr(start);
        }
        return log.substr(lineStart + 1);
    }
    return log;
}

LogFacts ReadLogFacts(std::string_view modLog, std::string_view halcyonLog) {
    LogFacts f;
    Lines(modLog, [&](std::string_view line) {
        if (std::size_t const at = line.find("] MEVR "); at != std::string_view::npos && line.find(" attaching to ") != std::string_view::npos) {
            std::string_view rest = line.substr(at + 7);
            std::size_t const space = rest.find(' ');
            f.modVersion = std::string(rest.substr(0, space));
            f.modBuild = Between(rest, "(", ")");
            std::size_t const commit = f.modBuild.find("commit ");
            f.commit = commit == std::string::npos ? std::string() : f.modBuild.substr(commit + 7);
            if (std::size_t const comma = f.commit.find_first_of(",;) "); comma != std::string::npos) {
                f.commit.resize(comma);
            }
        } else if (std::size_t const g = line.find("] game version "); g != std::string_view::npos) {
            std::string_view v = line.substr(g + 15);
            f.gameVersion = std::string(Trim(v.substr(0, v.find(';'))));
        } else if (line.find("colour: headset: runtime '") != std::string_view::npos) {
            f.xrRuntime = Between(line, "runtime '", "'");
            f.headsetSystem = Between(line, "system '", "'");
        } else if (std::size_t const h = line.find("calibration: headset system \""); h != std::string_view::npos && f.headsetSystem.empty()) {
            f.headsetSystem = Between(line, "system \"", "\"");
        } else if (std::size_t const p = line.find("colour: profile "); p != std::string_view::npos) {
            std::string_view v = line.substr(p + 16);
            std::size_t const end = v.find("]:");
            f.colourProfile = end == std::string_view::npos ? Cut(v, 120) : std::string(v.substr(0, end + 1));
        } else if (std::size_t const ip = line.find("the runtime's interaction profile: "); ip != std::string_view::npos) {
            f.interactionProfile = std::string(Trim(line.substr(ip + 35)));
            if (std::size_t const paren = f.interactionProfile.find(" (xrGetCurrent"); paren != std::string::npos) {
                f.interactionProfile.resize(paren);
            }
        } else if (std::size_t const cp = line.find("controllers' interaction profile "); cp != std::string_view::npos && f.interactionProfile.empty()) {
            std::string const v(Trim(line.substr(cp + 33)));
            if (v.find("none yet") == std::string::npos) {
                f.interactionProfile = v;
            }
        }
    });
    std::string halcyonRuntime, halcyonSystem;
    Lines(halcyonLog, [&](std::string_view line) {
        if (line.find(" | [XR] xrCreateInstance (") != std::string_view::npos) {
            f.xrCreateInstancePending = line.find(") starting (pid ") != std::string_view::npos;
        }
        if (line.find("[XR] recommended eye image ") != std::string_view::npos) {
            std::string_view v = line.substr(line.find("[XR] recommended eye image ") + 27);
            f.eyeSize = std::string(v.substr(0, v.find(';')));
            f.renderSize = Between(line, "game render source ", ";");
        } else if (line.find("[XRRUNTIME] name='") != std::string_view::npos) {
            halcyonRuntime = Between(line, "name='", "'");
        } else if (line.find("[MEVR-COLOUR] headset: runtime '") != std::string_view::npos) {
            halcyonSystem = Between(line, "system '", "'");
        }
    });
    if (f.xrRuntime.empty()) {
        f.xrRuntime = halcyonRuntime;
    }
    if (f.headsetSystem.empty()) {
        f.headsetSystem = halcyonSystem;
    }
    return f;
}

// ---- The crash ----------------------------------------------------------------------------------------------------
Crash ParseCrash(std::string_view breadcrumbs, std::size_t maxFrames) {
    Crash c;
    enum class Section { None, Native, Script } section = Section::None;
    Lines(breadcrumbs, [&](std::string_view line) {
        std::string_view const t = Trim(line);
        if (t.empty()) {
            section = Section::None;
            return;
        }
        if (c.when.empty() && t.size() >= 23 && t.rfind("20", 0) == 0 && t[4] == '-') {
            c.when = std::string(t.substr(0, 23));
        } else if (t.rfind("exception ", 0) == 0 && c.exception.empty()) {
            c.exception = std::string(t.substr(10));
            std::size_t const at = c.exception.find(" at ");
            if (at != std::string::npos) {
                std::string loc = c.exception.substr(at + 4);
                loc = loc.substr(0, loc.find_first_of(", "));
                c.location = loc;
            }
        } else if (t.rfind("faulting thread:", 0) == 0) {
            c.thread = std::string(t);
        } else if (t.rfind("native stack", 0) == 0) {
            section = Section::Native;
        } else if (t.rfind("script frames", 0) == 0) {
            section = Section::Script;
        } else if (section == Section::Native && t.front() == '[') {
            if (c.nativeFrames.size() < maxFrames) {
                std::string_view frame = t.substr(t.find(']') + 1);
                frame = Trim(frame.substr(0, frame.find("(rsp")));
                c.nativeFrames.emplace_back(frame);
            }
        } else if (section == Section::Script) {
            if (c.scriptFrames.size() < maxFrames) {
                c.scriptFrames.push_back(Cut(t, 200));
            }
        } else if (section == Section::Native) {
            section = Section::None;
        }
    });
    c.present = !c.exception.empty();
    return c;
}

// ---- Settings -----------------------------------------------------------------------------------------------------
std::vector<IniDefault> const& ModIniDefaults() {
    // The code's defaults (plugin/MainMenuSettings, game/*, plugin/Colour), as the menu shows them.
    static std::vector<IniDefault> const defaults = {
        {"Comfort", "turn", "game"}, {"Comfort", "snapDeg", "45"}, {"Comfort", "vignette", "0"}, {"Comfort", "vignetteStrength", "0.6"},
        {"Comfort", "vignetteWhen", "turn"}, {"Comfort", "walk", "head"},
        {"Hands", "physicalCrouch", "1"}, {"Hands", "aimAssist", "0"}, {"Hands", "recoilHaptic", "0.5"}, {"Hands", "exploreStance", "0"},
        {"Hands", "constantEye", "1"}, {"Hands", "drawRate", "6"}, {"Hands", "handPitch", "0"}, {"Hands", "handYaw", "0"},
        {"Hands", "handRoll", "0"},
        {"Holsters", "enabled", "1"}, {"Holsters", "gripHolds", "1"}, {"Holsters", "hapticAmplitude", "0.5"},
        {"Controls", "leftTrigger", "lb"},
        {"Throwables", "enabled", "1"}, {"Throwables", "melee", "1"},
        {"Sights", "pistol", "dot"}, {"Sights", "assaultRifle", "dot"}, {"Sights", "sniperRifle", "scope auto"}, {"Sights", "assist", "1"},
        {"Sights", "converge", "1"},
        {"Colour", "profile", "auto"}, {"Colour", "compare", "0"}, {"Colour", "dither", "0.5"}, {"Colour", "hdrDisplay", "-1"},
        {"Calibration", "use", "1"},
        {"Upscale", "method", "off"},
        {"Menu", "pause", "1"}, {"Menu", "distanceM", "1.3"}, {"Menu", "widthM", "1.45"}, {"Menu", "assets", ""},
    };
    return defaults;
}

std::vector<SettingDiff> DiffModIni(std::string_view text) {
    return DiffModIni(text, GameId::LE1);
}

std::vector<SettingDiff> DiffModIni(std::string_view text, GameId game) {
    std::string const file = std::string(Spec(game).key) + "MEVR.ini";
    std::vector<SettingDiff> out;
    for (IniDefault const& d : ModIniDefaults()) {
        auto const v = ini::Get(text, d.section, d.key);
        if (v && !SameValue(*v, d.value)) {
            out.push_back({file, d.section, d.key, *v, d.value});
        }
    }
    return out;
}

std::vector<SettingDiff> DiffSharedSettings(std::string_view text, GameId game) {
    // The three games' settings.ini (research/25 section 20): this game's [<section>.<GAME>] first, then [<section>].
    std::string const key = Spec(game).key;
    std::vector<SettingDiff> out;
    for (IniDefault const& d : ModIniDefaults()) {
        std::string const own = std::string(d.section) + "." + key;
        auto v = ini::Get(text, own, d.key);
        std::string const section = v ? own : std::string(d.section);
        if (!v) {
            v = ini::Get(text, d.section, d.key);
        }
        if (v && !SameValue(*v, d.value)) {
            out.push_back({"settings.ini", section, d.key, *v, d.value});
        }
    }
    return out;
}

std::vector<SettingDiff> DiffHalcyonIni(std::string_view text, std::string_view templateText) {
    std::vector<SettingDiff> out;
    std::string templateSection;
    std::vector<std::string> keys;
    bool inFirst = false;
    Lines(templateText, [&](std::string_view line) {
        std::string_view const t = Trim(line);
        if (t.empty() || t.front() == ';' || t.front() == '#') {
            return;
        }
        if (t.front() == '[') {
            std::string_view const name = t.substr(1, t.find(']') - 1);
            inFirst = templateSection.empty() && name.rfind("profile:", 0) == 0;
            if (inFirst) {
                templateSection = std::string(name);
            }
            return;
        }
        if (inFirst) {
            std::size_t const eq = t.find('=');
            if (eq != std::string_view::npos) {
                keys.emplace_back(Trim(t.substr(0, eq)));
            }
        }
    });
    std::string const active = "profile:" + ini::Get(text, "active", "profile").value_or("Default");
    for (std::string const& key : keys) {
        std::string const def = ini::Get(templateText, templateSection, key).value_or("");
        auto const v = ini::Get(text, active, key);
        if (!v) {
            out.push_back({"MELEVR.ini", active, key, "(not in the file: Halcyon's code default)", def});
        } else if (!SameValue(*v, def)) {
            out.push_back({"MELEVR.ini", active, key, *v, def});
        }
    }
    return out;
}

// ---- REPORT.md ----------------------------------------------------------------------------------------------------
std::string Headline(Bundle const& b) {
    if (b.crash.present && !b.crash.stale) {
        std::string e = b.crash.exception;
        if (std::size_t const comma = e.find(','); comma != std::string::npos) {
            e.resize(comma);
        }
        return "Crash: " + e;
    }
    if (b.facts.xrCreateInstancePending && (b.problems.items.empty() || b.problems.items.front().level != "error")) {
        return "OpenXR instance creation has no result in the renderer log";
    }
    for (Problem const& p : b.problems.items) {
        return (p.level == "error" ? "Error: " : "Warning: ") + Cut(p.text, 160);
    }
    return "No errors or warnings in the last session's log";
}

namespace {

std::string Or(std::string const& s, char const* fallback = "unknown") {
    return s.empty() ? std::string(fallback) : s;
}

void ProblemBlock(std::string& md, Problems const& p, std::size_t limit) {
    md += "```text\n";
    std::size_t shown = 0;
    for (Problem const& item : p.items) {
        if (shown++ >= limit) {
            break;
        }
        md += std::format("[{}] x{} (first {}) {}\n", item.level, item.count, item.time, Fenced(item.text));
    }
    md += "```\n";
    if (p.capped || p.items.size() > limit) {
        md += std::format("({} distinct lines in all; the full log is in the zip.)\n", p.distinct);
    }
}

std::string BuildWith(Bundle const& b, std::size_t problemLimit, std::size_t diffLimit) {
    Bundle const& x = b;
    // The report's game: its exe, its mod log and settings, its renderer's log and settings.
    GameSpec const& spec = Spec(x.game);
    std::string const key = spec.key;
    std::string const exe = spec.exe;
    std::string const rendererLog = detect::Utf8(spec.rendererLog);
    std::string const rendererIni = spec.rendererIni;
    std::string md;
    md += "# MEVR problem report\n\n";
    md += std::format(
        "MEVR is a free, open-source VR mod for Mass Effect Legendary Edition (Mass Effect 1 first): a C++ ASI plugin the game "
        "loads at start that renders the game in stereo through OpenXR (Halcyon's renderer, built in), with hand-tracked aiming, arm "
        "IK, body holsters, a VR menu and comfort options. It requires a compatible {} executable. Repository: {}. "
        "Troubleshooting guide: {}. Issues: {}.\n\n",
        exe, kRepoUrl, kTroubleshootingUrl, kIssuesUrl);
    md += std::format(
        "This report was made by MEVR Setup {} on the player's PC. Personal details were removed before anything was written "
        "({} redactions: Windows user name, computer name, profile folder, e-mail addresses). Nothing was uploaded: the player "
        "decides what to share.\n\n",
        Or(x.system.setupVersion), x.redactions.Total());

    // A report from the game's menu (research/100): what the player said, and where they were.
    if (Moment const& m = x.moment; m.Any()) {
        md += "## The moment (reported from the game's menu)\n\n";
        md += m.description.empty() ? "The player didn't describe it.\n\n"
                                    : "What the player said happened (spoken, so a word may be misheard):\n\n> " + Cut(m.description, 1500) + "\n\n";
        if (!m.map.empty()) md += "- Level: " + m.map + "\n";
        if (!m.weapon.empty()) md += "- Weapon in hand: " + m.weapon + "\n";
        if (!m.gameMode.empty()) md += "- The mod's game mode: " + m.gameMode + "\n";
        if (!m.snapshot.empty()) md += "- Snapshot taken in the menu: snapshot/" + m.snapshot + " (the eye images show the paused game)\n";
        if (m.recentSeconds > 0) {
            md += std::format("- The {:.0f} s of head and controller movement before the menu opened: recording/recent.mevrrec "
                              "(tools/replay.ps1 plays it back on a fake headset; tools/mevrrec.py prints it)\n", m.recentSeconds);
        }
        if (m.sceneTrailPeople > 0) {
            md += std::format("- The people of the conversation held in the world before the menu opened: scene/scene-trail.json "
                              "({} trails at 10 Hz: place, body yaw, pelvis and head against the pawn; {} events, {} of them pose jumps "
                              "drawn faster than a body could move)\n", m.sceneTrailPeople, m.sceneTrailEvents, m.sceneTrailJumps);
        }
        md += "\n";
    }

    // Every report from the game (research/123): who set the pace in the 30 s before it.
    if (!x.framesVerdict.empty()) {
        md += "## Frame rate (the 30 s before the report)\n\n" + x.framesVerdict +
              "\n\nEvery VR frame and engine tick of them: perf/recent-frames.json (its summary first).\n\n";
    }

    md += "## System\n\n| | |\n|---|---|\n";
    auto row = [&](char const* name, std::string const& value) { md += std::format("| {} | {} |\n", name, Or(value)); };
    row("MEVR running (from the log)", x.system.runningMod);
    row("MEVR installed (install record)", x.system.installedVersion);
    row(("Game (" + exe + ")").c_str(), x.system.gameVersion + (x.system.store.empty() ? "" : ", " + x.system.store));
    row("Windows", x.system.windows);
    row("GPU", x.system.gpu);
    row("GPU driver", x.system.gpuDriver);
    row("Active OpenXR runtime", x.system.xrRuntime);
    row("Headset (runtime's system name)", x.system.headset);
    row("Controllers (interaction profile)", x.system.controllers);
    row("Colour profile", x.system.colourProfile);
    row("Render resolution", x.system.resolution);
    md += "\n";

    md += "## What went wrong\n\n";
    if (x.facts.xrCreateInstancePending) {
        md += "The latest renderer log records the start of `xrCreateInstance` and has no result for that call. See logs/MELEVR_Log.txt.\n\n";
    }
    if (x.crash.present) {
        md += x.crash.stale ? "### An earlier crash (before the last two sessions: maybe not this problem)\n\n" : "### The game crashed\n\n";
        md += std::format("- When: {}\n- Exception: {}\n- Faulting module+offset: {}\n", Or(x.crash.when), x.crash.exception, Or(x.crash.location));
        if (!x.crash.thread.empty()) {
            md += "- " + x.crash.thread + "\n";
        }
        md += "\nTop native frames (innermost first):\n\n```text\n";
        for (std::string const& f : x.crash.nativeFrames) {
            md += Fenced(f) + "\n";
        }
        md += "```\n\nScript frames (UnrealScript on the faulting thread):\n\n```text\n";
        for (std::string const& f : x.crash.scriptFrames) {
            md += Fenced(f) + "\n";
        }
        if (x.crash.scriptFrames.empty()) {
            md += "(none)\n";
        }
        md += "```\n\nThe full breadcrumbs (the last ProcessEvents, script handler calls and mod writes) are in logs/crash-breadcrumbs.txt.\n\n";
    }
    md += std::format("### Last session (logs/{}MEVR.log): {} errors, {} warnings\n\n", key, x.problems.errors, x.problems.warnings);
    if (x.problems.items.empty()) {
        md += "None.\n\n";
    } else {
        ProblemBlock(md, x.problems, problemLimit);
        md += "\n";
    }
    if (!x.previousProblems.items.empty()) {
        md += std::format("### The session before (logs/{}MEVR.prev.log): {} errors, {} warnings\n\n", key, x.previousProblems.errors,
            x.previousProblems.warnings);
        ProblemBlock(md, x.previousProblems, std::max<std::size_t>(problemLimit / 3, 3));
        md += "\n";
    }
    if (!x.rendererProblems.items.empty()) {
        md += std::format("### Renderer log (Halcyon's, logs/{}): {} lines with error, failed or exception\n\n", rendererLog, x.rendererProblems.errors);
        ProblemBlock(md, x.rendererProblems, std::max<std::size_t>(problemLimit / 3, 3));
        md += "\n";
    }

    md += "## Settings that differ from the defaults\n\n";
    if (x.diffs.empty()) {
        md += "None of the keys we compare (or the settings files weren't there).\n\n";
    } else {
        std::size_t shown = 0;
        for (SettingDiff const& d : x.diffs) {
            if (shown++ >= diffLimit) {
                md += std::format("- ... and {} more (see settings/ in the zip)\n", x.diffs.size() - diffLimit);
                break;
            }
            md += std::format("- {} [{}] {} = {} (default {})\n", d.file, d.section, d.key, d.value, d.defaultValue.empty() ? "empty" : d.defaultValue);
        }
        md += x.game == GameId::LE1
            ? std::string("\nOnly the keys our templates name are compared: LE1MEVR.ini's player settings, and MELEVR.ini's active profile against the "
                          "release file the setup installs (the resolution keys differ by design).\n\n")
            : "\nOnly the keys our template names are compared: " + key + "MEVR.ini's player settings (the defaults are Mass Effect 1's). " +
                  rendererIni + ", the renderer's own settings, is in the zip as it is.\n\n";
    }

    md += "## Files in this zip\n\n";
    md += "- REPORT.md: this summary\n";
    for (File const& f : x.files) {
        md += std::format("- {} ({}{}{})\n", f.name, SizeText(f.bytes.size()), f.note.empty() ? "" : "; ", f.note);
    }
    if (!x.missing.empty()) {
        md += "\nNot found on this PC (not an error by itself): ";
        for (std::size_t i = 0; i < x.missing.size(); ++i) {
            md += (i == 0 ? "" : ", ") + x.missing[i];
        }
        md += ".\n";
    }
    md += "\nFor an assistant reading the zip: logs/LE1MEVR.log is the mod's own log of this session (lines \"[time] [level] text\"); "
          "logs/SetupLaunch.log records Setup's runtime check and game launch attempts; "
          "logs/MELEVR_Log.txt is the renderer's (Halcyon's) log of its last session; logs/MEVRLoader.log (or LEBinkProxy's bink2w64_proxy.log) is the ASI loader's; "
          "logs/MEVRLauncherLoader.log (if included) comes from the Legendary Edition picker; "
          "perf/ (if included) is a frame-timing capture: tools/perf-probe.py in the repository reads it; "
          "system/folders.txt lists the game's Win64 and ASI folders (other mods' DLLs there can conflict).\n\n";
    if (x.game != GameId::LE1) {
        // The paragraph above names Mass Effect 1's files: a sequel's report has its own in the same places.
        for (auto const& [from, to] : {std::pair<std::string, std::string>{"logs/LE1MEVR.log", "logs/" + key + "MEVR.log"},
                 std::pair<std::string, std::string>{"logs/MELEVR_Log.txt", "logs/" + rendererLog}}) {
            for (std::size_t at = md.find(from); at != std::string::npos; at = md.find(from, at + to.size())) {
                md.replace(at, from.size(), to);
            }
        }
    }

    md += "## Paste this into your AI assistant\n\n```text\n";
    md += std::format(
        "I'm reporting a problem with MEVR, a VR mod for Mass Effect Legendary Edition. Here is my report bundle. Read the "
        "troubleshooting guide at {}, tell me the likely cause and anything I can try, then help me write a GitHub issue with: what "
        "I did, what I expected, what happened, and this summary. Ask me what I was doing when it happened.\n",
        kTroubleshootingUrl);
    md += "```\n";
    return md;
}

} // namespace

std::string BuildReportMd(Bundle const& bundle) {
    std::size_t problems = 25, diffs = 60;
    std::string md = BuildWith(bundle, problems, diffs);
    while (md.size() > kReportMdBudget && (problems > 3 || diffs > 10)) {
        problems = std::max<std::size_t>(problems / 2, 3);
        diffs = std::max<std::size_t>(diffs / 2, 10);
        md = BuildWith(bundle, problems, diffs);
    }
    return md;
}

std::string IssueSummary(Bundle const& b) {
    System const& s = b.system;
    std::string out;
    out += "MEVR: " + Or(s.runningMod.empty() ? s.installedVersion : s.runningMod) + "\n";
    out += "Game: " + Or(s.gameVersion) + (s.store.empty() ? "" : " (" + s.store + ")") + "\n";
    out += "Windows: " + Or(s.windows) + "\n";
    out += "GPU: " + Or(s.gpu) + ", driver " + Or(s.gpuDriver) + "\n";
    out += "OpenXR runtime: " + Or(s.xrRuntime) + "\n";
    out += "Headset: " + Or(s.headset) + "\n";
    out += "Controllers: " + Or(s.controllers) + "\n";
    out += "Problem: " + Headline(b) + "\n";
    if (!b.framesVerdict.empty()) out += "Frame rate: " + b.framesVerdict + "\n";
    return out;
}

std::string UrlEncode(std::string_view text) {
    std::string out;
    for (char ch : text) {
        auto const c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~') {
            out += ch;
        } else {
            out += std::format("%{:02X}", c);
        }
    }
    return out;
}

std::string IssueUrl(Bundle const& b) {
    std::string title = b.moment.description.empty() ? Headline(b) : b.moment.description;
    if (title.rfind("No errors", 0) == 0) {
        title = "Problem report";
    }
    title = Cut(title, 90);
    std::string const version = b.system.runningMod.empty() ? b.system.installedVersion : b.system.runningMod;
    std::string summary = IssueSummary(b);
    std::string happened;
    if (!b.moment.description.empty()) {
        happened = Cut(b.moment.description, 1500) + (b.moment.map.empty() ? "" : "\n\n(In " + b.moment.map + "; reported from the game's menu.)");
    }
    std::string url;
    for (;;) {
        url = std::string(kNewIssueUrl) + "?template=bug.yml&title=" + UrlEncode("[Bug] " + title) + "&version=" + UrlEncode(version) +
              "&summary=" + UrlEncode(summary) + (happened.empty() ? "" : "&happened=" + UrlEncode(happened));
        if (url.size() < 7000 || (summary.size() < 200 && happened.size() < 200)) {
            break;
        }
        if (happened.size() > summary.size()) {
            happened = Cut(happened, happened.size() / 2);
        } else {
            summary = Cut(summary, summary.size() / 2);
        }
    }
    return url;
}

std::string UploadZip(Bundle const& bundle, std::int64_t time, std::size_t budget, std::vector<std::string>* dropped) {
    // What goes first when the zip is too big (each step leaves out one more kind).
    auto kind = [&](File const& f) -> int {
        std::string_view const n = f.name;
        auto ends = [&](std::string_view s) { return n.size() >= s.size() && n.compare(n.size() - s.size(), s.size(), s) == 0; };
        if (n.rfind("snapshot/", 0) == 0 && ends(".png")) return 1;
        if (n.rfind("perf/", 0) == 0) return 2;
        if (n.rfind("logs/", 0) == 0 && n.find(".prev") != std::string_view::npos) return 3;
        if (n == "logs/" + detect::Utf8(Spec(bundle.game).rendererLog)) return 4;
        if (n.rfind("logs/", 0) == 0 && n != "logs/crash-breadcrumbs.txt") return 5;
        return 9;  // REPORT.md's companions: the snapshot's JSON, the recording, settings, the crash, the folder listing
    };
    std::string archive;
    for (int leaveOut = 0; leaveOut <= 5; ++leaveOut) {
        zip::Writer writer(time);
        writer.Add("REPORT.md", bundle.reportMd);
        std::vector<std::string> out;
        for (File const& f : bundle.files) {
            int const k = kind(f);
            if (k <= leaveOut) {
                out.push_back(f.name);
            } else {
                writer.Add(f.name, f.bytes);
            }
        }
        archive = writer.Finish();
        if (archive.size() <= budget || leaveOut == 5) {
            if (dropped != nullptr) *dropped = std::move(out);
            break;
        }
    }
    return archive;
}

std::string MultipartBody(std::string_view boundary, std::vector<std::pair<std::string, std::string>> const& fields, std::string_view zip) {
    std::string body;
    for (auto const& [name, value] : fields) {
        body += std::format("--{}\r\nContent-Disposition: form-data; name=\"{}\"\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n", boundary, name);
        body += value;
        body += "\r\n";
    }
    body += std::format("--{}\r\nContent-Disposition: form-data; name=\"report\"; filename=\"report.zip\"\r\nContent-Type: application/zip\r\n\r\n", boundary);
    body.append(zip);
    body += std::format("\r\n--{}--\r\n", boundary);
    return body;
}

Sent ReadRelayAnswer(int status, std::string_view body) {
    Sent s;
    auto const value = json::Parse(body);
    if (value && value->IsObject() && value->Bool("ok") && status >= 200 && status < 300) {
        s.ok = true;
        s.issue = static_cast<int>(value->Number("issue"));
        s.url = value->String("url");
        if (s.url.rfind("https://github.com/", 0) != 0) s.url.clear();  // only GitHub's own pages are opened
        return s;
    }
    s.error = value && value->IsObject() && !value->String("error").empty() ? value->String("error")
              : status == 0                                               ? std::string("no answer")
                                                                          : std::format("the relay answered {}", status);
    return s;
}

bool OtherGamesCrash(Crash const& crash, std::string_view exe) {
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    std::string text = crash.exception + " " + crash.location;
    for (std::string const& f : crash.nativeFrames) text += " " + f;
    text = lower(text);
    std::string const mine = lower(std::string(exe));
    for (char const* other : {"masseffect1.exe", "masseffect2.exe", "masseffect3.exe"}) {
        if (other != mine && text.find(other) != std::string::npos && text.find(mine) == std::string::npos) return true;
    }
    return false;
}

std::string InboxJson(Bundle const& b, std::string_view when) {
    json::Value v = json::Value::Object();
    v["time"] = std::string(when);
    v["game"] = std::string(Spec(b.game).key);
    v["description"] = b.moment.description;
    v["map"] = b.moment.map;
    v["weapon"] = b.moment.weapon;
    v["headline"] = Headline(b);
    v["recentSeconds"] = b.moment.recentSeconds;
    v["framesPace"] = b.framesPace;
    v["framesVerdict"] = b.framesVerdict;
    v["version"] = b.system.runningMod.empty() ? b.system.installedVersion : b.system.runningMod;
    return json::Write(v);
}

fs::path WriteInbox(Bundle const& b, fs::path const& inbox, std::int64_t time, int keep, std::string* error) {
    std::time_t const t = time != 0 ? static_cast<std::time_t>(time) : std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    std::string const stamp = std::format("{:04}-{:02}-{:02}-{:02}{:02}{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
        tm.tm_min, tm.tm_sec);
    std::error_code ec;
    fs::path dir = inbox / detect::Wide(stamp + "-" + Spec(b.game).key);
    for (int n = 2; fs::exists(dir, ec) && n < 100; ++n) {
        dir = inbox / detect::Wide(std::format("{}-{}-{}", stamp, Spec(b.game).key, n));
    }
    auto write = [&](std::string const& name, std::string_view bytes) {
        // Names come from the bundle (logs/..., snapshot/...): never a path out of the folder.
        if (name.empty() || name.find("..") != std::string::npos || name.find(':') != std::string::npos || name.front() == '/') {
            return true;
        }
        fs::path const file = dir / detect::Wide(name);
        fs::create_directories(file.parent_path(), ec);
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(out);
    };
    bool ok = write("REPORT.md", b.reportMd);
    for (File const& f : b.files) ok = write(f.name, f.bytes) && ok;
    ok = write("report.json", InboxJson(b, NowIso())) && ok;
    if (!ok) {
        if (error != nullptr) *error = "couldn't write every file to " + detect::Utf8(dir.wstring());
        return {};
    }
    // Only the newest `keep` reports stay (their folder names start with the time).
    std::vector<fs::path> folders;
    for (auto const& entry : fs::directory_iterator(inbox, ec)) {
        if (entry.is_directory(ec) && entry.path() != dir) folders.push_back(entry.path());
    }
    std::sort(folders.begin(), folders.end(), [](fs::path const& x, fs::path const& y) { return x.filename().wstring() > y.filename().wstring(); });
    for (std::size_t i = keep > 1 ? static_cast<std::size_t>(keep - 1) : 0; i < folders.size(); ++i) {
        if (fs::exists(folders[i] / L"report.json", ec)) fs::remove_all(folders[i], ec);  // only our own report folders
    }
    return dir;
}

Moment ParseMoment(std::string_view snapshotJson) {
    Moment m;
    auto const value = json::Parse(snapshotJson);
    if (!value || !value->IsObject()) {
        return m;
    }
    json::Value const& mod = value->Get("mod");
    if (!mod.IsObject()) {
        return m;
    }
    m.map = mod.String("map");
    m.weapon = mod.Get("weapon").IsObject() ? mod.Get("weapon").String("type") : std::string();
    if (mod.Has("gameMode") && !mod.Get("gameMode").IsNull()) {
        m.gameMode = std::format("{}", static_cast<long long>(mod.Number("gameMode")));
    }
    return m;
}

std::vector<fs::path> OldReports(std::vector<fs::path> zips, int keep) {
    std::erase_if(zips, [](fs::path const& p) {
        std::wstring const name = p.filename().wstring();
        return name.rfind(L"MEVR-report-", 0) != 0 || p.extension() != L".zip";
    });
    std::sort(zips.begin(), zips.end(), [](fs::path const& a, fs::path const& b) { return a.filename().wstring() > b.filename().wstring(); });
    if (keep < 0) keep = 0;
    if (zips.size() <= static_cast<std::size_t>(keep)) {
        return {};
    }
    return {zips.begin() + keep, zips.end()};
}

std::string SizeText(std::uint64_t bytes) {
    if (bytes < 1024) {
        return std::format("{} B", bytes);
    }
    if (bytes < 1024 * 1024) {
        return std::format("{:.1f} KB", static_cast<double>(bytes) / 1024.0);
    }
    return MbText(bytes);
}

char const* BuildCommit() {
    return MEVR_GIT_COMMIT;
}

std::string StoreFor(fs::path const& gameRoot) {
    if (gameRoot.empty()) {
        return {};
    }
    std::wstring lower = gameRoot.wstring();
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    std::error_code ec;
    if (lower.find(L"\\steamapps\\common\\") != std::wstring::npos ||
        fs::exists(Layout{gameRoot}.Full(paths::kSteamAppId), ec)) {
        return "Steam";
    }
    for (detect::GameInstall const& install : detect::FindInstalls()) {
        if (fs::equivalent(install.root, gameRoot, ec)) {
            return install.source;
        }
    }
    return "a folder picked by hand";
}

// ---- Collect ------------------------------------------------------------------------------------------------------
Bundle Collect(Options const& options) {
    return Collect(options, Redactor::ForThisMachine());
}

Bundle Collect(Options const& options, Redactor const& redactor) {
    Bundle b;
    b.game = options.game;
    b.snapshot = options.snapshot;
    GameSpec const& spec = Spec(options.game);
    fs::path const local = options.localData.empty() ? LocalDataDir() : options.localData;
    fs::path const halcyonLog = options.halcyonLog.empty() ? detect::RendererLogPath(options.game) : options.halcyonLog;
    Layout const layout{options.gameRoot, options.game};
    GamePaths const& p = layout.Paths();
    // The names in the zip: logs/LE1MEVR.log, logs/MELEVR_Log.txt, settings/LE1MEVR.ini, settings/MELEVR.ini for Mass
    // Effect 1; the sequels' own in the same places.
    std::wstring const modName = detect::Wide(spec.key) + L"MEVR";
    std::string const modLogName = std::string("logs/") + spec.key + "MEVR.log";
    std::string const modPrevLogName = std::string("logs/") + spec.key + "MEVR.prev.log";
    std::string const rendererLogName = "logs/" + detect::Utf8(spec.rendererLog);
    std::string const modIniName = std::string("settings/") + spec.key + "MEVR.ini";
    std::string const rendererIniName = std::string("settings/") + spec.rendererIni;
    bool const game = !options.gameRoot.empty();
    std::error_code ec;

    auto addText = [&](std::string name, std::string text, std::uint64_t original, std::string note) -> File& {
        File f;
        f.name = std::move(name);
        Redactions r;
        f.bytes = redactor.Apply(text, &r);
        f.redactions = r.Total();
        b.redactions += r;
        f.originalSize = original;
        f.note = std::move(note);
        b.files.push_back(std::move(f));
        return b.files.back();
    };
    // A text file as is, or its first and last part when it's big.
    auto addFile = [&](std::string const& name, std::vector<fs::path> const& candidates, std::size_t head, std::size_t tail) -> bool {
        for (fs::path const& path : candidates) {
            if (path.empty()) {
                continue;
            }
            Excerpt e = ReadText(path);
            if (!e.found) {
                continue;
            }
            if (e.locked) {
                b.missing.push_back(name + " (" + e.note + ")");
                return false;
            }
            std::string note;
            std::string text = head + tail > 0 ? CutMiddle(e.text, head, tail, &note) : std::move(e.text);
            addText(name, std::move(text), e.size, note);
            return true;
        }
        b.missing.push_back(name);
        return false;
    };

    // ---- Logs.
    fs::path const logs = game ? layout.Win64() / L"Logs" : fs::path();
    addFile("logs/SetupLaunch.log", {local / L"SetupLaunch.log"}, 0, 256u << 10);
    addFile(modLogName, {game ? logs / (modName + L".log") : fs::path(), local / (modName + L".log")}, 1u << 20, 3u << 20);
    addFile(modPrevLogName, {game ? logs / (modName + L".prev.log") : fs::path(), local / (modName + L".prev.log")}, 1u << 20, 2u << 20);
    std::string halcyonSession;
    {
        Excerpt e = ReadText(halcyonLog, 48ull << 20);
        if (e.found && !e.locked) {
            std::string_view const session = LastHalcyonSession(e.text);
            std::string note;
            std::string text = CutMiddle(session, 512u << 10, 5u << 19, &note);
            if (e.size > session.size()) {
                note = std::format("trimmed to its last session{}{}; the file holds {} from every session", note.empty() ? "" : ", ", note, MbText(e.size));
            }
            halcyonSession = addText(rendererLogName, std::move(text), e.size, note).bytes;
        } else {
            b.missing.push_back(rendererLogName);
        }
    }
    // The ASI loader's log: ours, or ME3Tweaks' LEBinkProxy's (whichever is there; both if both are).
    if (game) {
        std::error_code exists;
        bool const ours = fs::exists(logs / L"MEVRLoader.log", exists);
        bool const proxy = fs::exists(logs / L"bink2w64_proxy.log", exists);
        if (ours || !proxy) {
            addFile("logs/MEVRLoader.log", {logs / L"MEVRLoader.log"}, 0, 0);
        }
        if (proxy) {
            addFile("logs/bink2w64_proxy.log", {logs / L"bink2w64_proxy.log"}, 0, 0);
        }
        fs::path const launcherLog = layout.Full(paths::kLauncherLoaderLog);
        if (fs::exists(launcherLog, exists)) {
            addFile("logs/MEVRLauncherLoader.log", {launcherLog}, 0, 256u << 10);
        }
    } else {
        b.missing.push_back("logs/MEVRLoader.log");
    }
    if (addFile("logs/crash-breadcrumbs.txt", {local / L"crash-breadcrumbs.txt"}, 0, 0)) {
        b.files.back().note = "written " + FileTimeText(local / L"crash-breadcrumbs.txt");
    }
    if (addFile("logs/crash-breadcrumbs.prev.txt", {local / L"crash-breadcrumbs.prev.txt"}, 0, 0)) {
        b.files.back().note = "written " + FileTimeText(local / L"crash-breadcrumbs.prev.txt");
    }
    // A fault at quit (research/36 "The fault at quit"): kept apart, never the report's crash.
    if (addFile("logs/crash-exit.txt", {local / L"crash-exit.txt"}, 0, 0)) {
        b.files.back().note = "a fault while the game quit, written " + FileTimeText(local / L"crash-exit.txt");
    }
    addFile("logs/reflect-check.json", {local / L"reflect-check.json"}, 0, 0);

    // ---- Settings.
    // The player's calibration, one file for the three games since 2026-11-18 (research/25 section 17); redacted as the rest.
    if (std::error_code exists; fs::exists(local / L"calibration.ini", exists)) {
        addFile("settings/calibration.ini", {local / L"calibration.ini"}, 0, 0);
    }
    // The settings, one file for the three games since 2026-11-18 (research/25 section 20); the game's old file still comes
    // too (an older build's, and what is changed in it applies to that game).
    if (std::error_code exists; fs::exists(local / L"settings.ini", exists)) {
        addFile("settings/settings.ini", {local / L"settings.ini"}, 0, 0);
    }
    if (game) {
        addFile(modIniName, {layout.Full(p.modIni)}, 0, 0);
        addFile(rendererIniName, {layout.Full(p.rendererIni)}, 0, 0);
        addFile("settings/MEVR-install.json", {layout.ManifestFile()}, 0, 0);
        addText("system/folders.txt", Listing(layout), 0, "file names, sizes and dates");
    }

    // ---- The snapshot.
    if (options.snapshot) {
        fs::path newest;
        fs::file_time_type newestTime{};
        for (auto const& entry : fs::directory_iterator(local / L"snapshots", ec)) {
            if (entry.path().extension() == L".json") {
                auto const t = entry.last_write_time(ec);
                if (newest.empty() || t > newestTime) {
                    newest = entry.path();
                    newestTime = t;
                }
            }
        }
        if (newest.empty()) {
            b.missing.push_back("snapshot (none taken yet)");
        } else {
            std::wstring const stem = newest.stem().wstring();
            addFile("snapshot/" + detect::Utf8(newest.filename().wstring()), {newest}, 0, 0);
            for (wchar_t const* eye : {L"-left.png", L"-right.png"}) {
                fs::path png = newest.parent_path() / (stem + eye);
                if (options.worldEyes) {
                    std::wstring const name = png.filename().wstring();
                    fs::path const world = newest.parent_path() / (name.substr(0, name.size() - 4) + L"-world.png");
                    if (fs::is_regular_file(world, ec)) png = world;  // the paused game without the menu in front of it
                }
                if (auto bytes = ReadFile(png)) {
                    File f;
                    f.name = "snapshot/" + detect::Utf8(png.filename().wstring());
                    f.originalSize = bytes->size();
                    f.bytes = std::move(*bytes);
                    f.text = false;
                    f.note = "what that eye showed";
                    b.files.push_back(std::move(f));
                }
            }
        }
    }

    // ---- The newest frame-timing capture (plugin/PerfProbe: <stamp>-probe.json, -frames.csv, -ticks.csv).
    if (options.perf) {
        fs::path newest;
        fs::file_time_type newestTime{};
        for (auto const& entry : fs::directory_iterator(local / L"perf", ec)) {
            std::wstring const name = entry.path().filename().wstring();
            if (name.size() > 11 && name.compare(name.size() - 11, 11, L"-probe.json") == 0) {
                auto const t = entry.last_write_time(ec);
                if (newest.empty() || t > newestTime) {
                    newest = entry.path();
                    newestTime = t;
                }
            }
        }
        if (newest.empty()) {
            b.missing.push_back("perf (no frame-timing capture yet)");
        } else {
            std::wstring const name = newest.filename().wstring();
            std::wstring const stem = name.substr(0, name.size() - 11);
            for (wchar_t const* part : {L"-probe.json", L"-frames.csv", L"-ticks.csv", L"-calls.csv"}) {
                fs::path const file = newest.parent_path() / (stem + part);
                if (std::wstring_view(part) == L"-calls.csv" && !fs::is_regular_file(file, ec)) continue;  // older probes
                if (addFile("perf/" + detect::Utf8(file.filename().wstring()), {file}, 0, 0)) {
                    b.files.back().note = "frame timing, written " + FileTimeText(file);
                }
            }
        }
    }

    // ---- The moment: a report from the game's menu (research/100).
    for (File const& f : b.files) {
        if (f.name.rfind("snapshot/", 0) == 0 && f.name.size() > 5 && f.name.compare(f.name.size() - 5, 5, ".json") == 0) {
            b.moment = ParseMoment(f.bytes);
            b.moment.snapshot = f.name.substr(9);
        }
    }
    b.moment.description = redactor.Apply(options.description, &b.redactions);
    if (!options.recent.empty()) {
        if (auto bytes = ReadFile(options.recent)) {
            File f;
            f.name = "recording/recent.mevrrec";
            f.originalSize = bytes->size();
            // core/vr/PoseRecording's header: "MEVRREC\0", u32 version, u32 headerBytes, u32 frameBytes; each frame starts with
            // its time from the first frame (i64 ns).
            std::uint32_t headerBytes = 0, frameBytes = 0;
            if (bytes->size() >= 32 && bytes->compare(0, 7, "MEVRREC") == 0) {
                std::memcpy(&headerBytes, bytes->data() + 12, sizeof headerBytes);
                std::memcpy(&frameBytes, bytes->data() + 16, sizeof frameBytes);
            }
            if (frameBytes >= 8 && headerBytes >= 32 && bytes->size() >= headerBytes + frameBytes) {
                std::size_t const frames = (bytes->size() - headerBytes) / frameBytes;
                std::int64_t lastNs = 0;
                std::memcpy(&lastNs, bytes->data() + headerBytes + (frames - 1) * frameBytes, sizeof lastNs);
                b.moment.recentSeconds = static_cast<double>(lastNs) * 1e-9;
            }
            f.bytes = std::move(*bytes);
            f.text = false;
            f.note = "the head and controllers before the menu opened";
            b.files.push_back(std::move(f));
        } else {
            b.missing.push_back("recording/recent.mevrrec (the recent movements weren't saved)");
        }
    }
    // The last 30 s of frame timing (every report from the game, research/123): the file, and its verdict for REPORT.md.
    if (!options.recentFrames.empty()) {
        Excerpt e = ReadText(options.recentFrames);
        if (e.found && !e.locked) {
            if (auto const value = json::Parse(e.text)) {
                b.framesPace = value->String("pace");
                b.framesVerdict = value->String("verdict");
            }
            std::size_t const size = e.text.size();
            addText("perf/recent-frames.json", std::move(e.text), size, "the last 30 s of frame timing before the report");
        } else {
            b.missing.push_back("perf/recent-frames.json (the last 30 s of frame timing weren't saved)");
        }
    }
    // The scene's people before the menu opened (lane POSE1): the mod writes it as our menu opens while, or within 30 s after, a
    // conversation was held in the world in first person, and removes it when none was; only a fresh one (15 minutes) comes.
    if (!options.sceneTrail.empty()) {
        std::error_code trailError;
        if (fs::is_regular_file(options.sceneTrail, trailError)) {
            auto const written = fs::last_write_time(options.sceneTrail, trailError);
            bool const fresh = !trailError && fs::file_time_type::clock::now() - written < std::chrono::minutes(15);
            Excerpt e = ReadText(options.sceneTrail);
            if (fresh && e.found && !e.locked) {
                if (auto const value = json::Parse(e.text); value && value->Get("kind").IsString() &&
                    value->String("kind") == "mevr-scene-trail") {
                    b.moment.sceneTrailPeople = static_cast<int>(value->Get("people").Items().size());
                    b.moment.sceneTrailEvents = static_cast<int>(value->Get("events").Items().size());
                    for (json::Value const& ev : value->Get("events").Items()) {
                        if (ev.String("what") == "pose-jump") ++b.moment.sceneTrailJumps;
                    }
                }
                std::size_t const size = e.text.size();
                addText("scene/scene-trail.json", std::move(e.text), size,
                    "the scene's people before the menu opened, written " + FileTimeText(options.sceneTrail));
            }
        }
    }

    // ---- What it says. (The pointers above may have moved with the vector: find the files by name.)
    auto text = [&](std::string_view name) -> std::string_view {
        for (File const& f : b.files) {
            if (f.name == name) {
                return f.bytes;
            }
        }
        return {};
    };
    b.problems = ExtractProblems(text(modLogName));
    b.previousProblems = ExtractProblems(text(modPrevLogName), 8);
    b.rendererProblems = ExtractRendererProblems(halcyonSession);
    b.crash = ParseCrash(text("logs/crash-breadcrumbs.txt"));
    if (b.crash.present) {
        // The crash's session wrote its log (LE1MEVR.prev.log once the game started again) until it crashed: breadcrumbs
        // older than that log's end are from a session before the last two.
        auto const crashTime = report_marks::Modified(local / L"crash-breadcrumbs.txt");
        auto const prevTime = report_marks::Modified(game ? logs / (modName + L".prev.log") : local / (modName + L".prev.log"));
        using namespace std::chrono_literals;
        b.crash.stale = crashTime && prevTime && *crashTime + 60s < *prevTime;
        // crash-breadcrumbs.txt is the three games' one file: a crash in another game's exe isn't this report's problem
        // (2026-11-29: an ME3 crash from the day before headed every ME1 and ME2 report).
        if (OtherGamesCrash(b.crash, spec.exe)) b.crash.stale = true;
    }
    b.facts = ReadLogFacts(text(modLogName).empty() ? text(modPrevLogName) : text(modLogName), halcyonSession);
    b.diffs = !text("settings/settings.ini").empty() ? DiffSharedSettings(text("settings/settings.ini"), options.game)
                                                     : DiffModIni(text(modIniName), options.game);
    if (options.game == GameId::LE1) {  // the sequels' renderer keeps another file ([VR] keys, no profiles): in the zip as it is
        for (SettingDiff& d : DiffHalcyonIni(text("settings/MELEVR.ini"), ini::HalcyonReleaseIni())) {
            if (!text("settings/MELEVR.ini").empty()) {
                b.diffs.push_back(std::move(d));
            }
        }
    }

    // ---- The system.
    System& s = b.system;
    s.setupVersion = std::format("{} (commit {})", updates::kVersion, BuildCommit());
    if (auto const value = json::Parse(text("settings/MEVR-install.json"))) {
        s.installedVersion = value->String("modVersion");
        if (std::string const at = value->String("installedAt"); !at.empty()) {
            s.installedVersion += ", installed " + at;
        }
        std::string const loader = value->String("loader");
        if (!loader.empty()) {
            s.installedVersion += ", loader " + loader;
        }
    }
    LogFacts const& f = b.facts;
    if (!f.modVersion.empty()) {
        s.runningMod = f.modVersion + (f.modBuild.empty() ? "" : " (" + f.modBuild + ")");
    }
    if (game) {
        auto const executable = layout.Full(p.exe);
        auto const v = detect::FileVersion(executable);
        s.gameVersion = (v ? v->ToString() : std::string("unknown")) +
            (detect::CheckVersion(executable, layout.game, v) == detect::VersionCheck::Supported ? " (supported)" : " (unrecognized build)");
        s.store = options.store.empty() ? StoreFor(options.gameRoot) : options.store;
    }
    s.windows = WindowsVersion();
    Gpu(s);
    detect::XrRuntime const xr = detect::ActiveRuntime();
    s.xrRuntime = xr.kind.empty() ? std::string("none active") : xr.kind + (xr.name.empty() || xr.name == xr.kind ? "" : " (" + xr.name + ")");
    s.headset = f.headsetSystem.empty() ? std::string() : f.headsetSystem + (f.xrRuntime.empty() ? "" : " on " + f.xrRuntime);
    s.controllers = f.interactionProfile;
    s.colourProfile = f.colourProfile;
    if (!f.eyeSize.empty()) {
        s.resolution = "headset " + f.eyeSize + " per eye" + (f.renderSize.empty() ? "" : "; rendering " + f.renderSize);
    } else if (std::string_view const melevr = text("settings/MELEVR.ini"); options.game == GameId::LE1 && !melevr.empty()) {
        std::string const active = "profile:" + ini::Get(melevr, "active", "profile").value_or("Default");
        auto const x = ini::Get(melevr, active, "sfr2ResX");
        auto const y = ini::Get(melevr, active, "sfr2ResY");
        if (x && y) {
            s.resolution = "stereo target " + *x + "x" + *y + " (MELEVR.ini; no VR session in the log)";
        }
    } else if (std::string_view const sequel = text(rendererIniName); options.game != GameId::LE1 && !sequel.empty()) {
        // No key: the renderer's code default (ME3's 3072x2216, GameSpec::rendererDefaultW/H).
        auto const orDefault = [](std::optional<std::string> v, int fallback) {
            return v || fallback <= 0 ? v : std::optional<std::string>(std::to_string(fallback));
        };
        auto const w = orDefault(ini::Get(sequel, "VR", "RenderW"), spec.rendererDefaultW);
        auto const h = orDefault(ini::Get(sequel, "VR", "RenderH"), spec.rendererDefaultH);
        if (w && h) {
            s.resolution = "render size " + *w + "x" + *h + " for both eyes (" + spec.rendererIni + "; no VR session in the log)";
        }
    }
    // The summary's own fields pass the redactor too (a GPU or runtime name never holds a user name, but cheap to be sure).
    for (std::string* field : {&s.runningMod, &s.installedVersion, &s.gameVersion, &s.store, &s.windows, &s.gpu, &s.gpuDriver, &s.xrRuntime,
             &s.headset, &s.controllers, &s.colourProfile, &s.resolution}) {
        *field = redactor.Apply(*field, &b.redactions);
    }
    return b;
}

Result Write(Bundle& bundle, Options const& options) {
    Result r;
    fs::path const local = options.localData.empty() ? LocalDataDir() : options.localData;
    std::time_t const t = options.now != 0 ? static_cast<std::time_t>(options.now) : std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    std::string const stamp = std::format("{:04}-{:02}-{:02}-{:02}{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);

    Redactor const redactor = Redactor::ForThisMachine();
    bundle.reportMd = redactor.Apply(BuildReportMd(bundle), &bundle.redactions);
    if (options.noZip) {
        r.ok = true;
        r.folder = "inbox";
        if (!local.empty()) report_marks::Touch(report_marks::LastMark(local), "kept in the inbox");
        if (!options.deferResult) WriteResult(bundle, r, options, nullptr);
        return r;
    }
    zip::Writer writer(static_cast<std::int64_t>(t));
    writer.Add("REPORT.md", bundle.reportMd);
    for (File const& f : bundle.files) {
        writer.Add(f.name, f.bytes);
    }
    std::string const& archive = writer.Finish();

    std::vector<std::pair<fs::path, std::string>> folders;
    if (!options.outputDir.empty()) {
        folders.emplace_back(options.outputDir, detect::Utf8(options.outputDir.wstring()));
    } else {
        if (auto const desktop = KnownFolder(FOLDERID_Desktop)) {
            folders.emplace_back(*desktop, "Desktop");
        }
        if (auto const documents = KnownFolder(FOLDERID_Documents)) {
            folders.emplace_back(*documents, "Documents");
        }
        if (!local.empty()) {
            folders.emplace_back(local / L"reports", detect::Utf8((local / L"reports").wstring()));
        }
    }
    std::error_code ec;
    for (auto const& [folder, label] : folders) {
        fs::create_directories(folder, ec);
        fs::path file = folder / detect::Wide("MEVR-report-" + stamp + ".zip");
        for (int n = 2; fs::exists(file, ec) && n < 100; ++n) {
            file = folder / detect::Wide(std::format("MEVR-report-{}-{}.zip", stamp, n));
        }
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out.write(archive.data(), static_cast<std::streamsize>(archive.size()));
        out.close();
        if (out) {
            r.ok = true;
            r.zip = file;
            r.folder = label;
            r.bytes = archive.size();
            break;
        }
        fs::remove(file, ec);
        r.error = "couldn't write to " + label;
    }
    // Only the newest few reports stay where the game's menu writes them (research/100: considerate of the player's disk).
    if (r.ok && options.keepNewest > 0) {
        std::vector<fs::path> zips;
        for (auto const& entry : fs::directory_iterator(r.zip.parent_path(), ec)) {
            if (entry.is_regular_file(ec) && entry.path() != r.zip) zips.push_back(entry.path());
        }
        for (fs::path const& old : OldReports(std::move(zips), options.keepNewest - 1)) {
            fs::remove(old, ec);
        }
    }
    if (!local.empty() && r.ok) {
        report_marks::Touch(report_marks::LastMark(local), detect::Utf8(r.zip.filename().wstring()));
    }
    if (!options.deferResult) {
        WriteResult(bundle, r, options, nullptr);
    }
    return r;
}

void WriteResult(Bundle const& bundle, Result const& r, Options const& options, Sent const* sent) {
    fs::path const local = options.localData.empty() ? LocalDataDir() : options.localData;
    if (local.empty()) {
        return;
    }
    json::Value result = json::Value::Object();
    result["ok"] = r.ok;
    result["name"] = r.ok ? detect::Utf8(r.zip.filename().wstring()) : std::string();
    result["folder"] = r.folder;
    result["path"] = r.ok ? detect::Utf8(r.zip.wstring()) : std::string();
    result["error"] = r.error;
    result["time"] = NowIso();
    result["redactions"] = bundle.redactions.Total();
    if (sent != nullptr && !sent->inbox.empty()) {
        result["inbox"] = sent->inbox;
    } else if (sent != nullptr) {
        result["sent"] = sent->ok;
        result["issue"] = static_cast<std::uint64_t>(sent->issue > 0 ? sent->issue : 0);
        result["issueUrl"] = sent->url;
        result["sendError"] = sent->error;
    }
    std::error_code ec;
    fs::create_directories(local, ec);
    WriteFileAtomic(report_marks::ResultFile(local), json::Write(result));
}

Result CreateReport(Options const& options) {
    Bundle bundle = Collect(options);
    return Write(bundle, options);
}

} // namespace mevr::install::report
