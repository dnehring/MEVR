// SPDX-License-Identifier: MIT
#include "ue3/Handles.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"

#include <atomic>
#include <cstring>

namespace mevr::ue3 {
namespace {
std::atomic<std::uint32_t> gHandleEpoch{1};
} // namespace

bool detail::Resolvable(Reach reach) {
    return reach == Reach::EveryGame ? runtime::Up() : runtime::Ready();
}

std::uint32_t detail::HandleEpoch() noexcept {
    return gHandleEpoch.load(std::memory_order_acquire);
}

void detail::BumpHandleEpoch() noexcept {
    std::uint32_t next = gHandleEpoch.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    if (next == 0u) {
        gHandleEpoch.compare_exchange_strong(next, 1u, std::memory_order_acq_rel);
    }
}

Class* ClassRef::Get() {
    std::uint32_t const ep = detail::HandleEpoch();
    if (epoch_ != ep) {
        Reset();
        epoch_ = ep;
    }
    if (!tried_ && detail::Resolvable(reach_)) {
        tried_ = true;
        cls_ = runtime::Get().FindClass(path_);
        runtime::FlushNotes();
        if (cls_ == nullptr) {
            log::Warn("reflect: class {} not found", path_);
        }
    }
    return cls_;
}

Function* FunctionRef::Get() {
    std::uint32_t const ep = detail::HandleEpoch();
    if (epoch_ != ep) {
        Reset();
        epoch_ = ep;
    }
    if (!tried_ && detail::Resolvable(reach_)) {
        tried_ = true;
        function_ = runtime::Get().FindFunction(path_);
        runtime::FlushNotes();
        if (function_ == nullptr) {
            log::Warn("reflect: function {} not found", path_);
        }
    }
    return function_;
}

PropertyInfo const* FieldRef::Get() {
    std::uint32_t const ep = detail::HandleEpoch();
    if (epoch_ != ep) {
        Reset();
        epoch_ = ep;
    }
    if (!tried_ && detail::Resolvable(Reaches())) {
        Reflection& r = runtime::Get();
        Struct const* owner = nullptr;
        if (outer_ != nullptr) {
            PropertyInfo const* const outer = outer_->Get();
            if (outer == nullptr) {
                return nullptr;  // the outer field already said why
            }
            // A struct member, or a member of an array's struct elements.
            PropertyInfo const* const element = outer->kind == Kind::Array ? outer_->Inner() : outer;
            owner = element != nullptr ? r.StructOf(*element) : nullptr;
        } else if (function_ != nullptr) {
            owner = function_->Get();
            if (owner == nullptr) {
                tried_ = true;
                return nullptr;  // the function already said why
            }
        } else {
            owner = r.FindClass(classPath_);
            owner_ = owner;
            runtime::FlushNotes();
        }
        tried_ = true;
        info_ = r.PropertyOf(owner, name_);
        if (info_ && function_ != nullptr && (info_->flags & property_flags::kParm) == 0) {
            info_.reset();  // a local of the function, not a parameter
        }
        if (!info_) {
            log::Warn("reflect: {} {}.{} not found", function_ != nullptr ? "parameter" : "field",
                outer_ != nullptr ? outer_->Name() : function_ != nullptr ? function_->Path() : classPath_, name_);
        }
    }
    return info_ ? &*info_ : nullptr;
}

PropertyInfo const* FieldRef::Inner() {
    PropertyInfo const* const info = Get();
    if (info == nullptr || info->kind != Kind::Array || info->typed == nullptr) {
        return nullptr;
    }
    if (!inner_) {
        inner_ = runtime::Get().Describe(static_cast<Property const*>(info->typed));
        if (!inner_ || inner_->elementSize <= 0) {
            inner_.reset();
            return nullptr;
        }
    }
    return &*inner_;
}

void FieldRef::ReportMisusedObjectBase() {
    if (!toldMisfit_) {
        toldMisfit_ = true;
        log::Warn("reflect: {} {}.{} refused on a UObject* base (expected struct/parameter address via outer.Address(obj))",
            function_ != nullptr ? "parameter" : "struct field",
            outer_ != nullptr ? outer_->Name() : function_ != nullptr ? function_->Path() : "?", name_);
    }
}

std::optional<Elements> FieldRef::ElementsOfRaw(void const* base, std::int32_t maxCount) {
    PropertyInfo const* const inner = Inner();
    TArray<std::uint8_t> const* const array = inner != nullptr ? InRaw<TArray<std::uint8_t>>(base) : nullptr;
    if (array == nullptr || array->count < 0 || array->count > maxCount || (array->data == nullptr && array->count > 0)) {
        return std::nullopt;
    }
    return Elements{array->data, array->count, inner->elementSize};
}

std::optional<Elements> FieldRef::ElementsOf(ObjectView const& view, std::int32_t maxCount) {
    PropertyInfo const* const inner = Inner();
    TArray<std::uint8_t> const* const array = inner != nullptr ? In<TArray<std::uint8_t>>(view) : nullptr;
    if (array == nullptr || array->count < 0 || array->count > maxCount || (array->data == nullptr && array->count > 0)) {
        return std::nullopt;
    }
    return Elements{array->data, array->count, inner->elementSize};
}

bool FieldRef::FitsClass(Class const* cls) {
    if (outer_ != nullptr || function_ != nullptr) {
        ReportMisusedObjectBase();
        return false;
    }
    if (epoch_ != detail::HandleEpoch() || !tried_) {
        (void)Get();
    }
    if (owner_ == nullptr || cls == nullptr) {
        return false;
    }
    if (cls == owner_ || runtime::Get().IsChildOf(cls, owner_)) {
        return true;
    }
    if (!toldMisfit_) {
        toldMisfit_ = true;
        log::Warn("reflect: field {}.{} refused on ObjectView ({}): not an object of that class",
            classPath_, name_, runtime::FullName(cls));
    }
    return false;
}

bool FieldRef::Fits(void const* base) {
    if (outer_ != nullptr || function_ != nullptr || base == nullptr) {
        return true;
    }
    if (epoch_ != detail::HandleEpoch() || !tried_) {
        (void)Get();
    }
    if (owner_ == nullptr) {
        return false;
    }
    struct Check {
        Object const* object;
        Struct const* owner;
        bool fits;
        Class const* cls;
    } check{static_cast<Object const*>(base), owner_, false, nullptr};
    // Guarded: a kept pointer can be memory the engine gave back (the caller's own read would have faulted there anyway).
    bool const read = runtime::Guarded([](void* context) {
        auto* const c = static_cast<Check*>(context);
        Reflection& r = runtime::Get();
        c->cls = r.ClassOf(c->object);
        c->fits = r.IsChildOf(c->cls, c->owner);
    }, &check);
    if (read && check.fits) {
        return true;
    }
    if (!toldMisfit_) {
        toldMisfit_ = true;
        std::string clsName = "unreadable";
        if (read && check.cls != nullptr) {
            struct NameRead {
                Class const* cls;
                std::string* out;
            } nameRead{check.cls, &clsName};
            (void)runtime::Guarded([](void* context) {
                auto* const n = static_cast<NameRead*>(context);
                *n->out = runtime::FullName(n->cls);
            }, &nameRead);
        }
        log::Warn("reflect: field {}.{} refused on 0x{:X} ({}): not an object of that class (a pointer kept after the engine freed "
                  "its object, the memory now another object's?)",
            classPath_, name_, reinterpret_cast<std::uintptr_t>(base), clsName);
    }
    return false;
}

std::optional<bool> FieldRef::ReadBoolRaw(void const* base) {
    PropertyInfo const* const info = Get();
    if (info == nullptr || base == nullptr || info->kind != Kind::Bool || info->boolMask == 0 || !Fits(base)) {
        return std::nullopt;
    }
    std::uint32_t word = 0;
    std::memcpy(&word, static_cast<std::uint8_t const*>(base) + info->offset, sizeof(word));
    return (word & info->boolMask) != 0;
}

std::optional<bool> FieldRef::ReadBool(ObjectView const& view) {
    PropertyInfo const* const info = Get();
    if (info == nullptr || !view || info->kind != Kind::Bool || info->boolMask == 0 || !FitsClass(view.cls)) {
        return std::nullopt;
    }
    std::uint32_t word = 0;
    std::memcpy(&word, static_cast<std::uint8_t const*>(static_cast<void const*>(view.object)) + info->offset, sizeof(word));
    return (word & info->boolMask) != 0;
}

bool FieldRef::WriteBoolRaw(void* base, bool value) {
    PropertyInfo const* const info = Get();
    if (info == nullptr || base == nullptr || info->kind != Kind::Bool || info->boolMask == 0 || !Fits(base)) {
        return false;
    }
    auto* const word = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(base) + info->offset);
    *word = value ? (*word | info->boolMask) : (*word & ~info->boolMask);
    write_journal::Wrote(name_, word);  // the field's name: a literal from the handle's declaration
    return true;
}

bool FieldRef::WriteBool(ObjectView const& view, bool value) {
    PropertyInfo const* const info = Get();
    if (info == nullptr || !view || info->kind != Kind::Bool || info->boolMask == 0 || !FitsClass(view.cls)) {
        return false;
    }
    auto* const word = reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(static_cast<void*>(view.object)) + info->offset);
    *word = value ? (*word | info->boolMask) : (*word & ~info->boolMask);
    write_journal::Wrote(name_, word);
    return true;
}

bool IsA(Object const* object, ClassRef& cls) {
    Class* const c = cls.Get();
    return c != nullptr && object != nullptr && runtime::Get().IsA(object, c);
}

} // namespace mevr::ue3
