// SPDX-License-Identifier: MIT
// Offline tests for the `video memory:` lines (core/d3d11/VideoMemory, research/78): one reading in words and a 10 s window's
// peak, least headroom and over-budget count. The readings are made up; the device query itself needs a GPU.

#include "core/d3d11/VideoMemory.hpp"

#include <cstdio>
#include <string>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/VideoMemoryTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace vm = mevr::d3d11::video_memory;

constexpr std::uint64_t kGb = 1024ull * 1024ull * 1024ull;

vm::Reading At(double usedGb, double budgetGb) {
    vm::Reading r;
    r.valid = true;
    r.localUsage = static_cast<std::uint64_t>(usedGb * static_cast<double>(kGb));
    r.localBudget = static_cast<std::uint64_t>(budgetGb * static_cast<double>(kGb));
    r.sharedUsage = kGb / 2;
    r.sharedBudget = 16 * kGb;
    return r;
}

bool Contains(std::string const& text, char const* part) {
    return text.find(part) != std::string::npos;
}

} // namespace

int RunVideoMemoryTests() {
    gFailures = 0;

    // One reading: used, budget, the share, the shared segment.
    std::string const one = vm::Describe(At(18.2, 21.9));
    CHECK(Contains(one, "local 18.2 GB used of a 21.9 GB budget (83%)"));
    CHECK(Contains(one, "shared 0.5 GB of 16.0 GB"));
    CHECK(vm::Describe(vm::Reading{}) == "no reading");

    // A window: the peak, the tightest headroom, no over-budget count while under.
    vm::Window window;
    CHECK(window.Line() == "no reading");
    window.Add(At(10.0, 20.0));
    window.Add(At(14.0, 20.0));
    window.Add(At(12.0, 19.0));
    window.Add(vm::Reading{});   // an invalid reading is skipped
    CHECK(window.readings == 3);
    CHECK(window.peakUsage == 14 * kGb);
    CHECK(window.leastHeadroom == static_cast<std::int64_t>(6 * kGb));
    CHECK(window.overBudget == 0);
    CHECK(Contains(window.Line(), "over the last 3 readings: peak 14.0 GB, least headroom 6.0 GB"));
    CHECK(!Contains(window.Line(), "over budget"));
    CHECK(Contains(window.Line(), "local 12.0 GB used of a 19.0 GB budget (63%)"));   // the last reading leads

    // Over the budget: negative headroom and the count (ME2's crash, research/78: the case the lines are for).
    window.Add(At(20.5, 20.0));
    CHECK(window.overBudget == 1);
    CHECK(window.leastHeadroom == -static_cast<std::int64_t>(kGb / 2));
    CHECK(Contains(window.Line(), "least headroom -0.5 GB, over budget in 1"));

    // A fresh window starts over.
    window = {};
    window.Add(At(5.0, 20.0));
    CHECK(window.readings == 1 && window.overBudget == 0 && window.leastHeadroom == static_cast<std::int64_t>(15 * kGb));

    return gFailures;
}
