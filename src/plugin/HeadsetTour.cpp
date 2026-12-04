// SPDX-License-Identifier: MIT
#include "plugin/HeadsetTour.hpp"

#include "plugin/Renderer.hpp"

#include "core/DevChannels.hpp"
#include "core/Ini.hpp"
#include "core/Log.hpp"

#include <Windows.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <thread>

namespace mevr::host::headset_tour {
namespace {

namespace fs = std::filesystem;
namespace tour = vr::headset_tour;

constexpr ULONGLONG kReadEveryMs = 1000;

struct State {
    ULONGLONG nextReadMs = 0;
    View view;
    std::int64_t shownSeq = -1;     // the stop last logged
    std::int64_t answeredSeq = -1;  // the stop whose answer is written
    std::string answeredId;
    std::string lastError;          // logged once each time it changes
};
State g;

fs::path TourDir() {
    wchar_t buffer[MAX_PATH]{};
    DWORD const n = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    return n > 0 && n < MAX_PATH ? fs::path(buffer) / L"MEVR" / L"tour" : fs::path();
}

double UnixNow() {
    using namespace std::chrono;
    return static_cast<double>(duration_cast<seconds>(system_clock::now().time_since_epoch()).count());
}

// The whole of a small file another process may be rewriting (the driver moves a new one over it), or "".
std::string ReadSmallFile(fs::path const& path) {
    std::string text;
    HANDLE const h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return text;
    }
    LARGE_INTEGER size{};
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart <= 64 * 1024) {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD read = 0;
        if (!ReadFile(h, text.data(), static_cast<DWORD>(text.size()), &read, nullptr)) {
            read = 0;
        }
        text.resize(read);
    }
    CloseHandle(h);
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) {
        text.erase(0, 3);  // PowerShell's UTF-8 with a mark
    }
    return text;
}

bool DriverAlive(std::uint32_t pid) {
    if (pid == 0) {
        return true;  // not named: the heartbeat alone
    }
    HANDLE const h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h == nullptr) {
        return GetLastError() == ERROR_ACCESS_DENIED;  // there, but not ours to open
    }
    DWORD code = 0;
    bool const alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
}

void NoteError(std::string const& error) {
    if (error != g.lastError) {
        g.lastError = error;
        if (!error.empty()) {
            log::Warn("headset tour: {}", error);
        }
    }
}

void Read() {
    View next;
    fs::path const dir = TourDir();
    if (dir.empty() || !dev_channels::Allowed(fs::path(mevr::host::SettingsPath()))) {
        g.view = next;
        return;
    }
    std::error_code ec;
    fs::path const file = dir / L"stop.json";
    if (!fs::exists(file, ec)) {
        if (g.view.on) {
            log::Info("headset tour: stop.json is gone: the tour ended");
        }
        g.view = next;
        NoteError("");
        return;
    }
    std::string error;
    std::optional<tour::Stop> const stop = tour::ParseStop(ReadSmallFile(file), &error);
    if (!stop) {
        // Half a file can't be read (the driver writes a temporary file and moves it over): the last stop stays a second,
        // and only while it is still fresh.
        NoteError("stop.json: " + error);
        g.view.on = g.view.on && tour::Fresh(g.view.stop, UnixNow()) && DriverAlive(g.view.stop.pid);
        return;
    }
    NoteError("");
    next.stop = *stop;
    next.on = tour::Fresh(*stop, UnixNow()) && DriverAlive(stop->pid);
    next.answered = next.on && stop->seq == g.answeredSeq && stop->id == g.answeredId;
    if (next.on && stop->seq != g.shownSeq) {
        g.shownSeq = stop->seq;
        log::Info("headset tour: {} ({}): {} {}, {}", tour::Progress(*stop), stop->id, stop->game, stop->key, stop->state);
    } else if (!next.on && g.view.on) {
        log::Info("headset tour: the driver stopped (its heartbeat {:.0f} s old, process {} {})", UnixNow() - stop->heartbeat, stop->pid,
            DriverAlive(stop->pid) ? "running" : "gone");
    }
    g.view = next;
}

}  // namespace

View Current() {
    ULONGLONG const now = GetTickCount64();
    if (now >= g.nextReadMs) {
        g.nextReadMs = now + kReadEveryMs;
        Read();
    }
    return g.view;
}

bool Answer(tour::Answer answer, bool report, std::string& message) {
    g.nextReadMs = 0;  // the latest stop, not one a second old
    View const view = Current();
    if (!view.on) {
        message = "No tour is running.";
        return false;
    }
    if (view.answered) {
        message = "This stop is answered: the next one is on its way.";
        return false;
    }
    fs::path const dir = TourDir();
    std::string const text = tour::AnswerJson(view.stop, answer, report, UnixNow());
    g.answeredSeq = view.stop.seq;
    g.answeredId = view.stop.id;
    g.view.answered = true;
    message = std::format("{}: {}. The tour goes on in a moment.", tour::Progress(view.stop), tour::Label(answer));
    log::Info("headset tour: {} ({}, seq {}): {}{}", tour::Progress(view.stop), view.stop.id, view.stop.seq, tour::Name(answer),
        report ? " with a tagged report" : "");
    // The file off the render thread: a file just written is busy now and then (antivirus,
    // docs/knowledge/gotchas/fresh-file-busy-for-a-moment), so the move is tried a few times.
    std::thread([dir, text] {
        std::error_code ec;
        fs::create_directories(dir, ec);
        fs::path const temp = dir / std::format(L"answer.{}.tmp", GetCurrentProcessId());
        fs::path const file = dir / L"answer.json";
        HANDLE const h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            log::Warn("headset tour: couldn't write {} (error {})", ini::Utf8(temp), GetLastError());
            return;
        }
        DWORD written = 0;
        bool const ok = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size();
        CloseHandle(h);
        if (!ok) {
            DeleteFileW(temp.c_str());
            log::Warn("headset tour: couldn't write the answer");
            return;
        }
        for (int attempt = 0;; ++attempt) {
            if (MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                return;
            }
            DWORD const error = GetLastError();
            if (attempt >= 8 || (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION)) {
                DeleteFileW(temp.c_str());
                log::Warn("headset tour: couldn't move the answer into place (error {})", error);
                return;
            }
            Sleep(25);
        }
    }).detach();
    return true;
}

} // namespace mevr::host::headset_tour
