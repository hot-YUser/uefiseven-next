#include "test_framework.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/deploy.hpp"
#include "uefiseven_iso/pe_verify.hpp"
#include "uefiseven_iso/sha256.hpp"

#include <cstring>
#include <filesystem>
#include <vector>

namespace {

using namespace uefiseven_iso;

std::vector<std::uint8_t> make_synthetic_pe(std::uint16_t subsystem, bool embed_bootmgr_guid) {
    std::vector<std::uint8_t> buf(4096, 0x00U);
    buf[0] = 'M';
    buf[1] = 'Z';
    const std::uint32_t lfanew = 0x80U;
    std::memcpy(buf.data() + 0x3C, &lfanew, 4);
    buf[lfanew + 0] = 'P';
    buf[lfanew + 1] = 'E';
    buf[lfanew + 2] = 0;
    buf[lfanew + 3] = 0;
    const std::uint16_t machine = 0x8664U;
    std::memcpy(buf.data() + lfanew + 4, &machine, 2);
    const std::uint16_t opt_sz = 0xF0U;
    std::memcpy(buf.data() + lfanew + 20, &opt_sz, 2);
    const std::uint16_t opt_magic = 0x020BU;
    std::memcpy(buf.data() + lfanew + 24, &opt_magic, 2);
    std::memcpy(buf.data() + lfanew + 24 + 68, &subsystem, 2);

    if (embed_bootmgr_guid) {
        std::memcpy(buf.data() + 0x400, kWindowsBootMgrGuid.data(), kWindowsBootMgrGuid.size());
    } else if (subsystem == 10U) {
        // Mark as UefiSeven-Next EFI payload for status detection
        const char tag[] = "U7FB";
        std::memcpy(buf.data() + 0x400, tag, 4);
    }
    return buf;
}

void run_deploy_tests() {
    std::error_code ec;
    const auto base = std::filesystem::temp_directory_path(ec) / "u7_test_deploy_esp";
    std::filesystem::remove_all(base, ec);
    const auto ms_dir = base / "EFI" / "Microsoft" / "Boot";
    std::filesystem::create_directories(ms_dir, ec);

    const auto stock_win7 = make_synthetic_pe(10U, true);
    const auto u7next_efi = make_synthetic_pe(10U, false);
    const auto non_win7   = make_synthetic_pe(16U, false);

    const auto stock_sha = sha256_hex(stock_win7);
    const auto u7_sha    = sha256_hex(u7next_efi);

    const auto efi_src_file = base / "UefiSevenNext.efi";
    REQUIRE(write_file_bytes(efi_src_file, u7next_efi).has_value());

    // 1. Safety guard: refuse to patch a non-Win7 bootmgfw.efi (no BootMgr GUID)
    REQUIRE(write_file_bytes(ms_dir / "bootmgfw.efi", non_win7).has_value());
    {
        auto st = deploy_status(base);
        REQUIRE(st.has_value());
        CHECK(st->find("state")->as_string_or() == "non-win7");

        auto ins = deploy_install(DeployInstallOptions{
            .esp_root = base,
            .efi_path = efi_src_file,
        });
        CHECK_MSG(!ins.has_value(), "deploy_install must refuse non-Win7 bootmgfw.efi");
    }

    // 2. Fresh stock Win7 ESP -> status -> install -> status -> idempotent upgrade -> uninstall
    REQUIRE(write_file_bytes(ms_dir / "bootmgfw.efi", stock_win7).has_value());
    {
        auto st = deploy_status(base);
        REQUIRE(st.has_value());
        CHECK(st->find("state")->as_string_or() == "stock-win7");
    }
    {
        auto ins = deploy_install(DeployInstallOptions{
            .esp_root = base,
            .efi_path = efi_src_file,
        });
        CHECK_MSG(ins.has_value(), ins ? "ok" : ins.error());
        REQUIRE(ins.has_value());
        CHECK(ins->find("original_bootmgfw_sha256")->as_string_or() == stock_sha);
        CHECK(ins->find("efi_sha256")->as_string_or() == u7_sha);
        CHECK(std::filesystem::is_regular_file(ms_dir / "bootmgfw.original.efi", ec));
        CHECK(std::filesystem::is_regular_file(ms_dir / "UefiSeven.ini", ec));
        CHECK(std::filesystem::is_regular_file(base / "EFI" / "Boot" / "bootx64.efi", ec));
        CHECK(std::filesystem::is_regular_file(base / "EFI" / "Boot" / "bootx64.original.efi", ec));
    }
    {
        auto st = deploy_status(base);
        REQUIRE(st.has_value());
        CHECK(st->find("state")->as_string_or() == "uefiseven-next");
        CHECK(st->find("original_sha256")->as_string_or() == stock_sha);
    }
    // Idempotent second install preserves original backup bit-for-bit
    {
        auto ins2 = deploy_install(DeployInstallOptions{
            .esp_root = base,
            .efi_path = efi_src_file,
        });
        REQUIRE(ins2.has_value());
        CHECK(ins2->find("original_bootmgfw_sha256")->as_string_or() == stock_sha);
    }
    // Uninstall restores stock Win7 bootmgfw.efi bit-for-bit
    {
        auto un = deploy_uninstall(DeployUninstallOptions{.esp_root = base});
        CHECK_MSG(un.has_value(), un ? "ok" : un.error());
        REQUIRE(un.has_value());
        CHECK(un->find("restored_bootmgfw_sha256")->as_string_or() == stock_sha);
        auto restored = sha256_file(ms_dir / "bootmgfw.efi");
        REQUIRE(restored.has_value());
        CHECK(*restored == stock_sha);
        CHECK(!std::filesystem::exists(ms_dir / "bootmgfw.original.efi", ec));
        CHECK(!std::filesystem::exists(ms_dir / "UefiSeven.ini", ec));
    }

    // 3. Live diag succeeds cleanly without elevation
    {
        auto dg = deploy_diagnose();
        CHECK(dg.has_value());
    }

    std::filesystem::remove_all(base, ec);
}

} // namespace

int main() {
    run_deploy_tests();
    return uefiseven_test::finish("test_deploy");
}
