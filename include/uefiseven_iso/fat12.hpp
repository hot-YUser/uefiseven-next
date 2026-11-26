#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace uefiseven_iso {

inline constexpr std::uint8_t kAttrReadOnly = 0x01;
inline constexpr std::uint8_t kAttrHidden = 0x02;
inline constexpr std::uint8_t kAttrSystem = 0x04;
inline constexpr std::uint8_t kAttrVolumeId = 0x08;
inline constexpr std::uint8_t kAttrDirectory = 0x10;
inline constexpr std::uint8_t kAttrArchive = 0x20;
inline constexpr std::uint8_t kAttrLfn = 0x0F;

// Default deterministic DOS timestamp: 2021-10-04 00:00:00 (UefiSeven v1.30 release date)
inline constexpr std::uint16_t kDefaultDosDate =
    static_cast<std::uint16_t>(((2021U - 1980U) << 9U) | (10U << 5U) | 4U);
inline constexpr std::uint16_t kDefaultDosTime = 0U;

using ShortName11 = std::array<std::uint8_t, 11>;

struct DosDateTime {
    std::uint16_t date{kDefaultDosDate};
    std::uint16_t time{kDefaultDosTime};
};

struct FatEntry {
    std::string name;
    ShortName11 short_name{' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    std::uint8_t attr{0};
    std::uint16_t first_cluster{0};
    std::uint32_t size{0};
    std::uint8_t crt_time_tenth{0};
    std::uint16_t crt_time{kDefaultDosTime};
    std::uint16_t crt_date{kDefaultDosDate};
    std::uint16_t lst_acc_date{kDefaultDosDate};
    std::uint16_t wrt_time{kDefaultDosTime};
    std::uint16_t wrt_date{kDefaultDosDate};
};

[[nodiscard]] std::uint8_t lfn_checksum(std::span<const std::uint8_t, 11> short11) noexcept;
[[nodiscard]] DosDateTime encode_dos_datetime(
    int year, int month, int day, int hour, int minute, int second) noexcept;

[[nodiscard]] std::expected<std::pair<ShortName11, bool>, std::string> make_short_name(
    std::string_view name, const std::set<ShortName11>& existing);

[[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> pack_lfn_entries(
    std::string_view name, std::span<const std::uint8_t, 11> short11);

[[nodiscard]] std::array<std::uint8_t, 32> pack_sfn_entry(const FatEntry& ent) noexcept;
[[nodiscard]] std::vector<FatEntry> parse_directory_entries(std::span<const std::uint8_t> buf);

/// Pure-C++23 deterministic FAT12 + VFAT Long File Name (LFN) image editor.
class Fat12Image {
public:
    [[nodiscard]] static std::expected<Fat12Image, std::string> from_bytes(
        std::vector<std::uint8_t> data);

    [[nodiscard]] std::uint16_t get_fat(std::uint16_t cluster) const noexcept;
    void set_fat(std::uint16_t cluster, std::uint16_t value) noexcept;

    [[nodiscard]] std::expected<std::vector<std::uint16_t>, std::string> get_chain(
        std::uint16_t first_cluster) const;
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> read_chain(
        std::uint16_t first_cluster, std::optional<std::size_t> size = std::nullopt) const;

    [[nodiscard]] std::expected<void, std::string> free_chain(std::uint16_t first_cluster);
    [[nodiscard]] std::expected<std::uint16_t, std::string> alloc_chain(
        std::span<const std::uint8_t> data);

    [[nodiscard]] std::expected<void, std::string> write_dir_entries(
        std::uint16_t dir_cluster, std::vector<FatEntry>& entries);

    [[nodiscard]] std::expected<std::vector<FatEntry>, std::string> list_dir(
        std::string_view path = "") const;
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> read_file(
        std::string_view path) const;

    [[nodiscard]] std::expected<void, std::string> rename_file(
        std::string_view dir_path, std::string_view old_name, std::string_view new_name);
    [[nodiscard]] std::expected<void, std::string> write_file(
        std::string_view path,
        std::span<const std::uint8_t> data,
        std::optional<DosDateTime> mtime = std::nullopt);

    [[nodiscard]] std::size_t free_bytes() const noexcept;
    [[nodiscard]] std::expected<void, std::string> validate() const;
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> to_bytes() const;

    [[nodiscard]] const std::string& label() const noexcept { return label_; }
    [[nodiscard]] const std::string& fstype() const noexcept { return fstype_; }
    [[nodiscard]] std::size_t cluster_size() const noexcept { return cluster_size_; }
    [[nodiscard]] std::size_t total_clusters() const noexcept { return total_clusters_; }
    [[nodiscard]] std::uint16_t max_cluster() const noexcept { return max_cluster_; }

private:
    Fat12Image() = default;

    [[nodiscard]] std::expected<std::size_t, std::string> cluster_offset(
        std::uint16_t cluster) const;
    [[nodiscard]] std::expected<std::vector<std::uint8_t>, std::string> read_dir_bytes(
        std::uint16_t dir_cluster) const;
    [[nodiscard]] std::expected<std::uint16_t, std::string> resolve_dir(
        const std::vector<std::string>& parts) const;

    std::vector<std::uint8_t> buf_;
    std::uint16_t bps_{0};
    std::uint8_t spc_{0};
    std::uint16_t reserved_sectors_{0};
    std::uint8_t num_fats_{0};
    std::uint16_t root_entries_{0};
    std::uint8_t media_{0};
    std::uint16_t spf_{0};
    std::uint16_t spt_{0};
    std::uint16_t heads_{0};
    std::uint32_t total_sectors_{0};
    std::string label_;
    std::string fstype_;

    std::size_t cluster_size_{0};
    std::size_t fat_start_{0};
    std::size_t fat_size_{0};
    std::size_t root_start_{0};
    std::size_t root_size_{0};
    std::size_t data_start_{0};
    std::size_t data_sectors_{0};
    std::size_t total_clusters_{0};
    std::uint16_t max_cluster_{0};
};

} // namespace uefiseven_iso
