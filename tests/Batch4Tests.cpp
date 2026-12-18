// SPDX-License-Identifier: MIT
// Unit tests for Batch 4 unifications: InputArbiter, PadPolicy seqlock, DeviceResourceTracker,
// and vr::vfx::Frame::Reset().
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "core/vr/InputArbiter.hpp"
#include "core/vr/PadPolicy.hpp"
#include "core/vr/VfxDash.hpp"
#include "plugin/ModChannel.hpp"

#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

namespace {

int gFailures = 0;
void Check(bool ok, char const* expr, int line) {
    if (!ok) {
        std::printf("FAIL Batch4Tests.cpp:%d: %s\n", line, expr);
        ++gFailures;
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

void TestInputArbiter() {
    using namespace mevr::vr::input_arbiter;

    // R3 priority: Menu > StickChord > VehicleOptics > SquadPowerWheel.
    {
        Sense s{};
        s.controllersActive = true;
        s.rightClickDown = true;
        s.r3Pressed = true;
        s.onFoot = true;
        s.powerHoldEnabled = true;
        Grant g = Resolve(s);
        CHECK(g.r3 == R3Owner::SquadPowerWheel);
        CHECK(g.r3AllowedForPowerHold);
        CHECK(!g.r3EdgeForVehicleOptics);

        // L3+R3 chord always wins over both squad power wheel and vehicle optics.
        s.leftClickDown = true;
        g = Resolve(s);
        CHECK(g.r3 == R3Owner::StickChord);
        CHECK(!g.r3AllowedForPowerHold);
        CHECK(!g.r3EdgeForVehicleOptics);

        // In vehicle with optics available: VehicleOptics wins and suppresses SquadPowerWheel.
        s.leftClickDown = false;
        s.onFoot = false;
        s.inVehicle = true;
        s.vehicleOpticsAvailable = true;
        g = Resolve(s);
        CHECK(g.r3 == R3Owner::VehicleOptics);
        CHECK(g.r3EdgeForVehicleOptics);
        CHECK(g.vehicleOpticsClaimsR3);
        CHECK(!g.r3AllowedForPowerHold);

        // Menu open overrides everything.
        s.menuOpen = true;
        g = Resolve(s);
        CHECK(g.r3 == R3Owner::Menu);
        CHECK(!g.r3EdgeForVehicleOptics);
        CHECK(!g.r3AllowedForPowerHold);
    }

    // Left squeeze priority: Throwables > Vent > Voice > PowerWheel > SupportGrip > Reload.
    {
        Sense s{};
        s.onFoot = true;
        s.leftSqueezeVoice = true;
        s.leftSqueezePowerWheel = true;
        Grant g = Resolve(s);
        CHECK(g.leftSqueeze == LeftSqueezeOwner::Voice);
        CHECK(g.leftSqueezeBlockedForPowerWheel);
        CHECK(g.leftSqueezeBlockedForReload);

        s.leftSqueezeVent = true;
        CHECK(Resolve(s).leftSqueeze == LeftSqueezeOwner::Vent);

        s.leftSqueezeThrowables = true;
        CHECK(Resolve(s).leftSqueeze == LeftSqueezeOwner::Throwables);

        s = Sense{};
        s.onFoot = true;
        g = Resolve(s);
        CHECK(g.leftSqueeze == LeftSqueezeOwner::Reload);
        CHECK(!g.leftSqueezeBlockedForReload);
        CHECK(!g.leftSqueezeBlockedForPowerWheel);
    }

    // B button priority: UI/wheels/placement > GameMelee (meleeKeepsB=false) > ReloadOnB.
    {
        Sense s{};
        s.onFoot = true;
        s.meleeKeepsB = true;
        CHECK(Resolve(s).b == BOwner::Reload && Resolve(s).reloadBAllowed);

        s.squadPlaceHolding = true;
        CHECK(Resolve(s).b == BOwner::Menu && !Resolve(s).reloadBAllowed);

        s.squadPlaceHolding = false;
        s.powerWheelOpen = true;
        CHECK(Resolve(s).b == BOwner::Menu && !Resolve(s).reloadBAllowed);

        s.powerWheelOpen = false;
        s.meleeKeepsB = false;
        CHECK(Resolve(s).b == BOwner::GameMelee && !Resolve(s).reloadBAllowed);
    }

    // Right grip priority: Throwables > Vehicle > Holsters.
    {
        Sense s{};
        s.rightGripHolsters = true;
        CHECK(Resolve(s).rightGrip == RightGripOwner::Holsters);
        s.rightGripVehicle = true;
        CHECK(Resolve(s).rightGrip == RightGripOwner::Vehicle);
        s.rightGripThrowables = true;
        CHECK(Resolve(s).rightGrip == RightGripOwner::Throwables);
    }
}

void TestPadPolicySeqlock() {
    using namespace mevr::vr::pad_policy;
    PolicyLatch latch{0x1111ull};
    Policy a{};
    a.supportDistance = 0.05f;
    a.supportAcquire = 0.10f;
    a.supportRelease = 0.20f;
    a.flags = 0xAAAABBBBCCCCDDDDull;
    Policy b{};
    b.supportDistance = 0.42f;
    b.supportAcquire = 0.15f;
    b.supportRelease = 0.30f;
    b.flags = 0x1111222233334444ull;

    latch.Store(a, 100);
    std::atomic<bool> stop{false};
    std::atomic<int> torn{0};
    std::thread reader([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            Snapshot const s = latch.Load();
            bool const matchA = s.inputMs == 100 && s.policy.supportDistance == a.supportDistance && s.policy.flags == a.flags;
            bool const matchB = s.inputMs == 200 && s.policy.supportDistance == b.supportDistance && s.policy.flags == b.flags;
            if (!matchA && !matchB) {
                torn.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    for (int i = 0; i < 40000; ++i) {
        if ((i & 1) == 0) {
            latch.Store(a, 100);
        } else {
            latch.Store(b, 200);
        }
    }
    stop.store(true, std::memory_order_relaxed);
    reader.join();
    CHECK(torn.load() == 0);
}

void TestVfxFrameReset() {
    mevr::vr::vfx::Frame frame{};
    frame.sprites.reserve(16);
    frame.trails.reserve(8);
    frame.sprites.emplace_back();
    frame.impactAt = {1.0f, 2.0f, 3.0f};
    frame.travel = {0.5f, 0.25f, 0.75f};
    frame.palettesSet = 3;
    frame.emblemCount = 4;
    frame.lightCount = 2;
    frame.Reset();
    CHECK(frame.sprites.empty() && frame.sprites.capacity() >= 16);
    CHECK(frame.trails.empty() && frame.trails.capacity() >= 8);
    CHECK(frame.impactAt.x == 0.0f && frame.impactAt.y == 0.0f && frame.impactAt.z == 0.0f);
    CHECK(frame.travel.x == 0.0f && frame.travel.y == 0.0f && frame.travel.z == -1.0f);
    CHECK(frame.palettesSet == 0);
    CHECK(frame.emblemCount == 0);
    CHECK(frame.lightCount == 0);
}

std::vector<int> gReleaseOrder;
void ReleaseFirst() { gReleaseOrder.push_back(1); }
void ReleaseSecond() { gReleaseOrder.push_back(2); }
void ReleaseThird() { gReleaseOrder.push_back(3); }

void TestDeviceResourceTracker() {
    namespace res = mevr::d3d11::resources;
    gReleaseOrder.clear();
    res::Register("first", &ReleaseFirst);
    res::Register("second", &ReleaseSecond);
    res::Register("second-dup", &ReleaseSecond);  // deduplicated by function pointer
    res::Register("third", &ReleaseThird);

    CHECK(!res::ProcessExiting());
    res::ReleaseAll();
    CHECK(gReleaseOrder.size() == 3);
    if (gReleaseOrder.size() == 3) {
        CHECK(gReleaseOrder[0] == 3 && gReleaseOrder[1] == 2 && gReleaseOrder[2] == 1);  // LIFO
    }

    gReleaseOrder.clear();
    res::MarkProcessExiting();
    CHECK(res::ProcessExiting());
    res::ReleaseAll();
    CHECK(gReleaseOrder.empty());  // suppressed under process exit
}

int gModChannelResets = 0;
void TestResetCallback() { ++gModChannelResets; }

void TestModChannelAndRegistry() {
    mevr::host::ModChannel<int> ch;
    CHECK(!ch.Latest(100, 50).has_value());
    int const v = 42;
    ch.Publish(&v, 100);
    CHECK(ch.Latest(120, 50).value_or(0) == 42);
    CHECK(!ch.Latest(151, 50).has_value());  // expired
    CHECK(!ch.Latest(99, 50).has_value());   // clock reversal fails closed
    ch.Publish(nullptr, 130);
    CHECK(!ch.Latest(130, 50).has_value());

    gModChannelResets = 0;
    mevr::host::RegisterModReset(&TestResetCallback);
    mevr::host::RegisterModReset(&TestResetCallback);  // deduplicated
    mevr::host::ModChannelRegistry::ResetAll();
    CHECK(gModChannelResets == 1);
}

} // namespace

int main() {
    TestInputArbiter();
    TestPadPolicySeqlock();
    TestVfxFrameReset();
    TestDeviceResourceTracker();
    TestModChannelAndRegistry();
    if (gFailures == 0) {
        std::printf("batch 4 tests passed\n");
    }
    return gFailures == 0 ? 0 : 1;
}
