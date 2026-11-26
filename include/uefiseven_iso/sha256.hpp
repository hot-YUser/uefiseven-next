#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>

namespace uefiseven_iso {

/// Self-contained FIPS 180-4 SHA-256 implementation (zero external library dependency).
class Sha256 {
public:
    Sha256() noexcept;

    void update(std::span<const std::uint8_t> data) noexcept;
    [[nodiscard]] std::array<std::uint8_t, 32> finalize() noexcept;
    [[nodiscard]] std::string finalize_hex();

private:
    void transform(const std::uint8_t block[64]) noexcept;

    std::array<std::uint32_t, 8> state_{};
    std::array<std::uint8_t, 64> buffer_{};
    std::uint64_t total_bits_{0};
    std::size_t buffer_len_{0};
};

[[nodiscard]] std::array<std::uint8_t, 32> sha256_bytes(std::span<const std::uint8_t> data) noexcept;
[[nodiscard]] std::string sha256_hex(std::span<const std::uint8_t> data);
[[nodiscard]] std::expected<std::string, std::string> sha256_file(const std::filesystem::path& path);

} // namespace uefiseven_iso
