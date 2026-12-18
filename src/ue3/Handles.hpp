// SPDX-License-Identifier: MIT
#pragma once

// Cached handles on the running game's reflection (research/34): declare them once (usually at
// namespace scope), resolve on first use, and read fields through them. A handle that can't be
// resolved stays null and says so once in the log; callers then stand down. Game thread only.
//
//   ue3::ClassRef gBioPawn{"SFXGame.BioPawn"};
//   ue3::FieldRef gCoverType{"SFXGame.BioPawn", "CoverType"};
//   if (ue3::IsA(pawn, gBioPawn)) { std::uint8_t const* type = gCoverType.In<std::uint8_t>(pawn); ... }

#include "ue3/Runtime.hpp"

#include <cstdint>
#include <optional>
#include <type_traits>

namespace mevr::ue3 {

// Where a handle resolves. By default only where this game's ME1 modules use the layer (runtime::Ready(): LE1), so a
// module not yet ported to LE2 finds nothing there and stands down; kEveryGame wherever the layer is up (runtime::Up()):
// engine access and the modules ported to every game (docs/le2-continuation-plan.md M1). A struct member's or a
// parameter's handle reaches as far as its outer field's or its function's.
enum class Reach : std::uint8_t { Modules, EveryGame };
inline constexpr Reach kEveryGame = Reach::EveryGame;

namespace detail {
bool Resolvable(Reach reach);
// Generation counter bumped on world change (NoteWorld) and Shutdown: auto-invalidates every ClassRef,
// FunctionRef, and FieldRef in O(1) while preserving constexpr constructors and trivial destructibility.
std::uint32_t HandleEpoch() noexcept;
void BumpHandleEpoch() noexcept;
}

// A class by "Package.Name".
class ClassRef {
public:
    explicit constexpr ClassRef(char const* path, Reach reach = Reach::Modules) : path_(path), reach_(reach) {}
    Class* Get();
    char const* Path() const { return path_; }
    void Reset() { cls_ = nullptr, tried_ = false, epoch_ = 0; }

private:
    char const* path_;
    Reach reach_;
    Class* cls_ = nullptr;
    bool tried_ = false;
    std::uint32_t epoch_ = 0;
};

// A function declared on exactly that class: "Engine.Actor.SetRotation".
class FunctionRef {
public:
    explicit constexpr FunctionRef(char const* path, Reach reach = Reach::Modules) : path_(path), reach_(reach) {}
    Function* Get();
    char const* Path() const { return path_; }
    Reach Reaches() const { return reach_; }
    void Reset() { function_ = nullptr, tried_ = false, epoch_ = 0; }

private:
    char const* path_;
    Reach reach_;
    Function* function_ = nullptr;
    bool tried_ = false;
    std::uint32_t epoch_ = 0;
};

// The elements of an array field (a TArray of structs or pointers), with the element's size from
// the array's inner property: `Elements` of `FieldRef{"Engine.AnimTree", "SkelControlLists"}`, then
// the members through `FieldRef{lists, "ControlHead"}` on each `At(i)`.
struct Elements {
    std::uint8_t* data = nullptr;
    std::int32_t count = 0;
    std::int32_t stride = 0;
    void* At(std::int32_t i) const { return data != nullptr && i >= 0 && i < count ? data + static_cast<std::ptrdiff_t>(i) * stride : nullptr; }
};

// A property of a class (its own or inherited), of a script struct reached through a struct
// property (`FieldRef{"Engine.Actor", "Location"}`, then `FieldRef{location, "X"}`) or through an
// array of structs (`FieldRef{lists, "ControlHead"}`: a member of each element), or a parameter of
// a function (`FieldRef{gGetFovAngle, "ReturnValue"}`: In<float>(parms) inside a hook's block).
class FieldRef {
public:
    constexpr FieldRef(char const* classPath, char const* name, Reach reach = Reach::Modules)
        : classPath_(classPath), name_(name), reach_(reach) {}
    constexpr FieldRef(FieldRef& outer, char const* name) : outer_(&outer), name_(name) {}
    constexpr FieldRef(FunctionRef& function, char const* name) : function_(&function), name_(name) {}

