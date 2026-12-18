// SPDX-License-Identifier: MIT
// Unit tests for Batch 5 improvements:
// - mevr::PointerHashTable (O(1) open-addressing + RCU concurrent stress)
// - ue3::ClassRef / FunctionRef / FieldRef handle-epoch auto-invalidation, ObjectView zero-SEH
//   fast path, FieldRef struct-member UObject* refusal, and ue3::Params inline/heap buffers +
//   Reflection::CachedParameters invalidation
// - mevr::hook::Finalize() + re-install round-trip
// - ik::SafeMax / ik::SafeClamp NaN guards, ik::PoseArm straight-arm continuity across full reach,
//   and seated ik::PoseTorso two-pass convergence
// - game::one_call::Writes::AddFlag and partial-fault restoration in game::one_call::Call
#include "core/Hook.hpp"
#include "core/RcuFunctionTable.hpp"
#include "core/ik/ArmPose.hpp"
#include "core/ik/Ik.hpp"
#include "core/ik/Rigid.hpp"
#include "core/ik/TorsoPose.hpp"
#include "game/OneCallWrites.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Params.hpp"
#include "ue3/Reflect.hpp"
#include "ue3/Runtime.hpp"

#include <Windows.h>
#include <excpt.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <numbers>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

int gFailures = 0;
void Check(bool ok, char const* expr, int line) {
    if (!ok) {
        std::printf("FAIL Batch5Tests.cpp:%d: %s\n", line, expr);
        ++gFailures;
    }
}
#define CHECK(x) Check((x), #x, __LINE__)

// ---- Minimal ue3::runtime harness so ue3/Handles.cpp runs offline against a synthetic Reflection ----
mevr::ue3::Reflection* gTestReflection = nullptr;
bool gTestRuntimeUp = false;
int gGuardedCalls = 0;

