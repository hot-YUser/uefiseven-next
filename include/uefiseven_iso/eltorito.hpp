#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace uefiseven_iso {

struct ElToritoReport {
    std::uint32_t catalog_lba{0};
    std::optional<std::uint32_t> bios_lba;
    std::uint16_t bios_sectors_512{0};
    std::optional<std::string> bios_sha256;
    std::optional<std::uint32_t> uefi_lba;
    std::uint16_t uefi_header_sectors{0};
    std::optional<std::vector<std::uint8_t>> uefi_image;

    [[nodiscard]] std::optional<std::string> uefi_sha256() const;
};

[[nodiscard]] std::expected<ElToritoReport, std::string> inspect_iso_eltorito(
    const std::filesystem::path& iso_path, std::size_t uefi_image_size = 1474560);

} // namespace uefiseven_iso
