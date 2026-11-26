#include "uefiseven_iso/fat12.hpp"
#include "uefiseven_iso/bytes.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <map>
#include <unordered_set>

namespace uefiseven_iso {
namespace {

[[nodiscard]] bool is_valid_sfn_char(char c) noexcept {
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
        return true;
    }
    constexpr std::string_view kExtra = "$%'-_@~`!(){}^#&";
    return kExtra.contains(c);
}

[[nodiscard]] std::pair<bool, std::optional<ShortName11>> needs_lfn(std::string_view name) {
    if (name == "." || name == "..") {
        ShortName11 s{};
        s.fill(' ');
        std::memcpy(s.data(), name.data(), name.size());
        return {false, s};
    }
    const auto dot_count = std::ranges::count(name, '.');
    if (dot_count > 1 || name.empty() || name.front() == '.' || name.back() == '.') {
        return {true, std::nullopt};
    }

    std::string_view stem = name;
    std::string_view ext;
    if (const auto pos = name.find('.'); pos != std::string_view::npos) {
        stem = name.substr(0, pos);
        ext = name.substr(pos + 1);
    }
    if (stem.empty() || stem.size() > 8 || ext.size() > 3) {
        return {true, std::nullopt};
    }
    if (std::ranges::all_of(stem, is_valid_sfn_char) &&
        std::ranges::all_of(ext, is_valid_sfn_char)) {
        ShortName11 s{};
        s.fill(' ');
        std::memcpy(s.data(), stem.data(), stem.size());
        std::memcpy(s.data() + 8, ext.data(), ext.size());
        return {false, s};
    }
    return {true, std::nullopt};
}

[[nodiscard]] std::string decode_sfn(std::span<const std::uint8_t, 11> short11) {
    auto trim_right = [](std::span<const std::uint8_t> sp) {
        std::size_t n = sp.size();
        while (n > 0 && sp[n - 1] == ' ') {
            --n;
        }
        std::string out;
        out.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            out.push_back(sp[i] < 0x80U ? static_cast<char>(sp[i]) : '?');
        }
        return out;
    };
    std::string stem = trim_right(short11.subspan(0, 8));
    std::string ext = trim_right(short11.subspan(8, 3));
    return ext.empty() ? stem : (stem + "." + ext);
}

[[nodiscard]] std::vector<std::uint16_t> utf8_to_utf16_bmp(std::string_view s) {
    std::vector<std::uint16_t> out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        const auto b0 = static_cast<std::uint8_t>(s[i]);
        if (b0 < 0x80U) {
            out.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0U) == 0xC0U && i + 1 < s.size()) {
            const auto b1 = static_cast<std::uint8_t>(s[i + 1]);
            out.push_back(static_cast<std::uint16_t>(((b0 & 0x1FU) << 6U) | (b1 & 0x3FU)));
            i += 2;
        } else if ((b0 & 0xF0U) == 0xE0U && i + 2 < s.size()) {
            const auto b1 = static_cast<std::uint8_t>(s[i + 1]);
            const auto b2 = static_cast<std::uint8_t>(s[i + 2]);
            out.push_back(static_cast<std::uint16_t>(
                ((b0 & 0x0FU) << 12U) | ((b1 & 0x3FU) << 6U) | (b2 & 0x3FU)));
            i += 3;
        } else {
            out.push_back(static_cast<std::uint16_t>('?'));
            ++i;
        }
    }
    return out;
}

