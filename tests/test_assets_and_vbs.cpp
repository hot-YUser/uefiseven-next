#include "test_framework.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/embedded_assets.hpp"
#include "uefiseven_iso/integrator.hpp"
#include "uefiseven_iso/process.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace {

using namespace uefiseven_iso;

void test_embedded_assets_pure_7bit_ascii() {
    auto chk_asset = [](std::span<const std::uint8_t> raw, std::string_view name) {
        auto norm = normalize_crlf_ascii(raw, name);
        REQUIRE(norm.has_value());
        CHECK(norm->size() > 20);
        const std::string s(norm->begin(), norm->end());
        CHECK(!s.contains("\n\n\r"));
    };

    chk_asset(assets::kWinpeshlIni, "winpeshl.ini");
    chk_asset(assets::kUefiSevenSetupVbs, "UefiSevenSetup.vbs");
    chk_asset(assets::kUefiSevenUnattendedIni, "UefiSeven.unattended.ini");
    chk_asset(assets::kReadmeUefiSevenTxt, "README_UefiSeven.txt");
}

void test_winpeshl_ini_comma_syntax() {
    const std::string txt(
        reinterpret_cast<const char*>(assets::kWinpeshlIni.data()),
        assets::kWinpeshlIni.size());
    CHECK(txt.contains("[LaunchApps]"));
    CHECK(txt.contains("wscript.exe,"));
    CHECK(txt.contains("UefiSevenSetup.vbs"));
}

void test_vbs_selftest_via_cscript() {
    auto cscript = find_executable("cscript.exe");
    if (!cscript.has_value()) {
        cscript = find_executable("cscript");
    }
    if (!cscript.has_value()) {
        std::cout << "[SKIP] cscript.exe not available on this platform\n";
        return;
    }

    auto vbs_norm = normalize_crlf_ascii(assets::kUefiSevenSetupVbs, "UefiSevenSetup.vbs");
    REQUIRE(vbs_norm.has_value());

    std::optional<std::filesystem::path> base_dir;
    if (is_wsl()) {
        std::error_code ec;
        if (std::filesystem::is_directory("/mnt/c/Windows/Temp", ec)) {
            base_dir = std::filesystem::path("/mnt/c/Windows/Temp");
        } else {
            std::cout << "[SKIP] Windows temp dir not accessible under WSL\n";
            return;
        }
    }

    auto td = create_temp_dir("u7_ut_", base_dir);
    REQUIRE(td.has_value());
    const auto script = *td / "UefiSevenSetup.vbs";
    CHECK(write_file_bytes(script, *vbs_norm).has_value());

    auto res = run_tool(
        {cscript->string(), "//NoLogo", to_win_path(script), "--selftest"},
        std::nullopt, std::nullopt, false);

    std::error_code ec;
    std::filesystem::remove_all(*td, ec);

    REQUIRE(res.has_value());
    CHECK_MSG(res->exit_code == 0, "cscript selftest failed: " + res->output);
    CHECK_MSG(res->output.contains("SELFTEST_PASS"), "Missing SELFTEST_PASS in: " + res->output);
}

} // namespace

int main() {
    test_embedded_assets_pure_7bit_ascii();
    test_winpeshl_ini_comma_syntax();
    test_vbs_selftest_via_cscript();
    return uefiseven_test::finish("test_assets_and_vbs");
}
