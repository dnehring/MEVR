// SPDX-License-Identifier: MIT
#include "core/d3d11/VideoMemory.hpp"

#include "core/Log.hpp"

#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <format>
#include <mutex>

namespace mevr::d3d11::video_memory {

namespace {

using Microsoft::WRL::ComPtr;

constexpr ULONGLONG kReadEveryMs = 250;
constexpr ULONGLONG kWindowMs = 10000;
constexpr unsigned kFailLinesPerWindow = 8;

std::string Gb(std::uint64_t bytes) {
    return std::format("{:.1f} GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
}

std::string SignedGb(std::int64_t bytes) {
    return bytes < 0 ? "-" + Gb(static_cast<std::uint64_t>(-bytes)) : Gb(static_cast<std::uint64_t>(bytes));
}

std::mutex gMutex;
ID3D11Device* gDevice = nullptr;   // the device gAdapter came from (compared only)
ComPtr<IDXGIAdapter3> gAdapter;
bool gDescribed = false;
Window gWindow;
ULONGLONG gWindowStart = 0;
ULONGLONG gLastRead = 0;
bool gWarned = false;              // this window's over-budget warning
ULONGLONG gFailWindow = 0;
unsigned gFailLines = 0;
unsigned gFailQuiet = 0;

// Under gMutex.
IDXGIAdapter3* Adapter(ID3D11Device* device) {
    if (device == nullptr || (device == gDevice && gAdapter)) {
        return gAdapter.Get();   // no device at hand: the last one's adapter (none before the first frame)
    }
    gAdapter.Reset();
    gDevice = device;
    gDescribed = false;
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    if (device == nullptr || FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.GetAddressOf()))) ||
        FAILED(dxgi->GetAdapter(adapter.GetAddressOf())) || FAILED(adapter.As(&gAdapter))) {
        gAdapter.Reset();
        return nullptr;
    }
    return gAdapter.Get();
}

// Under gMutex.
Reading ReadLocked(ID3D11Device* device) {
    Reading r;
    IDXGIAdapter3* const adapter = Adapter(device);
    if (adapter == nullptr) {
        return r;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO local{};
    DXGI_QUERY_VIDEO_MEMORY_INFO shared{};
    if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
        FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &shared))) {
        return r;
    }
    r.valid = true;
    r.localUsage = local.CurrentUsage;
    r.localBudget = local.Budget;
    r.localReserve = local.AvailableForReservation;
    r.sharedUsage = shared.CurrentUsage;
    r.sharedBudget = shared.Budget;
    if (!gDescribed) {
        gDescribed = true;
        DXGI_ADAPTER_DESC desc{};
        std::string name = "the GPU";
        if (SUCCEEDED(adapter->GetDesc(&desc))) {
            char text[128]{};
            if (WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, text, static_cast<int>(sizeof(text)), nullptr, nullptr) > 0) {
                name = text;
            }
        }
        log::Info("video memory: {}, {} dedicated; this process may use {} of it now (Windows' budget, after every other "
                  "program on the GPU); the first reading: {}",
            name, Gb(desc.DedicatedVideoMemory), Gb(r.localBudget), Describe(r));
    }
    return r;
}

} // namespace

std::string Describe(Reading const& reading) {
    if (!reading.valid) {
        return "no reading";
    }
    unsigned const percent =
        reading.localBudget != 0 ? static_cast<unsigned>(reading.localUsage * 100 / reading.localBudget) : 0u;
    return std::format("local {} used of a {} budget ({}%), shared {} of {}", Gb(reading.localUsage), Gb(reading.localBudget),
        percent, Gb(reading.sharedUsage), Gb(reading.sharedBudget));
}

void Window::Add(Reading const& reading) {
    if (!reading.valid) {
        return;
    }
    last = reading;
    ++readings;
    peakUsage = std::max(peakUsage, reading.localUsage);
    std::int64_t const headroom = static_cast<std::int64_t>(reading.localBudget) - static_cast<std::int64_t>(reading.localUsage);
    if (readings == 1 || headroom < leastHeadroom) {
        leastHeadroom = headroom;
    }
    if (reading.localUsage > reading.localBudget) {
        ++overBudget;
    }
}

std::string Window::Line() const {
    if (readings == 0) {
        return "no reading";
    }
    std::string line = std::format("{}; over the last {} readings: peak {}, least headroom {}", Describe(last), readings,
        Gb(peakUsage), SignedGb(leastHeadroom));
    if (overBudget != 0) {
        line += std::format(", over budget in {}", overBudget);
    }
    return line;
}

Reading Read(ID3D11Device* device) {
    std::lock_guard lock(gMutex);
    return ReadLocked(device);
}

void Frame(ID3D11DeviceContext* context) {
    if (context == nullptr) {
        return;
    }
    ULONGLONG const now = GetTickCount64();
    std::lock_guard lock(gMutex);
    if (gLastRead != 0 && now - gLastRead < kReadEveryMs) {
        return;
    }
    gLastRead = now;
    ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    Reading const r = ReadLocked(device.Get());
    if (!r.valid) {
        return;
    }
    if (gWindowStart == 0) {
        gWindowStart = now;
    }
    gWindow.Add(r);
    if (r.localUsage > r.localBudget && !gWarned) {
        gWarned = true;
        log::Warn("video memory: over budget: {}: Windows moves this process's resources out of the card's memory, and new "
                  "textures may fail", Describe(r));
    }
    if (now - gWindowStart >= kWindowMs) {
        log::Info("video memory: {}", gWindow.Line());
        gWindow = {};
        gWindowStart = now;
        gWarned = false;
    }
}

void Failed(ID3D11Device* device, std::string const& what) {
    ULONGLONG const now = GetTickCount64();
    std::lock_guard lock(gMutex);
    if (gFailWindow == 0 || now - gFailWindow >= kWindowMs) {
        if (gFailQuiet != 0) {
            log::Info("video memory: {} more failed creations in the last 10 s, not logged", gFailQuiet);
        }
        gFailWindow = now;
        gFailLines = 0;
        gFailQuiet = 0;
    }
    if (++gFailLines > kFailLinesPerWindow) {
        ++gFailQuiet;
        return;
    }
    Reading const r = ReadLocked(device);
    std::string state = "the device not at hand";
    if (device != nullptr) {
        HRESULT const removed = device->GetDeviceRemovedReason();
        state = removed == S_OK ? std::string("the device is not removed")
                                : std::format("the device was removed (0x{:08X})", static_cast<unsigned>(removed));
    }
    log::Error("video memory: {} failed: {}; {}", what, Describe(r), state);
}

} // namespace mevr::d3d11::video_memory
