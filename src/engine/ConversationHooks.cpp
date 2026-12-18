// SPDX-License-Identifier: MIT
#include "engine/ConversationHooks.hpp"

#include "core/Exe.hpp"
#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"
#include "engine/NativeHook.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace mevr::engine::conversation_hooks {
namespace {

#if defined(MEVR_GAME_LE3)
constexpr char const* kPlaceHookName = "UBioConversationController::SetPositionRotator";
#else
constexpr char const* kPlaceHookName = "UBioConversation::SetPositionRotator";
#endif
constexpr char const* kInterruptHookName = "ABioWorldInfo::InterruptConversation";
constexpr char const* kMoveTrackHookName = "AActor::MoveWithInterpMoveTrack";

constexpr std::uint32_t kSetPositionRotatorRva = addresses::kConversationSetPositionRotator;
constexpr std::uint32_t kInterruptConversationRva = addresses::kInterruptConversation;
constexpr std::uint32_t kMoveTrackRva = addresses::kMoveWithInterpMoveTrack;

// ME3's placement is the conversation controller's, with a fifth argument (drop to the floor) and, from two interp tracks'
// per-key placements, no controller (research/le3-conversations-in-world.md section 3.2): the detour takes and passes all five,
// and asks the provider without a conversation. ME1's and ME2's take four and always name the conversation.
#if defined(MEVR_GAME_LE3)
using tSetPositionRotator = void(void* conversation, void* actor, float* location, void* rotation, int dropToFloor);
constexpr bool kPlacementWithoutConversation = true;
#else
using tSetPositionRotator = void(void* conversation, void* actor, float* location, void* rotation);
constexpr bool kPlacementWithoutConversation = false;
#endif
// Where a move track wants its actor: the track's GetLocationAtTime in its vtable (MoveWithInterpMoveTrack reads it there):
// LE1 +0x390, ME2 +0x388, ME3 +0x398 (research/le2-conversations-in-world.md section 2, research/le3-conversations-in-world.md
// section 3.1).
#if defined(MEVR_GAME_LE3)
constexpr std::size_t kTrackPlaceSlot = 0x398;
#elif defined(MEVR_GAME_LE2)
constexpr std::size_t kTrackPlaceSlot = 0x388;
#else
constexpr std::size_t kTrackPlaceSlot = 0x390;
#endif
using tInterruptConversation = void(void* worldInfo, void* newcomer);
using tMoveTrack = int(void* actor, void* track, void* instance, float time, float delta);  // UBOOL: whether it moved

NativeHook<tSetPositionRotator> gPlaceHook;
NativeHook<tInterruptConversation> gInterruptHook;
NativeHook<tMoveTrack> gMoveHook;
std::atomic<MoveTrackProvider> gMove{nullptr};
std::atomic<unsigned> gTrackMoves{0};
std::atomic<unsigned> gTrackKept{0};
std::atomic<KeepProvider> gKeep{nullptr};
std::atomic<InterruptProvider> gInterrupt{nullptr};
std::atomic<unsigned> gPlacements{0};
std::atomic<unsigned> gKept{0};
std::atomic<unsigned> gFacings{0};
std::atomic<unsigned> gInterrupts{0};
std::atomic<unsigned> gRefused{0};

// The providers' answers, guarded: a fault there means the game's own behaviour, never a fault in the engine's code.
bool AskKeep(KeepProvider provider, void const* conversation, void const* actor, float const* location) {
    __try {
        return provider(conversation, actor, location);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gKeep.store(nullptr, std::memory_order_relaxed);  // never again this load
        return false;
    }
}

bool AskInterrupt(InterruptProvider provider, void const* worldInfo, void const* newcomer) {
    __try {
        return provider(worldInfo, newcomer);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gInterrupt.store(nullptr, std::memory_order_relaxed);
        return false;
    }
}

bool AskMove(MoveTrackProvider provider, void const* actor, void const* track, void const* instance, float time) {
    __try {
        return provider(actor, track, instance, time);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        gMove.store(nullptr, std::memory_order_relaxed);
        return false;
    }
}

// No C++ objects with destructors in the hooks, so __finally keeps the in-flight count right even when an exception
// unwinds through the engine's call.
#if defined(MEVR_GAME_LE3)
void SetPositionRotatorHook(void* conversation, void* actor, float* location, void* rotation, int dropToFloor) {
#else
void SetPositionRotatorHook(void* conversation, void* actor, float* location, void* rotation) {
#endif
    gPlaceHook.Enter();
    __try {
        float zero[3] = {0.0f, 0.0f, 0.0f};
        float* place = location;
        if (location != nullptr && (location[0] != 0.0f || location[1] != 0.0f || location[2] != 0.0f)) {
            gPlacements.fetch_add(1, std::memory_order_relaxed);
            KeepProvider const provider = gKeep.load(std::memory_order_relaxed);
            if (provider != nullptr && (conversation != nullptr || kPlacementWithoutConversation) && actor != nullptr &&
                AskKeep(provider, conversation, actor, location)) {
                place = zero;  // the game's own facing-only path: stopped, turned, not moved
                gKept.fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            gFacings.fetch_add(1, std::memory_order_relaxed);
        }
#if defined(MEVR_GAME_LE3)
        gPlaceHook.Orig()(conversation, actor, place, rotation, dropToFloor);
#else
        gPlaceHook.Orig()(conversation, actor, place, rotation);
#endif
    } __finally {
        gPlaceHook.Leave();
    }
}

void InterruptConversationHook(void* worldInfo, void* newcomer) {
    gInterruptHook.Enter();
    __try {
        gInterrupts.fetch_add(1, std::memory_order_relaxed);
        InterruptProvider const provider = gInterrupt.load(std::memory_order_relaxed);
        if (provider != nullptr && worldInfo != nullptr && AskInterrupt(provider, worldInfo, newcomer)) {
            gRefused.fetch_add(1, std::memory_order_relaxed);
        } else {
            gInterruptHook.Orig()(worldInfo, newcomer);
        }
    } __finally {
        gInterruptHook.Leave();
    }
}

int MoveTrackHook(void* actor, void* track, void* instance, float time, float delta) {
    gMoveHook.Enter();
    int moved = 0;
    __try {
        gTrackMoves.fetch_add(1, std::memory_order_relaxed);
        MoveTrackProvider const provider = gMove.load(std::memory_order_relaxed);
        if (provider != nullptr && actor != nullptr && AskMove(provider, actor, track, instance, time)) {
            gTrackKept.fetch_add(1, std::memory_order_relaxed);
        } else {
            moved = gMoveHook.Orig()(actor, track, instance, time, delta);
        }
    } __finally {
        gMoveHook.Leave();
    }
    return moved;
}

} // namespace

bool Install(hook::Context& init) {
    // The move track's hook is its own: the other two work without it.
    if (!gMoveHook.Installed() && kMoveTrackRva != 0) {
        if (gMoveHook.Install(init, kMoveTrackHookName, kMoveTrackRva, &MoveTrackHook)) {
            log::Info("hooked {}", kMoveTrackHookName);
        }
    }
    // The interruption is optional (a game without it has no flowed chains to protect: ME3's is another function, ME2's isn't
    // pinned); the placement isn't.
    constexpr bool kInterrupts = kInterruptConversationRva != 0;
    if (gPlaceHook.Installed() && (gInterruptHook.Installed() || !kInterrupts)) {
        return true;
    }
    if (kSetPositionRotatorRva == 0) {
        log::Warn("convo hooks: no placement address for this game: placements are undone after the fact, flowed chains unprotected");
        return false;
    }
    void* const place = init.Resolve(kSetPositionRotatorRva);
    void* const interrupt = kInterrupts ? init.Resolve(kInterruptConversationRva) : nullptr;
    if (place == nullptr || !exe::IsFunctionStart(place) || (kInterrupts && (interrupt == nullptr || !exe::IsFunctionStart(interrupt)))) {
        log::Error("convo hooks: {} or {} is not a function start; not hooking", place, interrupt);
        return false;
    }
    if (!gPlaceHook.Installed() && gPlaceHook.Install(init, kPlaceHookName, kSetPositionRotatorRva, &SetPositionRotatorHook)) {
        log::Info("hooked {}", kPlaceHookName);
    }
    if (kInterrupts && !gInterruptHook.Installed() &&
        gInterruptHook.Install(init, kInterruptHookName, kInterruptConversationRva, &InterruptConversationHook)) {
        log::Info("hooked {}", kInterruptHookName);
    }
    return gPlaceHook.Installed() && (gInterruptHook.Installed() || !kInterrupts);
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    gKeep.store(nullptr, std::memory_order_relaxed);
    gInterrupt.store(nullptr, std::memory_order_relaxed);
    gMove.store(nullptr, std::memory_order_relaxed);
    bool ok = true;
    if (gMoveHook.Installed()) {
        ok = gMoveHook.Uninstall(init, kMoveTrackHookName, waitForCalls) && ok;
        if (!gMoveHook.Installed()) log::Info("unhooked {}", kMoveTrackHookName);
    }
    if (gPlaceHook.Installed()) {
        ok = gPlaceHook.Uninstall(init, kPlaceHookName, waitForCalls) && ok;
        if (!gPlaceHook.Installed()) log::Info("unhooked {}", kPlaceHookName);
    }
    if (gInterruptHook.Installed()) {
        ok = gInterruptHook.Uninstall(init, kInterruptHookName, waitForCalls) && ok;
        if (!gInterruptHook.Installed()) log::Info("unhooked {}", kInterruptHookName);
    }
    return ok;
}

bool Installed() {
    return gPlaceHook.Installed() && (gInterruptHook.Installed() || kInterruptConversationRva == 0);
}

bool MoveTrackInstalled() {
    return gMoveHook.Installed();
}

void SetKeepProvider(KeepProvider provider) {
    gKeep.store(provider, std::memory_order_relaxed);
}

void SetInterruptProvider(InterruptProvider provider) {
    gInterrupt.store(provider, std::memory_order_relaxed);
}

void SetMoveTrackProvider(MoveTrackProvider provider) {
    gMove.store(provider, std::memory_order_relaxed);
}

bool MoveTrackPlace(void const* track, void const* instance, float time, float place[3]) {
    using tGetLocationAtTime = int(void* track, void* instance, float time, float* place, int* rotation);
    if (track == nullptr || instance == nullptr || place == nullptr) {
        return false;
    }
    __try {
        auto const* const table = *reinterpret_cast<void* const* const*>(track);
        auto* const get = reinterpret_cast<tGetLocationAtTime*>(table[kTrackPlaceSlot / sizeof(void*)]);
        // The slot must point into the game's own code (a function start), or the layout is not the one read.
        if (get == nullptr || !exe::IsFunctionStart(reinterpret_cast<void const*>(get))) {
            return false;
        }
        float at[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        int rotation[4] = {0, 0, 0, 0};
        if (get(const_cast<void*>(track), const_cast<void*>(instance), time, at, rotation) == 0) {
            return false;
        }
        place[0] = at[0];
        place[1] = at[1];
        place[2] = at[2];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

namespace {
// The move track's position curve (Engine.InterpTrackMove.PosTrack: FInterpCurveVector, its Points' InVal the key times).
ue3::FieldRef gPosTrack{"Engine.InterpTrackMove", "PosTrack", ue3::kEveryGame};
ue3::FieldRef gPosPoints{gPosTrack, "Points"};
ue3::FieldRef gPosInVal{gPosPoints, "InVal"};
} // namespace

bool MoveTrackEnd(void const* track, void const* instance, float place[3]) {
    auto* const t = static_cast<ue3::Object*>(const_cast<void*>(track));
    auto* const i = static_cast<ue3::Object*>(const_cast<void*>(instance));
    if (t == nullptr || i == nullptr || place == nullptr || !ue3::runtime::IsAlive(t) || !ue3::runtime::IsAlive(i)) {
        return false;
    }
    void* const curve = gPosTrack.Address(t);
    auto const points = curve != nullptr ? gPosPoints.ElementsOf(curve, 4096) : std::nullopt;
    if (!points || points->count <= 0) {
        return false;
    }
    auto const last = gPosInVal.Read<float>(points->At(points->count - 1));
    return last && MoveTrackPlace(track, instance, *last, place);
}

Stats Totals() {
    Stats stats;
    stats.placements = gPlacements.load(std::memory_order_relaxed);
    stats.kept = gKept.load(std::memory_order_relaxed);
    stats.facings = gFacings.load(std::memory_order_relaxed);
    stats.interrupts = gInterrupts.load(std::memory_order_relaxed);
    stats.refused = gRefused.load(std::memory_order_relaxed);
    stats.trackMoves = gTrackMoves.load(std::memory_order_relaxed);
    stats.trackKept = gTrackKept.load(std::memory_order_relaxed);
    return stats;
}

} // namespace mevr::engine::conversation_hooks
