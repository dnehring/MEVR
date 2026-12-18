// SPDX-License-Identifier: MIT
#include "engine/ProcessEvent.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "core/RcuFunctionTable.hpp"
#include "engine/Addresses.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace mevr::engine::process_event {
namespace {

constexpr char const* kHookName = "UObject::ProcessEvent";

struct Entry {
    ue3::Function* function = nullptr;
    ue3::Kept kept;
    Handler handler = nullptr;
};

struct Slice {
    std::uint32_t offset = 0;
    std::uint32_t count = 0;
};

struct Table {
    PointerHashTable<Slice> map;
    std::vector<Handler> handlers;
};

// Writer-owned canonical entries + retired immutable tables (reclaimed once unhooked and drained).
std::mutex gWriteMutex;
std::vector<Entry> gEntries;
std::unique_ptr<Table> gLiveTable;
std::vector<std::unique_ptr<Table>> gRetired;
std::atomic<Table const*> gTable{nullptr};

std::atomic<bool> gInstalled{false};
SetHostCallback gHostSet = nullptr;
bool gViaHost = false;

using tProcessEvent = void(ue3::Object* context, ue3::Function* function, void* parms, void* result);
tProcessEvent* gProcessEventOrig = nullptr;
std::atomic<Observer> gObserver{nullptr};
std::atomic<int> gInFlight{0};
thread_local int tInFlight = 0;

void PublishLocked() {
    std::unique_ptr<Table> next;
    if (!gEntries.empty()) {
        next = std::make_unique<Table>();
        std::unordered_map<void const*, std::vector<Handler>> grouped;
        grouped.reserve(gEntries.size());
        for (Entry const& e : gEntries) {
            grouped[e.function].push_back(e.handler);
        }
        next->map.Reserve(grouped.size());
        next->handlers.reserve(gEntries.size());
        for (auto const& [fn, list] : grouped) {
            Slice slice{static_cast<std::uint32_t>(next->handlers.size()), static_cast<std::uint32_t>(list.size())};
            next->handlers.insert(next->handlers.end(), list.begin(), list.end());
            next->map.EmplaceOrGet(fn) = slice;
        }
    }
    Table const* const published = next.get();
    gTable.store(published, std::memory_order_release);
    if (gLiveTable) {
        if (gInstalled.load(std::memory_order_acquire) || gInFlight.load(std::memory_order_acquire) > 0) {
            gRetired.push_back(std::move(gLiveTable));
        } else {
            gLiveTable.reset();
        }
    }
    gLiveTable = std::move(next);
}

void DispatchTable(ue3::Object* context, ue3::Function* function, void* parms, void* result) {
    if (Observer const observer = gObserver.load(std::memory_order_relaxed)) {
        observer(context, function);
    }
    Table const* const table = gTable.load(std::memory_order_acquire);
    if (table == nullptr) {
        return;
    }
    Slice const* const slice = table->map.Find(function);
    if (slice == nullptr) {
        return;
    }
    Handler const* const data = table->handlers.data() + slice->offset;
    for (std::uint32_t i = 0; i < slice->count; ++i) {
        data[i](context, function, parms, result);
    }
}

void Dispatch(ue3::Object* context, ue3::Function* function, void* parms, void* result) {
    gInFlight.fetch_add(1, std::memory_order_acquire);
    ++tInFlight;
    __try {
        DispatchTable(context, function, parms, result);
    } __finally {
        --tInFlight;
        gInFlight.fetch_sub(1, std::memory_order_release);
    }
}

void ProcessEventHook(ue3::Object* context, ue3::Function* function, void* parms, void* result) {
    gInFlight.fetch_add(1, std::memory_order_acquire);
    ++tInFlight;
    __try {
        gProcessEventOrig(context, function, parms, result);
        DispatchTable(context, function, parms, result);
    } __finally {
        --tInFlight;
        gInFlight.fetch_sub(1, std::memory_order_release);
    }
}

} // namespace

