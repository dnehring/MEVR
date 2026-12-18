// SPDX-License-Identifier: MIT
#pragma once

// A UFunction's parameter block, built from the function's own parameter properties (offsets,
// sizes, bool masks) instead of a generated *_Parms struct. Zeroed on construction; values go in
// and out by parameter name (case-insensitive), with the size checked against the type.
//
//   ue3::Params p(reflection, fn);
//   p.Set("NewRotation", rotation);
//   ue3::runtime::CallProcessEvent(pawn, fn, p);
//   bool ok = p.ReturnBool().value_or(false);

#include "ue3/Reflect.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace mevr::ue3 {

#pragma warning(push)
#pragma warning(disable : 4324)  // intentional 16-byte alignment padding for inlineBuf_
class Params {
public:
    static constexpr std::size_t kInlineBytes = 256;
    static constexpr std::int32_t kSlackBytes = 16;

    Params() = default;
    Params(Params const&) = delete;
    Params& operator=(Params const&) = delete;
    Params(Params&&) = delete;
    Params& operator=(Params&&) = delete;
    // From a parameter list and the function's ParmsSize (the tests build these by hand).
    Params(std::vector<ParamSpec> specs, std::int32_t parmsSize);
    // Short-lived stack block borrowing cached specs from `reflection`: do not call
    // reflection.Forget() / ForgetClassIndex() while this Params instance is alive.
    Params(Reflection& reflection, Function const* function);

    // False if the function had no parameter information (null function).
    bool Valid() const { return valid_; }
    void* Data() { return allocated_ ? (heapBuf_ ? static_cast<void*>(heapBuf_.get()) : static_cast<void*>(inlineBuf_)) : nullptr; }
    void const* Data() const { return allocated_ ? (heapBuf_ ? static_cast<void const*>(heapBuf_.get()) : static_cast<void const*>(inlineBuf_)) : nullptr; }
    std::int32_t Size() const { return size_; }
    std::vector<ParamSpec> const& Specs() const { return cachedSpecs_ != nullptr ? *cachedSpecs_ : ownedSpecs_; }
    bool UsesInlineBuffer() const { return allocated_ && !heapBuf_; }

    ParamSpec const* Find(std::string_view name) const;
    ParamSpec const* ReturnSpec() const;

    // False (nothing written) if there's no such parameter or its size isn't sizeof(T).
    template <class T>
    bool Set(std::string_view name, T const& value) {
        ParamSpec const* const spec = Find(name);
        if (!FitsSpec(spec, static_cast<std::int32_t>(sizeof(T))) || spec->boolMask != 0) {
            return false;
        }
        std::memcpy(Bytes() + spec->offset, &value, sizeof(T));
        return true;
    }
    template <class T>
    std::optional<T> Get(std::string_view name) const {
        return Read<T>(Find(name));
    }
    template <class T>
    std::optional<T> Return() const {
        return Read<T>(ReturnSpec());
    }

    bool SetBool(std::string_view name, bool value);
    std::optional<bool> GetBool(std::string_view name) const;
    // A bool return value as UE3 tests it: the whole 32-bit word non-zero (natives write a UBOOL), not only
    // the mask bit; nullopt if there's no bool return value.
    std::optional<bool> ReturnBool() const;

private:
    template <class T>
    std::optional<T> Read(ParamSpec const* spec) const {
        if (!FitsSpec(spec, static_cast<std::int32_t>(sizeof(T))) || spec->boolMask != 0) {
            return std::nullopt;
        }
        T value{};
        std::memcpy(&value, Bytes() + spec->offset, sizeof(T));
        return value;
    }
    bool FitsSpec(ParamSpec const* spec, std::int32_t bytes) const noexcept {
        return allocated_ && spec != nullptr && spec->offset >= 0 && spec->size == bytes
            && static_cast<std::int64_t>(spec->offset) + bytes <= static_cast<std::int64_t>(size_) + kSlackBytes;
    }
    bool FitsBoolSpec(ParamSpec const* spec) const noexcept {
        return allocated_ && spec != nullptr && spec->boolMask != 0 && spec->offset >= 0
            && static_cast<std::int64_t>(spec->offset) + static_cast<std::int64_t>(sizeof(std::uint32_t))
                <= static_cast<std::int64_t>(size_) + kSlackBytes;
    }
    std::optional<bool> ReadBool(ParamSpec const* spec) const;
    std::uint8_t* Bytes() const {
        return heapBuf_ ? reinterpret_cast<std::uint8_t*>(heapBuf_.get())
                        : reinterpret_cast<std::uint8_t*>(const_cast<std::byte*>(inlineBuf_));
    }
    void Allocate(std::int32_t parmsSize);

    std::vector<ParamSpec> const* cachedSpecs_ = nullptr;
    std::vector<ParamSpec> ownedSpecs_;
    std::unique_ptr<std::uint64_t[]> heapBuf_;  // used only when size_ + kSlack > kInlineBytes
    alignas(16) std::byte inlineBuf_[kInlineBytes];  // 16-byte aligned fast path (zero heap allocs)
    std::int32_t size_ = 0;
    std::int32_t returnIndex_ = -1;
    bool allocated_ = false;
    bool valid_ = false;
};
#pragma warning(pop)

} // namespace mevr::ue3
