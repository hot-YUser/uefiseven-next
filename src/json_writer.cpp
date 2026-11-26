#include "uefiseven_iso/json_writer.hpp"

#include <format>

namespace uefiseven_iso {
namespace {

void escape_json_string(std::string& out, std::string_view s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20U) {
                    out += std::format("\\u{:04x}", static_cast<unsigned>(c));
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void append_indent(std::string& out, int indent, int level) {
    if (indent > 0 && level > 0) {
        out.append(static_cast<std::size_t>(indent * level), ' ');
    }
}

} // namespace

void JsonValue::set(std::string key, JsonValue val) {
    if (!std::holds_alternative<Object>(value_)) {
        value_ = Object{};
    }
    auto& obj = std::get<Object>(value_);
    for (auto& [k, v] : obj) {
        if (k == key) {
            v = std::move(val);
            return;
        }
    }
    obj.emplace_back(std::move(key), std::move(val));
}

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    if (const auto* obj = std::get_if<Object>(&value_)) {
        for (const auto& [k, v] : *obj) {
            if (k == key) {
                return &v;
            }
        }
    }
    return nullptr;
}

std::string JsonValue::as_string_or(std::string_view fallback) const {
    if (const auto* s = std::get_if<std::string>(&value_)) {
        return *s;
    }
    return std::string(fallback);
}

std::uint64_t JsonValue::as_u64_or(std::uint64_t fallback) const noexcept {
    if (const auto* u = std::get_if<std::uint64_t>(&value_)) {
        return *u;
    }
    if (const auto* i = std::get_if<std::int64_t>(&value_); i != nullptr && *i >= 0) {
        return static_cast<std::uint64_t>(*i);
    }
    return fallback;
}

std::string JsonValue::dump(int indent) const {
    std::string out;
    dump_impl(out, indent, 0);
    return out;
}

void JsonValue::dump_impl(std::string& out, int indent, int level) const {
    if (std::holds_alternative<std::nullptr_t>(value_)) {
        out += "null";
    } else if (const auto* b = std::get_if<bool>(&value_)) {
        out += (*b ? "true" : "false");
    } else if (const auto* i = std::get_if<std::int64_t>(&value_)) {
        out += std::to_string(*i);
    } else if (const auto* u = std::get_if<std::uint64_t>(&value_)) {
        out += std::to_string(*u);
    } else if (const auto* s = std::get_if<std::string>(&value_)) {
        escape_json_string(out, *s);
    } else if (const auto* arr = std::get_if<Array>(&value_)) {
        if (arr->empty()) {
            out += "[]";
            return;
        }
        out.push_back('[');
        if (indent > 0) {
            out.push_back('\n');
        }
        for (std::size_t idx = 0; idx < arr->size(); ++idx) {
            append_indent(out, indent, level + 1);
            (*arr)[idx].dump_impl(out, indent, level + 1);
            if (idx + 1 < arr->size()) {
                out.push_back(',');
            }
            if (indent > 0) {
                out.push_back('\n');
            }
        }
        append_indent(out, indent, level);
        out.push_back(']');
    } else if (const auto* obj = std::get_if<Object>(&value_)) {
        if (obj->empty()) {
            out += "{}";
            return;
        }
        out.push_back('{');
        if (indent > 0) {
            out.push_back('\n');
        }
        for (std::size_t idx = 0; idx < obj->size(); ++idx) {
            append_indent(out, indent, level + 1);
            escape_json_string(out, (*obj)[idx].first);
            out += (indent > 0 ? ": " : ":");
            (*obj)[idx].second.dump_impl(out, indent, level + 1);
            if (idx + 1 < obj->size()) {
                out.push_back(',');
            }
            if (indent > 0) {
                out.push_back('\n');
            }
        }
        append_indent(out, indent, level);
        out.push_back('}');
    }
}

} // namespace uefiseven_iso
