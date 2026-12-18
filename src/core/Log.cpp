// SPDX-License-Identifier: MIT
#include "core/Log.hpp"

#include <Windows.h>
#include <io.h>
#include <share.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace mevr::log {
namespace {

std::mutex gMutex;
std::FILE* gFile = nullptr;
std::atomic<HANDLE> gRawHandle{INVALID_HANDLE_VALUE};
std::filesystem::path gPath;
std::atomic<Sink> gSink{nullptr};

std::filesystem::path ExeDirectory() {
    wchar_t buffer[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    return std::filesystem::path(buffer).parent_path();
}

std::filesystem::path LocalAppDataDirectory() {
    wchar_t buffer[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH) == 0) {
        return {};
    }
    return std::filesystem::path(buffer) / L"MEVR";
}

std::FILE* TryOpen(std::filesystem::path const& directory, std::wstring_view fileName) {
    if (directory.empty()) {
        return nullptr;
    }
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    auto const path = directory / fileName;
    // Keep the previous run's log (e.g. LE1MEVR.prev.log): a crash's evidence shouldn't be
    // overwritten by the relaunch.
    if (std::filesystem::exists(path, ec)) {
        auto previous = path;
        previous.replace_extension(L".prev.log");
        std::filesystem::rename(path, previous, ec);
    }
    std::FILE* file = _wfsopen(path.c_str(), L"w", _SH_DENYWR);
    if (file != nullptr) {
        gPath = path;
    }
    return file;
}

void WriteHandleAll(HANDLE h, char const* data, std::size_t size) {
    if (h == INVALID_HANDLE_VALUE || h == nullptr || data == nullptr || size == 0) {
        return;
    }
    std::size_t offset = 0;
    while (offset < size) {
        DWORD const chunk = static_cast<DWORD>(size - offset > 0x40000000u ? 0x40000000u : size - offset);
        DWORD written = 0;
        if (!WriteFile(h, data + offset, chunk, &written, nullptr) || written == 0) {
            break;
        }
        offset += written;
    }
}

void UpdateRawHandle() {
    if (gFile == nullptr) {
        gRawHandle.store(INVALID_HANDLE_VALUE, std::memory_order_release);
        return;
    }
    int const fd = _fileno(gFile);
    intptr_t const osf = fd >= 0 ? _get_osfhandle(fd) : -1;
    HANDLE const h = osf != -1 ? reinterpret_cast<HANDLE>(osf) : INVALID_HANDLE_VALUE;
    gRawHandle.store(h, std::memory_order_release);
}

} // namespace

bool Open(std::wstring_view fileName) {
    std::lock_guard lock(gMutex);
    if (gFile != nullptr) {
        return true;
    }
    gFile = TryOpen(ExeDirectory() / L"Logs", fileName);
    if (gFile == nullptr) {
        gFile = TryOpen(LocalAppDataDirectory(), fileName);
    }
    UpdateRawHandle();
    return gFile != nullptr;
}

void Close() {
    std::lock_guard lock(gMutex);
    gRawHandle.store(INVALID_HANDLE_VALUE, std::memory_order_release);
    if (gFile != nullptr) {
        std::fclose(gFile);
        gFile = nullptr;
    }
}

std::filesystem::path const& Path() {
    return gPath;
}

void SetSink(Sink sink) {
    gSink.store(sink, std::memory_order_release);
}

void Write(std::string_view level, std::string_view message) {
    if (Sink const sink = gSink.load(std::memory_order_acquire); sink != nullptr) {
        char levelBuf[32];
        std::size_t const ln = level.size() < sizeof(levelBuf) - 1 ? level.size() : sizeof(levelBuf) - 1;
        std::memcpy(levelBuf, level.data(), ln);
        levelBuf[ln] = '\0';
        std::string msgCopy(message);
        sink(levelBuf, msgCopy.c_str());
        return;
    }

    SYSTEMTIME t{};
    GetLocalTime(&t);
    auto const line = std::format("[{:02}:{:02}:{:02}.{:03}] [{}] {}\n",
        t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, level, message);

    std::lock_guard lock(gMutex);
    if (gFile != nullptr) {
        std::fwrite(line.data(), 1, line.size(), gFile);
        std::fflush(gFile);
    }
    OutputDebugStringA(line.c_str());
}

void WriteRawTry(char const* level, std::string_view text) {
    if (gRawHandle.load(std::memory_order_acquire) == INVALID_HANDLE_VALUE) {
        return;
    }
    // Try lock without spinning: a VEH must never block on a suspended/faulting thread's mutex.
    if (!gMutex.try_lock()) {
        return;
    }
    // Re-read under gMutex so Close() cannot close gRawHandle between the fast check and WriteFile.
    HANDLE const h = gRawHandle.load(std::memory_order_acquire);
    if (h == INVALID_HANDLE_VALUE) {
        gMutex.unlock();
        return;
    }
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char hdr[64];
    int const hn = std::snprintf(hdr, sizeof(hdr), "[%02u:%02u:%02u.%03u] [%s] ", t.wHour, t.wMinute, t.wSecond,
        t.wMilliseconds, level != nullptr ? level : "warn");
    if (hn > 0) {
        std::size_t const len = static_cast<std::size_t>(hn < static_cast<int>(sizeof(hdr)) ? hn : static_cast<int>(sizeof(hdr)) - 1);
        WriteHandleAll(h, hdr, len);
    }
    WriteHandleAll(h, text.data(), text.size());
    if (text.empty() || text.back() != '\n') {
        WriteHandleAll(h, "\r\n", 2);
    }
    gMutex.unlock();
}

void WriteUnformatted(char const* level, char const* header, std::string_view text) {
    bool locked = false;
    for (int i = 0; i < 200 && !(locked = gMutex.try_lock()); ++i) {
        Sleep(1);
    }
    // Use raw Win32 WriteFile so a crash while another thread holds the CRT _lock_file cannot deadlock.
    HANDLE const h = gRawHandle.load(std::memory_order_acquire);
    if (h != INVALID_HANDLE_VALUE) {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        char line[512];
        int const n = std::snprintf(line, sizeof(line), "[%02u:%02u:%02u.%03u] [%s] %s\r\n", t.wHour, t.wMinute, t.wSecond,
            t.wMilliseconds, level != nullptr ? level : "error", header != nullptr ? header : "");
        if (n > 0) {
            std::size_t const len = static_cast<std::size_t>(n < static_cast<int>(sizeof(line)) ? n : static_cast<int>(sizeof(line)) - 1);
            WriteHandleAll(h, line, len);
        }
        WriteHandleAll(h, text.data(), text.size());
        FlushFileBuffers(h);
    }
    if (locked) {
        gMutex.unlock();
    }
}

} // namespace mevr::log
