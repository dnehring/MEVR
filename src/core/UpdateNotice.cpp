// SPDX-License-Identifier: MIT
#include "core/UpdateNotice.hpp"

#include "core/Json.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace mevr::update_notice {

namespace {

std::vector<long> Parts(std::string_view v) {
    if (!v.empty() && (v.front() == 'v' || v.front() == 'V')) {
        v.remove_prefix(1);
    }
    v = v.substr(0, v.find_first_of("-+ "));
    std::vector<long> parts;
    std::size_t start = 0;
    while (start <= v.size()) {
        std::size_t const dot = v.find('.', start);
        std::string const piece(v.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start));
        parts.push_back(std::strtol(piece.c_str(), nullptr, 10));
        if (dot == std::string_view::npos) {
            break;
        }
        start = dot + 1;
    }
    while (!parts.empty() && parts.back() == 0) {
        parts.pop_back();
    }
    return parts;
}

std::string_view Bare(std::string_view version) {
    if (!version.empty() && (version.front() == 'v' || version.front() == 'V')) {
        version.remove_prefix(1);
    }
    return version;
}

} // namespace

int CompareVersions(std::string_view a, std::string_view b) {
    std::vector<long> const x = Parts(a);
    std::vector<long> const y = Parts(b);
    for (std::size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
        long const p = i < x.size() ? x[i] : 0;
        long const q = i < y.size() ? y[i] : 0;
        if (p != q) {
            return p < q ? -1 : 1;
        }
    }
    return 0;
}

std::string Write(Notice const& notice) {
    json::Value v = json::Value::Object();
    v["checked"] = static_cast<std::int64_t>(notice.checked);
    v["latest"] = notice.latest;
    v["page"] = notice.page;
    return json::Write(v);
}

std::optional<Notice> Read(std::string_view text) {
    std::optional<json::Value> const v = json::Parse(text);
    if (!v || !v->IsObject()) {
        return std::nullopt;
    }
    Notice notice;
    notice.checked = static_cast<std::int64_t>(v->Number("checked"));
    notice.latest = v->String("latest");
    notice.page = v->String("page");
    return notice;
}

std::string MenuLine(Notice const& notice, std::string_view running) {
    if (notice.latest.empty() || running.empty() || CompareVersions(notice.latest, running) <= 0) {
        return {};
    }
    return "MEVR " + std::string(Bare(notice.latest)) + " is out: quit the game and open MEVR Setup to update";
}

} // namespace mevr::update_notice