    PropertyInfo const* Get();
    char const* Name() const { return name_; }
    // How far it resolves: its own reach, or its outer field's or function's.
    Reach Reaches() const { return outer_ != nullptr ? outer_->Reaches() : function_ != nullptr ? function_->Reaches() : reach_; }
    void Reset() { info_.reset(), inner_.reset(), owner_ = nullptr, toldMisfit_ = false, tried_ = false, epoch_ = 0; }

    // The field inside `object` (or inside a struct value at `base` for a struct member), or
    // nullptr: unresolved, a null object, or a size that isn't sizeof(T).
    // A class's field also needs `object` to be one of that class (Fits).
    // Passing a UObject-derived pointer directly to a struct-member or parameter FieldRef is refused
    // (prevents C5-class bugs where callers forget `outer.Address(object)`).
    template <class T, class Ptr>
    T* In(Ptr base) {
        if (!AcceptsBase<Ptr>()) {
            return nullptr;
        }
        return InRaw<T>(static_cast<void const*>(base));
    }
    template <class T>
    T* In(ObjectView const& view) {
        PropertyInfo const* const info = Get();
        if (info == nullptr || !view || info->kind == Kind::Bool
            || info->elementSize * info->arrayDim < static_cast<std::int32_t>(sizeof(T)) || !FitsClass(view.cls)) {
            return nullptr;
        }
        return reinterpret_cast<T*>(static_cast<std::uint8_t*>(static_cast<void*>(view.object)) + info->offset);
    }

    // The value, or nullopt.
    template <class T, class Ptr>
    std::optional<T> Read(Ptr base) {
        T const* const p = In<T>(base);
        return p != nullptr ? std::optional<T>(*p) : std::nullopt;
    }
    template <class T>
    std::optional<T> Read(ObjectView const& view) {
        T const* const p = In<T>(view);
        return p != nullptr ? std::optional<T>(*p) : std::nullopt;
    }

    // Where a struct field's value starts (for its members' FieldRefs), or nullptr.
    template <class Ptr>
    void* Address(Ptr base) { return In<std::uint8_t>(base); }
    void* Address(ObjectView const& view) { return In<std::uint8_t>(view); }

    // Element `index` of a static array field (`T Foo[4]`), or nullptr: unresolved, out of range, or an
    // element size that isn't sizeof(T).
    template <class T, class Ptr>
    T* At(Ptr base, std::int32_t index) {
        if (!AcceptsBase<Ptr>()) {
            return nullptr;
        }
        return AtRaw<T>(static_cast<void const*>(base), index);
    }
    template <class T>
    T* At(ObjectView const& view, std::int32_t index) {
        PropertyInfo const* const info = Get();
        if (info == nullptr || !view || info->kind == Kind::Bool || index < 0 || index >= info->arrayDim
            || info->elementSize != static_cast<std::int32_t>(sizeof(T)) || !FitsClass(view.cls)) {
            return nullptr;
        }
        return reinterpret_cast<T*>(static_cast<std::uint8_t*>(static_cast<void*>(view.object)) + info->offset) + index;
    }

    // Bool fields (bitfields: the property's mask in the uint32 at its offset).
    template <class Ptr>
    std::optional<bool> ReadBool(Ptr base) {
        if (!AcceptsBase<Ptr>()) {
            return std::nullopt;
        }
        return ReadBoolRaw(static_cast<void const*>(base));
    }
    std::optional<bool> ReadBool(ObjectView const& view);

    template <class Ptr>
    bool WriteBool(Ptr base, bool value) {
        if (!AcceptsBase<Ptr>()) {
            return false;
        }
        return WriteBoolRaw(static_cast<void*>(base), value);
    }
    bool WriteBool(ObjectView const& view, bool value);

