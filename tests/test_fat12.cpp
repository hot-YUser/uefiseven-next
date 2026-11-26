#include "test_framework.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/fat12.hpp"

#include <algorithm>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace uefiseven_iso;

ShortName11 make_sfn_literal(std::string_view s) {
    ShortName11 out{};
    out.fill(' ');
    std::memcpy(out.data(), s.data(), std::min(s.size(), std::size_t{11}));
    return out;
}

std::vector<std::uint8_t> build_blank_1440k_efisys(std::span<const std::uint8_t> initial_bootx64) {
    std::vector<std::uint8_t> buf(1474560, 0x00U);

    buf[0] = 0xEB;
    buf[1] = 0x3C;
    buf[2] = 0x90;
    std::memcpy(buf.data() + 3, "MSDOS5.0", 8);
    write_u16_le(buf, 11, 512);   // bps
    buf[13] = 1;                  // spc
    write_u16_le(buf, 14, 1);     // reserved
    buf[16] = 2;                  // num_fats
    write_u16_le(buf, 17, 224);   // root_entries
    write_u16_le(buf, 19, 2880);  // total_sectors
    buf[21] = 0xF0;               // media
    write_u16_le(buf, 22, 9);     // spf
    write_u16_le(buf, 24, 18);    // spt
    write_u16_le(buf, 26, 2);     // heads
    buf[38] = 0x29;
    std::memcpy(buf.data() + 43, "EFISECTOR  ", 11);
    std::memcpy(buf.data() + 54, "FAT12   ", 8);
    buf[510] = 0x55;
    buf[511] = 0xAA;

    for (std::size_t fat_off : {std::size_t{512}, std::size_t{512 + 9 * 512}}) {
        buf[fat_off] = 0xF0;
        buf[fat_off + 1] = 0xFF;
        buf[fat_off + 2] = 0xFF;
    }

    auto img = Fat12Image::from_bytes(std::move(buf));
    CHECK(img.has_value());
    img->set_fat(2, 0xFFF);
    img->set_fat(3, 0xFFF);

    std::vector<FatEntry> root_entries;
    root_entries.push_back(FatEntry{
        .name = "EFISECTOR",
        .short_name = make_sfn_literal("EFISECTOR  "),
        .attr = kAttrVolumeId,
        .first_cluster = 0,
        .size = 0,
    });
    root_entries.push_back(FatEntry{
        .name = "EFI",
        .short_name = make_sfn_literal("EFI        "),
        .attr = kAttrDirectory,
        .first_cluster = 2,
        .size = 0,
    });
    CHECK(img->write_dir_entries(0, root_entries).has_value());

    std::vector<FatEntry> efi_entries;
    efi_entries.push_back(FatEntry{.name = ".", .short_name = make_sfn_literal(".          "), .attr = kAttrDirectory, .first_cluster = 2, .size = 0});
    efi_entries.push_back(FatEntry{.name = "..", .short_name = make_sfn_literal("..         "), .attr = kAttrDirectory, .first_cluster = 0, .size = 0});
    efi_entries.push_back(FatEntry{.name = "BOOT", .short_name = make_sfn_literal("BOOT       "), .attr = kAttrDirectory, .first_cluster = 3, .size = 0});
    CHECK(img->write_dir_entries(2, efi_entries).has_value());

    std::vector<FatEntry> boot_entries;
    boot_entries.push_back(FatEntry{.name = ".", .short_name = make_sfn_literal(".          "), .attr = kAttrDirectory, .first_cluster = 3, .size = 0});
    boot_entries.push_back(FatEntry{.name = "..", .short_name = make_sfn_literal("..         "), .attr = kAttrDirectory, .first_cluster = 2, .size = 0});
    CHECK(img->write_dir_entries(3, boot_entries).has_value());

    CHECK(img->write_file("EFI/BOOT/BOOTX64.EFI", initial_bootx64).has_value());
    auto out = img->to_bytes();
    CHECK(out.has_value());
    return std::move(*out);
}

void test_lfn_roundtrip_and_checksum() {
    auto res = make_short_name("BOOTX64.ORIGINAL.EFI", std::set<ShortName11>{});
    REQUIRE(res.has_value());
    const auto [short11, req_lfn] = *res;
    CHECK(req_lfn);
    CHECK(short11 == make_sfn_literal("BOOTX6~1EFI"));

    auto lfn = pack_lfn_entries("BOOTX64.ORIGINAL.EFI", short11);
    REQUIRE(lfn.has_value());
    CHECK(lfn->size() == 64);
    CHECK((*lfn)[0] == 0x42);
    CHECK((*lfn)[13] == lfn_checksum(short11));
    CHECK((*lfn)[32] == 0x01);

    FatEntry ent;
    ent.name = "BOOTX64.ORIGINAL.EFI";
    ent.short_name = short11;
    ent.attr = kAttrArchive;
    ent.first_cluster = 4;
    ent.size = 440832;
    const auto sfn = pack_sfn_entry(ent);

    std::vector<std::uint8_t> combined = *lfn;
    combined.insert(combined.end(), sfn.begin(), sfn.end());
    const auto parsed = parse_directory_entries(combined);
    REQUIRE(parsed.size() == 1);
    CHECK(parsed[0].name == "BOOTX64.ORIGINAL.EFI");
    CHECK(parsed[0].size == 440832);
}

