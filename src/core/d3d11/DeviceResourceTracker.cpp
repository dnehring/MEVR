// SPDX-License-Identifier: MIT
#include "core/d3d11/DeviceResourceTracker.hpp"

#include <atomic>
#include <mutex>
#include <vector>

namespace mevr::d3d11::resources {
namespace {

struct Entry {
    char const* name = nullptr;
    ReleaseFn release = nullptr;
};

// Function-local heap storage avoids static destruction order hazards at DLL unload.
std::mutex& RegistryMutex() {
    static auto* m = new std::mutex();
    return *m;
}

std::vector<Entry>& Registry() {
    static auto* v = new std::vector<Entry>();
    return *v;
}

std::atomic<bool> gProcessExiting{false};

} // namespace

void Register(char const* name, ReleaseFn release) {
    if (release == nullptr) {
        return;
    }
    std::lock_guard const lock(RegistryMutex());
    auto& entries = Registry();
    for (Entry const& e : entries) {
        if (e.release == release) {
            return;
        }
    }
    entries.push_back(Entry{name != nullptr ? name : "", release});
}

void ReleaseAll() {
    if (gProcessExiting.load(std::memory_order_acquire)) {
        return;
    }
    std::vector<Entry> snapshot;
    {
        std::lock_guard const lock(RegistryMutex());
        snapshot = Registry();
    }
    for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
        if (gProcessExiting.load(std::memory_order_acquire)) {
            break;
        }
        if (it->release != nullptr) {
            it->release();
        }
    }
}

void MarkProcessExiting() {
    gProcessExiting.store(true, std::memory_order_release);
}

bool ProcessExiting() {
    return gProcessExiting.load(std::memory_order_acquire);
}

} // namespace mevr::d3d11::resources