    // An array field's elements, or nullopt: unresolved, not an array, or an empty or implausible
    // array (more than `maxCount` elements, a null buffer with elements).
    template <class Ptr>
    std::optional<Elements> ElementsOf(Ptr base, std::int32_t maxCount = 4096) {
        if (!AcceptsBase<Ptr>()) {
            return std::nullopt;
        }
        return ElementsOfRaw(static_cast<void const*>(base), maxCount);
    }
    std::optional<Elements> ElementsOf(ObjectView const& view, std::int32_t maxCount = 4096);
    // The array's inner property (its element), resolved with the field.
    PropertyInfo const* Inner();

    // A class's field (`FieldRef{"Package.Class", "Name"}`): true if `base` is an object of that class (or a subclass); a struct
    // member's or a parameter's: always. A pointer kept after the engine freed its object can point at another object in the
    // same memory: a field read or written there is another field of another class (ME2's third same-map reload crashed in
    // the engine's purge of an object whose empty array a camera-shake restore had set to 1, 2026-11-19,
    // research/le2-reload-crash.md). Refused, and said once per field in the log.
    bool Fits(void const* base);
    // Zero-SEH class check for ObjectView (class fields only; struct-member/parameter fields return false).
    bool FitsClass(Class const* cls);

private:
    template <class Ptr>
    static constexpr bool IsUObjectPointer() noexcept {
        if constexpr (!std::is_pointer_v<Ptr>) {
            return false;
        } else {
            using Pointee = std::remove_cv_t<std::remove_pointer_t<Ptr>>;
            if constexpr (std::is_class_v<Pointee>) {
                return std::is_same_v<Pointee, Object> || std::is_base_of_v<Object, Pointee>;
            } else {
                return false;
            }
        }
    }

    template <class Ptr>
    bool AcceptsBase() {
        if constexpr (IsUObjectPointer<Ptr>()) {
            if (outer_ != nullptr || function_ != nullptr) {
                ReportMisusedObjectBase();
                return false;
            }
        }
        return true;
    }

    template <class T>
    T* InRaw(void const* base) {
        PropertyInfo const* const info = Get();
        if (info == nullptr || base == nullptr || info->kind == Kind::Bool
            || info->elementSize * info->arrayDim < static_cast<std::int32_t>(sizeof(T)) || !Fits(base)) {
            return nullptr;
        }
        return reinterpret_cast<T*>(static_cast<std::uint8_t*>(const_cast<void*>(base)) + info->offset);
    }

    template <class T>
    T* AtRaw(void const* base, std::int32_t index) {
        PropertyInfo const* const info = Get();
        if (info == nullptr || base == nullptr || info->kind == Kind::Bool || index < 0 || index >= info->arrayDim
            || info->elementSize != static_cast<std::int32_t>(sizeof(T)) || !Fits(base)) {
            return nullptr;
        }
        return reinterpret_cast<T*>(static_cast<std::uint8_t*>(const_cast<void*>(base)) + info->offset) + index;
    }

    std::optional<bool> ReadBoolRaw(void const* base);
    bool WriteBoolRaw(void* base, bool value);
    std::optional<Elements> ElementsOfRaw(void const* base, std::int32_t maxCount);
    void ReportMisusedObjectBase();

    FieldRef* outer_ = nullptr;
    FunctionRef* function_ = nullptr;
    char const* classPath_ = nullptr;
    Struct const* owner_ = nullptr;  // a class's field: the class it was found on
    bool toldMisfit_ = false;
    char const* name_;
    Reach reach_ = Reach::Modules;
    std::optional<PropertyInfo> info_;
    std::optional<PropertyInfo> inner_;  // Kind::Array: the element's property
    bool tried_ = false;
    std::uint32_t epoch_ = 0;
};

// IsA against a handle's class (false if it doesn't resolve).
bool IsA(Object const* object, ClassRef& cls);
// The object if it IsA that class, else nullptr.
inline Object* As(Object* object, ClassRef& cls) {
    return IsA(object, cls) ? object : nullptr;
}

} // namespace mevr::ue3
