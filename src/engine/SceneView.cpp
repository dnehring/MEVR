// SPDX-License-Identifier: MIT
#include "engine/SceneView.hpp"

#include "core/Hook.hpp"
#include "core/Log.hpp"
#include "engine/Addresses.hpp"
#include "engine/NativeHook.hpp"

#include <Windows.h>
#include <intrin.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace mevr::engine::scene_view {
namespace {

constexpr char const* kHookName = "ULocalPlayer::CalcSceneView";

struct Addresses {
    std::uint32_t calcSceneView;  // RVA of ULocalPlayer::CalcSceneView
    std::uint32_t primaryReturn;  // RVA its gameplay call in FViewportClient::Draw returns to (0: unknown)
    std::uint32_t drawStart;      // FViewportClient::Draw's range: with no known return address,
    std::uint32_t drawEnd;        // any call from inside it counts as the player view
};

// All verified as function starts (and the LE1 return address as inside Draw, the ends as .pdata ends) in each
// exe's .pdata (tools/verify_rvas.py), and checked at attach (engine/Addresses.hpp). Source of the facts:
// Halcyon's MassEffect1/2/3-VR (research/13).
constexpr Addresses kAddresses{addresses::kCalcSceneView, addresses::kCalcSceneViewPrimaryReturn, addresses::kViewportDraw,
    addresses::kViewportDrawEnd};

using tCalcSceneView = void*(void* player, void* viewFamily, void* viewLocation, void* viewRotation,
    void* viewport, void* viewDrawer);
NativeHook<tCalcSceneView> gHook;
std::atomic<BeforePrimaryView> gBefore{nullptr};
std::uintptr_t gModuleBase = 0;
std::uintptr_t gPrimaryReturn = 0;
std::uintptr_t gDrawStart = 0;
std::uintptr_t gDrawEnd = 0;
// Distinct player-view callers and their counts (LE2/LE3: pins the call site on the first run;
// two sites in one Draw would show up here). Game thread.
struct CallerCount {
    std::uintptr_t caller = 0;
    unsigned count = 0;
};
CallerCount gPrimaryCallers[4];

thread_local bool tInPrimary = false;

std::atomic<unsigned> gPrimaryCalls{0};
std::atomic<unsigned> gOtherCalls{0};
std::atomic<std::uintptr_t> gLastOtherCaller{0};

// Clears the flag even if the engine call unwinds.
struct PrimaryScope {
    PrimaryScope() { tInPrimary = true; }
    ~PrimaryScope() { tInPrimary = false; }
    PrimaryScope(PrimaryScope const&) = delete;
    PrimaryScope& operator=(PrimaryScope const&) = delete;
};

void* CalcSceneViewBody(std::uintptr_t caller, void* player, void* viewFamily, void* viewLocation, void* viewRotation,
    void* viewport, void* viewDrawer) {
    bool const primary = gPrimaryReturn != 0 ? caller == gPrimaryReturn : caller >= gDrawStart && caller < gDrawEnd;
    if (!primary || tInPrimary) {
        gOtherCalls.fetch_add(1, std::memory_order_relaxed);
        gLastOtherCaller.store(caller, std::memory_order_relaxed);
        return gHook.Orig()(player, viewFamily, viewLocation, viewRotation, viewport, viewDrawer);
    }
    gPrimaryCalls.fetch_add(1, std::memory_order_relaxed);
    for (CallerCount& slot : gPrimaryCallers) {
        if (slot.caller == caller || slot.caller == 0) {
            slot.caller = caller;
            ++slot.count;
            break;
        }
    }
    if (BeforePrimaryView const before = gBefore.load(std::memory_order_acquire)) {
        before();
    }
    PrimaryScope const scope;
    return gHook.Orig()(player, viewFamily, viewLocation, viewRotation, viewport, viewDrawer);
}

void* CalcSceneViewHook(void* player, void* viewFamily, void* viewLocation, void* viewRotation,
    void* viewport, void* viewDrawer) {
    auto const caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
    gHook.Enter();
    void* result = nullptr;
    __try {
        result = CalcSceneViewBody(caller, player, viewFamily, viewLocation, viewRotation, viewport, viewDrawer);
    } __finally {
        gHook.Leave();
    }
    return result;
}

// The decrypted entry bytes, logged once so a byte signature can be pinned later.
std::string EntryBytes(void const* address) {
    auto const* const bytes = static_cast<unsigned char const*>(address);
    std::string text;
    for (int i = 0; i < 16; ++i) {
        text += std::format("{:02x} ", bytes[i]);
    }
    return text;
}

} // namespace

bool Install(hook::Context& init, BeforePrimaryView before) {
    if (kAddresses.calcSceneView == 0) {
        log::Warn("CalcSceneView: no address for this game; render-only head tracking unavailable");
        return false;
    }
    gModuleBase = init.ModuleBase();
    gPrimaryReturn = kAddresses.primaryReturn != 0 ? reinterpret_cast<std::uintptr_t>(init.Resolve(kAddresses.primaryReturn)) : 0;
    gDrawStart = reinterpret_cast<std::uintptr_t>(init.Resolve(kAddresses.drawStart));
    gDrawEnd = reinterpret_cast<std::uintptr_t>(init.Resolve(kAddresses.drawEnd));
    if (gPrimaryReturn == 0) {
        log::Info("CalcSceneView: player view = any call from FViewportClient::Draw (call site not pinned yet)");
    }
    gBefore.store(before, std::memory_order_release);
    void* target = nullptr;
    if (!gHook.Install(init, kHookName, kAddresses.calcSceneView, &CalcSceneViewHook, &target)) {
        gBefore.store(nullptr, std::memory_order_release);
        return false;
    }
    log::Info("hooked {} at {} (entry bytes {})", kHookName, target, EntryBytes(target));
    return true;
}

bool Uninstall(hook::Context& init, bool waitForCalls) {
    if (!gHook.Installed()) {
        return true;
    }
    gBefore.store(nullptr, std::memory_order_release);  // the handler belongs to a mod that's shutting down
    bool const drained = gHook.Uninstall(init, kHookName, waitForCalls);
    if (!gHook.Installed()) {
        log::Info("unhooked {}", kHookName);
    }
    return drained;
}

bool InPrimaryView() {
    return tInPrimary;
}

unsigned OtherCalls() {
    return gOtherCalls.load(std::memory_order_relaxed);
}

void LogStats() {
    if (!gHook.Installed()) {
        return;
    }
    unsigned const primary = gPrimaryCalls.exchange(0);
    unsigned const other = gOtherCalls.exchange(0);
    std::uintptr_t const lastOther = gLastOtherCaller.load();
    std::string callers;
    for (CallerCount& slot : gPrimaryCallers) {
        if (slot.caller != 0) {
            callers += std::format(" exe+0x{:X}x{}", slot.caller - gModuleBase, slot.count);
        }
        slot = {};
    }
    if (other > 0) {
        log::Info("    scene views: {} primary (from{}), {} other (last other caller exe+0x{:X})", primary, callers, other,
            lastOther - gModuleBase);
    } else {
        log::Info("    scene views: {} primary (from{})", primary, callers);
    }
}

} // namespace mevr::engine::scene_view
