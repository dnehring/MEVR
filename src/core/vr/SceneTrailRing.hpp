// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

// The scene-trail ring (lane CENSUS1, research/103): the sequels' continuity layer writes each first-person scene's trail as the
// scene ends (game/SequelContinuity.inc: the last 30 s of every person at 10 Hz and the whole scene's absorbed events, the raw offset
// each blend, root lock and facing decision took in), and on a development machine also keeps the last kKeep of them as files of
// their own in %LOCALAPPDATA%\MEVR\scene-trails\ (named by time and scene, the oldest removed) for tools/pose-census.py's
// `calibrate`: free calibration of the continuity census from the owner's own play. Players' machines collect none: only with the
// menu's development reports ([Report] mode = local) or the developer request files ([Debug] requests = 1; a development build's
// default). Engine-agnostic; tests/SceneTrailRingTests.cpp.
namespace mevr::vr::scene_trail_ring {

inline constexpr std::size_t kKeep = 50;

// Whether the ring is kept: `reportMode` is [Report] mode's value, `requestsAllowed` whether the developer request files are read
// (core/DevChannels' Allowed).
bool Wanted(std::wstring_view reportMode, bool requestsAllowed);

// "<yyyymmdd>-<hhmmss>-<mmm>-<scene>.json": sorts by time; the scene's key with anything but [a-z0-9_] dropped (at most 80).
std::wstring FileName(int year, int month, int day, int hour, int minute, int second, int millisecond, std::string_view scene);

// Whether a file name is one of the ring's (FileName's shape), so Prune never touches anything else in the folder.
bool IsRingFile(std::wstring_view name);

// Keeps the newest `keep` ring files of `dir` (by name), removes the rest; how many it removed. A missing folder is none.
std::size_t Prune(std::filesystem::path const& dir, std::size_t keep = kKeep);

}  // namespace mevr::vr::scene_trail_ring