void AddPostHandler(ue3::Function* function, Handler handler) {
    if (function == nullptr || handler == nullptr) return;
    std::lock_guard const lock(gWriteMutex);
    for (Entry const& entry : gEntries) {
        if (entry.function == function && entry.handler == handler) return;
    }
    ue3::Kept kept;
    if (ue3::runtime::Up()) {
        kept = ue3::Kept(function);
    }
    gEntries.push_back({function, kept, handler});
    PublishLocked();
}

void PruneDead() {
    if (!ue3::runtime::Up()) {
        return;
    }
    std::lock_guard const lock(gWriteMutex);
    std::size_t const before = gEntries.size();
    std::erase_if(gEntries, [](Entry const& e) {
        return e.kept ? (e.kept.Live() == nullptr) : !ue3::runtime::IsAlive(e.function);
    });
    if (gEntries.size() != before) {
        PublishLocked();
    }
}

void ClearHandlers() {
    std::lock_guard const lock(gWriteMutex);
    gEntries.clear();
    PublishLocked();
    if (!gInstalled.load(std::memory_order_acquire) && gInFlight.load(std::memory_order_acquire) == 0) {
        gRetired.clear();
    }
}

void SetObserver(Observer observer) {
    gObserver.store(observer, std::memory_order_release);
}

void UseHost(SetHostCallback set) {
    gHostSet = set;
}

bool Install(hook::Context& init) {
    std::size_t count = 0;
    {
        std::lock_guard const lock(gWriteMutex);
        count = gEntries.size();
    }
    if (gHostSet != nullptr) {
        gHostSet(&Dispatch);
        gViaHost = true;
        gInstalled.store(true, std::memory_order_release);
        log::Info("ProcessEvent handlers live on the host's hook ({} handlers)", count);
        return true;
    }
    auto* const target = init.ResolveTyped<tProcessEvent>(addresses::kProcessEvent);
    if (target == nullptr) {
        log::Error("failed to resolve UObject::ProcessEvent");
        return false;
    }
    if (!hook::Install(init, kHookName, target, &ProcessEventHook, gProcessEventOrig)) {
        log::Error("failed to hook UObject::ProcessEvent");
        return false;
    }
    gInstalled.store(true, std::memory_order_release);
    log::Info("hooked UObject::ProcessEvent ({} handlers)", count);
    return true;
}

bool Uninstall(hook::Context& init) {
    if (!gInstalled.load(std::memory_order_acquire)) {
        return true;
    }
    if (gViaHost) {
        // Waits (bounded) for in-flight handlers; the host keeps this DLL loaded if one stays.
        gHostSet(nullptr);
        for (int wait = 0; wait < 200 && gInFlight.load(std::memory_order_acquire) > tInFlight; ++wait) {
            Sleep(1);
        }
        if (gInFlight.load(std::memory_order_acquire) > 0) {
            log::Warn("process event (host): {} call(s) still in flight after disconnect; keeping mod loaded",
                gInFlight.load(std::memory_order_relaxed));
            return false;
        }
        gViaHost = false;
        gInstalled.store(false, std::memory_order_release);
        std::lock_guard const lock(gWriteMutex);
        gRetired.clear();
        return true;
    }
    if (!hook::Uninstall(init, kHookName)) {
        return false;  // still live, and still calling gProcessEventOrig
    }
    for (int wait = 0; wait < 200 && gInFlight.load(std::memory_order_acquire) > tInFlight; ++wait) {
        Sleep(1);
    }
    if (gInFlight.load(std::memory_order_acquire) > 0) {
        log::Warn("process event: {} call(s) still in flight after unhook; keeping mod loaded",
            gInFlight.load(std::memory_order_relaxed));
        return false;
    }
    gInstalled.store(false, std::memory_order_release);
    {
        std::lock_guard const lock(gWriteMutex);
        gRetired.clear();
    }
    log::Info("unhooked UObject::ProcessEvent");
    return true;
}

} // namespace mevr::engine::process_event
