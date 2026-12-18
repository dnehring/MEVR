// SPDX-License-Identifier: MIT
#include "plugin/GameThreadCalls.hpp"

#include "core/CallQueue.hpp"
#include "core/FixedText.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/GameAdapter.hpp"
#include "plugin/CrashBreadcrumbs.hpp"
#if defined(MEVR_WITH_PERF_PROBE)
#include "plugin/PerfProbe.hpp"  // the frame breakdown's queued-call timing
#endif
#include "ue3/Types.hpp"

#include <Windows.h>

#include <cstdint>
#include <optional>

namespace mevr::host::game_thread {
namespace {

constexpr std::size_t kCapacity = 64;
call_queue::Queue<kCapacity> gQueue;

struct Engine {
    bool ok = false;
    ue3::Layout layout;
    std::uintptr_t objects = 0;  // &GObjects
};

Engine const& Get() {
    static Engine const instance = [] {
        Engine e;
        auto const layout = engine::adapter::ReflectionLayout();
        auto const globals = engine::adapter::ReflectionGlobalsForGame();
        if (layout && globals) {
            e.layout = *layout;
            e.objects = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)) + globals->objectsRva;
            e.ok = true;
        }
        return e;
    }();
    return instance;
}

// The function's ParmsSize and the object's identity (class, GObjects index, FName); false if either can't be read.
bool Describe(Engine const& e, void* object, void* function, std::uint16_t& parmsSize, void const*& objectClass,
    std::int32_t& objectIndex, ue3::Name& objectName) {
    __try {
        parmsSize = *reinterpret_cast<std::uint16_t const*>(static_cast<std::uint8_t const*>(function) + e.layout.functionParmsSize);
        auto const* const base = static_cast<std::uint8_t const*>(object);
        objectClass = *reinterpret_cast<void const* const*>(base + e.layout.objectClass);
        objectIndex = *reinterpret_cast<std::int32_t const*>(base + e.layout.objectIndex);
        objectName = *reinterpret_cast<ue3::Name const*>(base + e.layout.objectName);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool Listed(Engine const& e, void const* object) {
    auto const* const objects = reinterpret_cast<ue3::TArray<void*> const*>(e.objects);
    std::int32_t const index = *reinterpret_cast<std::int32_t const*>(static_cast<std::uint8_t const*>(object) + e.layout.objectIndex);
    return index >= 0 && index < objects->count && objects->data != nullptr && objects->data[index] == object;
}

// Still the object it was when queued: in GObjects at its exact index, not pending kill, the same class and FName.
bool StillAlive(Engine const& e, call_queue::Call const& c) {
    __try {
        if (!Listed(e, c.object) || !Listed(e, c.function)) {
            return false;
        }
        auto const* const base = static_cast<std::uint8_t const*>(c.object);
        std::uint64_t const flags = *reinterpret_cast<std::uint64_t const*>(base + e.layout.objectFlags);
        void const* const cls = *reinterpret_cast<void const* const*>(base + e.layout.objectClass);
        if ((flags & e.layout.pendingKillFlag) != 0 || cls != c.objectClass) {
            return false;
        }
        if (c.objectIndex >= 0) {
            std::int32_t const idx = *reinterpret_cast<std::int32_t const*>(base + e.layout.objectIndex);
            if (idx != c.objectIndex) {
                return false;
            }
        }
        if (c.objectNameIndex >= 0) {
            ue3::Name const name = *reinterpret_cast<ue3::Name const*>(base + e.layout.objectName);
            if (name.index != c.objectNameIndex || name.number != c.objectNameNumber) {
                return false;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

using ProcessEventFn = void(__fastcall*)(void*, void*, void*, void*);

// Copies caller parameters under SEH before acquiring the queue mutex so a fault cannot deadlock Drain().
bool CopyParmsGuarded(void const* parms, std::uint32_t size, std::uint8_t (&out)[call_queue::kMaxParms]) {
    if (size == 0) {
        return true;
    }
    if (parms == nullptr || size > call_queue::kMaxParms) {
        return false;
    }
    __try {
        std::memcpy(out, parms, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void InvokeWithNativeCleared(ProcessEventFn processEvent, void* object, void* function, void* parms,
    std::uint16_t* nativeSlot, std::uint16_t savedNative) {
    if (savedNative != 0) {
        *nativeSlot = 0;
        write_journal::Wrote("GameThreadCalls.iNative", nativeSlot, sizeof(*nativeSlot));
    }
    __try {
        processEvent(object, function, parms, nullptr);
    } __finally {
        if (savedNative != 0) {
            *nativeSlot = savedNative;
            write_journal::Wrote("GameThreadCalls.iNative", nativeSlot, sizeof(*nativeSlot));
        }
    }
}

// Through the object's vtable, as Halcyon's own call did (so every ProcessEvent hook sees it).
// Temporarily zeroes UFunction.iNative (gotchas/process-event-skips-opcode-natives) so opcode natives aren't skipped.
bool Run(Engine const& e, call_queue::Call& c) {
    __try {
        void** const vtable = *reinterpret_cast<void***>(c.object);
        auto const processEvent = reinterpret_cast<ProcessEventFn>(vtable[e.layout.processEventSlot / sizeof(void*)]);
        if (processEvent == nullptr) {
            return false;
        }
        auto* const nativeSlot = e.layout.functionNative != 0
            ? reinterpret_cast<std::uint16_t*>(static_cast<std::uint8_t*>(c.function) + e.layout.functionNative)
            : nullptr;
        std::uint16_t const savedNative = nativeSlot != nullptr ? *nativeSlot : 0;
        InvokeWithNativeCleared(processEvent, c.object, c.function, c.parms, nativeSlot, savedNative);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Counts, game thread only.
std::uint64_t gRun = 0;
std::uint64_t gSkipped = 0;
std::uint64_t gFailed = 0;
bool gToldFirst = false;
ULONGLONG gNextStatsMs = 0;
std::uint64_t gStatsPushed = 0;

} // namespace

bool OnGameThread() {
    std::uint32_t const game = crash::gGameThread.load(std::memory_order_relaxed);
    return game != 0 && breadcrumbs::ThreadId() == game;
}

bool Queue(void* object, void* function, void const* parms) {
    Engine const& e = Get();
    std::uint16_t size = 0;
    void const* cls = nullptr;
    std::int32_t objIndex = -1;
    ue3::Name objName{};
    if (!e.ok || object == nullptr || function == nullptr || !Describe(e, object, function, size, cls, objIndex, objName)) {
        return false;
    }
    if (size > call_queue::kMaxParms || (size > 0 && parms == nullptr)) {
        return gQueue.Push(object, function, cls, parms, size, objIndex, objName.index, objName.number);  // records refusal count
    }
    std::uint8_t localParms[call_queue::kMaxParms]{};
    if (!CopyParmsGuarded(parms, size, localParms)) {
        return false;
    }
    return gQueue.Push(object, function, cls, localParms, size, objIndex, objName.index, objName.number);
}

bool Queue(void* object, void* function, void const* parms, std::uint32_t size) {
    Engine const& e = Get();
    std::uint16_t parmsSize = 0;
    void const* cls = nullptr;
    std::int32_t objIndex = -1;
    ue3::Name objName{};
    if (!e.ok || object == nullptr || function == nullptr || !Describe(e, object, function, parmsSize, cls, objIndex, objName)) {
        return false;
    }
    // Never read past the caller's buffer or exceed the function's ParmsSize when both are known.
    std::uint32_t const copySize = (parmsSize != 0 && size > parmsSize) ? parmsSize : size;
    if (copySize > call_queue::kMaxParms || (copySize > 0 && parms == nullptr)) {
        return gQueue.Push(object, function, cls, parms, copySize, objIndex, objName.index, objName.number);  // records refusal count
    }
    std::uint8_t localParms[call_queue::kMaxParms]{};
    if (!CopyParmsGuarded(parms, copySize, localParms)) {
        return false;
    }
    return gQueue.Push(object, function, cls, localParms, copySize, objIndex, objName.index, objName.number);
}

void Drain() {
    if (gQueue.Empty()) {
        return;
    }
    Engine const& e = Get();
    static call_queue::Call calls[kCapacity];
    std::size_t const n = gQueue.TakeAll(calls);
    for (std::size_t i = 0; i < n; ++i) {
        call_queue::Call& c = calls[i];
        if (!gToldFirst) {
            gToldFirst = true;
            char buffer[512];
            text::Appender name(buffer, sizeof(buffer));
            crash::AppendObject(name, c.function);
            log::Info("game thread calls: a ProcessEvent from another thread ({}) was queued and runs at the next engine tick "
                      "(script must run on the game thread only; research/36)", name.View());
        }
#if defined(MEVR_WITH_PERF_PROBE)
        auto const timing = perf::QueueCallBegin(c.object, c.function);
#endif
        if (!StillAlive(e, c)) {
            ++gSkipped;
#if defined(MEVR_WITH_PERF_PROBE)
            perf::QueueCallEnd(timing, 0);
#endif
            continue;
        }
        bool const ran = Run(e, c);
#if defined(MEVR_WITH_PERF_PROBE)
        perf::QueueCallEnd(timing, ran ? 1 : 2);
#endif
        (ran ? gRun : gFailed) += 1;
    }
    ULONGLONG const now = GetTickCount64();
    std::uint64_t const pushed = gQueue.Pushed();
    if (pushed != gStatsPushed && now >= gNextStatsMs) {
        gNextStatsMs = now + 10000;
        gStatsPushed = pushed;
        log::Info("game thread calls: {} queued from other threads, {} run, {} skipped (object gone), {} faulted, {} dropped "
                  "(queue full), {} refused (parameters too big)",
            pushed, gRun, gSkipped, gFailed, gQueue.Dropped(), gQueue.Refused());
    }
}

} // namespace mevr::host::game_thread
