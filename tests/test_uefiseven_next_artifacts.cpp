#include "test_framework.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/pe_verify.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <string_view>

namespace {

using namespace uefiseven_iso;

bool contains_ascii(const std::vector<std::uint8_t>& buf, std::string_view needle) {
    const auto it = std::search(
        buf.begin(), buf.end(),
        reinterpret_cast<const std::uint8_t*>(needle.data()),
        reinterpret_cast<const std::uint8_t*>(needle.data() + needle.size()));
    return it != buf.end();
}

void verify_artifacts(
    const std::filesystem::path& loader_path,
    const std::filesystem::path& dxe_path,
    const std::filesystem::path& gop_sys_path,
    const std::filesystem::path& kbd_sys_path) {
    // 1. Validate UefiSevenNext.efi (EFI_APPLICATION, PE32+ x64, Subsystem == 10, FakeVESA + UefiSeven.ini)
    {
        auto raw = read_file_bytes(loader_path);
        CHECK_MSG(raw.has_value(), "Failed to read UefiSevenNext.efi");
        REQUIRE(raw.has_value());
        auto pe = inspect_pe_efi(*raw);
        CHECK_MSG(pe.has_value(), "Invalid PE32+ header in UefiSevenNext.efi");
        REQUIRE(pe.has_value());
        CHECK(pe->is_uefi_x64_app());
        CHECK(pe->subsystem == 10U);
        CHECK(raw->size() >= 16384U);
        // Verify FakeVESA INT 10h VBE return opcode (mov ax, 0x004F; iret) and UTF-16LE "UefiSeven.ini"
        constexpr std::array<std::uint8_t, 4> kVbeOkIret{0xB8, 0x4F, 0x00, 0xCF};
        const auto vesa_it = std::search(
            raw->begin(), raw->end(), kVbeOkIret.begin(), kVbeOkIret.end());
        CHECK_MSG(vesa_it != raw->end(), "UefiSevenNext.efi missing FakeVESA INT 10h handler");
        constexpr std::array<std::uint8_t, 26> kIniUtf16{
            'U',0,'e',0,'f',0,'i',0,'S',0,'e',0,'v',0,'e',0,'n',0,'.',0,'i',0,'n',0,'i',0};
        const auto ini_it = std::search(
            raw->begin(), raw->end(), kIniUtf16.begin(), kIniUtf16.end());
        CHECK_MSG(ini_it != raw->end(), "UefiSevenNext.efi missing UefiSeven.ini loader");
    }

    // 2. Validate UefiSevenNextDxe.efi (EFI_RUNTIME_DRIVER, PE32+ x64, Subsystem == 12, ACPI U7FB emitter)
    {
        auto raw = read_file_bytes(dxe_path);
        CHECK_MSG(raw.has_value(), "Failed to read UefiSevenNextDxe.efi");
        REQUIRE(raw.has_value());
        auto pe = inspect_pe_efi(*raw);
        CHECK_MSG(pe.has_value(), "Invalid PE32+ header in UefiSevenNextDxe.efi");
        REQUIRE(pe.has_value());
        CHECK(pe->machine == 0x8664U);
        CHECK(pe->opt_magic == 0x020BU);
        CHECK(pe->subsystem == 12U);
        CHECK_MSG(contains_ascii(*raw, "U7FB"), "UefiSevenNextDxe.efi missing ACPI U7FB emitter");
    }

    // 3. Validate u7gop.sys (NATIVE x64 driver, Subsystem == 1, clean ACPI U7FB query via ZwQuerySystemInformation)
    {
        auto raw = read_file_bytes(gop_sys_path);
        CHECK_MSG(raw.has_value(), "Failed to read u7gop.sys");
        REQUIRE(raw.has_value());
        auto pe = inspect_pe_efi(*raw);
        CHECK_MSG(pe.has_value(), "Invalid PE32+ header in u7gop.sys");
        REQUIRE(pe.has_value());
        CHECK(pe->machine == 0x8664U);
        CHECK(pe->opt_magic == 0x020BU);
        CHECK(pe->subsystem == 1U); // IMAGE_SUBSYSTEM_NATIVE
        CHECK_MSG(contains_ascii(*raw, "ZwQuerySystemInformation"),
                  "u7gop.sys missing ZwQuerySystemInformation import for ACPI U7FB");
        CHECK_MSG(contains_ascii(*raw, "KeRegisterBugCheckCallback"),
                  "u7gop.sys missing KeRegisterBugCheckCallback import for UEFI GOP BSOD renderer");
        CHECK_MSG(contains_ascii(*raw, "KiBugCheckData"),
                  "u7gop.sys missing KiBugCheckData import for UEFI GOP BSOD renderer");
        CHECK_MSG(contains_ascii(*raw, "ACPI_BIOS_ERROR"),
                  "u7gop.sys missing UEFI Class 3 BSOD stop-code diagnostics");
        CHECK_MSG(!contains_ascii(*raw, "U7GOPCFG"),
                  "u7gop.sys should no longer use legacy .data memory stamping (U7GOPCFG)");
    }

    // 4. Validate u7kbd.sys (NATIVE x64 WDM driver, Subsystem == 1, Hyper-V Gen 2 VMBus Synthetic Keyboard)
    {
        auto raw = read_file_bytes(kbd_sys_path);
        CHECK_MSG(raw.has_value(), "Failed to read u7kbd.sys");
        REQUIRE(raw.has_value());
        auto pe = inspect_pe_efi(*raw);
        CHECK_MSG(pe.has_value(), "Invalid PE32+ header in u7kbd.sys");
        REQUIRE(pe.has_value());
        CHECK(pe->machine == 0x8664U);
        CHECK(pe->opt_magic == 0x020BU);
        CHECK(pe->subsystem == 1U); // IMAGE_SUBSYSTEM_NATIVE
        CHECK_MSG(contains_ascii(*raw, "IoAttachDeviceToDeviceStack"),
                  "u7kbd.sys missing IoAttachDeviceToDeviceStack WDM PnP import");
        CHECK_MSG(contains_ascii(*raw, "IoBuildDeviceIoControlRequest"),
                  "u7kbd.sys missing IoBuildDeviceIoControlRequest VMBus IOCTL import");
        CHECK_MSG(!contains_ascii(*raw, "WDFLDR"),
                  "u7kbd.sys must remain zero-KMDF freestanding WDM");
    }
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc >= 5);
    if (argc >= 5) {
        verify_artifacts(argv[1], argv[2], argv[3], argv[4]);
    }
    return uefiseven_test::finish("test_uefiseven_next_artifacts");
}
