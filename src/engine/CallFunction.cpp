// SPDX-License-Identifier: MIT
#include "engine/CallFunction.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "core/RcuFunctionTable.hpp"
#include "core/WriteJournal.hpp"
#include "engine/Addresses.hpp"
#include "engine/GameAdapter.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

struct FFrame;  // the script stack frame: passed through; a skip reads Node and Code and moves Code

namespace mevr::engine::call_function {
namespace {

constexpr char const* kHookName = "UObject::CallFunction";

// FFrame's Node and Code, per game (engine/GameAdapter: packed on 4 bytes, Node at 0x14 in LE1 and LE2, 0x18 in LE3).
constexpr std::size_t kFrameNode = adapter::kFrame.node;
constexpr std::size_t kFrameCode = adapter::kFrame.code;
constexpr std::size_t kFrameLocals = adapter::kFrame.locals;
// UE3's token after a call's last parameter.
constexpr std::uint8_t kEndFunctionParms = 0x16;

struct SkipEntry {
    ue3::Function* function = nullptr;
    ue3::Kept kept;
    SkipHandler handler = nullptr;
};
struct AnswerEntry {
    ue3::Function* function = nullptr;
    ue3::Kept kept;
    AnswerHandler handler = nullptr;
};
struct Entry {
    ue3::Function* function = nullptr;
    ue3::Kept kept;
    Handler handler = nullptr;
};
struct FrameEntry {
    ue3::Function* function = nullptr;
    ue3::Kept kept;
    FramePostHandler handler = nullptr;
};
struct ScopeEntry {
    ue3::Function* function = nullptr;
    ue3::Kept kept;
    ScopedCall::Registration registration{};
};

struct Bucket {
    std::uint32_t scopeOff = 0, scopeCount = 0;
    std::uint32_t skipOff = 0, skipCount = 0;
    std::uint32_t answerOff = 0, answerCount = 0;
    std::uint32_t postOff = 0, postCount = 0;
    std::uint32_t frameOff = 0, frameCount = 0;
};

struct Table {
    PointerHashTable<Bucket> map;
    std::vector<ScopedCall::Registration> scopes;
    std::vector<SkipHandler> skips;
    std::vector<AnswerHandler> answers;
    std::vector<Handler> posts;
    std::vector<FramePostHandler> frames;
};

std::mutex gWriteMutex;
std::vector<SkipEntry> gSkips;
std::vector<AnswerEntry> gAnswers;
std::vector<Entry> gHandlers;
std::vector<FrameEntry> gFrameHandlers;
std::vector<ScopeEntry> gScopes;
std::unique_ptr<Table> gLiveTable;
std::vector<std::unique_ptr<Table>> gRetired;
std::atomic<Table const*> gTable{nullptr};

std::atomic<bool> gToldNoEndToken{false};
std::atomic<int> gInFlight{0};
thread_local int tInFlight = 0;

// UObject::CallFunction(Stack, Result, Function), as the engine calls it.
using tCallFunction = void(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function);

std::atomic<bool> gInstalled{false};
tCallFunction* gCallFunctionOrig = nullptr;

std::atomic<BeginCrumb> gBeginCrumb{nullptr};
std::atomic<EndCrumb> gEndCrumb{nullptr};
std::atomic<Observer> gObserver{nullptr};

void PublishLocked() {
    std::unique_ptr<Table> next;
    std::size_t const total = gScopes.size() + gSkips.size() + gAnswers.size() + gHandlers.size() + gFrameHandlers.size();
    if (total > 0) {
        struct Grouped {
            std::vector<ScopedCall::Registration> scopes;
            std::vector<SkipHandler> skips;
            std::vector<AnswerHandler> answers;
            std::vector<Handler> posts;
            std::vector<FramePostHandler> frames;
        };
        std::unordered_map<void const*, Grouped> byFn;
        byFn.reserve(total);
        for (ScopeEntry const& e : gScopes) byFn[e.function].scopes.push_back(e.registration);
        for (SkipEntry const& e : gSkips) byFn[e.function].skips.push_back(e.handler);
        for (AnswerEntry const& e : gAnswers) byFn[e.function].answers.push_back(e.handler);
        for (Entry const& e : gHandlers) byFn[e.function].posts.push_back(e.handler);
        for (FrameEntry const& e : gFrameHandlers) byFn[e.function].frames.push_back(e.handler);

        next = std::make_unique<Table>();
        next->map.Reserve(byFn.size());
        next->scopes.reserve(gScopes.size());
        next->skips.reserve(gSkips.size());
        next->answers.reserve(gAnswers.size());
        next->posts.reserve(gHandlers.size());
        next->frames.reserve(gFrameHandlers.size());
        for (auto const& [fn, grp] : byFn) {
            Bucket b{};
            b.scopeOff = static_cast<std::uint32_t>(next->scopes.size());
            b.scopeCount = static_cast<std::uint32_t>(grp.scopes.size());
            next->scopes.insert(next->scopes.end(), grp.scopes.begin(), grp.scopes.end());
            b.skipOff = static_cast<std::uint32_t>(next->skips.size());
            b.skipCount = static_cast<std::uint32_t>(grp.skips.size());
            next->skips.insert(next->skips.end(), grp.skips.begin(), grp.skips.end());
            b.answerOff = static_cast<std::uint32_t>(next->answers.size());
            b.answerCount = static_cast<std::uint32_t>(grp.answers.size());
            next->answers.insert(next->answers.end(), grp.answers.begin(), grp.answers.end());
            b.postOff = static_cast<std::uint32_t>(next->posts.size());
            b.postCount = static_cast<std::uint32_t>(grp.posts.size());
            next->posts.insert(next->posts.end(), grp.posts.begin(), grp.posts.end());
            b.frameOff = static_cast<std::uint32_t>(next->frames.size());
            b.frameCount = static_cast<std::uint32_t>(grp.frames.size());
            next->frames.insert(next->frames.end(), grp.frames.begin(), grp.frames.end());
            next->map.EmplaceOrGet(fn) = b;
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

void CallFunctionBody(Table const* table, Bucket const* bucket, ue3::Object* context, FFrame* stack, void* result,
    ue3::Function* function) {
    if (Observer const observer = gObserver.load(std::memory_order_relaxed)) {
        observer(context, function, stack != nullptr ? ReadNode(stack) : nullptr);
    }
    if (bucket != nullptr) {
        SkipHandler const* const skips = table->skips.data() + bucket->skipOff;
        for (std::uint32_t i = 0; i < bucket->skipCount; ++i) {
            if (TrySkip(context, stack, function, skips[i])) {
                return;
            }
        }
        AnswerHandler const* const answers = table->answers.data() + bucket->answerOff;
        for (std::uint32_t i = 0; i < bucket->answerCount; ++i) {
            if (TryAnswer(context, stack, result, function, answers[i])) {
                return;
            }
        }
    }
    gCallFunctionOrig(context, stack, result, function);
    if (bucket == nullptr) {
        return;
    }
    if (bucket->postCount > 0) {
        Handler const* const posts = table->posts.data() + bucket->postOff;
        for (std::uint32_t i = 0; i < bucket->postCount; ++i) {
            BeginCrumb const begin = gBeginCrumb.load(std::memory_order_relaxed);
            EndCrumb const end = gEndCrumb.load(std::memory_order_relaxed);
            std::uint64_t const crumb = begin != nullptr ? begin(function, context) : 0;
            posts[i](context, function, result);
            if (begin != nullptr && end != nullptr) {
                end(crumb);
            }
        }
    }
    if (bucket->frameCount > 0) {
        FramePostHandler const* const frames = table->frames.data() + bucket->frameOff;
        for (std::uint32_t i = 0; i < bucket->frameCount; ++i) {
            BeginCrumb const begin = gBeginCrumb.load(std::memory_order_relaxed);
            EndCrumb const end = gEndCrumb.load(std::memory_order_relaxed);
            std::uint64_t const crumb = begin != nullptr ? begin(function, context) : 0;
            frames[i](context, function, stack != nullptr ? ReadNode(stack) : nullptr, stack != nullptr ? ReadLocals(stack) : nullptr,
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
void ScopedCallFunction(Table const* table, Bucket const* bucket, ue3::Object* context, FFrame* stack, void* result,
    ue3::Function* function) {
    ScopedCall::Invocation invocation;
    FFrame* const outerStack = tScopedStack;
    __try {
        tScopedStack = stack;
        ScopedCall::Registration const* const scopes = table->scopes.data() + bucket->scopeOff;
        for (std::uint32_t i = 0; i < bucket->scopeCount; ++i) {
            invocation.Begin(scopes[i], context, function);
        }
        tScopedStack = outerStack;  // only the Enters see it: the call below may make scoped calls of its own
        CallFunctionBody(table, bucket, context, stack, result, function);
    } __finally {
        tScopedStack = outerStack;
        invocation.End();
    }
}

void CallFunctionHook(ue3::Object* context, FFrame* stack, void* result, ue3::Function* function) {
    gInFlight.fetch_add(1, std::memory_order_acquire);
    ++tInFlight;
    __try {
        Table const* const table = gTable.load(std::memory_order_acquire);
        Bucket const* const bucket = table != nullptr ? table->map.Find(function) : nullptr;
        if (bucket != nullptr && bucket->scopeCount > 0) {
            ScopedCallFunction(table, bucket, context, stack, result, function);
        } else if (bucket == nullptr && gObserver.load(std::memory_order_relaxed) == nullptr) {
            // Fast path: 99%+ of UnrealScript calls have no handlers or observer — O(1) miss straight to original.
            gCallFunctionOrig(context, stack, result, function);
        } else {
            CallFunctionBody(table, bucket, context, stack, result, function);
        }
    } __finally {
        --tInFlight;
        gInFlight.fetch_sub(1, std::memory_order_release);
    }
}

ue3::Kept MakeKept(ue3::Function* fn) {
    return ue3::runtime::Up() ? ue3::Kept(fn) : ue3::Kept{};
}

} // namespace

bool AddScopedHandler(ue3::Function* function, ScopedCall::Enter enter, ScopedCall::Leave leave) {
    if (!function || !enter || !leave) return false;
    std::lock_guard const lock(gWriteMutex);
    std::size_t count = 0;
    for (auto const& entry : gScopes) {
        if (entry.function == function && entry.registration.enter == enter && entry.registration.leave == leave) return true;
        if (entry.function == function && ++count >= ScopedCall::kCapacity) return false;
    }
    gScopes.push_back({function, MakeKept(function), {enter, leave}});
    PublishLocked();
    return true;
}

void AddPostHandler(ue3::Function* function, Handler handler) {
    if (function == nullptr || handler == nullptr) return;
    std::lock_guard const lock(gWriteMutex);
    for (auto const& entry : gHandlers) {
        if (entry.function == function && entry.handler == handler) return;
    }
    gHandlers.push_back({function, MakeKept(function), handler});
    PublishLocked();
}

void AddFramePostHandler(ue3::Function* function, FramePostHandler handler) {
    if (function == nullptr || handler == nullptr) return;
    std::lock_guard const lock(gWriteMutex);
    for (auto const& entry : gFrameHandlers) {
        if (entry.function == function && entry.handler == handler) return;
    }
    gFrameHandlers.push_back({function, MakeKept(function), handler});
    PublishLocked();
}

void AddSkipHandler(ue3::Function* function, SkipHandler handler) {
    if (function == nullptr || handler == nullptr) return;
    std::lock_guard const lock(gWriteMutex);
    for (auto const& entry : gSkips) {
        if (entry.function == function && entry.handler == handler) return;
    }
    gSkips.push_back({function, MakeKept(function), handler});
    PublishLocked();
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
    std::lock_guard const lock(gWriteMutex);
    for (auto const& entry : gAnswers) {
        if (entry.function == function && entry.handler == handler) return;
    }
    gAnswers.push_back({function, MakeKept(function), handler});
    PublishLocked();
}

void PruneDead() {
    if (!ue3::runtime::Up()) {
        return;
    }
    std::lock_guard const lock(gWriteMutex);
    auto const dead = [](auto const& e) {
        return e.kept ? (e.kept.Live() == nullptr) : !ue3::runtime::IsAlive(e.function);
    };
    std::size_t const dropped = std::erase_if(gScopes, dead) + std::erase_if(gSkips, dead) +
        std::erase_if(gAnswers, dead) + std::erase_if(gHandlers, dead) + std::erase_if(gFrameHandlers, dead);
    if (dropped > 0) {
        PublishLocked();
    }
}

void ClearHandlers() {
    std::lock_guard const lock(gWriteMutex);
    gScopes.clear();
    gHandlers.clear();
    gFrameHandlers.clear();
    gSkips.clear();
    gAnswers.clear();
    PublishLocked();
    if (!gInstalled.load(std::memory_order_acquire) && gInFlight.load(std::memory_order_acquire) == 0) {
        gRetired.clear();
    }
}

void SetObserver(Observer observer) {
    gObserver.store(observer, std::memory_order_release);
}

void SetBreadcrumbs(BeginCrumb begin, EndCrumb end) {
    gEndCrumb.store(end, std::memory_order_release);
    gBeginCrumb.store(begin, std::memory_order_release);
}

bool Install(hook::Context& init) {
    auto* const target = init.ResolveTyped<tCallFunction>(addresses::kCallFunction);
    if (target == nullptr) {
        log::Error("failed to resolve UObject::CallFunction");
        return false;
    }
    std::size_t count = 0;
    {
        std::lock_guard const lock(gWriteMutex);
        count = gHandlers.size();
    }
    if (!hook::Install(init, kHookName, target, &CallFunctionHook, gCallFunctionOrig)) {
        log::Error("failed to hook UObject::CallFunction");
        return false;
    }
    gInstalled.store(true, std::memory_order_release);
    log::Info("hooked UObject::CallFunction ({} handlers)", count);
    return true;
}

bool Installed() {
    return gInstalled.load(std::memory_order_acquire);
}

bool Uninstall(hook::Context& init) {
    if (!gInstalled.load(std::memory_order_acquire)) {
        return true;
    }
    if (!hook::Uninstall(init, kHookName)) {
        return false;  // still live, and still calling gCallFunctionOrig
    }
    for (int wait = 0; wait < 200 && gInFlight.load(std::memory_order_acquire) > tInFlight; ++wait) {
        Sleep(1);
    }
    if (gInFlight.load(std::memory_order_acquire) > 0) {
        log::Warn("call function: {} call(s) still in flight after unhook; keeping mod loaded",
            gInFlight.load(std::memory_order_relaxed));
        return false;
    }
    gInstalled.store(false, std::memory_order_release);
    {
        std::lock_guard const lock(gWriteMutex);
        gRetired.clear();
    }
    log::Info("unhooked UObject::CallFunction");
    return true;
}

} // namespace mevr::engine::call_function
