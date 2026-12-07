// SPDX-License-Identifier: MIT
#include "plugin/ReportRequest.hpp"

#include "core/Json.hpp"
#include "core/Log.hpp"
#include "install/ReportMarks.hpp"
#include "plugin/TestLoop.hpp"
#include "core/DevChannels.hpp"
#include "core/vr/SettingsFile.hpp"
#include "plugin/Renderer.hpp"
#if defined(MEVR_WITH_PERF_PROBE)
#include "plugin/RecentFrames.hpp"
#endif

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <format>
#include <iterator>
#include <random>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

namespace mevr::host::report_request {
namespace {

namespace fs = std::filesystem;
namespace marks = install::report_marks;

fs::path AsiDir() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&StatusText), &self);
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(self, path, MAX_PATH);
    return fs::path(path).parent_path();
}

std::mutex gMutex;
std::atomic<bool> gStarting{false};
std::string gStatus;             // what the menu shows
marks::Time gRequestedAt{};      // the result must be newer than this to be ours
bool gWaiting = false;           // a request is out and its result hasn't come
ULONGLONG gNextRead = 0;
bool gOffer = false;
ULONGLONG gNextOffer = 0;
bool gMenuReport = false;        // the request out is the menu's bug report (its result reads differently)

std::string Utf8(fs::path const& path) {
    std::wstring const w = path.wstring();
    int const n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

} // namespace

void Start(BugReport const& report, bool menuReport, std::string& message);

void Request(bool snapshot, bool perf, std::string& message) {
    BugReport report;
    report.snapshot = snapshot;
    report.perf = perf;
    report.recent = false;
    report.issueAfterGame = false;
    report.description.clear();
    Start(report, false, message);
}

void Request(BugReport const& report, std::string& message) {
    Start(report, true, message);
}

void Start(BugReport const& report, bool menuReport, std::string& message) {
    if (gStarting.exchange(true)) {
        message = "A report is already being started.";
        return;
    }
    fs::path const setup = AsiDir() / L"MEVR-Setup.exe";
    std::error_code ec;
    bool const haveSetup = fs::exists(setup, ec);
    {
        std::lock_guard const lock(gMutex);
        gRequestedAt = marks::Time::clock::now();
        gWaiting = haveSetup;
        gMenuReport = menuReport;
        gStatus = haveSetup ? (menuReport ? "Saving the moment and writing the report in the background..." : "Writing the report in the background...")
                            : "MEVR Setup isn't in the game's ASI folder: after the game, run MEVR Setup and it opens on Report a problem.";
        message = gStatus;
    }
    // The file and the process start off the render thread: a few milliseconds, but never in a frame. A menu report first
    // waits here (never in a frame) for its snapshot and the movements' copy.
    std::thread([report, menuReport, setup, haveSetup] {
        fs::path const local = marks::LocalData();
        std::error_code ec;
        fs::create_directories(local, ec);
        bool snapshot = report.snapshot;
        std::string recent;
        if (menuReport) {
            if (report.snapshot) {
                std::string const before = testloop::GetStatus().lastSnapshot;
                testloop::SnapshotRequest shot;
                shot.tag = "report";
                shot.trigger = "bug report";
                testloop::RequestSnapshot(shot);
                bool taken = false;
                for (int i = 0; i < 100 && !taken; ++i) {  // 10 s: the eyes are converted and written on the snapshot worker
                    Sleep(100);
                    taken = testloop::GetStatus().lastSnapshot != before;
                }
                snapshot = taken;
                if (!taken) log::Warn("report: the snapshot wasn't written within 10 s; the report goes without it");
            }
            if (report.recent) {
                fs::path const file = local / L"reports" / L"recent.mevrrec";
                fs::create_directories(file.parent_path(), ec);
                if (testloop::SaveRecent(file)) recent = Utf8(file);
            }
        }
        // Every report: the last 30 s of frame timing and who set the pace (plugin/RecentFrames, research/123).
        std::string recentFrames;
#if defined(MEVR_WITH_PERF_PROBE)
        {
            fs::path const file = local / L"reports" / L"recent-frames.json";
            fs::create_directories(file.parent_path(), ec);
            std::string verdict;
            if (recent_frames::Save(file, &verdict)) {
                recentFrames = Utf8(file);
                log::Info("report: the last 30 s of frame timing: {}", verdict);
            } else {
                log::Warn("report: the last 30 s of frame timing couldn't be written");
            }
        }
#endif
        json::Value request = json::Value::Object();
        request["snapshot"] = snapshot;
        request["recentFrames"] = recentFrames;
        request["perf"] = report.perf;
        request["pid"] = static_cast<std::uint64_t>(GetCurrentProcessId());
        if (menuReport) {
            request["menuReport"] = true;
            request["description"] = report.description;
            request["recent"] = recent;
            request["issueAfterGame"] = report.issueAfterGame;
            if (report.local) {
                request["local"] = true;
            } else if (report.send && !report.relay.empty()) {
                request["send"] = true;
                request["relay"] = report.relay;
                request["install"] = report.install;
            }
        }
        {
            std::ofstream out(marks::RequestFile(local), std::ios::binary | std::ios::trunc);
            out << json::Write(request);
        }
        if (haveSetup) {
            // --game: the Win64 folder (the setup finds the game root above it).
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring command = L"\"" + setup.wstring() + L"\" --report --from-game --game \"" + fs::path(exe).parent_path().wstring() + L"\"";
            STARTUPINFOW startup{};
            startup.cb = sizeof startup;
            PROCESS_INFORMATION process{};
            if (CreateProcessW(setup.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS | BELOW_NORMAL_PRIORITY_CLASS,
                    nullptr, setup.parent_path().c_str(), &startup, &process)) {
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
                log::Info("report: started MEVR Setup --report (snapshot {}, frame timing {}{})", snapshot, report.perf,
                    menuReport ? std::format(", the menu's bug report: recent movements {}, {} characters described", !recent.empty(), report.description.size())
                               : std::string());
            } else {
                DWORD const error = GetLastError();
                log::Warn("report: couldn't start MEVR Setup (error {}); the request waits for its next start", error);
                std::lock_guard const lock(gMutex);
                gWaiting = false;
                gStatus = "Couldn't start MEVR Setup: after the game, run it and it opens on Report a problem.";
            }
        } else {
            log::Info("report: requested; no MEVR Setup in the ASI folder, so it waits for the setup's next start");
        }
        gStarting = false;
    }).detach();
}

