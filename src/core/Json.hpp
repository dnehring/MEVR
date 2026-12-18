// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// A small JSON value with a parser and a writer: enough for the installer's manifest (MEVR-install.json), the
// setup request file and the GitHub Releases answer. UTF-8 in and out; \u escapes become UTF-8 (surrogate pairs
// joined). Objects keep their keys sorted (std::map), so a written file is stable. Numbers are doubles.
namespace mevr::json {

class Value {
public:
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : data_(b) {}
    Value(double n) : data_(n) {}
    Value(int n) : data_(static_cast<double>(n)) {}
    Value(std::int64_t n) : data_(static_cast<double>(n)) {}
    Value(std::uint64_t n) : data_(static_cast<double>(n)) {}
    Value(char const* s) : data_(std::string(s)) {}
    Value(std::string s) : data_(std::move(s)) {}
    Value(std::string_view s) : data_(std::string(s)) {}

    static Value Array() {
        Value v;
        v.data_.emplace<ArrayType>();
        return v;
    }
    static Value Object() {
        Value v;
        v.data_.emplace<ObjectType>();
        return v;
    }

    Kind GetKind() const { return data_.valueless_by_exception() ? Kind::Null : static_cast<Kind>(data_.index()); }
    bool IsNull() const { return std::holds_alternative<std::monostate>(data_); }
    bool IsObject() const { return std::holds_alternative<ObjectType>(data_); }
    bool IsArray() const { return std::holds_alternative<ArrayType>(data_); }
    bool IsString() const { return std::holds_alternative<std::string>(data_); }

    // Typed reads with a fallback for the wrong kind.
    bool AsBool(bool fallback = false) const {
        auto const* p = std::get_if<bool>(&data_);
        return p != nullptr ? *p : fallback;
    }
    double AsNumber(double fallback = 0.0) const {
        auto const* p = std::get_if<double>(&data_);
        return p != nullptr ? *p : fallback;
    }
    std::string const& AsString() const;

    // Arrays.
    std::vector<Value> const& Items() const;
    std::vector<Value>* MutableItems();
    void Push(Value v);

    // Objects. Get returns a null value for a missing key (or a non-object).
    Value const& Get(std::string const& key) const;
    bool Has(std::string const& key) const;
    Value& operator[](std::string const& key);  // makes this an object if it's null
    std::map<std::string, Value> const& Members() const;
    void Erase(std::string const& key);

    // Shortcuts: a member's string / number / bool with a fallback.
    std::string String(std::string const& key, std::string const& fallback = {}) const;
    double Number(std::string const& key, double fallback = 0.0) const;
    bool Bool(std::string const& key, bool fallback = false) const;

private:
    using ArrayType = std::vector<Value>;
    using ObjectType = std::map<std::string, Value>;
    std::variant<std::monostate, bool, double, std::string, ArrayType, ObjectType> data_;
};

// Parses `text`; nullopt (and `error`, if given) when it isn't valid JSON.
std::optional<Value> Parse(std::string_view text, std::string* error = nullptr);

struct ParseOptions {
    bool rejectDuplicateKeys = false;  // compares decoded keys, in every object
    bool integerNumbersOnly = false;  // JSON integer tokens only; values still use double
};
// Additive strict policies. Bool remains a distinct kind; callers must check
// field types/ranges. Integer token syntax does not guarantee exact large values.
std::optional<Value> Parse(std::string_view text, ParseOptions options, std::string* error = nullptr);

// Writes `value`; `indent` > 0 pretty-prints with that many spaces per level.
std::string Write(Value const& value, int indent = 2);

} // namespace mevr::json