void test_full_efisys_workflow_and_determinism() {
    std::vector<std::uint8_t> orig_cdboot(440832);
    for (std::size_t i = 0; i < orig_cdboot.size(); ++i) {
        orig_cdboot[i] = static_cast<std::uint8_t>(i & 0xFFU);
    }
    std::vector<std::uint8_t> u7_payload(96896);
    for (std::size_t i = 0; i < u7_payload.size(); i += 2) {
        u7_payload[i] = 'U';
        u7_payload[i + 1] = '7';
    }
    const std::string ini_str = "[config]\nskiperrors=1\nforce_fakevesa=0\nverbose=0\nlogfile=0\n";
    const std::vector<std::uint8_t> ini_payload(ini_str.begin(), ini_str.end());

    const auto base_img = build_blank_1440k_efisys(orig_cdboot);

    auto apply_patch = [&](const std::vector<std::uint8_t>& raw) -> std::vector<std::uint8_t> {
        auto im = Fat12Image::from_bytes(raw);
        CHECK(im.has_value());
        CHECK(im->rename_file("EFI/BOOT", "BOOTX64.EFI", "BOOTX64.ORIGINAL.EFI").has_value());
        CHECK(im->write_file("EFI/BOOT/BOOTX64.EFI", u7_payload).has_value());
        CHECK(im->write_file("EFI/BOOT/UefiSeven.ini", ini_payload).has_value());
        auto out = im->to_bytes();
        CHECK(out.has_value());
        return std::move(*out);
    };

    const auto out1 = apply_patch(base_img);
    const auto out2 = apply_patch(base_img);
    CHECK_MSG(out1 == out2, "FAT12 patching must be 100% deterministic");
    CHECK(out1.size() == 1474560);

    auto chk = Fat12Image::from_bytes(out1);
    REQUIRE(chk.has_value());
    CHECK(chk->validate().has_value());
    CHECK(chk->label() == "EFISECTOR");
    CHECK(chk->read_file("EFI/BOOT/BOOTX64.EFI") == u7_payload);
    CHECK(chk->read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI") == orig_cdboot);
    CHECK(chk->read_file("EFI/BOOT/UefiSeven.ini") == ini_payload);

    auto entries = chk->list_dir("EFI/BOOT");
    REQUIRE(entries.has_value());
    std::vector<std::string> names;
    for (const auto& e : *entries) {
        names.push_back(e.name);
    }
    std::ranges::sort(names);
    const std::vector<std::string> expected{"BOOTX64.EFI", "BOOTX64.ORIGINAL.EFI", "UefiSeven.ini"};
    CHECK(names == expected);
}

void test_subdirectory_cluster_growth() {
    std::vector<std::uint8_t> init_a(512, 'A');
    const auto base_img = build_blank_1440k_efisys(init_a);
    auto im = Fat12Image::from_bytes(base_img);
    REQUIRE(im.has_value());

    for (int i = 0; i < 12; ++i) {
        const std::string fn = std::format("EFI/BOOT/VeryLongTestFilename_{:02d}.txt", i);
        const std::string body = std::format("payload-{}", i);
        CHECK(im->write_file(fn, {reinterpret_cast<const std::uint8_t*>(body.data()), body.size()}).has_value());
    }
    auto raw = im->to_bytes();
    REQUIRE(raw.has_value());

    auto chk = Fat12Image::from_bytes(*raw);
    REQUIRE(chk.has_value());
    CHECK(chk->validate().has_value());
    for (int i = 0; i < 12; ++i) {
        const std::string fn = std::format("EFI/BOOT/VeryLongTestFilename_{:02d}.txt", i);
        const std::string body = std::format("payload-{}", i);
        auto got = chk->read_file(fn);
        REQUIRE(got.has_value());
        CHECK(std::string(got->begin(), got->end()) == body);
    }
}

} // namespace

int main() {
    test_lfn_roundtrip_and_checksum();
    test_full_efisys_workflow_and_determinism();
    test_subdirectory_cluster_growth();
    return uefiseven_test::finish("test_fat12");
}