std::string StatusText() {
    std::lock_guard const lock(gMutex);
    ULONGLONG const now = GetTickCount64();
    if (!gWaiting || now < gNextRead) {
        return gStatus;
    }
    gNextRead = now + 1000;
    fs::path const local = marks::LocalData();
    auto const written = marks::Modified(marks::ResultFile(local));
    if (!written || *written < gRequestedAt) {
        return gStatus;
    }
    std::ifstream in(marks::ResultFile(local), std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    auto const result = json::Parse(s.str());
    if (!result) {
        return gStatus;  // still being written
    }
    gWaiting = false;
    if (result->Bool("ok") && gMenuReport && !result->String("inbox").empty()) {
        std::string const folder = result->String("inbox");
        gStatus = "Kept on this PC for your agents (development mode): reports\\inbox\\" + folder.substr(folder.find_last_of("\\/") + 1) +
                  ". Nothing was sent.";
        gOffer = false;
    } else if (result->Bool("ok") && gMenuReport && result->Bool("sent")) {
        gStatus = std::format("Filed as issue #{}. Thank you! The developers can see the report; you don't need to do anything more.",
            static_cast<long long>(result->Number("issue")));
        gOffer = false;
    } else if (result->Bool("ok") && gMenuReport && result->Has("sent")) {
        gStatus = "Saved, but it couldn't be sent (" + result->String("sendError", "no answer") +
                  "). After the game the issue page opens, filled in, with the report's folder beside it.";
        gOffer = false;
    } else if (result->Bool("ok") && gMenuReport) {
        gStatus = "Saved: " + result->String("name") + ". After the game the issue page opens, filled in, with the report's folder beside "
                  "it to attach the zip. Nothing was sent.";
        gOffer = false;
    } else if (result->Bool("ok")) {
        gStatus = "Saved to " + (result->String("folder") == "Desktop" ? std::string("the Desktop") : result->String("folder")) + ": " +
                  result->String("name") + ". Open it after the game: nothing was sent.";
        gOffer = false;
    } else {
        gStatus = "The report wasn't saved: " + result->String("error", "unknown error") + ". MEVR Setup > Report a problem can try again.";
    }
    log::Info("report: {}", gStatus);
    return gStatus;
}

// ---- Send's settings (research/101) -------------------------------------------------------------------------------------

// The deployed relay (services/report-relay, the Vercel project mevr-reports, live since 2026-11-29: issue #2 was its test).
constexpr wchar_t kReportRelay[] = L"https://mevr-reports-daniel-nehrings-projects.vercel.app/api/report";

namespace {
std::wstring ReportSetting(wchar_t const* key, wchar_t const* fallback) {
    std::wstring const& path = mevr::host::SettingsPath();
    if (path.empty()) return fallback;
    wchar_t text[512]{};
    vr::settings_file::String(L"Report", key, fallback, text, static_cast<DWORD>(std::size(text)), path.c_str());
    return text;
}
}  // namespace

std::string RelayUrl() {
    std::wstring const url = ReportSetting(L"relay", kReportRelay);
    if (url.empty() || url == L"off" || url.rfind(L"https://", 0) != 0) return {};
    return Utf8(fs::path(url));
}

std::string InstallId() {
    std::wstring id = ReportSetting(L"install", L"");
    if (id.size() < 16) {
        std::random_device random;
        static constexpr wchar_t kDigits[] = L"0123456789abcdefghijklmnopqrstuvwxyz";
        id.clear();
        for (int i = 0; i < 24; ++i) id += kDigits[random() % 36];
        std::wstring const& path = mevr::host::SettingsPath();
        if (!path.empty()) vr::settings_file::Write(L"Report", L"install", id.c_str(), path.c_str());
    }
    return Utf8(fs::path(id));
}

bool LocalReports() {
    return dev_channels::kDevelopmentBuild || ReportSetting(L"mode", L"") == L"local";
}

bool SendAccepted() {
    return ReportSetting(L"sendAccepted", L"0") == L"1";
}

void AcceptSend() {
    std::wstring const& path = mevr::host::SettingsPath();
    if (!path.empty()) vr::settings_file::Write(L"Report", L"sendAccepted", L"1", path.c_str());
    log::Info("report: the player accepted sending reports ([Report] sendAccepted = 1)");
}

bool CrashOffer() {
    std::lock_guard const lock(gMutex);
    ULONGLONG const now = GetTickCount64();
    if (now >= gNextOffer) {
        gNextOffer = now + 2000;
        gOffer = !gWaiting && marks::CrashOffer(marks::LocalData());
    }
    return gOffer;
}

void DismissCrash() {
    {
        std::lock_guard const lock(gMutex);
        gOffer = false;
        gNextOffer = GetTickCount64() + 2000;
    }
    std::thread([] { marks::Touch(marks::DismissedMark(marks::LocalData()), "dismissed in the game's menu"); }).detach();
    log::Info("report: the crash offer was dismissed");
}

} // namespace mevr::host::report_request
