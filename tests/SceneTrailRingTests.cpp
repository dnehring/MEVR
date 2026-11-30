// SPDX-License-Identifier: MIT
// Offline tests for the scene-trail ring (core/vr/SceneTrailRing, lane CENSUS1, research/103): kept only on a development machine,
// named by time and scene so the names sort by time, and pruned to the newest kKeep without touching anything else in the folder.

#include "core/vr/SceneTrailRing.hpp"

#include "TestTemp.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

int gFailures = 0;

void Check(bool ok, char const* what, int line) {
    if (!ok) {
        std::printf("FAIL tests/SceneTrailRingTests.cpp line %d: %s\n", line, what);
        ++gFailures;
    }
}
#define CHECK(expr) Check((expr), #expr, __LINE__)

namespace ring = mevr::vr::scene_trail_ring;

void TestWanted() {
    // Players' machines: no development reports, no request files.
    CHECK(!ring::Wanted(L"", false));
    CHECK(!ring::Wanted(L"github", false));
    // The owner's: the menu's local reports, or the developer request files.
    CHECK(ring::Wanted(L"local", false));
    CHECK(ring::Wanted(L" Local ", false));
    CHECK(ring::Wanted(L"", true));
}

void TestNames() {
    std::wstring const name = ring::FileName(2026, 11, 30, 9, 5, 7, 42, "procer_vixen_intro_d");
    CHECK(name == L"20261130-090507-042-procer_vixen_intro_d.json");
    CHECK(ring::IsRingFile(name));
    // A scene's name with characters a file name shouldn't hold, upper case, or nothing at all.
    CHECK(ring::FileName(2026, 1, 2, 3, 4, 5, 6, "Nor/VX: Starter*H") == L"20260102-030405-006-norvxstarterh.json");
    CHECK(ring::FileName(2026, 1, 2, 3, 4, 5, 6, "") == L"20260102-030405-006-scene.json");
    CHECK(ring::FileName(2026, 1, 2, 3, 4, 5, 6, std::string(200, 'a')).size() == 20 + 80 + 5);
    // Names sort by time.
    CHECK(ring::FileName(2026, 11, 30, 9, 5, 7, 42, "b") < ring::FileName(2026, 11, 30, 9, 5, 7, 43, "a"));
    CHECK(ring::FileName(2026, 11, 30, 23, 59, 59, 999, "z") < ring::FileName(2026, 12, 1, 0, 0, 0, 0, "a"));
    // Not the ring's: the 30 s trail beside it, anything else.
    CHECK(!ring::IsRingFile(L"scene-trail.json"));
    CHECK(!ring::IsRingFile(L"20261130-090507-042-.json"));
    CHECK(!ring::IsRingFile(L"20261130-090507-042-procer.txt"));
    CHECK(!ring::IsRingFile(L"2026113a-090507-042-procer.json"));
}

void TestPrune() {
    std::filesystem::path const dir = mevr::tests::TempRoot() / L"scene-trails";
    std::filesystem::create_directories(dir);
    CHECK(ring::Prune(dir / L"missing", 3) == 0);
    for (int i = 0; i < 7; ++i) {
        std::ofstream(dir / ring::FileName(2026, 11, 30, 10, 0, i, 0, "scene" + std::to_string(i))) << "{}";
    }
    std::ofstream(dir / L"notes.json") << "{}";  // not the ring's: never removed
    CHECK(ring::Prune(dir, 7) == 0);
    CHECK(ring::Prune(dir, 3) == 4);
    int left = 0;
    for (auto const& e : std::filesystem::directory_iterator(dir)) {
        if (ring::IsRingFile(e.path().filename().wstring())) ++left;
    }
    CHECK(left == 3);
    CHECK(std::filesystem::exists(dir / ring::FileName(2026, 11, 30, 10, 0, 6, 0, "scene6")));   // the newest kept
    CHECK(!std::filesystem::exists(dir / ring::FileName(2026, 11, 30, 10, 0, 0, 0, "scene0")));  // the oldest removed
    CHECK(std::filesystem::exists(dir / L"notes.json"));
}

}  // namespace

int RunSceneTrailRingTests() {
    gFailures = 0;
    TestWanted();
    TestNames();
    TestPrune();
    return gFailures;
}
