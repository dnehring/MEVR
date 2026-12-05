// SPDX-License-Identifier: GPL-3.0-only
#include "logger.h"
#include "../MevrLogRotate.h"  // [MEVR]

#include <ShlObj.h>

#include <cstdio>
#include <share.h>  // [MEVR] _SH_DENYWR
#include <atomic>
#include <mutex>
#include <string>

// Logger. The log lives in %LOCALAPPDATA%\MELE2VR, matching ME1 VR's convention: AppData\Local is
// hidden by default in Explorer, writable without admin, and outside the game tree, so a Steam
// verify cannot wipe it and it never clutters the game folder. Falls back to the dll's own
// folder if LOCALAPPDATA is somehow unset.

namespace
{
std::mutex g_mutex;

std::wstring OwnModuleDir()
{
    wchar_t path[MAX_PATH] = {};
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&OwnModuleDir), &self) != 0 &&
        GetModuleFileNameW(self, path, MAX_PATH) != 0)
    {
        std::wstring full(path);
        const size_t slash = full.find_last_of(L'\\');
        if (slash != std::wstring::npos) return full.substr(0, slash);
    }
    return L".";
}

std::wstring BaseDir()
{
    wchar_t local[MAX_PATH] = {};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (len > 0 && len < MAX_PATH)
    {
        std::wstring folder = std::wstring(local, len) + L"\\MELE2VR";
        CreateDirectoryW(folder.c_str(), nullptr);   // harmless if it already exists
        const DWORD attr = GetFileAttributesW(folder.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) return folder;
    }
    return OwnModuleDir();
}

void EnsureDir(const std::wstring& dir) noexcept
{
    CreateDirectoryW(dir.c_str(), nullptr);
}
}

namespace ME2VR::Log
{
std::wstring LogPath()
{
    return BaseDir() + L"\\MELE2VR_Log.txt";
}

std::string WideToUtf8(const std::wstring& text)
{
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        out.data(), needed, nullptr, nullptr);
    return out;
}

std::atomic_bool g_diagnostics{false};

// Tags that exist to investigate the renderer, not to tell anyone what happened. They are per-frame or
// per-draw and would bury the useful lines (one session was 24k ME2DISC entries). Suppressed unless
// diagnostics are on. Anything not listed here still gets through, so a new message is visible by
// default rather than silently lost.
const char* const kDiagnosticTags[] = {
    "ME2DISC", "VEHDIAG", "VEHAIM", "OBJPANEL", "OBJCIRC", "DISPQ", "SFRDIAG", "UIGATE", "AERPACE2",
    "EYETAG2", "UIRATIO2", "UIRATIO", "GAMEUIQ", "FOVEXIT", "UIGHOST", "PANELCENSUS", "HUDDISC",
    "FILLSRC", "POSETAG", "INVMAT", "SFRCONV", "MOVEFIX", "FPSTORM", "DECOUPLE", "ME2WPN", "CINEXCL",
    "XRAPI", "DIBR", "SFR", "ME2FP", "ME2PW", "HUDGRP", "OBJTEXT", "CINEUI", "VRCINE",
};

bool IsDiagnosticLine(const std::string& line) noexcept
{
    // A line can carry more than one tag ("[ME2XR] [EYETAG2] ..."), so check them all.
    for (const char* tag : kDiagnosticTags)
    {
        std::string needle = "[";
        needle += tag;
        needle += "]";
        if (line.find(needle) != std::string::npos) return true;
    }
    return false;
}

void Line(const std::string& line) noexcept
{
    if (!g_diagnostics.load(std::memory_order_relaxed) && IsDiagnosticLine(line)) return;
    try
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        // [MEVR] research/111: the folder resolved and the file opened once, as ME3's logger does (every line used to
        // create the folder, look its attributes up twice and open and close the file, mostly on the render thread).
        static std::wstring s_path;
        static FILE* s_file = nullptr;
        if (s_path.empty())
        {
            EnsureDir(BaseDir());
            s_path = LogPath();
        }
        // [MEVR] each launch starts a fresh MELE2VR_Log.txt and keeps the one before as MELE2VR_Log.prev.txt; a launch's
        // file past 32 MB moves there too (src/halcyon/MevrLogRotate.h, research/100 section 5).
        static mevr_log_rotate::SessionBudget s_budget;
        static bool s_opened = false;
        if (!s_opened || s_budget.Full())
        {
            if (s_file != nullptr)
            {
                fclose(s_file);
                s_file = nullptr;
            }
            s_opened = true;
            mevr_log_rotate::MoveToPrevious(s_path);
            s_budget.Opened(mevr_log_rotate::FileBytes(s_path));
        }
        if (s_file == nullptr) s_file = _wfsopen(s_path.c_str(), L"ab", _SH_DENYWR);
        if (s_file != nullptr)
        {
            SYSTEMTIME st = {};
            GetLocalTime(&st);
            const int written = fprintf_s(s_file,
                      "%04u-%02u-%02u %02u:%02u:%02u.%03u | %s\r\n",
                      st.wYear, st.wMonth, st.wDay,
                      st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                      line.c_str());
            fflush(s_file);
            if (written > 0) s_budget.Wrote(static_cast<unsigned long long>(written));
        }
        if (IsDebuggerPresent()) OutputDebugStringA((line + "\r\n").c_str());
    }
    catch (...)
    {
    }
}

void SetDiagnostics(bool on) noexcept { g_diagnostics.store(on, std::memory_order_relaxed); }
bool DiagnosticsOn() noexcept { return g_diagnostics.load(std::memory_order_relaxed); }

void WindowsError(const char* context, DWORD error) noexcept
{
    char buffer[256] = {};
    sprintf_s(buffer, "%s failed; GetLastError=%lu", context != nullptr ? context : "<unknown>", error);
    Line(buffer);
}
}
