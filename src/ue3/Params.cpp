// SPDX-License-Identifier: MIT
#include "ue3/Params.hpp"

#include <algorithm>

namespace mevr::ue3 {

Params::Params(std::vector<ParamSpec> specs, std::int32_t parmsSize) : ownedSpecs_(std::move(specs)) {
    std::int32_t end = parmsSize;
    for (std::size_t i = 0; i < ownedSpecs_.size(); ++i) {
        ParamSpec const& spec = ownedSpecs_[i];
        end = std::max(end, spec.offset + spec.size);
        if (returnIndex_ < 0 && (spec.flags & property_flags::kReturnParm) != 0) {
            returnIndex_ = static_cast<std::int32_t>(i);
        }
    }
    Allocate(end);
    valid_ = true;
}

Params::Params(Reflection& reflection, Function const* function) {
    if (function == nullptr) {
        Allocate(0);
        return;
    }
    Reflection::CachedParams const* const cached = reflection.CachedParameters(function);
    if (cached == nullptr) {
        Allocate(0);
        return;
    }
    cachedSpecs_ = &cached->specs;
    returnIndex_ = cached->returnIndex;
    Allocate(cached->end);
    valid_ = true;
}

void Params::Allocate(std::int32_t parmsSize) {
    size_ = std::max(parmsSize, 0);
    std::size_t const bytes = static_cast<std::size_t>(size_) + static_cast<std::size_t>(kSlackBytes);
    if (bytes <= kInlineBytes) {
        heapBuf_.reset();
        std::memset(inlineBuf_, 0, bytes);
    } else {
        std::size_t const words = (bytes + 7) / 8;
        heapBuf_ = std::make_unique<std::uint64_t[]>(words);  // value-initialized: zeroed
    }
    allocated_ = true;
}

ParamSpec const* Params::Find(std::string_view name) const {
    for (ParamSpec const& spec : Specs()) {
        if (names::EqualsNoCase(spec.name, name)) {
            return &spec;
        }
    }
    return nullptr;
}

ParamSpec const* Params::ReturnSpec() const {
    std::vector<ParamSpec> const& specs = Specs();
    if (returnIndex_ >= 0 && static_cast<std::size_t>(returnIndex_) < specs.size()) {
        return &specs[static_cast<std::size_t>(returnIndex_)];
    }
    return nullptr;
}

bool Params::SetBool(std::string_view name, bool value) {
    ParamSpec const* const spec = Find(name);
    if (!FitsBoolSpec(spec)) {
        return false;
    }
    std::uint32_t word = 0;
    std::memcpy(&word, Bytes() + spec->offset, sizeof(word));
    word = value ? (word | spec->boolMask) : (word & ~spec->boolMask);
    std::memcpy(Bytes() + spec->offset, &word, sizeof(word));
    return true;
}

std::optional<bool> Params::ReadBool(ParamSpec const* spec) const {
    if (!FitsBoolSpec(spec)) {
        return std::nullopt;
    }
    std::uint32_t word = 0;
    std::memcpy(&word, Bytes() + spec->offset, sizeof(word));
    return (word & spec->boolMask) != 0;
}

std::optional<bool> Params::GetBool(std::string_view name) const {
    return ReadBool(Find(name));
}

std::optional<bool> Params::ReturnBool() const {
    // A native writes its bool result as a whole UBOOL (*(UBOOL*)Result = ...), and script tests the word for
    // non-zero: any bit counts, not just the property's mask (the generated *_Parms blocks read it the same way).
    ParamSpec const* const spec = ReturnSpec();
    if (!FitsBoolSpec(spec)) {
        return std::nullopt;
    }
    std::uint32_t word = 0;
    std::memcpy(&word, Bytes() + spec->offset, sizeof(word));
    return word != 0;
}

} // namespace mevr::ue3