void append_utf16_bmp_to_utf8(std::string& out, std::uint16_t ch) {
    if (ch < 0x80U) {
        out.push_back(static_cast<char>(ch));
    } else if (ch < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (ch >> 6U)));
        out.push_back(static_cast<char>(0x80U | (ch & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xE0U | (ch >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((ch >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (ch & 0x3FU)));
    }
}

[[nodiscard]] std::vector<std::string> split_fat_path(std::string_view path) {
    std::vector<std::string> parts;
    std::size_t i = 0;
    while (i < path.size()) {
        while (i < path.size() && (path[i] == '/' || path[i] == '\\')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < path.size() && path[i] != '/' && path[i] != '\\') {
            ++i;
        }
        if (i > start) {
            parts.emplace_back(path.substr(start, i - start));
        }
    }
    return parts;
}

[[nodiscard]] std::string decode_ascii_trimmed(std::span<const std::uint8_t> sp, bool trim_both) {
    std::string out;
    out.reserve(sp.size());
    for (std::uint8_t b : sp) {
        out.push_back(b < 0x80U ? static_cast<char>(b) : '?');
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    if (trim_both) {
        std::size_t start = 0;
        while (start < out.size() && out[start] == ' ') {
            ++start;
        }
        out.erase(0, start);
    }
    return out;
}

} // namespace

std::uint8_t lfn_checksum(std::span<const std::uint8_t, 11> short11) noexcept {
    std::uint8_t chk = 0;
    for (std::uint8_t b : short11) {
        chk = static_cast<std::uint8_t>((((chk & 1U) << 7U) + (chk >> 1U) + b) & 0xFFU);
    }
    return chk;
}

DosDateTime encode_dos_datetime(
    int year, int month, int day, int hour, int minute, int second) noexcept {
    const int clamped_year = std::clamp(year, 1980, 2107);
    const auto dos_date = static_cast<std::uint16_t>(
        ((clamped_year - 1980) << 9) | (month << 5) | day);
    const auto dos_time = static_cast<std::uint16_t>(
        (hour << 11) | (minute << 5) | (second / 2));
    return DosDateTime{dos_date, dos_time};
}

std::expected<std::pair<ShortName11, bool>, std::string> make_short_name(
    std::string_view name, const std::set<ShortName11>& existing) {
    const auto [req_lfn, exact] = needs_lfn(name);
    if (!req_lfn && exact.has_value() && !existing.contains(*exact)) {
        return std::pair<ShortName11, bool>{*exact, false};
    }

    const std::string upper = ascii_upper(name);
    std::string_view raw_stem = upper;
    std::string_view raw_ext;
    if (const auto pos = upper.rfind('.'); pos != std::string::npos) {
        raw_stem = std::string_view(upper).substr(0, pos);
        raw_ext = std::string_view(upper).substr(pos + 1);
    }

    std::string clean_stem;
    for (char c : raw_stem) {
        if (is_valid_sfn_char(c) && c != '.') {
            clean_stem.push_back(c);
        }
    }
    std::string clean_ext;
    for (char c : raw_ext) {
        if (is_valid_sfn_char(c) && c != '.') {
            clean_ext.push_back(c);
            if (clean_ext.size() == 3) {
                break;
            }
        }
    }
    if (clean_stem.empty()) {
        clean_stem = "FILE";
    }

    for (int num = 1; num < 10000; ++num) {
        const std::string suffix = std::format("~{}", num);
        const std::size_t max_base = (suffix.size() < 8) ? (8 - suffix.size()) : 1;
        const std::string base = clean_stem.substr(0, std::min(clean_stem.size(), max_base)) + suffix;

        ShortName11 cand{};
        cand.fill(' ');
        std::memcpy(cand.data(), base.data(), std::min(base.size(), std::size_t{8}));
        std::memcpy(cand.data() + 8, clean_ext.data(), std::min(clean_ext.size(), std::size_t{3}));
        if (!existing.contains(cand)) {
            return std::pair<ShortName11, bool>{cand, true};
        }
    }
    return std::unexpected(std::format("Unable to allocate unique 8.3 short name for '{}'", name));
}

std::expected<std::vector<std::uint8_t>, std::string> pack_lfn_entries(
    std::string_view name, std::span<const std::uint8_t, 11> short11) {
    const std::uint8_t chk = lfn_checksum(short11);
    const std::vector<std::uint16_t> u16 = utf8_to_utf16_bmp(name);
    if (u16.empty()) {
        return std::unexpected("Empty LFN name");
    }

    std::vector<std::array<std::uint16_t, 13>> chunks;
    for (std::size_t i = 0; i < u16.size(); i += 13) {
        std::array<std::uint16_t, 13> part{};
        part.fill(0xFFFFU);
        const std::size_t count = std::min(std::size_t{13}, u16.size() - i);
        for (std::size_t j = 0; j < count; ++j) {
            part[j] = u16[i + j];
        }
        if (count < 13) {
            part[count] = 0x0000U;
        }
        chunks.push_back(part);
    }

    std::vector<std::uint8_t> out;
    out.reserve(chunks.size() * 32);
    const std::size_t total = chunks.size();
    for (std::size_t idx = total; idx >= 1; --idx) {
        const auto& part = chunks[idx - 1];
        std::array<std::uint8_t, 32> entry{};
        entry[0] = static_cast<std::uint8_t>(idx | (idx == total ? 0x40U : 0x00U));
        for (std::size_t k = 0; k < 5; ++k) {
            write_u16_le(entry, 1 + k * 2, part[k]);
        }
        entry[11] = kAttrLfn;
        entry[12] = 0x00;
        entry[13] = chk;
        for (std::size_t k = 0; k < 6; ++k) {
            write_u16_le(entry, 14 + k * 2, part[5 + k]);
        }
        write_u16_le(entry, 26, 0x0000U);
        write_u16_le(entry, 28, part[11]);
        write_u16_le(entry, 30, part[12]);
        out.insert(out.end(), entry.begin(), entry.end());
    }
    return out;
}

std::array<std::uint8_t, 32> pack_sfn_entry(const FatEntry& ent) noexcept {
    std::array<std::uint8_t, 32> raw{};
    std::memcpy(raw.data(), ent.short_name.data(), 11);
    raw[11] = ent.attr;
    raw[12] = 0x00; // NTRes
    raw[13] = ent.crt_time_tenth;
    write_u16_le(raw, 14, ent.crt_time);
    write_u16_le(raw, 16, ent.crt_date);
    write_u16_le(raw, 18, ent.lst_acc_date);
    write_u16_le(raw, 20, 0); // FstClusHI (always 0 for FAT12)
    write_u16_le(raw, 22, ent.wrt_time);
    write_u16_le(raw, 24, ent.wrt_date);
    write_u16_le(raw, 26, ent.first_cluster);
    write_u32_le(raw, 28, ent.size);
    return raw;
}

std::vector<FatEntry> parse_directory_entries(std::span<const std::uint8_t> buf) {
    std::vector<FatEntry> entries;
    std::map<std::uint8_t, std::string> lfn_parts;
    std::optional<std::uint8_t> lfn_chk;
    std::optional<std::uint8_t> lfn_expected_count;

    auto reset_lfn = [&]() {
        lfn_parts.clear();
        lfn_chk.reset();
        lfn_expected_count.reset();
    };

    for (std::size_t off = 0; off + 32 <= buf.size(); off += 32) {
        const auto rec = buf.subspan(off, 32);
        const std::uint8_t first = rec[0];
        if (first == 0x00U) {
            break;
        }
        if (first == 0xE5U) {
            reset_lfn();
            continue;
        }

        const std::uint8_t attr = rec[11];
        if (attr == kAttrLfn) {
            const auto seq = static_cast<std::uint8_t>(first & 0x3FU);
            const bool is_last = (first & 0x40U) != 0;
            const std::uint8_t chk = rec[13];
            if (is_last) {
                lfn_parts.clear();
                lfn_chk = chk;
                lfn_expected_count = seq;
            } else if (!lfn_chk.has_value() || *lfn_chk != chk) {
                reset_lfn();
                continue;
            }

            std::array<std::uint16_t, 13> chars{};
            for (std::size_t k = 0; k < 5; ++k) {
                chars[k] = read_u16_le(rec, 1 + k * 2);
            }
            for (std::size_t k = 0; k < 6; ++k) {
                chars[5 + k] = read_u16_le(rec, 14 + k * 2);
            }
            chars[11] = read_u16_le(rec, 28);
            chars[12] = read_u16_le(rec, 30);

            std::string part_text;
            for (std::uint16_t ch : chars) {
                if (ch == 0x0000U || ch == 0xFFFFU) {
                    break;
                }
                append_utf16_bmp_to_utf8(part_text, ch);
            }
            lfn_parts[seq] = std::move(part_text);
            continue;
        }

        ShortName11 short11{};
        std::memcpy(short11.data(), rec.data(), 11);
        std::string name = decode_sfn(short11);

        if (lfn_expected_count.has_value() && lfn_chk.has_value() &&
            *lfn_chk == lfn_checksum(short11) &&
            lfn_parts.size() == static_cast<std::size_t>(*lfn_expected_count)) {
            bool all_present = true;
            std::string rebuilt;
            for (std::uint8_t i = 1; i <= *lfn_expected_count; ++i) {
                const auto it = lfn_parts.find(i);
                if (it == lfn_parts.end()) {
                    all_present = false;
                    break;
                }
                rebuilt += it->second;
            }
            if (all_present) {
                name = std::move(rebuilt);
            }
        }
        reset_lfn();

        FatEntry ent;
        ent.name = std::move(name);
        ent.short_name = short11;
        ent.attr = attr;
        ent.crt_time_tenth = rec[13];
        ent.crt_time = read_u16_le(rec, 14);
        ent.crt_date = read_u16_le(rec, 16);
        ent.lst_acc_date = read_u16_le(rec, 18);
        ent.wrt_time = read_u16_le(rec, 22);
        ent.wrt_date = read_u16_le(rec, 24);
        ent.first_cluster = read_u16_le(rec, 26);
        ent.size = read_u32_le(rec, 28);
        entries.push_back(std::move(ent));
    }

    return entries;
}

std::expected<Fat12Image, std::string> Fat12Image::from_bytes(std::vector<std::uint8_t> data) {
    if (data.size() < 512) {
        return std::unexpected("Image too small to be a FAT12 volume");
    }

    Fat12Image img;
    img.buf_ = std::move(data);
    const std::span<const std::uint8_t> sp(img.buf_);

    img.bps_ = read_u16_le(sp, 11);
    img.spc_ = sp[13];
    img.reserved_sectors_ = read_u16_le(sp, 14);
    img.num_fats_ = sp[16];
    img.root_entries_ = read_u16_le(sp, 17);
    const std::uint16_t tot16 = read_u16_le(sp, 19);
    img.media_ = sp[21];
    img.spf_ = read_u16_le(sp, 22);
    img.spt_ = read_u16_le(sp, 24);
    img.heads_ = read_u16_le(sp, 26);
    const std::uint32_t tot32 = read_u32_le(sp, 32);
    img.total_sectors_ = (tot16 != 0) ? static_cast<std::uint32_t>(tot16) : tot32;
    img.label_ = decode_ascii_trimmed(sp.subspan(43, 11), false);
    img.fstype_ = decode_ascii_trimmed(sp.subspan(54, 8), true);

    if (img.bps_ != 512 || img.spc_ < 1 || img.num_fats_ < 1 || img.spf_ < 1) {
        return std::unexpected(std::format(
            "Unsupported FAT12 BPB: bps={} spc={} nfats={} spf={}",
            img.bps_, img.spc_, img.num_fats_, img.spf_));
    }
    const std::size_t expected_size =
        static_cast<std::size_t>(img.total_sectors_) * static_cast<std::size_t>(img.bps_);
    if (expected_size != img.buf_.size()) {
        return std::unexpected(std::format(
            "Image size mismatch: expected {}, got {}", expected_size, img.buf_.size()));
    }

    img.cluster_size_ = static_cast<std::size_t>(img.bps_) * static_cast<std::size_t>(img.spc_);
    img.fat_start_ = static_cast<std::size_t>(img.reserved_sectors_) * img.bps_;
    img.fat_size_ = static_cast<std::size_t>(img.spf_) * img.bps_;
    img.root_start_ = img.fat_start_ + static_cast<std::size_t>(img.num_fats_) * img.fat_size_;
    img.root_size_ = static_cast<std::size_t>(img.root_entries_) * 32U;
    img.data_start_ = img.root_start_ + img.root_size_;
    if (img.data_start_ > img.buf_.size()) {
        return std::unexpected("FAT12 geometry exceeds image bounds");
    }

    img.data_sectors_ = img.total_sectors_ - (img.data_start_ / img.bps_);
    img.total_clusters_ = img.data_sectors_ / img.spc_;
    if (img.total_clusters_ >= 4085) {
        return std::unexpected(std::format(
            "Not a FAT12 volume (total_clusters={})", img.total_clusters_));
    }
    img.max_cluster_ = static_cast<std::uint16_t>(img.total_clusters_ + 1);

    const auto fat0 = sp.subspan(img.fat_start_, img.fat_size_);
    for (std::uint8_t i = 1; i < img.num_fats_; ++i) {
        const auto fati = sp.subspan(img.fat_start_ + static_cast<std::size_t>(i) * img.fat_size_,
                                     img.fat_size_);
        if (!std::ranges::equal(fat0, fati)) {
            return std::unexpected(std::format("FAT copy {} differs from FAT 0", i));
        }
    }

    return img;
}

std::expected<std::size_t, std::string> Fat12Image::cluster_offset(std::uint16_t cluster) const {
    if (cluster < 2 || cluster > max_cluster_) {
        return std::unexpected(std::format(
            "Cluster out of range: {} (max={})", cluster, max_cluster_));
    }
    return data_start_ + static_cast<std::size_t>(cluster - 2) * cluster_size_;
}

std::uint16_t Fat12Image::get_fat(std::uint16_t cluster) const noexcept {
    const std::size_t off = fat_start_ + (static_cast<std::size_t>(cluster) * 3U) / 2U;
    const std::uint16_t val = read_u16_le(buf_, off);
    return (cluster & 1U) ? static_cast<std::uint16_t>((val >> 4U) & 0xFFFU)
                          : static_cast<std::uint16_t>(val & 0xFFFU);
}

void Fat12Image::set_fat(std::uint16_t cluster, std::uint16_t value) noexcept {
    value &= 0xFFFU;
    const std::size_t rel = (static_cast<std::size_t>(cluster) * 3U) / 2U;
    for (std::uint8_t copy = 0; copy < num_fats_; ++copy) {
        const std::size_t off = fat_start_ + static_cast<std::size_t>(copy) * fat_size_ + rel;
        std::uint16_t cur = read_u16_le(buf_, off);
        if (cluster & 1U) {
            cur = static_cast<std::uint16_t>((cur & 0x000FU) | (value << 4U));
        } else {
            cur = static_cast<std::uint16_t>((cur & 0xF000U) | value);
        }
        write_u16_le(buf_, off, cur);
    }
}

std::expected<std::vector<std::uint16_t>, std::string> Fat12Image::get_chain(
    std::uint16_t first_cluster) const {
    if (first_cluster == 0) {
        return std::vector<std::uint16_t>{};
    }
    std::vector<std::uint16_t> chain;
    std::unordered_set<std::uint16_t> seen;
    std::uint16_t cur = first_cluster;
    while (cur >= 2 && cur <= max_cluster_) {
        if (!seen.insert(cur).second) {
            return std::unexpected(std::format("FAT12 cluster loop detected at cluster {}", cur));
        }
        chain.push_back(cur);
        const std::uint16_t nxt = get_fat(cur);
        if (nxt >= 0xFF8U) {
            break;
        }
        cur = nxt;
    }
    return chain;
}

std::expected<std::vector<std::uint8_t>, std::string> Fat12Image::read_chain(
    std::uint16_t first_cluster, std::optional<std::size_t> size) const {
    auto chain = get_chain(first_cluster);
    if (!chain) {
        return std::unexpected(chain.error());
    }
    std::vector<std::uint8_t> out;
    out.reserve(chain->size() * cluster_size_);
    for (std::uint16_t cl : *chain) {
        auto off = cluster_offset(cl);
        if (!off) {
            return std::unexpected(off.error());
        }
        out.insert(out.end(),
                   buf_.begin() + static_cast<std::ptrdiff_t>(*off),
                   buf_.begin() + static_cast<std::ptrdiff_t>(*off + cluster_size_));
    }
    if (size.has_value() && out.size() > *size) {
        out.resize(*size);
    }
    return out;
}

std::expected<void, std::string> Fat12Image::free_chain(std::uint16_t first_cluster) {
    auto chain = get_chain(first_cluster);
    if (!chain) {
        return std::unexpected(chain.error());
    }
    for (std::uint16_t cl : *chain) {
        set_fat(cl, 0x000U);
    }
    return {};
}

std::expected<std::uint16_t, std::string> Fat12Image::alloc_chain(
    std::span<const std::uint8_t> data) {
    if (data.empty()) {
        return std::uint16_t{0};
    }
    const std::size_t needed = (data.size() + cluster_size_ - 1) / cluster_size_;
    std::vector<std::uint16_t> free_clusters;
    free_clusters.reserve(needed);
    for (std::uint16_t cl = 2; cl <= max_cluster_; ++cl) {
        if (get_fat(cl) == 0) {
            free_clusters.push_back(cl);
            if (free_clusters.size() == needed) {
                break;
            }
        }
    }
    if (free_clusters.size() < needed) {
        return std::unexpected(std::format(
            "Insufficient free space in FAT12 image: need {} clusters, found {}",
            needed, free_clusters.size()));
    }
    for (std::size_t i = 0; i < free_clusters.size(); ++i) {
        const std::uint16_t cl = free_clusters[i];
        const std::uint16_t nxt = (i + 1 < free_clusters.size()) ? free_clusters[i + 1] : 0xFFFU;
        set_fat(cl, nxt);
        auto off = cluster_offset(cl);
        if (!off) {
            return std::unexpected(off.error());
        }
        std::memset(buf_.data() + *off, 0, cluster_size_);
        const std::size_t src_off = i * cluster_size_;
        const std::size_t copy_len = std::min(cluster_size_, data.size() - src_off);
        std::memcpy(buf_.data() + *off, data.data() + src_off, copy_len);
    }
    return free_clusters.front();
}

std::expected<std::vector<std::uint8_t>, std::string> Fat12Image::read_dir_bytes(
    std::uint16_t dir_cluster) const {
    if (dir_cluster == 0) {
        return std::vector<std::uint8_t>(
            buf_.begin() + static_cast<std::ptrdiff_t>(root_start_),
            buf_.begin() + static_cast<std::ptrdiff_t>(root_start_ + root_size_));
    }
    return read_chain(dir_cluster);
}

std::expected<void, std::string> Fat12Image::write_dir_entries(
    std::uint16_t dir_cluster, std::vector<FatEntry>& entries) {
    std::vector<std::uint8_t> raw;
    std::set<ShortName11> used_sfn;

    for (FatEntry& ent : entries) {
        if ((ent.attr & kAttrVolumeId) != 0 || ent.name == "." || ent.name == "..") {
            used_sfn.insert(ent.short_name);
            const auto sfn = pack_sfn_entry(ent);
            raw.insert(raw.end(), sfn.begin(), sfn.end());
            continue;
        }
        auto sfn_res = make_short_name(ent.name, used_sfn);
        if (!sfn_res) {
            return std::unexpected(sfn_res.error());
        }
        const auto [short11, req_lfn] = *sfn_res;
        used_sfn.insert(short11);
        ent.short_name = short11;
        if (req_lfn) {
            auto lfn = pack_lfn_entries(ent.name, short11);
            if (!lfn) {
                return std::unexpected(lfn.error());
            }
            raw.insert(raw.end(), lfn->begin(), lfn->end());
        }
        const auto sfn = pack_sfn_entry(ent);
        raw.insert(raw.end(), sfn.begin(), sfn.end());
    }

    if (dir_cluster == 0) {
        if (raw.size() > root_size_) {
            return std::unexpected("FAT12 root directory overflow");
        }
        std::memset(buf_.data() + root_start_, 0, root_size_);
        std::memcpy(buf_.data() + root_start_, raw.data(), raw.size());
        return {};
    }

    auto chain_res = get_chain(dir_cluster);
    if (!chain_res) {
        return std::unexpected(chain_res.error());
    }
    auto chain = std::move(*chain_res);
    if (chain.empty()) {
        return std::unexpected("Invalid empty cluster chain for subdirectory");
    }

    const std::size_t needed = std::max(
        std::size_t{1}, (raw.size() + cluster_size_ - 1) / cluster_size_);
    if (needed > chain.size()) {
        const std::size_t extra_needed = needed - chain.size();
        std::vector<std::uint16_t> extra;
        extra.reserve(extra_needed);
        for (std::uint16_t cl = 2; cl <= max_cluster_; ++cl) {
            if (get_fat(cl) == 0) {
                extra.push_back(cl);
                if (extra.size() == extra_needed) {
                    break;
                }
            }
        }
        if (extra.size() < extra_needed) {
            return std::unexpected("Insufficient free space to grow FAT12 subdirectory");
        }
        std::uint16_t prev = chain.back();
        for (std::uint16_t cl : extra) {
            set_fat(prev, cl);
            prev = cl;
        }
        set_fat(prev, 0xFFFU);
        chain.insert(chain.end(), extra.begin(), extra.end());
    } else if (needed < chain.size()) {
        set_fat(chain[needed - 1], 0xFFFU);
        for (std::size_t i = needed; i < chain.size(); ++i) {
            set_fat(chain[i], 0x000U);
        }
        chain.resize(needed);
    }

    raw.resize(chain.size() * cluster_size_, 0x00U);
    for (std::size_t i = 0; i < chain.size(); ++i) {
        auto off = cluster_offset(chain[i]);
        if (!off) {
            return std::unexpected(off.error());
        }
        std::memcpy(buf_.data() + *off, raw.data() + i * cluster_size_, cluster_size_);
    }
    return {};
}

std::expected<std::uint16_t, std::string> Fat12Image::resolve_dir(
    const std::vector<std::string>& parts) const {
    std::uint16_t cur = 0;
    for (const std::string& part : parts) {
        if (part.empty()) {
            continue;
        }
        auto dir_bytes = read_dir_bytes(cur);
        if (!dir_bytes) {
            return std::unexpected(dir_bytes.error());
        }
        const auto entries = parse_directory_entries(*dir_bytes);
        const auto it = std::ranges::find_if(entries, [&](const FatEntry& e) {
            return (e.attr & kAttrDirectory) != 0 && iequals_ascii(e.name, part);
        });
        if (it == entries.end()) {
            std::string joined;
            for (std::size_t i = 0; i < parts.size(); ++i) {
                if (i > 0) {
                    joined += '/';
                }
                joined += parts[i];
            }
            return std::unexpected("Directory not found in FAT12 image: " + joined);
        }
        cur = it->first_cluster;
    }
    return cur;
}

std::expected<std::vector<FatEntry>, std::string> Fat12Image::list_dir(
    std::string_view path) const {
    const auto parts = split_fat_path(path);
    auto cl = resolve_dir(parts);
    if (!cl) {
        return std::unexpected(cl.error());
    }
    auto dir_bytes = read_dir_bytes(*cl);
    if (!dir_bytes) {
        return std::unexpected(dir_bytes.error());
    }
    std::vector<FatEntry> filtered;
    for (auto& e : parse_directory_entries(*dir_bytes)) {
        if ((e.attr & kAttrVolumeId) == 0 && e.name != "." && e.name != "..") {
            filtered.push_back(std::move(e));
        }
    }
    return filtered;
}

std::expected<std::vector<std::uint8_t>, std::string> Fat12Image::read_file(
    std::string_view path) const {
    const auto parts = split_fat_path(path);
    if (parts.empty()) {
        return std::unexpected("Empty file path");
    }
    const std::vector<std::string> dir_parts(parts.begin(), parts.end() - 1);
    auto dir_cl = resolve_dir(dir_parts);
    if (!dir_cl) {
        return std::unexpected(dir_cl.error());
    }
    auto dir_bytes = read_dir_bytes(*dir_cl);
    if (!dir_bytes) {
        return std::unexpected(dir_bytes.error());
    }
    const auto entries = parse_directory_entries(*dir_bytes);
    const std::string& target = parts.back();
    const auto it = std::ranges::find_if(entries, [&](const FatEntry& e) {
        return (e.attr & (kAttrDirectory | kAttrVolumeId)) == 0 && iequals_ascii(e.name, target);
    });
    if (it == entries.end()) {
        return std::unexpected("File not found in FAT12 image: " + std::string(path));
    }
    return read_chain(it->first_cluster, it->size);
}

std::expected<void, std::string> Fat12Image::rename_file(
    std::string_view dir_path, std::string_view old_name, std::string_view new_name) {
    const auto parts = split_fat_path(dir_path);
    auto dir_cl = resolve_dir(parts);
    if (!dir_cl) {
        return std::unexpected(dir_cl.error());
    }
    auto dir_bytes = read_dir_bytes(*dir_cl);
    if (!dir_bytes) {
        return std::unexpected(dir_bytes.error());
    }
    auto entries = parse_directory_entries(*dir_bytes);
    bool found = false;
    for (FatEntry& ent : entries) {
        if ((ent.attr & (kAttrDirectory | kAttrVolumeId)) == 0 &&
            iequals_ascii(ent.name, old_name)) {
            ent.name = std::string(new_name);
            found = true;
            break;
        }
    }
    if (!found) {
        return std::unexpected(std::format(
            "Cannot rename missing file: {}/{}", dir_path, old_name));
    }
    return write_dir_entries(*dir_cl, entries);
}

std::expected<void, std::string> Fat12Image::write_file(
    std::string_view path,
    std::span<const std::uint8_t> data,
    std::optional<DosDateTime> mtime) {
    const auto parts = split_fat_path(path);
    if (parts.empty()) {
        return std::unexpected("Empty file path");
    }
    const std::vector<std::string> dir_parts(parts.begin(), parts.end() - 1);
    auto dir_cl = resolve_dir(dir_parts);
    if (!dir_cl) {
        return std::unexpected(dir_cl.error());
    }
    const std::string& filename = parts.back();
    auto dir_bytes = read_dir_bytes(*dir_cl);
    if (!dir_bytes) {
        return std::unexpected(dir_bytes.error());
    }
    auto entries = parse_directory_entries(*dir_bytes);

    std::vector<FatEntry> kept;
    kept.reserve(entries.size() + 1);
    for (FatEntry& ent : entries) {
        if ((ent.attr & (kAttrDirectory | kAttrVolumeId)) == 0 &&
            iequals_ascii(ent.name, filename)) {
            if (auto fr = free_chain(ent.first_cluster); !fr) {
                return std::unexpected(fr.error());
            }
        } else {
            kept.push_back(std::move(ent));
        }
    }

    auto first_cl = alloc_chain(data);
    if (!first_cl) {
        return std::unexpected(first_cl.error());
    }

    const DosDateTime dt = mtime.value_or(DosDateTime{kDefaultDosDate, kDefaultDosTime});
    FatEntry neo;
    neo.name = filename;
    neo.attr = kAttrArchive;
    neo.first_cluster = *first_cl;
    neo.size = static_cast<std::uint32_t>(data.size());
    neo.crt_time = dt.time;
    neo.crt_date = dt.date;
    neo.lst_acc_date = dt.date;
    neo.wrt_time = dt.time;
    neo.wrt_date = dt.date;
    kept.push_back(std::move(neo));

    return write_dir_entries(*dir_cl, kept);
}

std::size_t Fat12Image::free_bytes() const noexcept {
    std::size_t free_cl = 0;
    for (std::uint16_t cl = 2; cl <= max_cluster_; ++cl) {
        if (get_fat(cl) == 0) {
            ++free_cl;
        }
    }
    return free_cl * cluster_size_;
}

std::expected<void, std::string> Fat12Image::validate() const {
    const std::span<const std::uint8_t> sp(buf_);
    const auto fat0 = sp.subspan(fat_start_, fat_size_);
    for (std::uint8_t i = 1; i < num_fats_; ++i) {
        const auto fati = sp.subspan(fat_start_ + static_cast<std::size_t>(i) * fat_size_, fat_size_);
        if (!std::ranges::equal(fat0, fati)) {
            return std::unexpected(std::format("FAT copy {} out of sync with FAT 0", i));
        }
    }

    std::map<std::uint16_t, std::string> owner;
    auto walk = [&](auto& self, std::uint16_t dir_cl, const std::string& prefix)
        -> std::expected<void, std::string> {
        auto dir_bytes = read_dir_bytes(dir_cl);
        if (!dir_bytes) {
            return std::unexpected(dir_bytes.error());
        }
        for (const FatEntry& ent : parse_directory_entries(*dir_bytes)) {
            if ((ent.attr & kAttrVolumeId) != 0 || ent.name == "." || ent.name == "..") {
                continue;
            }
            const std::string full = prefix.empty() ? ent.name : (prefix + "/" + ent.name);
            auto chain = get_chain(ent.first_cluster);
            if (!chain) {
                return std::unexpected(chain.error());
            }
            for (std::uint16_t cl : *chain) {
                if (const auto it = owner.find(cl); it != owner.end()) {
                    return std::unexpected(std::format(
                        "Cross-linked cluster {}: {} vs {}", cl, it->second, full));
                }
                owner.emplace(cl, full);
            }
            if ((ent.attr & kAttrDirectory) != 0) {
                if (auto sub = self(self, ent.first_cluster, full); !sub) {
                    return sub;
                }
            } else {
                const std::size_t expected =
                    (ent.size > 0) ? ((ent.size + cluster_size_ - 1) / cluster_size_) : 0;
                if (chain->size() != expected) {
                    return std::unexpected(std::format(
                        "Cluster count mismatch for {}: size={}, clusters={} (expected {})",
                        full, ent.size, chain->size(), expected));
                }
            }
        }
        return {};
    };

    return walk(walk, 0, "");
}

std::expected<std::vector<std::uint8_t>, std::string> Fat12Image::to_bytes() const {
    if (auto v = validate(); !v) {
        return std::unexpected(v.error());
    }
    return buf_;
}

} // namespace uefiseven_iso
