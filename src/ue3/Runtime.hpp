// SPDX-License-Identifier: MIT
#pragma once

// The game's side of our reflection layer (research/34): finds GObjects and the name pools in the
// running exe (the RVA from engine/GameAdapter, checked, else a byte pattern), checks the layout
// against what it reads, and then serves lookups and ProcessEvent calls. Nothing here crashes on a
// wrong guess: every read during the checks is guarded, a failed check leaves the layer off
// (Ready() false, Status() says why), and the modules using it stand down.
//
// Game thread only (the caches aren't locked). Init after the script packages are loaded.

#include "ue3/Params.hpp"
#include "ue3/Reflect.hpp"

#include <cstdint>
#include <string>

namespace mevr::ue3::runtime {

// Finds and checks everything; once it has an answer, later calls return it. Logs what it found.
// While the game is still starting (GObjects nearly empty, Engine.u not loaded yet) it isn't an
// answer: Init returns false with Pending() true, says so once in the log, and the next call tries
// again (the mod calls it once a second until it's ready; research/34 stage 3). After
// kMaxPendingTries such tries it gives up for good.
bool Init();
// The layer is found and checked on this game: lookups, calls, names, the engine's allocator. Engine access (the self-check,
// the console, the world's path, head tracking's reads) and the handles declared kEveryGame (ue3/Handles) ask this.
bool Up();
// Up, and this game's ME1 modules use the layer (engine::adapter::kModulesOnLayer): LE1. On LE2 the layer is up (M1) but
// a module not yet ported to ME2 (docs/le2-continuation-plan.md M3, M6) sees Ready() false and stands down, as it did
// before LE2 had a layout. A module ported to every game asks Up() and declares its handles kEveryGame.
bool Ready();
// The last Init found the game still starting: call it again later.
bool Pending();
inline constexpr int kMaxPendingTries = 600;
std::string const& Status();
// Drops the layer (the mod unloads); Init finds it again.
void Shutdown();

// Valid only while Up().
Reflection& Get();

// How each global was found, for the self-check and the log.
struct Found {
    std::uintptr_t module = 0;
    std::uintptr_t objects = 0;    // &GObjects (the TArray)
    std::uintptr_t namePools = 0;  // the pools' base pointer array
    std::uintptr_t processEvent = 0;  // from the vtable slot
    char const* objectsBy = "none";   // "rva", "pattern" or "none"
    char const* namePoolsBy = "none";
    bool processEventMatchesRva = false;
    // The engine's allocator (ue3/Memory): appMalloc, appFree and the GMalloc both load.
    std::uintptr_t appMalloc = 0;
    std::uintptr_t appFree = 0;
    std::uintptr_t gmalloc = 0;
    char const* appMallocBy = "none";
    char const* appFreeBy = "none";
};
Found const& Where();

// Runs fn(context) with access violations caught (false if one happened). For reads whose
// layout isn't proven yet; fn mustn't rely on destructors running if it faults.
bool Guarded(void (*fn)(void*), void* context);

// UObject::ProcessEvent through the object's vtable (the way the engine itself calls it, so the
// host's hook and Halcyon's see it). `parms` must be the function's full parameter block.
void CallProcessEvent(Object* object, Function* function, void* parms);
// The same with a Params block; false (nothing called) if not Up or either pointer is null. A native with an opcode of
// its own (UFunction.iNative, e.g. Actor.Trace) has that index cleared for the call: ProcessEvent skips it otherwise.
bool Call(Object* object, Function* function, Params& params);

// Engine.GameEngine's live instance (not its Default__ object), found once by class.
Object* GameEngine();
// GameEngine.GamePlayers[0].Actor, or nullptr.
Object* LocalPlayerController();
// A live GObjects entry, not pending kill (see engine::IsAlive for when that check means anything).
bool IsAlive(Object const* object);
// The world the game is in now (the mod's tick passes engine::World()): another one than last time drops the reflection's
// classes-by-name index and bumps the handle epoch so cached *Ref handles re-resolve cleanly (Reflection::ForgetClassIndex;
// gotchas/stale-class-index). Returns true when the world changed. Game thread.
bool NoteWorld(void const* world);

// "Class Engine.Actor" or "None" (null, or the layer is off), as the log lines print objects.
std::string FullName(Object const* object);
// A name's text ("Hand_R", "Foo_2"), or "None" while the layer is off.
std::string NameText(Name name);
inline std::string NameText(std::uint64_t key) {
    return NameText(Name::FromKey(key));
}

// Logs and clears the reflection's notes (a class found in another package...).
void FlushNotes();

} // namespace mevr::ue3::runtime

namespace mevr::ue3 {

// An object kept across ticks (to put one of its fields back later, say), with who it was (Reflection::Identity). Live()
// gives it back only while it is still that object. IsAlive alone isn't enough for a kept pointer: a load frees the object
// and the engine often puts another one at the same address and in the same GObjects slot, and a field put back there
// lands in that other object (ME2's third same-map reload crashed in the engine's purge of an object whose array our
// camera-shake restore had turned into 1, 2026-11-19: research/le2-reload-crash.md). Game thread.
class Kept {
public:
    Kept() = default;
    explicit Kept(Object* object);
    // The object, while it is alive and still the one kept; else nullptr.
    Object* Live() const;
    // The pointer as kept (to compare or log; never to read or write through).
    Object* Raw() const { return object_; }
    Class const* ClassPtr() const { return identity_.cls; }
    explicit operator bool() const { return object_ != nullptr; }

private:
    Object* object_ = nullptr;
    Reflection::Identity identity_;
};

// A single-tick validated handle to a live UObject + its UClass. Passing ObjectView to FieldRef
// verifies class membership against the already-validated cls without repeating SEH per field read.
struct ObjectView {
    Object* object = nullptr;
    Class const* cls = nullptr;

    explicit operator bool() const noexcept { return object != nullptr && cls != nullptr; }
    static ObjectView From(Object* object);
    static ObjectView From(Kept const& kept);
};

} // namespace mevr::ue3
