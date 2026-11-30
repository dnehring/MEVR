// SPDX-License-Identifier: MIT
#include "core/vr/SceneTrailRing.hpp"

#include <algorithm>
#include <cwctype>
#include <format>
#include <system_error>
#include <vector>

namespace mevr::vr::scene_trail_ring {

bool Wanted(std::wstring_view reportMode, bool requestsAllowed) {
    std::wstring mode(reportMode);
    for (wchar_t& c : mode) c = static_cast<wchar_t>(std::towlower(c));
    while (!mode.empty() && std::iswspace(mode.back())) mode.pop_back();
    while (!mode.empty() && std::iswspace(mode.front())) mode.erase(mode.begin());
    return requestsAllowed || mode == L"local";
}

std::wstring FileName(int year, int month, int day, int hour, int minute, int second, int millisecond, std::string_view scene) {
    std::wstring key;
    for (char c : scene) {
        char const l = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '_') key.push_back(static_cast<wchar_t>(l));
        if (key.size() >= 80) break;
    }
    if (key.empty()) key = L"scene";
    return std::format(L"{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}-{}.json", year, month, day, hour, minute, second, millisecond, key);
}

bool IsRingFile(std::wstring_view name) {
    // 8 digits, '-', 6 digits, '-', 3 digits, '-', a key, ".json"
    constexpr std::size_t kHead = 8 + 1 + 6 + 1 + 3 + 1;
    if (name.size() < kHead + 1 + 5 || !name.ends_with(L".json")) return false;
    for (std::size_t i = 0; i < kHead; ++i) {
        bool const dash = i == 8 || i == 15 || i == 19;
        if (dash ? name[i] != L'-' : (name[i] < L'0' || name[i] > L'9')) return false;
    }
    return true;
}

std::size_t Prune(std::filesystem::path const& dir, std::size_t keep) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return 0;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec) && IsRingFile(it->path().filename().wstring())) files.push_back(it->path());
    }
    if (files.size() <= keep) return 0;
    std::sort(files.begin(), files.end(), [](auto const& a, auto const& b) { return a.filename().wstring() < b.filename().wstring(); });
    std::size_t removed = 0;
    for (std::size_t i = 0; i + keep < files.size(); ++i) {
        if (std::filesystem::remove(files[i], ec)) ++removed;
    }
    return removed;
}

}  // namespace mevr::vr::scene_trail_ring
