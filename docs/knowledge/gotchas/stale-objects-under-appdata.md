---
type: Gotcha
title: In a tree under AppData a changed header compiles nothing, and one DLL ends up with two layouts of a struct
description: MSBuild's tracker leaves every file under %APPDATA%, %LOCALAPPDATA% and %TEMP% out of the record of what a compile read, so a worktree there recompiles only the .cpp files that changed; ME3 crashed in hand_contact::Fill freeing a vector that was never there, because BonePose.hpp had grown and HandContact.cpp still had the old size; tools/build.ps1 now deletes such objects first (tools/stale-objects.py).
tags: [build, msbuild, tooling, crash]
status: stable
timestamp: 2026-12-24T09:00:00Z
generated: { by: claude-code/opus-5.6, at: 2026-12-24T09:00:00Z }
bitten: [2026-12-24]
---

# Symptom

A development build crashes, or misbehaves with values that make no sense, in code nobody touched; `git diff` shows no reason,
and a build of the same commit elsewhere is fine. 2026-12-24, ME3 from a worktree in `%LOCALAPPDATA%\MEVR\worktrees`:
`LE3MEVR_mod...dll+0x362604`, access violation reading `0x5FF8`, `mevr::game::hand_contact::Fill`, in the first statement that
clears `request.contact` (a vector whose pointer was garbage). `engine::bone_pose::Request` had changed in `BonePose.hpp` the
evening before; `ArmIk.obj` was from after the change, `HandContact.obj` from three days earlier.

# Cause

MSBuild recompiles a file when something its last compile read is newer. The record (`CL.read.1.tlog`) comes from its file
tracker, which leaves out everything under the user's application data and temp folders. In a build tree there the record of
`HandContact.cpp` held 73 files, all of them the SDK's and the compiler's, and none of ours (on H: the same kind of record names
404). So only the `.cpp` files that changed are compiled. 85 objects were stale at once when it was found.

# Check

`python tools/stale-objects.py <build tree>` (3 s): it follows the `#include "..."` lines itself and names every object older
than a header it uses. Exit 1 when there is one. A crash in our own module: compare the times of the `.obj` files that share the
struct with its header's before reading any code.

# Fix in place

- `tools/build.ps1` runs `stale-objects.py --fix` before every build: the stale objects are deleted and compiled again. A build
  by hand with `cmake --build` in such a tree is not covered: use the script.
- `tools/play-latest.ps1`'s worktree is on H: (inside the checkout), where the record is whole: the owner's builds were not
  affected (checked 2026-12-24).
- A source whose whole text is behind an `#if` for another game shows once as stale and is compiled again; that is harmless.
