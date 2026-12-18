// SPDX-License-Identifier: MIT
#include "engine/CallFunction.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "engine/Addresses.hpp"
#include "engine/GameAdapter.hpp"

#include <Windows.h>

#include <atomic>
#include <vector>

struct FFrame;  // the script stack frame: passed through; a skip reads Node and Code and moves Code

namespace mevr::engine::call_function {
namespace {

constexpr char const* kHookName = "UObject::CallFunction";

// FFrame's Node and Code, per game (engine/GameAdapter: packed on 4 bytes, Node at 0x14 in LE1 and LE2, 0x18 in LE3).
constexpr std::size_t kFrameNode = adapter::kFrame.node;
constexpr std::size_t kFrameCode = adapter::kFrame.code;
// UE3's token after a call's last parameter.
constexpr std::uint8_t kEndFunctionParms = 0x16;

struct SkipEntry {
    void const* function;
    SkipHandler handler;
};
std::vector<SkipEntry> gSkips;
struct AnswerEntry {
    void const* function;
    AnswerHandler handler;
};
std::vector<AnswerEntry> gAnswers;
constexpr std::size_t kFrameLocals = adapter::kFrame.locals;
std::atomic<bool> gToldNoEndToken{false};
std::atomic<int> gInFlight{0};
thread_local int tInFlight = 0;

// UObject::CallFunction(Stack, Result, Function), as the engine calls it.
using tCallFunction = void(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function);

struct Entry {
    void const* function;
    Handler handler;
};

// Every script call passes through here, so the lookup is a short pointer scan.
std::vector<Entry> gHandlers;
struct FrameEntry {
    void const* function;
    FramePostHandler handler;
};
std::vector<FrameEntry> gFrameHandlers;
struct ScopeEntry {
    ue3::Function* function;
    ScopedCall::Registration registration;
};
std::vector<ScopeEntry> gScopes;
bool gInstalled = false;

tCallFunction* gCallFunctionOrig = nullptr;

std::atomic<BeginCrumb> gBeginCrumb{nullptr};
std::atomic<EndCrumb> gEndCrumb{nullptr};
std::atomic<Observer> gObserver{nullptr};

// The frame's caller and the next bytecode byte; false if the frame can't be read.
bool ReadFrame(FFrame const* stack, ue3::Function** caller, std::uint8_t const** code, std::uint8_t* next) {
    __try {
        auto const* const frame = reinterpret_cast<std::uint8_t const*>(stack);
        *caller = *reinterpret_cast<ue3::Function* const*>(frame + kFrameNode);
        *code = *reinterpret_cast<std::uint8_t const* const*>(frame + kFrameCode);
        *next = *code != nullptr ? **code : 0;
        return *code != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Only the frame's Node (the trace's caller): no bytecode read, since some calls' frames hold no code position (their Code
// is -1) and a fault per call is slow. The caller checks that what comes back is a listed object.
ue3::Function* ReadNode(FFrame const* stack) {
    __try {
        return *reinterpret_cast<ue3::Function* const*>(reinterpret_cast<std::uint8_t const*>(stack) + kFrameNode);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// True: the call was skipped (its EX_EndFunctionParms consumed).
bool TrySkip(ue3::Object* context, FFrame* stack, ue3::Function* function, SkipHandler handler) {
    ue3::Function* caller = nullptr;
    std::uint8_t const* code = nullptr;
    std::uint8_t next = 0;
    if (stack == nullptr || !ReadFrame(stack, &caller, &code, &next)) {
        return false;
    }
    if (next != kEndFunctionParms) {
        if (!gToldNoEndToken.exchange(true)) {
            log::Warn("call function: a call to skip wasn't followed by EX_EndFunctionParms (0x{:02X}): it runs as normal", next);
        }
        return false;
    }
    if (!handler(context, function, caller)) {
        return false;
    }
    auto** const codeSlot = reinterpret_cast<std::uint8_t const**>(reinterpret_cast<std::uint8_t*>(stack) + kFrameCode);
    *codeSlot = code + 1;
    write_journal::Wrote("CallFunction.skip", codeSlot, sizeof(*codeSlot));
    return true;
}

// The frame's Locals, or null.
std::uint8_t* ReadLocals(FFrame const* stack) {
    __try {
        return *reinterpret_cast<std::uint8_t* const*>(reinterpret_cast<std::uint8_t const*>(stack) + kFrameLocals);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The frame's Object (the object running the calling function), or null.
ue3::Object* ReadObject(FFrame const* stack) {
    __try {
        return *reinterpret_cast<ue3::Object* const*>(reinterpret_cast<std::uint8_t const*>(stack) + adapter::kFrame.object);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The calling frame's Object while an answer handler runs (the game thread only: script runs there).
thread_local ue3::Object* tAnswerCallerObject = nullptr;

// True: the handler answered the call (its EX_EndFunctionParms consumed, the result written by the handler).
bool TryAnswer(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function, AnswerHandler handler) {
    ue3::Function* caller = nullptr;
    std::uint8_t const* code = nullptr;
    std::uint8_t next = 0;
    if (stack == nullptr || !ReadFrame(stack, &caller, &code, &next)) {
        return false;
    }
    if (next != kEndFunctionParms) {
        if (!gToldNoEndToken.exchange(true)) {
            log::Warn("call function: a call to answer wasn't followed by EX_EndFunctionParms (0x{:02X}): it runs as normal", next);
        }
        return false;
    }
    BeginCrumb const begin = gBeginCrumb.load(std::memory_order_relaxed);
    EndCrumb const end = gEndCrumb.load(std::memory_order_relaxed);
    std::uint64_t const crumb = begin != nullptr ? begin(function, context) : 0;
    ue3::Object* const outerCaller = tAnswerCallerObject;
    tAnswerCallerObject = ReadObject(stack);
    bool const answered = handler(context, function, caller, ReadLocals(stack), result);
    tAnswerCallerObject = outerCaller;
    if (begin != nullptr && end != nullptr) {
        end(crumb);
    }
    if (!answered) {
        return false;
    }
    auto** const codeSlot = reinterpret_cast<std::uint8_t const**>(reinterpret_cast<std::uint8_t*>(stack) + kFrameCode);
    *codeSlot = code + 1;
    write_journal::Wrote("CallFunction.answer", codeSlot, sizeof(*codeSlot));
    return true;
}

void CallFunctionBody(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function) {
    if (Observer const observer = gObserver.load(std::memory_order_relaxed)) {
        observer(context, function, stack != nullptr ? ReadNode(stack) : nullptr);
    }
    for (SkipEntry const& entry : gSkips) {
        if (entry.function == function && TrySkip(context, stack, function, entry.handler)) {
            return;
        }
    }
    for (AnswerEntry const& entry : gAnswers) {
        if (entry.function == function && TryAnswer(context, stack, result, function, entry.handler)) {
            return;
        }
    }
    gCallFunctionOrig(context, stack, result, function);
    for (Entry const& entry : gHandlers) {
        if (entry.function == function) {
            BeginCrumb const begin = gBeginCrumb.load(std::memory_order_relaxed);
            EndCrumb const end = gEndCrumb.load(std::memory_order_relaxed);
            std::uint64_t const crumb = begin != nullptr ? begin(function, context) : 0;
            entry.handler(context, function, result);
            if (begin != nullptr && end != nullptr) {
                end(crumb);
            }
        }
    }
    for (FrameEntry const& entry : gFrameHandlers) {
        if (entry.function == function) {
            BeginCrumb const begin = gBeginCrumb.load(std::memory_order_relaxed);
            EndCrumb const end = gEndCrumb.load(std::memory_order_relaxed);
            std::uint64_t const crumb = begin != nullptr ? begin(function, context) : 0;
            entry.handler(context, function, stack != nullptr ? ReadNode(stack) : nullptr, stack != nullptr ? ReadLocals(stack) : nullptr,
                result);
            if (begin != nullptr && end != nullptr) {
                end(crumb);
            }
        }
    }
}

// The calling frame while the scoped handlers' Enter run (the game thread only: script runs there); ScopedCallerObject and
// ScopedCallerFunction read it.
thread_local FFrame* tScopedStack = nullptr;

// Keep this wrapper free of C++ objects requiring unwinding: MSVC permits __finally here, and
// it runs for script skip/answer returns, C++ exceptions and SEH unwinding alike.
void ScopedCallFunction(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function) {
    ScopedCall::Invocation invocation;
    FFrame* const outerStack = tScopedStack;
    __try {
        tScopedStack = stack;
        for (auto const& entry : gScopes) {
            if (entry.function == function) invocation.Begin(entry.registration, context, function);
        }
        tScopedStack = outerStack;  // only the Enters see it: the call below may make scoped calls of its own
        CallFunctionBody(context, stack, result, function);
    } __finally {
        tScopedStack = outerStack;
        invocation.End();
    }
}

void CallFunctionHook(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function) {
    gInFlight.fetch_add(1, std::memory_order_acquire);
    ++tInFlight;
    __try {
        for (auto const& entry : gScopes) {
            if (entry.function == function) {
                ScopedCallFunction(context, stack, result, function);
                return;
            }
        }
        // The usual call allocates no scope storage and keeps its original callback ordering.
        CallFunctionBody(context, stack, result, function);
    } __finally {
        --tInFlight;
        gInFlight.fetch_sub(1, std::memory_order_release);
    }
}

} // namespace

bool AddScopedHandler(ue3::Function* function, ScopedCall::Enter enter, ScopedCall::Leave leave) {
    if (!function || !enter || !leave) return false;
    std::size_t count = 0;
    for (auto const& entry : gScopes) {
        if (entry.function == function && entry.registration.enter == enter && entry.registration.leave == leave) return true;
        if (entry.function == function && ++count >= ScopedCall::kCapacity) return false;
    }
    gScopes.push_back({function, {enter, leave}});
    return true;
}

void AddPostHandler(ue3::Function* function, Handler handler) {
    // Room reserved up front: a handler added on the game thread after the hook is in (game/PowerVfx's for a content class
    // loaded later) never moves the table under a script call another thread is running.
    if (function == nullptr || handler == nullptr) return;
    for (auto const& entry : gHandlers) {
        if (entry.function == function && entry.handler == handler) return;
    }
    if (gHandlers.capacity() < 512) {
        gHandlers.reserve(512);
    }
    gHandlers.push_back({function, handler});
}

void AddFramePostHandler(ue3::Function* function, FramePostHandler handler) {
    if (function == nullptr || handler == nullptr) return;
    for (auto const& entry : gFrameHandlers) {
        if (entry.function == function && entry.handler == handler) return;
    }
    if (gFrameHandlers.capacity() < 64) {
        gFrameHandlers.reserve(64);
    }
    gFrameHandlers.push_back({function, handler});
}

void AddSkipHandler(ue3::Function* function, SkipHandler handler) {
    if (function == nullptr || handler == nullptr) return;
    for (auto const& entry : gSkips) {
        if (entry.function == function && entry.handler == handler) return;
    }
    if (gSkips.capacity() < 64) {
        gSkips.reserve(64);
    }
    gSkips.push_back({function, handler});
}

ue3::Object* AnswerCallerObject() {
    return tAnswerCallerObject;
}

ue3::Object* ScopedCallerObject() {
    return tScopedStack != nullptr ? ReadObject(tScopedStack) : nullptr;
}

ue3::Function* ScopedCallerFunction() {
    return tScopedStack != nullptr ? ReadNode(tScopedStack) : nullptr;
}

void AddAnswerHandler(ue3::Function* function, AnswerHandler handler) {
    if (function == nullptr || handler == nullptr) return;
    for (auto const& entry : gAnswers) {
        if (entry.function == function && entry.handler == handler) return;
    }
    if (gAnswers.capacity() < 256) {
        gAnswers.reserve(256);   // (room for a late add, as AddPostHandler's)
    }
    gAnswers.push_back({function, handler});
}

void ClearHandlers() {
    gScopes.clear();
    gHandlers.clear();
    gFrameHandlers.clear();
    gSkips.clear();
    gAnswers.clear();
}

void SetObserver(Observer observer) {
    gObserver.store(observer);
}

void SetBreadcrumbs(BeginCrumb begin, EndCrumb end) {
    gEndCrumb.store(end);
    gBeginCrumb.store(begin);
}

bool Install(hook::Context& init) {
    auto* const target = init.ResolveTyped<tCallFunction>(addresses::kCallFunction);
    if (target == nullptr) {
        log::Error("failed to resolve UObject::CallFunction");
        return false;
    }
    if (gHandlers.capacity() < 512) gHandlers.reserve(512);
    if (gAnswers.capacity() < 256) gAnswers.reserve(256);
    if (gSkips.capacity() < 64) gSkips.reserve(64);
    if (gFrameHandlers.capacity() < 64) gFrameHandlers.reserve(64);
    if (gScopes.capacity() < 64) gScopes.reserve(64);
    if (!hook::Install(init, kHookName, target, &CallFunctionHook, gCallFunctionOrig)) {
        log::Error("failed to hook UObject::CallFunction");
        return false;
    }
    gInstalled = true;
    log::Info("hooked UObject::CallFunction ({} handlers)", gHandlers.size());
    return true;
}

bool Installed() {
    return gInstalled;
}

bool Uninstall(hook::Context& init) {
    if (!gInstalled) {
        return true;
    }
    if (!hook::Uninstall(init, kHookName)) {
        return false;  // still live, and still calling gCallFunctionOrig
    }
    for (int wait = 0; wait < 100 && gInFlight.load(std::memory_order_acquire) > tInFlight; ++wait) {
        Sleep(1);
    }
    if (gInFlight.load(std::memory_order_acquire) > tInFlight) {
        log::Warn("call function: {} call(s) still in flight after unhook; keeping mod loaded", gInFlight.load(std::memory_order_relaxed));
        return false;
    }
    gInstalled = false;
    log::Info("unhooked UObject::CallFunction");
    return true;
}

} // namespace mevr::engine::call_function
