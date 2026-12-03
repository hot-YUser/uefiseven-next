#pragma once

#include "uefiseven_iso/fat12.hpp"
#include "uefiseven_iso/json_writer.hpp"
#include "u7_version.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace uefiseven_iso {

inline constexpr std::string_view kVersion = U7_VERSION;
inline constexpr std::string_view kDefaultTimestampUtc = "2021-10-04T00:00:00Z";
inline constexpr std::string_view kOfficialUefiSeven130Url =
    "https://github.com/manatails/uefiseven/releases/download/1.30/UefiSeven_1.30.zip";
inline constexpr std::string_view kOfficialUefiSeven130ZipSha256 =
    "893c21ea6400cae8376d556625971b319923f41afbb2f720302e6cb07da4e6da";

/// UTC timestamp used across FAT12, Stage 2 boot.wim, and oscdimg UDF 1.02 for full-ISO determinism.
struct UtcTimestamp {
    int year{2021};
    int month{10};
    int day{4};
    int hour{0};
    int minute{0};
    int second{0};

    [[nodiscard]] std::uint64_t to_windows_filetime() const noexcept;
    [[nodiscard]] std::uint32_t filetime_high() const noexcept {
        return static_cast<std::uint32_t>((to_windows_filetime() >> 32U) & 0xFFFFFFFFULL);
    }
    [[nodiscard]] std::uint32_t filetime_low() const noexcept {
        return static_cast<std::uint32_t>(to_windows_filetime() & 0xFFFFFFFFULL);
    }
    [[nodiscard]] DosDateTime to_dos_datetime() const noexcept {
        return encode_dos_datetime(year, month, day, hour, minute, second);
    }
    [[nodiscard]] std::string to_iso8601_utc() const;
    [[nodiscard]] std::string to_oscdimg_flag() const;
};

[[nodiscard]] std::expected<UtcTimestamp, std::string> parse_utc_timestamp(std::string_view text);

enum class IntegrationMode {
    Full,
    Stage1Only,
};

enum class IniPreset {
    Unattended,
    Upstream,
    None,
};

struct IntegrateOptions {
    std::filesystem::path input_iso;
    std::filesystem::path output_iso;
    bool overwrite{false};
    IntegrationMode mode{IntegrationMode::Full};
    std::optional<std::filesystem::path> uefiseven_zip;
    std::optional<std::filesystem::path> uefiseven_efi;
    std::optional<std::filesystem::path> u7gop_sys;
    std::optional<std::filesystem::path> u7gop_cer;
    std::optional<std::filesystem::path> u7kbd_sys;
    IniPreset ini_preset{IniPreset::Unattended};
    std::optional<std::filesystem::path> ini_file;
    std::string volume_label{"Win_7_Ultimate_x64"};
    UtcTimestamp timestamp_utc{};
    bool no_recovery_folder{false};
    std::optional<std::filesystem::path> manifest_path;
    std::optional<std::string> seven_zip;
    std::optional<std::string> wimlib;
    std::optional<std::string> oscdimg;
    std::optional<std::filesystem::path> work_dir;
    bool keep_work_dir{false};
};

struct VerifyOptions {
    std::filesystem::path iso_path;
    std::optional<std::string> expected_install_wim_sha256;
    std::optional<std::filesystem::path> seven_zip;
    std::optional<std::filesystem::path> wimlib;
    std::optional<std::filesystem::path> work_dir;
};

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> normalize_crlf_ascii(
    std::span<const std::uint8_t> data, std::string_view name);

[[nodiscard]] std::optional<std::filesystem::path> find_case_insensitive(
    const std::filesystem::path& base, std::span<const std::string_view> rel_parts);

[[nodiscard]] std::expected<JsonValue, std::string> patch_fat12_efisys(
    const std::filesystem::path& efisys_path,
    std::span<const std::uint8_t> u7_efi,
    std::optional<std::span<const std::uint8_t>> u7_ini,
    std::optional<DosDateTime> mtime = std::nullopt);

[[nodiscard]] std::expected<JsonValue, std::string> verify_iso(const VerifyOptions& opts);
[[nodiscard]] std::expected<JsonValue, std::string> integrate_iso(const IntegrateOptions& opts);

} // namespace uefiseven_iso
