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

    // Cross-OS determinism: LF, CRLF, and mixed inputs must normalize to identical CRLF bytes
    const std::string lf_sample = "[config]\nskiperrors=1\nverbose=0\n";
    const std::string crlf_sample = "[config]\r\nskiperrors=1\r\nverbose=0\r\n";
    const std::string mixed_sample = "[config]\r\nskiperrors=1\nverbose=0\r";
    auto n_lf = normalize_crlf_ascii(
        {reinterpret_cast<const std::uint8_t*>(lf_sample.data()), lf_sample.size()}, "lf");
    auto n_crlf = normalize_crlf_ascii(
        {reinterpret_cast<const std::uint8_t*>(crlf_sample.data()), crlf_sample.size()}, "crlf");
    auto n_mixed = normalize_crlf_ascii(
        {reinterpret_cast<const std::uint8_t*>(mixed_sample.data()), mixed_sample.size()}, "mixed");
    REQUIRE(n_lf.has_value() && n_crlf.has_value() && n_mixed.has_value());
    CHECK(*n_lf == *n_crlf);
    CHECK(*n_lf == *n_mixed);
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

void test_utc_timestamp_and_filetime() {
    auto ts = parse_utc_timestamp("2021-10-04T00:00:00Z");
    REQUIRE(ts.has_value());
    CHECK(ts->to_windows_filetime() == 0x01D7B8B2C6388000ULL);
    CHECK(ts->filetime_high() == 0x01D7B8B2U);
    CHECK(ts->filetime_low() == 0xC6388000U);
    CHECK(ts->to_iso8601_utc() == "2021-10-04T00:00:00Z");
    CHECK(ts->to_oscdimg_flag() == "-t10/04/2021,00:00:00");
    const auto dos = ts->to_dos_datetime();
    CHECK(dos.date == kDefaultDosDate);
    CHECK(dos.time == kDefaultDosTime);

    auto short_ts = parse_utc_timestamp("2026-11-27");
    REQUIRE(short_ts.has_value());
    CHECK(short_ts->to_iso8601_utc() == "2026-11-27T00:00:00Z");
    CHECK(short_ts->to_oscdimg_flag() == "-t11/27/2026,00:00:00");

    CHECK(!parse_utc_timestamp("2021-02-29").has_value());
    CHECK(!parse_utc_timestamp("1979-12-31").has_value());
    CHECK(!parse_utc_timestamp("not-a-date").has_value());

    auto td = create_temp_dir("u7_ts_test_");
    REQUIRE(td.has_value());
    const auto f = *td / "probe.txt";
    const std::string body = "test";
    CHECK(write_file_bytes(f, {reinterpret_cast<const std::uint8_t*>(body.data()), body.size()}).has_value());
    CHECK(set_path_timestamps_utc(f, ts->to_windows_filetime()).has_value());
    CHECK(set_path_timestamps_utc(*td, ts->to_windows_filetime()).has_value());
    std::error_code ec;
    std::filesystem::remove_all(*td, ec);
}

int main() {
    test_embedded_assets_pure_7bit_ascii();
    test_winpeshl_ini_comma_syntax();
    test_utc_timestamp_and_filetime();
    test_vbs_selftest_via_cscript();
    return uefiseven_test::finish("test_assets_and_vbs");
}
