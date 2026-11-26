#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace uefiseven_iso {

[[nodiscard]] inline constexpr std::uint16_t read_u16_le(
    std::span<const std::uint8_t> buf, std::size_t off) noexcept {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(buf[off]) |
        (static_cast<std::uint16_t>(buf[off + 1]) << 8U));
}

[[nodiscard]] inline constexpr std::uint32_t read_u32_le(
    std::span<const std::uint8_t> buf, std::size_t off) noexcept {
    return static_cast<std::uint32_t>(buf[off]) |
           (static_cast<std::uint32_t>(buf[off + 1]) << 8U) |
           (static_cast<std::uint32_t>(buf[off + 2]) << 16U) |
           (static_cast<std::uint32_t>(buf[off + 3]) << 24U);
}

inline constexpr void write_u16_le(
    std::span<std::uint8_t> buf, std::size_t off, std::uint16_t val) noexcept {
    buf[off] = static_cast<std::uint8_t>(val & 0xFFU);
    buf[off + 1] = static_cast<std::uint8_t>((val >> 8U) & 0xFFU);
}

inline constexpr void write_u32_le(
    std::span<std::uint8_t> buf, std::size_t off, std::uint32_t val) noexcept {
    buf[off] = static_cast<std::uint8_t>(val & 0xFFU);
    buf[off + 1] = static_cast<std::uint8_t>((val >> 8U) & 0xFFU);
    buf[off + 2] = static_cast<std::uint8_t>((val >> 16U) & 0xFFU);
    buf[off + 3] = static_cast<std::uint8_t>((val >> 24U) & 0xFFU);
}

[[nodiscard]] inline std::string to_hex_lower(std::span<const std::uint8_t> data) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (std::uint8_t b : data) {
        out.push_back(kHex[(b >> 4U) & 0x0FU]);
        out.push_back(kHex[b & 0x0FU]);
    }
    return out;
}

[[nodiscard]] inline char ascii_tolower_char(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

[[nodiscard]] inline char ascii_toupper_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

[[nodiscard]] inline std::string ascii_lower(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(ascii_tolower_char(c));
    }
    return out;
}

[[nodiscard]] inline std::string ascii_upper(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        out.push_back(ascii_toupper_char(c));
    }
    return out;
}

[[nodiscard]] inline bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ascii_tolower_char(a[i]) != ascii_tolower_char(b[i])) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] inline std::expected<std::vector<std::uint8_t>, std::string> read_file_bytes(
    const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        return std::unexpected("Unable to open file for reading: " + path.string());
    }
    const auto end_pos = ifs.tellg();
    if (end_pos < 0) {
        return std::unexpected("Unable to determine file size: " + path.string());
    }
    std::vector<std::uint8_t> data(static_cast<std::size_t>(end_pos));
    ifs.seekg(0, std::ios::beg);
    if (!data.empty()) {
        if (!ifs.read(reinterpret_cast<char*>(data.data()),
                      static_cast<std::streamsize>(data.size()))) {
            return std::unexpected("Failed reading file: " + path.string());
        }
    }
    return data;
}

[[nodiscard]] inline std::expected<void, std::string> write_file_bytes(
    const std::filesystem::path& path, std::span<const std::uint8_t> data) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        return std::unexpected("Unable to open file for writing: " + path.string());
    }
    if (!data.empty()) {
        if (!ofs.write(reinterpret_cast<const char*>(data.data()),
                       static_cast<std::streamsize>(data.size()))) {
            return std::unexpected("Failed writing file: " + path.string());
        }
    }
    ofs.flush();
    if (!ofs) {
        return std::unexpected("Failed flushing file: " + path.string());
    }
    return {};
}

} // namespace uefiseven_iso