bool CallGuardedHelper(void (*fn)(void*), void* context) {
    __try {
        fn(context);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

namespace mevr::ue3::runtime {
bool Up() { return gTestRuntimeUp && gTestReflection != nullptr; }
bool Ready() { return Up(); }
Reflection& Get() { return *gTestReflection; }
void FlushNotes() {
    if (gTestReflection != nullptr) {
        (void)gTestReflection->TakeNotes();
    }
}
bool Guarded(void (*fn)(void*), void* context) {
    ++gGuardedCalls;
    return CallGuardedHelper(fn, context);
}
std::string FullName(Object const* object) {
    return gTestReflection != nullptr ? gTestReflection->FullName(object) : "None";
}
} // namespace mevr::ue3::runtime

namespace {

using namespace mevr;

// ---- Synthetic UE3 reflection universe (modeled after ReflectTests.cpp) ----
ue3::Layout TestLayout() {
    ue3::Layout l;
    l.objectIndex = 0x08;
    l.objectFlags = 0x10;
    l.objectOuter = 0x18;
    l.objectName = 0x20;
    l.objectClass = 0x28;
    l.pendingKillFlag = 1ull << 40;
    l.processEventSlot = 0x10;
    l.fieldSuper = 0x30;
    l.fieldNext = 0x38;
    l.structChildren = 0x40;
    l.structPropertySize = 0x48;
    l.propertyArrayDim = 0x40;
    l.propertyElementSize = 0x44;
    l.propertyFlags = 0x48;
    l.propertyOffset = 0x50;
    l.propertyTyped = 0x58;
    l.functionFlags = 0x50;
    l.functionNative = 0x54;
    l.functionParmsSize = 0x56;
    l.functionReturnOffset = 0x58;
    l.functionFunc = 0x60;
    l.namePoolShift = 29;
    l.namePoolMask = 7;
    l.nameOffsetMask = 0x1FFFFFFF;
    l.nameChars = 0x0C;
    l.nameWideFlag = 0x40000000;
    return l;
}

struct FakeUniverse {
    static constexpr std::size_t kObjectSize = 0x100;

    ue3::Layout layout = TestLayout();
    std::vector<std::uint8_t> pool = std::vector<std::uint8_t>(16);
    std::uintptr_t bases[2]{};
    std::vector<std::unique_ptr<std::uint64_t[]>> storage;
    std::vector<ue3::Object*> objects;
    ue3::TArray<ue3::Object*> array;

    ue3::Object* pkgCore = nullptr;
    ue3::Object* pkgEngine = nullptr;
    ue3::Object* clsClass = nullptr;
    ue3::Object* clsStruct = nullptr;
    ue3::Object* clsFunction = nullptr;
    ue3::Object* clsProperty = nullptr;
    ue3::Object* clsIntProp = nullptr;
    ue3::Object* clsFloatProp = nullptr;
    ue3::Object* clsBoolProp = nullptr;
    ue3::Object* clsStructProp = nullptr;

    FakeUniverse() {
        pkgCore = Make("Core", nullptr, nullptr);
        pkgEngine = Make("Engine", nullptr, nullptr);
        clsClass = Make("Class", nullptr, pkgCore);
        Set(clsClass, layout.objectClass, clsClass);
        clsStruct = Make("Struct", clsClass, pkgCore);
        clsFunction = Make("Function", clsClass, pkgCore);
        clsProperty = Make("Property", clsClass, pkgCore);
        clsIntProp = Make("IntProperty", clsClass, pkgCore);
        clsFloatProp = Make("FloatProperty", clsClass, pkgCore);
        clsBoolProp = Make("BoolProperty", clsClass, pkgCore);
        clsStructProp = Make("StructProperty", clsClass, pkgCore);
        Set(clsIntProp, layout.fieldSuper, clsProperty);
        Set(clsFloatProp, layout.fieldSuper, clsProperty);
        Set(clsBoolProp, layout.fieldSuper, clsProperty);
        Set(clsStructProp, layout.fieldSuper, clsProperty);
        Set(clsClass, layout.fieldSuper, clsStruct);
        Set(clsFunction, layout.fieldSuper, clsStruct);
    }

    std::int32_t Name(std::string const& text) {
        while (pool.size() % 4 != 0) {
            pool.push_back(0);
        }
        std::size_t const at = pool.size();
        std::uint32_t const header = static_cast<std::uint32_t>(text.size()) << 20;
        pool.resize(at + layout.nameChars);
        std::memcpy(pool.data() + at, &header, sizeof(header));
        for (char c : text) {
            pool.push_back(static_cast<std::uint8_t>(c));
        }
        pool.push_back(0);
        return static_cast<std::int32_t>((1u << layout.namePoolShift) | static_cast<std::uint32_t>(at));
    }

    template <class T>
    void Set(ue3::Object* object, std::uint32_t offset, T const& value) {
        std::memcpy(reinterpret_cast<std::uint8_t*>(object) + offset, &value, sizeof(T));
    }

    ue3::Object* Make(std::string const& name, ue3::Object* cls, ue3::Object* outer) {
        storage.push_back(std::make_unique<std::uint64_t[]>(kObjectSize / 8));
        auto* const object = reinterpret_cast<ue3::Object*>(storage.back().get());
        Set(object, layout.objectIndex, static_cast<std::int32_t>(objects.size()));
        Set(object, layout.objectName, ue3::Name{Name(name), 0});
        Set(object, layout.objectClass, cls);
        Set(object, layout.objectOuter, outer);
        objects.push_back(object);
        return object;
    }

    ue3::Object* MakeProp(std::string const& name, ue3::Object* propCls, ue3::Object* owner,
        std::int32_t offset, std::int32_t elementSize, std::uint64_t flags = 0, ue3::Object* typed = nullptr,
        std::uint32_t boolMask = 0) {
        ue3::Object* const p = Make(name, propCls, owner);
        Set<std::int32_t>(p, layout.propertyArrayDim, 1);
        Set<std::int32_t>(p, layout.propertyElementSize, elementSize);
        Set<std::uint64_t>(p, layout.propertyFlags, flags);
        Set<std::int32_t>(p, layout.propertyOffset, offset);
        if (boolMask != 0) {
            Set<std::uint32_t>(p, layout.propertyTyped, boolMask);
        } else {
            Set<ue3::Object*>(p, layout.propertyTyped, typed);
        }
        return p;
    }

    void Link(ue3::Object* owner, std::vector<ue3::Object*> const& fields) {
        Set(owner, layout.structChildren, fields.empty() ? nullptr : fields.front());
        for (std::size_t i = 0; i + 1 < fields.size(); ++i) {
            Set(fields[i], layout.fieldNext, fields[i + 1]);
        }
        if (!fields.empty()) {
            Set<ue3::Object*>(fields.back(), layout.fieldNext, nullptr);
        }
    }

    ue3::Universe Universe() {
        bases[0] = 0;
        bases[1] = reinterpret_cast<std::uintptr_t>(pool.data());
        array.data = objects.data();
        array.count = static_cast<std::int32_t>(objects.size());
        array.max = array.count;
        ue3::Universe u;
        u.layout = layout;
        u.objects = &array;
        u.pools.bases = bases;
        u.pools.count = 2;
        return u;
    }
};

// ---- 1. RcuFunctionTable (PointerHashTable) ----
void TestRcuPointerHashTable() {
    struct Bucket {
        std::vector<int> ids;
    };

    PointerHashTable<Bucket> table;
    CHECK(table.Empty());
    CHECK(table.Find(nullptr) == nullptr);
    int sentinel = 0;
    CHECK(table.Find(&sentinel) == nullptr);

    constexpr int kCount = 200;
    std::vector<int> keys(kCount);
    table.Reserve(kCount);
    CHECK(table.Empty() && table.Size() == 0);
    // nullptr key must not corrupt empty-slot sentinels or grow Size().
    table.EmplaceOrGet(nullptr).ids.push_back(123);
    CHECK(table.Empty() && table.Find(nullptr) == nullptr);
    for (int i = 0; i < kCount; ++i) {
        table.EmplaceOrGet(&keys[i]).ids.push_back(i * 3 + 1);
    }
    CHECK(!table.Empty() && table.Size() == kCount);
    // Auto-grow & rehash past default capacity without calling Reserve().
    PointerHashTable<int> growing;
    for (int i = 0; i < 64; ++i) {
        growing.EmplaceOrGet(&keys[i]) = i + 10;
    }
    CHECK(growing.Size() == 64);
    for (int i = 0; i < 64; ++i) {
        int const* v = growing.Find(&keys[i]);
        CHECK(v != nullptr && *v == i + 10);
    }
    CHECK(growing.Find(&sentinel) == nullptr);
    // Idempotent duplicate lookup.
    table.EmplaceOrGet(&keys[42]).ids.push_back(999);
    for (int i = 0; i < kCount; ++i) {
        Bucket const* b = table.Find(&keys[i]);
        CHECK(b != nullptr);
        if (b != nullptr) {
            CHECK(!b->ids.empty() && b->ids[0] == i * 3 + 1);
            if (i == 42) {
                CHECK(b->ids.size() == 2 && b->ids[1] == 999);
            }
        }
    }
    CHECK(table.Find(&sentinel) == nullptr);

    // Concurrent RCU writer/reader stress test.
    std::vector<std::unique_ptr<PointerHashTable<int>>> retired;
    auto initial = std::make_unique<PointerHashTable<int>>();
    initial->Reserve(4);
    initial->EmplaceOrGet(&keys[0]) = 777;
    std::atomic<PointerHashTable<int> const*> published{initial.get()};
    retired.push_back(std::move(initial));

    std::atomic<bool> stop{false};
    std::atomic<int> readerErrors{0};
    auto reader = [&]() {
        while (!stop.load(std::memory_order_relaxed)) {
            auto const* snap = published.load(std::memory_order_acquire);
            int const* found = snap->Find(&keys[0]);
            if (found == nullptr || *found != 777) {
                readerErrors.fetch_add(1, std::memory_order_relaxed);
            }
        }
    };

    std::thread r1(reader);
    std::thread r2(reader);
    for (int iter = 1; iter <= 200; ++iter) {
        auto next = std::make_unique<PointerHashTable<int>>();
        next->Reserve(static_cast<std::size_t>(1 + (iter % 32)));
        next->EmplaceOrGet(&keys[0]) = 777;
        for (int k = 1; k <= (iter % 32); ++k) {
            next->EmplaceOrGet(&keys[k]) = iter + k;
        }
        published.store(next.get(), std::memory_order_release);
        retired.push_back(std::move(next));
    }
    stop.store(true, std::memory_order_relaxed);
    r1.join();
    r2.join();
    CHECK(readerErrors.load() == 0);
}

// ---- 2. ue3 Handles epoch, ObjectView zero-SEH, struct-member safety, Params inline/heap & cache ----
void TestUe3HandlesEpochAndParams() {
    FakeUniverse fake;

    // Build Engine.VecStruct { float X @ 0 } and Engine.Widget { int Count @ 0x80, bool bActive @ 0x84 mask 0x4, VecStruct Pos @ 0x88 }
    ue3::Object* const stVec = fake.Make("VecStruct", fake.clsStruct, fake.pkgEngine);
    ue3::Object* const propX = fake.MakeProp("X", fake.clsFloatProp, stVec, 0, 4);
    fake.Link(stVec, {propX});

    ue3::Object* const clsWidget = fake.Make("Widget", fake.clsClass, fake.pkgEngine);
    ue3::Object* const propCount = fake.MakeProp("Count", fake.clsIntProp, clsWidget, 0x80, 4);
    ue3::Object* const propActive = fake.MakeProp("bActive", fake.clsBoolProp, clsWidget, 0x84, 4, 0, nullptr, 0x4u);
    ue3::Object* const propPos = fake.MakeProp("Pos", fake.clsStructProp, clsWidget, 0x88, 12, 0, stVec);

    // Function Engine.Widget.SmallFn(int A @ 0, bool ReturnValue @ 4 mask 1) -> ParmsSize 8 (inline buffer)
    ue3::Object* const fnSmall = fake.Make("SmallFn", fake.clsFunction, clsWidget);
    fake.Set<std::uint16_t>(fnSmall, fake.layout.functionParmsSize, 8);
    ue3::Object* const pA = fake.MakeProp("A", fake.clsIntProp, fnSmall, 0, 4, ue3::property_flags::kParm);
    ue3::Object* const pRet = fake.MakeProp("ReturnValue", fake.clsBoolProp, fnSmall, 4, 4,
        ue3::property_flags::kParm | ue3::property_flags::kReturnParm, nullptr, 1u);
    fake.Link(fnSmall, {pA, pRet});

    // Function Engine.Widget.LargeFn(int BigTail @ 400) -> ParmsSize 404 (heap buffer > 256 B)
    ue3::Object* const fnLarge = fake.Make("LargeFn", fake.clsFunction, clsWidget);
    fake.Set<std::uint16_t>(fnLarge, fake.layout.functionParmsSize, 404);
    ue3::Object* const pTail = fake.MakeProp("BigTail", fake.clsIntProp, fnLarge, 400, 4, ue3::property_flags::kParm);
    fake.Link(fnLarge, {pTail});

    fake.Link(clsWidget, {propCount, propActive, propPos, fnSmall, fnLarge});

    ue3::Object* const inst = fake.Make("Widget_0", clsWidget, fake.pkgEngine);
    fake.Set<std::int32_t>(inst, 0x80, 1234);
    fake.Set<std::uint32_t>(inst, 0x84, 0x4u);
    fake.Set<float>(inst, 0x88, 42.5f);

    ue3::Reflection refl(fake.Universe());
    gTestReflection = &refl;
    gTestRuntimeUp = true;

    // Resolve ClassRef, FunctionRef, FieldRefs.
    ue3::ClassRef rWidget{"Engine.Widget", ue3::kEveryGame};
    ue3::FunctionRef rSmall{"Engine.Widget.SmallFn", ue3::kEveryGame};
    ue3::FieldRef fCount{"Engine.Widget", "Count", ue3::kEveryGame};
    ue3::FieldRef fActive{"Engine.Widget", "bActive", ue3::kEveryGame};
    ue3::FieldRef fPos{"Engine.Widget", "Pos", ue3::kEveryGame};
    ue3::FieldRef fPosX{fPos, "X"};
    ue3::FieldRef fParamA{rSmall, "A"};

    CHECK(rWidget.Get() == reinterpret_cast<ue3::Class*>(clsWidget));
    CHECK(rSmall.Get() == reinterpret_cast<ue3::Function*>(fnSmall));
    CHECK(fCount.Get() != nullptr && fCount.Get()->offset == 0x80);

    // ObjectView reads/writes execute with ZERO runtime::Guarded SEH frames.
    ue3::ObjectView const view{inst, reinterpret_cast<ue3::Class const*>(clsWidget)};
    gGuardedCalls = 0;
    auto const countViaView = fCount.Read<std::int32_t>(view);
    auto const activeViaView = fActive.ReadBool(view);
    CHECK(countViaView.has_value() && *countViaView == 1234);
    CHECK(activeViaView.has_value() && *activeViaView == true);
    CHECK(fActive.WriteBool(view, false));
    CHECK(fActive.ReadBool(view).value_or(true) == false);
    CHECK(gGuardedCalls == 0);

    // Raw Object* path invokes Guarded for class safety.
    CHECK(fCount.Read<std::int32_t>(inst).value_or(0) == 1234);
    CHECK(gGuardedCalls > 0);

    // Struct-member & parameter FieldRefs MUST refuse a UObject* directly, and accept struct/parm void*!
    CHECK(fPosX.In<float>(inst) == nullptr);
    CHECK(!fPosX.Read<float>(inst).has_value());
    CHECK(fParamA.In<std::int32_t>(inst) == nullptr);
    void* const posAddr = fPos.Address(view);
    CHECK(posAddr != nullptr);
    CHECK(fPosX.Read<float>(posAddr).has_value() && std::abs(*fPosX.Read<float>(posAddr) - 42.5f) < 1e-5f);

    // HandleEpoch invalidation: rename old Widget class and add a new Engine.Widget class in GObjects,
    // call ForgetClassIndex() + BumpHandleEpoch(), and verify ClassRef re-resolves automatically without Reset().
    fake.Set(clsWidget, fake.layout.objectName, ue3::Name{fake.Name("Widget_Old"), 0});
    ue3::Object* const clsWidgetNew = fake.Make("Widget", fake.clsClass, fake.pkgEngine);
    ue3::Object* const propCountNew = fake.MakeProp("Count", fake.clsIntProp, clsWidgetNew, 0x90, 4);
    fake.Link(clsWidgetNew, {propCountNew});
    refl = ue3::Reflection(fake.Universe());  // refreshes GObjects count to include clsWidgetNew
    refl.ForgetClassIndex();
    std::uint32_t const beforeEp = ue3::detail::HandleEpoch();
    ue3::detail::BumpHandleEpoch();
    CHECK(ue3::detail::HandleEpoch() != beforeEp);
    CHECK(rWidget.Get() == reinterpret_cast<ue3::Class*>(clsWidgetNew));
    CHECK(fCount.Get() != nullptr && fCount.Get()->offset == 0x90);

    // ue3::Params inline buffer (<= 256 B) vs heap buffer (> 256 B) and CachedParameters invalidation.
    auto* const fnSmallTyped = reinterpret_cast<ue3::Function const*>(fnSmall);
    auto* const fnLargeTyped = reinterpret_cast<ue3::Function const*>(fnLarge);

    ue3::Reflection::CachedParams const* const cached1 = refl.CachedParameters(fnSmallTyped);
    ue3::Reflection::CachedParams const* const cached2 = refl.CachedParameters(fnSmallTyped);
    CHECK(cached1 != nullptr && cached1 == cached2 && cached1->returnIndex == 1);

    ue3::Params smallParams(refl, fnSmallTyped);
    CHECK(smallParams.Valid());
    CHECK(smallParams.UsesInlineBuffer());
    CHECK((reinterpret_cast<std::uintptr_t>(smallParams.Data()) & 15u) == 0u);
    CHECK(smallParams.Set<std::int32_t>("A", 99));
    CHECK(smallParams.Get<std::int32_t>("a").value_or(0) == 99);
    CHECK(smallParams.SetBool("ReturnValue", true));
    CHECK(smallParams.ReturnBool().value_or(false) == true);

    ue3::Params largeParams(refl, fnLargeTyped);
    CHECK(largeParams.Valid());
    CHECK(!largeParams.UsesInlineBuffer());
    CHECK(largeParams.Size() >= 404);
    CHECK(largeParams.Set<std::int32_t>("BigTail", -777));
    CHECK(largeParams.Get<std::int32_t>("BigTail").value_or(0) == -777);

    // Params must be non-copyable and non-movable so inlineBuf_ / heapBuf_ cannot dangle or overflow.
    static_assert(!std::is_copy_constructible_v<ue3::Params>);
    static_assert(!std::is_move_constructible_v<ue3::Params>);

    // Negative ParamSpec offset must be safely rejected.
    {
        ue3::ParamSpec bad{"Bad", -4, 4, ue3::property_flags::kParm, 0u, ue3::Kind::Int};
        ue3::Params badParams({bad}, 16);
        CHECK(!badParams.Set<std::int32_t>("Bad", 1));
        CHECK(!badParams.Get<std::int32_t>("Bad").has_value());
    }

    // FieldRef::FitsClass called directly after BumpHandleEpoch() refreshes owner_ automatically.
    CHECK(fCount.FitsClass(reinterpret_cast<ue3::Class const*>(clsWidgetNew)));

    // ForgetClassIndex clears cached params; next call rebuilds cleanly.
    refl.ForgetClassIndex();
    ue3::Reflection::CachedParams const* const cachedAfter = refl.CachedParameters(fnSmallTyped);
    CHECK(cachedAfter != nullptr && cachedAfter->specs.size() == 2 && cachedAfter->returnIndex == 1);

    gTestRuntimeUp = false;
    gTestReflection = nullptr;
}

// ---- 3. hook::Finalize() + re-install round-trip + concurrent Uninstall trampoline survival ----
using TargetFn = int (*)(int);
TargetFn gHookOriginal = nullptr;
std::atomic<int> gHookHits{0};
std::atomic<bool> gDetourEntered{false};
std::atomic<bool> gDetourProceed{false};
std::atomic<int> gDetourResult{0};

__declspec(noinline) int HookTarget(int x) {
    // Enough instructions for MinHook's 5-byte relative jmp patch in both Debug and Release.
    volatile int acc = x * 3 + 7;
    acc = (acc ^ 0x55) + 11;
    return acc;
}

int HookDetour(int x) {
    gHookHits.fetch_add(1, std::memory_order_relaxed);
    return gHookOriginal(x) + 1000;
}

int BlockingDetour(int x) {
    gDetourEntered.store(true, std::memory_order_release);
    while (!gDetourProceed.load(std::memory_order_acquire)) {
        Sleep(1);
    }
    // Called AFTER hook::Uninstall disabled the hook: trampoline must still be valid until Finalize()!
    int const out = gHookOriginal(x) + 2000;
    gDetourResult.store(out, std::memory_order_release);
    return out;
}

void TestHookFinalizeRoundTrip() {
    int const baseline = HookTarget(5);
    hook::Context ctx(nullptr, "Batch5Test");

    // First install -> detour active.
    CHECK(hook::Install(ctx, "Target", &HookTarget, &HookDetour, gHookOriginal));
    CHECK(gHookOriginal != nullptr);
    gHookHits.store(0);
    CHECK(HookTarget(5) == baseline + 1000);
    CHECK(gHookHits.load() == 1);

    // Uninstall + Finalize -> MinHook cleanly torn down.
    CHECK(hook::Uninstall(ctx, "Target"));
    hook::Finalize();
    CHECK(HookTarget(5) == baseline);

    // Re-install after Finalize -> MinHook cleanly re-initializes and works again.
    gHookOriginal = nullptr;
    CHECK(hook::Install(ctx, "Target", &HookTarget, &HookDetour, gHookOriginal));
    CHECK(gHookOriginal != nullptr);
    CHECK(HookTarget(5) == baseline + 1000);
    CHECK(gHookHits.load() == 2);

    CHECK(hook::Uninstall(ctx, "Target"));
    hook::Finalize();
    CHECK(HookTarget(5) == baseline);

    // Concurrent Uninstall while a worker is mid-detour BEFORE calling gHookOriginal:
    // hook::Uninstall must disable (not free/overwrite) the trampoline so the in-flight call completes cleanly.
    gHookOriginal = nullptr;
    gDetourEntered.store(false);
    gDetourProceed.store(false);
    gDetourResult.store(0);
    CHECK(hook::Install(ctx, "Target", &HookTarget, &BlockingDetour, gHookOriginal));
    std::thread worker([] { (void)HookTarget(5); });
    while (!gDetourEntered.load(std::memory_order_acquire)) {
        Sleep(1);
    }
    CHECK(hook::Uninstall(ctx, "Target"));
    // New calls on main thread bypass the detour immediately.
    CHECK(HookTarget(5) == baseline);
    // Now let the in-flight detour finish calling through gHookOriginal's trampoline.
    gDetourProceed.store(true, std::memory_order_release);
    worker.join();
    CHECK(gDetourResult.load() == baseline + 2000);
    hook::Finalize();
    CHECK(HookTarget(5) == baseline);
}

// ---- 4. IK NaN guards, straight-arm continuity, and seated TorsoPose convergence ----
void TestIkSafetyAndContinuity() {
    double const qnan = std::numeric_limits<double>::quiet_NaN();
    double const inf = std::numeric_limits<double>::infinity();

    CHECK(ik::SafeMax(qnan, 0.0) == 0.0);
    CHECK(ik::SafeMax(-5.0, 0.0) == 0.0);
    CHECK(ik::SafeMax(3.5, 0.0) == 3.5);
    CHECK(ik::SafeMax(inf, 0.0) == 0.0);

    CHECK(ik::SafeClamp(qnan, -1.0, 1.0, 0.25) == 0.25);
    CHECK(ik::SafeClamp(qnan, -1.0, 1.0) == -1.0);
    CHECK(ik::SafeClamp(inf, -1.0, 1.0, 0.0) == 1.0);
    CHECK(ik::SafeClamp(-inf, -1.0, 1.0, 0.0) == -1.0);
    CHECK(ik::SafeClamp(-2.0, -1.0, 1.0) == -1.0);
    CHECK(ik::SafeClamp(2.0, -1.0, 1.0) == 1.0);
    CHECK(ik::SafeClamp(0.5, -1.0, 1.0) == 0.5);

    // Build a minimal 5-bone arm skeleton (root -> upper -> fore -> hand -> finger).
    std::vector<int> const parents{-1, 0, 1, 2, 3};
    ik::ArmChain const chain{1, 2, 3};
    ik::BodyFrame const body{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};

    auto makePose = []() {
        std::vector<ik::Transform> pose(5);
        pose[0].translation = {0.0, 0.0, 0.0};
        pose[1].translation = {0.0, 20.0, 140.0};          // right shoulder
        pose[2].translation = {15.0, 25.0, 115.0};         // elbow (bent naturally)
        pose[3].translation = {40.0, 22.0, 120.0};         // wrist
        pose[4].translation = {48.0, 22.0, 120.0};         // finger
        return pose;
    };

    auto const basePose = makePose();
    double const upperLen = ik::Length(basePose[2].translation - basePose[1].translation);
    double const lowerLen = ik::Length(basePose[3].translation - basePose[2].translation);
    double const maxReach = upperLen + lowerLen;

    // Sweep finely across the straight-arm singularity (0.9995 .. 1.12 * maxReach):
    // geometric elbow bend at 0.9995 is ~1.8 deg, so any pole-plane flip (e.g. 90-180 deg) fails loudly.
    constexpr double kRatios[] = {0.9995, 0.9998, 0.99995, 0.99999, 1.0, 1.00001, 1.0001, 1.001, 1.02, 1.08, 1.12};
    for (double maxStretch : {1.0, 1.25}) {
        double maxStepDeg = 0.0;
        ik::Quat prevUpper{};
        ik::Quat prevFore{};
        bool havePrev = false;

        for (double ratio : kRatios) {
            auto pose = basePose;
            ik::ArmGoal goal;
            goal.wrist = basePose[1].translation + ik::Vec3{1.0, 0.0, 0.0} * (ratio * maxReach);
            goal.maxStretch = maxStretch;

            ik::ArmResult const res = ik::PoseArm(pose, parents, chain, 1, body, goal);
            CHECK(res.ok);
            CHECK(std::isfinite(pose[1].rotation.w) && std::isfinite(pose[2].rotation.w));

            if (havePrev) {
                double const du = ik::AngleBetween(prevUpper, pose[1].rotation) * (180.0 / std::numbers::pi);
                double const df = ik::AngleBetween(prevFore, pose[2].rotation) * (180.0 / std::numbers::pi);
                if (du > maxStepDeg) maxStepDeg = du;
                if (df > maxStepDeg) maxStepDeg = df;
            }
            prevUpper = pose[1].rotation;
            prevFore = pose[2].rotation;
            havePrev = true;
        }
        if (maxStepDeg >= 5.0) {
            std::printf("  maxStepDeg=%.2f (maxStretch=%.2f)\n", maxStepDeg, maxStretch);
        }
        CHECK(maxStepDeg < 5.0);
    }

    // Folded-arm singularity check for lower > upper AND lower == upper:
    // approaching |upper - lower| along +X must stay smooth with no 180-deg elbow flip.
    for (double const lowerExtra : {0.0, 15.0}) {
        std::vector<ik::Transform> foldBase(5);
        foldBase[0].translation = {0.0, 0.0, 0.0};
        foldBase[1].translation = {0.0, 20.0, 140.0};
        foldBase[2].translation = {0.0, 20.0, 115.0};                     // upper = 25
        foldBase[3].translation = {25.0 + lowerExtra, 20.0, 115.0};       // lower = 25 or 40
        foldBase[4].translation = {30.0 + lowerExtra, 20.0, 115.0};
        double const uLen = ik::Length(foldBase[2].translation - foldBase[1].translation);
        double const lLen = ik::Length(foldBase[3].translation - foldBase[2].translation);
        double const minR = std::abs(lLen - uLen);
        constexpr double kFoldEps[] = {0.05, 0.01, 0.002, 0.0005, 0.0001, 0.00001};
        double maxFoldStepDeg = 0.0;
        ik::Quat prevU{};
        bool haveFoldPrev = false;
        for (double eps : kFoldEps) {
            auto pose = foldBase;
            ik::ArmGoal goal;
            goal.wrist = foldBase[1].translation + ik::Vec3{1.0, 0.0, 0.0} * (minR + (minR > 1.0 ? eps * minR : eps * 5.0));
            ik::ArmResult const res = ik::PoseArm(pose, parents, chain, 1, body, goal);
            CHECK(res.ok);
            CHECK(std::isfinite(pose[1].rotation.w) && std::isfinite(pose[2].rotation.w));
            if (haveFoldPrev) {
                double const du = ik::AngleBetween(prevU, pose[1].rotation) * (180.0 / std::numbers::pi);
                if (du > maxFoldStepDeg) maxFoldStepDeg = du;
            }
            prevU = pose[1].rotation;
            haveFoldPrev = true;
        }
        if (maxFoldStepDeg >= 15.0) {
            std::printf("  maxFoldStepDeg=%.2f (lowerExtra=%.1f)\n", maxFoldStepDeg, lowerExtra);
        }
        CHECK(maxFoldStepDeg < 15.0);
    }

    // Seated TorsoPose two-pass convergence check:
    // Skeleton: 0=God, 1=Root(body), 2=Spine0, 3=Spine1, 4=Head, 5=LShoulder, 6=LElbow, 7=LHand, 8=RShoulder, 9=RElbow, 10=RHand
    std::vector<int> const torsoParents{-1, 0, 1, 2, 3, 3, 5, 6, 3, 8, 9};
    std::vector<ik::Transform> seatedPose(11);
    seatedPose[0].translation = {0.0, 0.0, 0.0};
    seatedPose[1].translation = {0.0, 0.0, 60.0};   // Root (hips on seat)
    seatedPose[2].translation = {0.0, 0.0, 75.0};   // Spine0
    seatedPose[3].translation = {0.0, 0.0, 105.0};  // Spine1
    seatedPose[4].translation = {0.0, 0.0, 125.0};  // Head
    seatedPose[5].translation = {0.0, -18.0, 105.0};
    seatedPose[6].translation = {10.0, -22.0, 85.0};
    seatedPose[7].translation = {25.0, -18.0, 85.0};
    seatedPose[8].translation = {0.0, 18.0, 105.0};
    seatedPose[9].translation = {10.0, 22.0, 85.0};
    seatedPose[10].translation = {25.0, 18.0, 85.0};

    ik::TorsoChain torsoChain;
    torsoChain.spine = {2, 3};
    ik::ArmChain const leftArm{5, 6, 7};
    ik::ArmChain const rightArm{8, 9, 10};

    ik::TorsoGoal torsoGoal;
    torsoGoal.body = 1;
    torsoGoal.seated = true;
    torsoGoal.seatTolerance = 2.0;
    torsoGoal.seatMaxRise = 15.0;
    torsoGoal.reference = {4, -1};
    torsoGoal.forward = {1.0, 0.25, 0.0};
    // Head shifted forward and slightly right beyond static seated reach -> hips shift to let spine converge.
    torsoGoal.head = {35.0, 12.0, 122.0};
    torsoGoal.maxBendDegrees = 30.0;
    torsoGoal.maxTiltDegrees = 40.0;

    ik::TorsoResult const tr = ik::PoseTorso(seatedPose, torsoParents, torsoChain, leftArm, rightArm, body, torsoGoal);
    CHECK(tr.ok);
    double const residual = ik::Length(seatedPose[4].translation - torsoGoal.head);
    CHECK(residual <= torsoGoal.seatTolerance + 1.0);
}

// ---- 5. game::one_call::Writes::AddFlag & partial-fault restoration ----
void InvokeNullFault(game::one_call::Writes& w, bool* caught) {
    *caught = false;
    __try {
        (void)game::one_call::Call(w, [](void*) {}, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *caught = true;
    }
}

void TestOneCallWrites() {
    // Normal AddFlag round-trip preserves sibling bits in the same 32-bit word.
    struct FakeObj {
        std::uint32_t pad = 0;
        std::uint32_t flags = 0xA5A50010u;
    } obj;

    game::one_call::Writes w;
    CHECK(w.AddFlag(&obj, 4, 0x00000004u, true));
    CHECK(w.AddFlag(&obj, 4, 0x00000010u, false));
    std::uint32_t seenInside = 0;
    struct Ctx {
        FakeObj* obj;
        std::uint32_t* seen;
    } ctx{&obj, &seenInside};
    int const wrong = game::one_call::Call(w, [](void* p) {
        auto* const c = static_cast<Ctx*>(p);
        *c->seen = c->obj->flags;
    }, &ctx);
    CHECK(wrong == 0);
    CHECK(seenInside == 0xA5A50004u);
    CHECK(obj.flags == 0xA5A50010u);

    // Partial-fault restoration: write 0 applies, write 1 faults on nullptr, write 2 never applied.
    // __finally MUST restore write 0 and MUST NOT touch write 2 (which would clobber it with 0).
    std::uint32_t word0 = 0x11223344u;
    std::uint32_t word2 = 0x55667788u;
    game::one_call::Writes faultW;
    CHECK(faultW.Add(&word0, 0xDEADBEEFu));
    // Deliberately inject a null pointer at slot 1 to simulate a faulting mid-batch write.
    faultW.list[static_cast<std::size_t>(faultW.count++)] = {nullptr, ~0u, 0x1u, 0u};
    CHECK(faultW.Add(&word2, 0xCAFEBABEu));

    bool caught = false;
    InvokeNullFault(faultW, &caught);
    CHECK(caught);
    CHECK(word0 == 0x11223344u);
    CHECK(word2 == 0x55667788u);
}

} // namespace

int main() {
    TestRcuPointerHashTable();
    TestUe3HandlesEpochAndParams();
    TestHookFinalizeRoundTrip();
    TestIkSafetyAndContinuity();
    TestOneCallWrites();
    if (gFailures != 0) {
        std::printf("Batch5Tests: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("Batch5Tests: all passed\n");
    return 0;
}
