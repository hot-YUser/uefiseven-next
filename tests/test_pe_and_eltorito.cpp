#include "test_framework.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/eltorito.hpp"
#include "uefiseven_iso/pe_verify.hpp"
#include "uefiseven_iso/process.hpp"

#include <cstring>
#include <filesystem>
#include <vector>

namespace {

using namespace uefiseven_iso;

std::vector<std::uint8_t> make_synthetic_pe(
    std::uint16_t subsystem, bool include_guid = true, bool aligned8 = true) {
    std::vector<std::uint8_t> buf(512, 0x00U);
    buf[0] = 'M';
    buf[1] = 'Z';
    const std::uint32_t pe_off = 0x80;
    write_u32_le(buf, 0x3C, pe_off);
    buf[pe_off] = 'P';
    buf[pe_off + 1] = 'E';
    buf[pe_off + 2] = 0x00;
    buf[pe_off + 3] = 0x00;
    write_u16_le(buf, pe_off + 4, kImageFileMachineAmd64);
    write_u16_le(buf, pe_off + 24, kPe32PlusMagic);
    write_u16_le(buf, pe_off + 24 + 68, subsystem);
    if (include_guid) {
        const std::size_t off = aligned8 ? 0x180 : 0x183;
        std::memcpy(buf.data() + off, kWindowsBootMgrGuid.data(), kWindowsBootMgrGuid.size());
    }
    return buf;
}

void test_pe_chainload_compatibility() {
    auto good = inspect_pe_efi(make_synthetic_pe(kImageSubsystemEfiApplication, true, true));
    REQUIRE(good.has_value());
    CHECK(good->is_uefi_x64_app());
    CHECK(good->is_uefiseven_chainload_compatible());
    CHECK(good->bootmgr_guid_offset == std::size_t{0x180});

    auto unaligned = inspect_pe_efi(make_synthetic_pe(kImageSubsystemEfiApplication, true, false));
    REQUIRE(unaligned.has_value());
    CHECK(unaligned->is_uefi_x64_app());
    CHECK(!unaligned->is_uefiseven_chainload_compatible());

    auto bootmgr = inspect_pe_efi(make_synthetic_pe(kImageSubsystemWindowsBootApplication, true, true));
    REQUIRE(bootmgr.has_value());
    CHECK(!bootmgr->is_uefi_x64_app());
    CHECK(!bootmgr->is_uefiseven_chainload_compatible());
}

void test_eltorito_dual_boot_parser() {
    std::vector<std::uint8_t> iso(30 * 2048, 0x00U);

    // Sector 17: Boot Record Volume Descriptor
    std::span<std::uint8_t> vd(iso.data() + 17 * 2048, 2048);
    vd[0] = 0;
    std::memcpy(vd.data() + 1, "CD001", 5);
    vd[6] = 1;
    std::memcpy(vd.data() + 7, "EL TORITO SPECIFICATION", 23);
    write_u32_le(vd, 71, 20);

    // Sector 20: Boot Catalog
    std::span<std::uint8_t> cat(iso.data() + 20 * 2048, 2048);
    auto e0 = cat.subspan(0, 32);
    e0[0] = 0x01; // Validation
    e0[1] = 0x00; // BIOS default
    e0[30] = 0x55;
    e0[31] = 0xAA;
    std::uint32_t s = 0;
    for (std::size_t i = 0; i < 32; i += 2) {
        s += read_u16_le(e0, i);
    }
    write_u16_le(e0, 28, static_cast<std::uint16_t>((0x10000U - (s & 0xFFFFU)) & 0xFFFFU));

    auto e1 = cat.subspan(32, 32);
    e1[0] = 0x88;
    write_u16_le(e1, 6, 8);
    write_u32_le(e1, 8, 22);

    auto e2 = cat.subspan(64, 32);
    e2[0] = 0x91; // Final section header
    e2[1] = 0xEF; // UEFI
    write_u16_le(e2, 2, 1);

    auto e3 = cat.subspan(96, 32);
    e3[0] = 0x88;
    write_u16_le(e3, 6, 1);
    write_u32_le(e3, 8, 25);

    std::memset(iso.data() + 22 * 2048, 'B', 4096);
    std::memset(iso.data() + 25 * 2048, 'U', 512);

    auto td = create_temp_dir("u7_et_test_");
    REQUIRE(td.has_value());
    const auto iso_path = *td / "test.iso";
    CHECK(write_file_bytes(iso_path, iso).has_value());

    auto rep = inspect_iso_eltorito(iso_path, 512);
    std::error_code ec;
    std::filesystem::remove_all(*td, ec);

    REQUIRE(rep.has_value());
    CHECK(rep->catalog_lba == 20U);
    CHECK(rep->bios_lba == std::uint32_t{22});
    CHECK(rep->bios_sectors_512 == 8U);
    CHECK(rep->uefi_lba == std::uint32_t{25});
    REQUIRE(rep->uefi_image.has_value());
    CHECK(rep->uefi_image->size() == 512);
    CHECK((*rep->uefi_image)[0] == 'U');
}

} // namespace

int main() {
    test_pe_chainload_compatibility();
    test_eltorito_dual_boot_parser();
    return uefiseven_test::finish("test_pe_and_eltorito");
}
