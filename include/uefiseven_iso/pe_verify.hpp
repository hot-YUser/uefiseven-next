#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>

namespace uefiseven_iso {

inline constexpr std::uint16_t kImageFileMachineAmd64 = 0x8664;
inline constexpr std::uint16_t kPe32PlusMagic = 0x020B;
inline constexpr std::uint16_t kImageSubsystemEfiApplication = 10;
inline constexpr std::uint16_t kImageSubsystemWindowsBootApplication = 16;

// {9DEA862C-5CDD-4E70-ACC1-F32B344D4795} in little-endian mixed-endian GUID layout
inline constexpr std::array<std::uint8_t, 16> kWindowsBootMgrGuid = {
    0x2C, 0x86, 0xEA, 0x9D, 0xDD, 0x5C, 0x70, 0x4E,
    0xAC, 0xC1, 0xF3, 0x2B, 0x34, 0x4D, 0x47, 0x95,
};

struct PeEfiInfo {
    std::size_t size{0};
    std::string sha256;
    std::uint16_t machine{0};
    std::uint16_t opt_magic{0};
    std::uint16_t subsystem{0};
    std::optional<std::size_t> bootmgr_guid_offset;
    bool bootmgr_guid_aligned8{false};

    [[nodiscard]] bool is_uefi_x64_app() const noexcept {
        return machine == kImageFileMachineAmd64 &&
               opt_magic == kPe32PlusMagic &&
               subsystem == kImageSubsystemEfiApplication;
    }

    /// Matches UefiSeven Filesystem.c CheckBootMgrGuid + EfiLoaderCode checks.
    [[nodiscard]] bool is_uefiseven_chainload_compatible() const noexcept {
        return is_uefi_x64_app() && bootmgr_guid_aligned8;
    }
};

[[nodiscard]] std::expected<PeEfiInfo, std::string> inspect_pe_efi(
    std::span<const std::uint8_t> data);

} // namespace uefiseven_iso
