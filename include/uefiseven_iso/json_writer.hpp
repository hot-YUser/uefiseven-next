#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace uefiseven_iso {

/// Zero-dependency deterministic JSON value & serializer preserving insertion order.
class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;
    using Storage = std::variant<
        std::nullptr_t,
        bool,
        std::int64_t,
        std::uint64_t,
        std::string,
        Array,
        Object>;

    JsonValue() noexcept : value_(nullptr) {}
    JsonValue(std::nullptr_t) noexcept : value_(nullptr) {}
    JsonValue(bool b) noexcept : value_(b) {}
    JsonValue(int v) noexcept : value_(static_cast<std::int64_t>(v)) {}
    JsonValue(std::int64_t v) noexcept : value_(v) {}
    JsonValue(std::uint32_t v) noexcept : value_(static_cast<std::uint64_t>(v)) {}
    JsonValue(std::uint64_t v) noexcept : value_(v) {}
    JsonValue(const char* s) : value_(std::string(s)) {}
    JsonValue(std::string_view s) : value_(std::string(s)) {}
    JsonValue(std::string s) : value_(std::move(s)) {}
    JsonValue(Array arr) : value_(std::move(arr)) {}
    JsonValue(Object obj) : value_(std::move(obj)) {}

    [[nodiscard]] static JsonValue object(Object entries = {}) {
        return JsonValue(std::move(entries));
    }

    [[nodiscard]] static JsonValue array(Array elements = {}) {
        return JsonValue(std::move(elements));
    }

    /// Append or replace a field on an Object node.
    void set(std::string key, JsonValue val);

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept;
    [[nodiscard]] std::string as_string_or(std::string_view fallback = "") const;
    [[nodiscard]] std::uint64_t as_u64_or(std::uint64_t fallback = 0) const noexcept;

    [[nodiscard]] std::string dump(int indent = 2) const;

private:
    void dump_impl(std::string& out, int indent, int level) const;

    Storage value_;
};

} // namespace uefiseven_iso
