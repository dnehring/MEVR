// SPDX-License-Identifier: GPL-3.0-only
// [MEVR] One cap for the three renderers' logs (research/100 section 5, 2026-11-29: MELEVR_Log.txt had grown to 191 MB on
// the development machine, and every player's copy would keep growing). Each launch starts a fresh file and keeps the one
// before as <name>.prev<ext>; inside one launch a file past kSessionCapBytes moves to .prev the same way and a new one
// starts, so the newest lines are always kept and the folder never holds more than about two caps per game. A move fails
// harmlessly while another program holds the file open without delete sharing: the log then goes on in the same file.
#pragma once

#include <Windows.h>

#include <string>

namespace mevr_log_rotate
{
inline constexpr unsigned long long kSessionCapBytes = 32ull * 1024 * 1024;

// C:\...\MELEVR_Log.txt -> C:\...\MELEVR_Log.prev.txt (no extension: <name>.prev).
inline std::wstring PreviousPath(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return path + L".prev";
    return path.substr(0, dot) + L".prev" + path.substr(dot);
}

inline unsigned long long FileBytes(const std::wstring& path)
{
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) return 0;
    return (static_cast<unsigned long long>(attributes.nFileSizeHigh) << 32) | attributes.nFileSizeLow;
}

// The file (closed by the caller) becomes the previous one; true if it moved.
inline bool MoveToPrevious(const std::wstring& path)
{
    if (FileBytes(path) == 0) return false;
    return MoveFileExW(path.c_str(), PreviousPath(path).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

// Counts what one launch writes into its file: Opened() with the file's size after opening, Wrote() after each line;
// Full() says when to close, MoveToPrevious and open again (then Opened() once more).
class SessionBudget
{
public:
    void Opened(unsigned long long bytes) { bytes_ = bytes; }
    void Wrote(unsigned long long bytes) { bytes_ += bytes; }
    bool Full() const { return bytes_ >= kSessionCapBytes; }

private:
    unsigned long long bytes_ = 0;
};
}
