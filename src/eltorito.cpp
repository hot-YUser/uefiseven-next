#include "uefiseven_iso/eltorito.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/sha256.hpp"

#include <array>
#include <cstring>
#include <fstream>
#include <string_view>

namespace uefiseven_iso {

std::optional<std::string> ElToritoReport::uefi_sha256() const {
    if (!uefi_image.has_value()) {
        return std::nullopt;
    }
    return sha256_hex(*uefi_image);
}

std::expected<ElToritoReport, std::string> inspect_iso_eltorito(
    const std::filesystem::path& iso_path, std::size_t uefi_image_size) {
    std::ifstream ifs(iso_path, std::ios::binary);
    if (!ifs) {
        return std::unexpected("Unable to open ISO: " + iso_path.string());
    }

    std::optional<std::uint32_t> cat_lba;
    std::array<std::uint8_t, 2048> vd{};
    constexpr std::string_view kElToritoSig = "EL TORITO SPECIFICATION";

    for (std::uint32_t sec = 16; sec < 40; ++sec) {
        ifs.seekg(static_cast<std::streamoff>(sec) * 2048, std::ios::beg);
        if (!ifs.read(reinterpret_cast<char*>(vd.data()), static_cast<std::streamsize>(vd.size()))) {
            break;
        }
        const std::string_view id(reinterpret_cast<const char*>(vd.data() + 1), 5);
        const std::string_view sys_id(reinterpret_cast<const char*>(vd.data() + 7), 32);
        if (vd[0] == 0x00U && id == "CD001" && sys_id.contains(kElToritoSig)) {
            cat_lba = read_u32_le(vd, 71);
            break;
        }
        if (vd[0] == 255U) {
            break;
        }
    }

    if (!cat_lba.has_value()) {
        return std::unexpected("No El Torito Boot Record Volume Descriptor found in " + iso_path.string());
    }

    std::array<std::uint8_t, 2048> cat{};
    ifs.clear();
    ifs.seekg(static_cast<std::streamoff>(*cat_lba) * 2048, std::ios::beg);
    if (!ifs.read(reinterpret_cast<char*>(cat.data()), static_cast<std::streamsize>(cat.size()))) {
        return std::unexpected("Failed reading El Torito Boot Catalog sector");
    }

    const std::span<const std::uint8_t> cat_sp(cat);
    const auto e0 = cat_sp.subspan(0, 32);
    std::uint32_t csum = 0;
    for (std::size_t i = 0; i < 32; i += 2) {
        csum += read_u16_le(e0, i);
    }
    if (e0[0] != 0x01U || e0[30] != 0x55U || e0[31] != 0xAAU || (csum & 0xFFFFU) != 0U) {
        return std::unexpected("Invalid El Torito Validation Entry checksum/signature");
    }

    ElToritoReport rep;
    rep.catalog_lba = *cat_lba;

    auto read_bios_hash = [&](std::uint32_t lba, std::uint16_t cnt) -> std::expected<std::string, std::string> {
        std::vector<std::uint8_t> buf(static_cast<std::size_t>(cnt) * 512U);
        ifs.clear();
        ifs.seekg(static_cast<std::streamoff>(lba) * 2048, std::ios::beg);
        if (!ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()))) {
            return std::unexpected("Failed reading El Torito BIOS boot image");
        }
        return sha256_hex(buf);
    };

    // Entry 1: Initial / Default Boot Entry
    const std::uint8_t default_plat = e0[1];
    const auto e1 = cat_sp.subspan(32, 32);
    if (e1[0] == 0x88U) {
        const std::uint16_t cnt = read_u16_le(e1, 6);
        const std::uint32_t lba = read_u32_le(e1, 8);
        if (default_plat == 0x00U) {
            rep.bios_lba = lba;
            rep.bios_sectors_512 = cnt;
            auto h = read_bios_hash(lba, cnt);
            if (!h) {
                return std::unexpected(h.error());
            }
            rep.bios_sha256 = std::move(*h);
        } else if (default_plat == 0xEFU) {
            rep.uefi_lba = lba;
            rep.uefi_header_sectors = cnt;
        }
    }

    // Subsequent Section Headers & Entries
    std::size_t off = 64;
    while (off + 32 <= cat_sp.size()) {
        const auto hdr = cat_sp.subspan(off, 32);
        if (hdr[0] != 0x90U && hdr[0] != 0x91U) {
            break;
        }
        const std::uint8_t plat = hdr[1];
        const std::uint16_t num_entries = read_u16_le(hdr, 2);
        off += 32;
        for (std::uint16_t i = 0; i < num_entries; ++i) {
            if (off + 32 > cat_sp.size()) {
                break;
            }
            const auto ent = cat_sp.subspan(off, 32);
            off += 32;
            if (ent[0] == 0x88U) {
                const std::uint16_t cnt = read_u16_le(ent, 6);
                const std::uint32_t lba = read_u32_le(ent, 8);
                if (plat == 0x00U && !rep.bios_lba.has_value()) {
                    rep.bios_lba = lba;
                    rep.bios_sectors_512 = cnt;
                    auto h = read_bios_hash(lba, cnt);
                    if (!h) {
                        return std::unexpected(h.error());
                    }
                    rep.bios_sha256 = std::move(*h);
                } else if (plat == 0xEFU && !rep.uefi_lba.has_value()) {
                    rep.uefi_lba = lba;
                    rep.uefi_header_sectors = cnt;
                }
            }
        }
        if (hdr[0] == 0x91U) {
            break;
        }
    }

    if (rep.uefi_lba.has_value()) {
        std::vector<std::uint8_t> uefi_img(uefi_image_size);
        ifs.clear();
        ifs.seekg(static_cast<std::streamoff>(*rep.uefi_lba) * 2048, std::ios::beg);
        if (!ifs.read(reinterpret_cast<char*>(uefi_img.data()),
                      static_cast<std::streamsize>(uefi_img.size()))) {
            return std::unexpected("Failed reading El Torito UEFI FAT12 boot image");
        }
        rep.uefi_image = std::move(uefi_img);
    }

    return rep;
}

} // namespace uefiseven_iso
