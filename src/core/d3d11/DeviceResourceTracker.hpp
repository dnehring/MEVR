// SPDX-License-Identifier: MIT
#pragma once

// Process-wide registry of D3D11 / DXGI / NGX resource owners in the host.
//
// Global static ComPtrs and NGX wrappers must never run COM or driver teardowns inside atexit() /
// DLL_PROCESS_DETACH while the Windows Loader Lock is held (that deadlocks or crashes at exit).
// Instead, GPU/NGX resource owners register a release callback here once and store static GPU handles
// in immortal storage (or guard their destructors with ProcessExiting()). Explicit session stops,
// device-lost transitions, and clean shutdowns invoke ReleaseAll() outside Loader Lock.
namespace mevr::d3d11::resources {

using ReleaseFn = void (*)();

// Registers a release callback once (deduplicated by function pointer). Thread-safe.
void Register(char const* name, ReleaseFn release);

// Runs all registered release callbacks in reverse registration order (dependents before pools).
// No-op once MarkProcessExiting() has been called so teardown never runs under Loader Lock.
void ReleaseAll();

// Marks process exit (called from ExitProcessHook / SpiOnDetach) so static destructors and late
// ReleaseAll() calls skip unsafe COM / NGX teardowns.
void MarkProcessExiting();
bool ProcessExiting();

// Helper for one-time static registration alongside a resource owner.
struct Registration {
    Registration(char const* name, ReleaseFn release) { Register(name, release); }
};

} // namespace mevr::d3d11::resources
