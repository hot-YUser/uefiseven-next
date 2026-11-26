#include "uefiseven_iso/pe_verify.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/sha256.hpp"

#include <algorithm>

namespace uefiseven_iso {

std::expected<PeEfiInfo, std::string> inspect_pe_efi(std::span<const std::uint8_t> data) {
    if (data.size() < 0x100U || data[0] != 'M' || data[1] != 'Z') {
        return std::unexpected("Not a valid MZ/PE binary");
    }

    const std::uint32_t pe_off = read_u32_le(data, 0x3C);
    if (static_cast<std::size_t>(pe_off) + 24U + 72U > data.size() ||
        data[pe_off] != 'P' || data[pe_off + 1] != 'E' ||
        data[pe_off + 2] != 0x00 || data[pe_off + 3] != 0x00) {
        return std::unexpected("Invalid PE header signature");
    }

    const std::uint16_t machine = read_u16_le(data, static_cast<std::size_t>(pe_off) + 4U);
    const std::uint16_t opt_magic = read_u16_le(data, static_cast<std::size_t>(pe_off) + 24U);
    const std::uint16_t subsystem = read_u16_le(data, static_cast<std::size_t>(pe_off) + 24U + 68U);

    std::optional<std::size_t> guid_off;
    bool aligned8 = false;

    auto search_begin = data.begin();
    while (search_begin < data.end()) {
        const auto hit = std::search(
            search_begin, data.end(), kWindowsBootMgrGuid.begin(), kWindowsBootMgrGuid.end());
        if (hit == data.end()) {
            break;
        }
        const auto offset = static_cast<std::size_t>(hit - data.begin());
        if (!guid_off.has_value()) {
            guid_off = offset;
        }
        if ((offset % 8U) == 0U) {
            guid_off = offset;
            aligned8 = true;
            break;
        }
        search_begin = hit + 1;
    }

    return PeEfiInfo{
        .size = data.size(),
        .sha256 = sha256_hex(data),
        .machine = machine,
        .opt_magic = opt_magic,
        .subsystem = subsystem,
        .bootmgr_guid_offset = guid_off,
        .bootmgr_guid_aligned8 = aligned8,
    };
}

} // namespace uefiseven_iso
