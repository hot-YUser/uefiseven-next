#include "uefiseven_iso/integrator.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/eltorito.hpp"
#include "uefiseven_iso/embedded_assets.hpp"
#include "uefiseven_iso/fat12.hpp"
#include "uefiseven_iso/pe_verify.hpp"
#include "uefiseven_iso/process.hpp"
#include "uefiseven_iso/sha256.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <format>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#endif

namespace uefiseven_iso {
namespace {

struct TempDirGuard {
    std::filesystem::path path;
    bool active{false};
    bool prune_parent_if_named{false};

    ~TempDirGuard() {
        if (!active || path.empty()) {
            return;
        }
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        if (prune_parent_if_named && path.parent_path().filename() == "WorkUefiIntegratorTmp") {
            std::filesystem::remove(path.parent_path(), ec);
        }
    }
};

std::expected<std::pair<std::vector<std::uint8_t>, std::optional<std::vector<std::uint8_t>>>, std::string>
load_uefiseven_payload(
    const std::optional<std::filesystem::path>& uefiseven_zip,
    const std::optional<std::filesystem::path>& uefiseven_efi,
    IniPreset ini_preset,
    const std::optional<std::filesystem::path>& ini_file,
    const std::filesystem::path& seven_zip,
    const std::filesystem::path& work_root) {
    std::vector<std::uint8_t> efi_bytes;
    std::optional<std::vector<std::uint8_t>> upstream_ini;

    if (uefiseven_efi.has_value()) {
        auto r = read_file_bytes(*uefiseven_efi);
        if (!r) {
            return std::unexpected(r.error());
        }
        efi_bytes = std::move(*r);
    } else if (uefiseven_zip.has_value()) {
        const auto zip_dir = work_root / "u7_zip_extract";
        std::error_code ec;
        std::filesystem::create_directories(zip_dir, ec);
        auto res = run_tool({
            seven_zip.string(),
            "x",
            "-y",
            format_path_for(seven_zip, *uefiseven_zip),
            "-o" + format_path_for(seven_zip, zip_dir),
        });
        if (!res) {
            return std::unexpected(res.error());
        }

        std::optional<std::filesystem::path> found_efi;
        std::optional<std::filesystem::path> found_ini;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(zip_dir, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            const std::string fname = entry.path().filename().string();
            if (!found_efi.has_value() && iequals_ascii(fname, "bootx64.efi")) {
                found_efi = entry.path();
            } else if (!found_ini.has_value() && iequals_ascii(fname, "uefiseven.ini")) {
                found_ini = entry.path();
            }
        }
        if (!found_efi.has_value()) {
            return std::unexpected("No bootx64.efi found inside " + uefiseven_zip->string());
        }
        auto r_efi = read_file_bytes(*found_efi);
        if (!r_efi) {
            return std::unexpected(r_efi.error());
        }
        efi_bytes = std::move(*r_efi);
        if (found_ini.has_value()) {
            auto r_ini = read_file_bytes(*found_ini);
            if (!r_ini) {
                return std::unexpected(r_ini.error());
            }
            upstream_ini = std::move(*r_ini);
        }
    } else {
        return std::unexpected("Provide either --uefiseven-zip or --uefiseven-efi");
    }

    auto efi_info = inspect_pe_efi(efi_bytes);
    if (!efi_info) {
        return std::unexpected("Invalid UefiSeven EFI binary: " + efi_info.error());
    }
    if (!efi_info->is_uefi_x64_app()) {
        return std::unexpected(std::format(
            "UefiSeven binary is not a valid PE32+ x64 EFI application "
            "(machine=0x{:x}, opt=0x{:x}, subsys={})",
            efi_info->machine, efi_info->opt_magic, efi_info->subsystem));
    }

    std::optional<std::vector<std::uint8_t>> ini_bytes;
    if (ini_file.has_value()) {
        auto r = read_file_bytes(*ini_file);
        if (!r) {
            return std::unexpected(r.error());
        }
        ini_bytes = std::move(*r);
    } else if (ini_preset == IniPreset::None) {
        ini_bytes = std::nullopt;
    } else if (ini_preset == IniPreset::Upstream) {
        if (upstream_ini.has_value()) {
            ini_bytes = std::move(upstream_ini);
        } else {
            auto norm = normalize_crlf_ascii(
                assets::kUefiSevenUnattendedIni, "UefiSeven.unattended.ini");
            if (!norm) {
                return std::unexpected(norm.error());
            }
            std::string s(norm->begin(), norm->end());
            if (const auto pos = s.find("skiperrors=1"); pos != std::string::npos) {
                s.replace(pos, 12, "skiperrors=0");
            }
            ini_bytes = std::vector<std::uint8_t>(s.begin(), s.end());
        }
    } else {
        auto norm = normalize_crlf_ascii(
            assets::kUefiSevenUnattendedIni, "UefiSeven.unattended.ini");
        if (!norm) {
            return std::unexpected(norm.error());
        }
        ini_bytes = std::move(*norm);
    }

    return std::pair{std::move(efi_bytes), std::move(ini_bytes)};
}

#ifdef _WIN32
bool is_process_elevated() noexcept {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elev{};
    DWORD ret_len = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elev, sizeof(elev), &ret_len);
    CloseHandle(token);
    return ok && elev.TokenIsElevated != 0;
}
#endif

struct RegHiveGuard {
    std::filesystem::path reg_exe;
    std::string mount_key;
    bool loaded{false};

    ~RegHiveGuard() {
        if (loaded && !reg_exe.empty() && !mount_key.empty()) {
            (void)run_tool({reg_exe.string(), "unload", mount_key});
        }
    }
};

std::expected<void, std::string> configure_winpe_system_hive_for_u7gop(
    const std::filesystem::path& system_hive_path,
    bool register_u7gop,
    bool register_u7kbd) {
    const std::array<std::string_view, 1> kRegCands{"reg.exe"};
    auto reg_exe = find_tool(std::nullopt, kRegCands);
    if (!reg_exe) {
        return std::unexpected(
            "reg.exe not found (registering u7gop.sys/u7kbd.sys into WinPE boot.wim requires Windows reg.exe)");
    }

    const std::string mount_key = "HKLM\\U7WIMPE_SYS";
    if (auto r = run_tool({reg_exe->string(), "load", mount_key, format_path_for(*reg_exe, system_hive_path)});
        !r) {
        return std::unexpected(
            "Failed to load offline WinPE SYSTEM hive via reg.exe (Administrator privileges required for --u7gop-sys/--u7kbd-sys in full mode): " +
            r.error());
    }

    RegHiveGuard guard{*reg_exe, mount_key, true};
    const std::string cs = mount_key + "\\ControlSet001";
    // Dedicated VideoID GUID for u7gop (NEVER hijack VgaSave's {23A77BF7-ED96-40EC-AF06-9B1F4867732A}!)
    const std::string vid_guid = "{7A5E1102-2026-4E58-9755-5537474F5034}";

    auto reg_add = [&](std::string key, std::string val, std::string type, std::string data)
        -> std::expected<void, std::string> {
        auto r = run_tool({reg_exe->string(), "add", std::move(key), "/v", std::move(val),
                           "/t", std::move(type), "/d", std::move(data), "/f"});
        if (!r) return std::unexpected(r.error());
        return {};
    };

    // Promote Hyper-V VMBus & StorVSC to boot-start (Start=0) if present in WinPE hive
    if (run_tool({reg_exe->string(), "query", cs + "\\Services\\vmbus"}).has_value()) {
        if (auto r = reg_add(cs + "\\Services\\vmbus", "Start", "REG_DWORD", "0"); !r) return r;
    }
    if (run_tool({reg_exe->string(), "query", cs + "\\Services\\storvsc"}).has_value()) {
        if (auto r = reg_add(cs + "\\Services\\storvsc", "Start", "REG_DWORD", "0"); !r) return r;
    }

    if (register_u7gop) {
        // Register u7gop.sys (reads ACPI "U7FB" cleanly; returns ERROR_DEV_NOT_EXIST when FakeVESA/BIOS is used!)
        if (auto r = reg_add(cs + "\\Services\\u7gop", "Type", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "Start", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "ErrorControl", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "Group", "REG_SZ", "Video Init"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "ImagePath", "REG_EXPAND_SZ",
                             "\\SystemRoot\\System32\\drivers\\u7gop.sys"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Device0", "InstalledDisplayDrivers", "REG_MULTI_SZ", "framebuf"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Device0", "VgaCompatible", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Video", "Service", "REG_SZ", "u7gop"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Video", "VideoID", "REG_SZ", vid_guid); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Video", "InstalledDisplayDrivers", "REG_MULTI_SZ", "framebuf"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\0000", "InstalledDisplayDrivers", "REG_MULTI_SZ", "framebuf"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\0000", "VgaCompatible", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\0000", "Attach.ToDesktop", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\Video", "Service", "REG_SZ", "u7gop"); !r) return r;
    }

    if (register_u7kbd) {
        // Register u7kbd.sys as Boot-Start (Start=0) so winload.efi loads it alongside u7gop.sys/vmbus.sys
        // under testsigning=on in WinPE without requiring the test cert in WinPE's SOFTWARE\ROOT store.
        // On non-Hyper-V machines, VMBUS\{f912ad6d-...} is absent so U7AddDevice is never invoked.
        if (auto r = reg_add(cs + "\\Services\\u7kbd", "Type", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7kbd", "Start", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7kbd", "ErrorControl", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7kbd", "Group", "REG_SZ", "Extended Base"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7kbd", "ImagePath", "REG_EXPAND_SZ",
                             "\\SystemRoot\\System32\\drivers\\u7kbd.sys"); !r) return r;
        const std::string cddb = cs + "\\Control\\CriticalDeviceDatabase\\vmbus#{f912ad6d-2b17-48ea-bd65-f927a61c7684}";
        if (auto r = reg_add(cddb, "Service", "REG_SZ", "u7kbd"); !r) return r;
        if (auto r = reg_add(cddb, "ClassGUID", "REG_SZ", "{4D36E96B-E325-11CE-BFC1-08002BE10318}"); !r) return r;
    }

    // Explicitly unload and verify rc == 0 so hive is 100% cleanly flushed
    if (auto r = run_tool({reg_exe->string(), "unload", mount_key}); !r) {
        return std::unexpected("Failed to cleanly unload offline WinPE SYSTEM hive: " + r.error());
    }
    guard.loaded = false;
    return {};
}

std::expected<void, std::string> enable_iso_bcd_testsigning(const std::filesystem::path& bcd_path) {
    const std::array<std::string_view, 1> kBcdCands{"bcdedit.exe"};
    auto bcd_exe = find_tool(std::nullopt, kBcdCands);
    if (!bcd_exe) {
        return std::unexpected("bcdedit.exe not found (required for --u7gop-sys WinPE UEFI BCD testsigning)");
    }
    if (auto r = run_tool({bcd_exe->string(), "/store", format_path_for(*bcd_exe, bcd_path),
                           "/set", "{default}", "testsigning", "on"}); !r) {
        return std::unexpected("Failed enabling testsigning on ISO UEFI BCD: " + r.error());
    }
    return {};
}

std::string mode_to_string(IntegrationMode m) noexcept {
    return (m == IntegrationMode::Full) ? "full" : "stage1-only";
}

std::string preset_to_string(IniPreset p) noexcept {
    switch (p) {
        case IniPreset::Unattended: return "unattended";
        case IniPreset::Upstream: return "upstream";
        case IniPreset::None: return "none";
    }
    return "unattended";
}

} // namespace

std::uint64_t UtcTimestamp::to_windows_filetime() const noexcept {
    const auto ymd = std::chrono::year{year} /
                     std::chrono::month{static_cast<unsigned>(month)} /
                     std::chrono::day{static_cast<unsigned>(day)};
    const auto tp = std::chrono::sys_days{ymd} +
                    std::chrono::hours{hour} +
                    std::chrono::minutes{minute} +
                    std::chrono::seconds{second};
    const auto unix_sec = std::chrono::duration_cast<std::chrono::seconds>(
                              tp.time_since_epoch())
                              .count();
    constexpr std::uint64_t kWindowsToUnixEpochSec = 11644473600ULL;
    return (static_cast<std::uint64_t>(unix_sec) + kWindowsToUnixEpochSec) * 10000000ULL;
}

std::string UtcTimestamp::to_iso8601_utc() const {
    return std::format(
        "{:04d}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}Z",
        year, month, day, hour, minute, second);
}

std::string UtcTimestamp::to_oscdimg_flag() const {
    return std::format(
        "-t{:02d}/{:02d}/{:04d},{:02d}:{:02d}:{:02d}",
        month, day, year, hour, minute, second);
}

std::expected<UtcTimestamp, std::string> parse_utc_timestamp(std::string_view text) {
    auto parse_int = [](std::string_view sv, int& out) -> bool {
        if (sv.empty()) {
            return false;
        }
        int val = 0;
        const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
        if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
            return false;
        }
        out = val;
        return true;
    };

    UtcTimestamp ts{};
    const bool date_only = (text.size() == 10);
    const bool date_time =
        (text.size() == 19) || (text.size() == 20 && (text[19] == 'Z' || text[19] == 'z'));
    if (!date_only && !date_time) {
        return std::unexpected(std::format(
            "Invalid --timestamp '{}' (expected YYYY-MM-DD or YYYY-MM-DDTHH:MM:SSZ)", text));
    }
    if (text[4] != '-' || text[7] != '-') {
        return std::unexpected(std::format("Invalid --timestamp date separators: '{}'", text));
    }
    if (!parse_int(text.substr(0, 4), ts.year) ||
        !parse_int(text.substr(5, 2), ts.month) ||
        !parse_int(text.substr(8, 2), ts.day)) {
        return std::unexpected(std::format("Invalid --timestamp date digits: '{}'", text));
    }
    if (date_time) {
        if ((text[10] != 'T' && text[10] != 't' && text[10] != ' ') ||
            text[13] != ':' || text[16] != ':') {
            return std::unexpected(std::format("Invalid --timestamp time separators: '{}'", text));
        }
        if (!parse_int(text.substr(11, 2), ts.hour) ||
            !parse_int(text.substr(14, 2), ts.minute) ||
            !parse_int(text.substr(17, 2), ts.second)) {
            return std::unexpected(std::format("Invalid --timestamp time digits: '{}'", text));
        }
    }

    if (ts.year < 1980 || ts.year > 2099 ||
        ts.month < 1 || ts.month > 12 ||
        ts.day < 1 || ts.day > 31 ||
        ts.hour < 0 || ts.hour > 23 ||
        ts.minute < 0 || ts.minute > 59 ||
        ts.second < 0 || ts.second > 59) {
        return std::unexpected(std::format("Out-of-range --timestamp: '{}'", text));
    }
    const auto ymd = std::chrono::year{ts.year} /
                     std::chrono::month{static_cast<unsigned>(ts.month)} /
                     std::chrono::day{static_cast<unsigned>(ts.day)};
    if (!ymd.ok()) {
        return std::unexpected(std::format("Invalid calendar date in --timestamp: '{}'", text));
    }
    return ts;
}

std::expected<std::vector<std::uint8_t>, std::string> normalize_crlf_ascii(
    std::span<const std::uint8_t> data, std::string_view name) {
    for (std::uint8_t b : data) {
        if (b >= 0x80U) {
            return std::unexpected(std::format(
                "{} contains non-ASCII byte: 0x{:02x}", name, static_cast<unsigned>(b)));
        }
    }
    std::vector<std::uint8_t> out;
    out.reserve(data.size() + data.size() / 16);
    for (std::size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '\r') {
            if (i + 1 < data.size() && data[i + 1] == '\n') {
                ++i;
            }
            out.push_back('\r');
            out.push_back('\n');
        } else if (data[i] == '\n') {
            out.push_back('\r');
            out.push_back('\n');
        } else {
            out.push_back(data[i]);
        }
    }
    return out;
}

std::optional<std::filesystem::path> find_case_insensitive(
    const std::filesystem::path& base, std::span<const std::string_view> rel_parts) {
    std::error_code ec;
    std::filesystem::path cur = base;
    for (std::string_view part : rel_parts) {
        if (!std::filesystem::is_directory(cur, ec)) {
            return std::nullopt;
        }
        std::optional<std::filesystem::path> matched;
        for (const auto& entry : std::filesystem::directory_iterator(cur, ec)) {
            if (iequals_ascii(entry.path().filename().string(), part)) {
                matched = entry.path();
                break;
            }
        }
        if (!matched.has_value()) {
            return std::nullopt;
        }
        cur = std::move(*matched);
    }
    return cur;
}

std::expected<JsonValue, std::string> patch_fat12_efisys(
    const std::filesystem::path& efisys_path,
    std::span<const std::uint8_t> u7_efi,
    std::optional<std::span<const std::uint8_t>> u7_ini,
    std::optional<DosDateTime> mtime) {
    auto raw = read_file_bytes(efisys_path);
    if (!raw) {
        return std::unexpected(raw.error());
    }
    const std::size_t original_size = raw->size();

    auto img = Fat12Image::from_bytes(std::move(*raw));
    if (!img) {
        return std::unexpected(img.error());
    }
    // Support both fresh Win7 ISOs and idempotent upgrades of previously integrated ISOs:
    // if BOOTX64.ORIGINAL.EFI already exists and is a valid Microsoft Win7 bootmgfw, preserve it!
    std::vector<std::uint8_t> orig_boot_bytes;
    PeEfiInfo orig_info{};
    if (auto existing_orig = img->read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI"); existing_orig.has_value()) {
        auto info = inspect_pe_efi(*existing_orig);
        if (!info || !info->is_uefiseven_chainload_compatible()) {
            return std::unexpected(std::format(
                "{} existing EFI/BOOT/BOOTX64.ORIGINAL.EFI failed CheckBootMgrGuid",
                efisys_path.filename().string()));
        }
        orig_boot_bytes = std::move(*existing_orig);
        orig_info = *info;
    } else {
        auto orig_boot = img->read_file("EFI/BOOT/BOOTX64.EFI");
        if (!orig_boot) {
            return std::unexpected(orig_boot.error());
        }
        auto info = inspect_pe_efi(*orig_boot);
        if (!info) {
            return std::unexpected(info.error());
        }
        if (!info->is_uefiseven_chainload_compatible()) {
            return std::unexpected(std::format(
                "{} EFI/BOOT/BOOTX64.EFI failed UefiSeven CheckBootMgrGuid (subsys={}, guid_aligned8={})",
                efisys_path.filename().string(), info->subsystem, info->bootmgr_guid_aligned8));
        }
        orig_boot_bytes = std::move(*orig_boot);
        orig_info = *info;
        if (auto r = img->rename_file("EFI/BOOT", "BOOTX64.EFI", "BOOTX64.ORIGINAL.EFI"); !r) {
            return std::unexpected(r.error());
        }
    }
    if (auto r = img->write_file("EFI/BOOT/BOOTX64.EFI", u7_efi, mtime); !r) {
        return std::unexpected(r.error());
    }
    if (u7_ini.has_value()) {
        if (auto r = img->write_file("EFI/BOOT/UefiSeven.ini", *u7_ini, mtime); !r) {
            return std::unexpected(r.error());
        }
    }

    auto patched_bytes = img->to_bytes();
    if (!patched_bytes) {
        return std::unexpected(patched_bytes.error());
    }
    if (patched_bytes->size() != original_size) {
        return std::unexpected("FAT12 size unexpectedly changed for " + efisys_path.filename().string());
    }

    // Round-trip verification through fresh parser
    auto verify_img = Fat12Image::from_bytes(*patched_bytes);
    if (!verify_img) {
        return std::unexpected("Round-trip FAT12 parse failed: " + verify_img.error());
    }
    if (auto v = verify_img->validate(); !v) {
        return std::unexpected("Round-trip FAT12 validate failed: " + v.error());
    }
    auto chk_u7 = verify_img->read_file("EFI/BOOT/BOOTX64.EFI");
    auto chk_orig = verify_img->read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI");
    if (!chk_u7 || !std::ranges::equal(*chk_u7, u7_efi)) {
        return std::unexpected("Round-trip verification mismatch on EFI/BOOT/BOOTX64.EFI");
    }
    if (!chk_orig || !std::ranges::equal(*chk_orig, orig_boot_bytes)) {
        return std::unexpected("Round-trip verification mismatch on EFI/BOOT/BOOTX64.ORIGINAL.EFI");
    }
    if (u7_ini.has_value()) {
        auto chk_ini = verify_img->read_file("EFI/BOOT/UefiSeven.ini");
        if (!chk_ini || !std::ranges::equal(*chk_ini, *u7_ini)) {
            return std::unexpected("Round-trip verification mismatch on EFI/BOOT/UefiSeven.ini");
        }
    }

    if (auto w = write_file_bytes(efisys_path, *patched_bytes); !w) {
        return std::unexpected(w.error());
    }

    JsonValue rep = JsonValue::object();
    rep.set("file", efisys_path.filename().string());
    rep.set("size", static_cast<std::uint64_t>(patched_bytes->size()));
    rep.set("sha256", sha256_hex(*patched_bytes));
    rep.set("label", verify_img->label());
    rep.set("free_bytes", static_cast<std::uint64_t>(verify_img->free_bytes()));
    rep.set("original_bootx64_sha256", orig_info.sha256);
    rep.set("original_bootx64_size", static_cast<std::uint64_t>(orig_info.size));
    if (orig_info.bootmgr_guid_offset.has_value()) {
        rep.set("original_guid_offset", static_cast<std::uint64_t>(*orig_info.bootmgr_guid_offset));
    } else {
        rep.set("original_guid_offset", nullptr);
    }
    return rep;
}

std::expected<JsonValue, std::string> verify_iso(const VerifyOptions& opts) {
    std::error_code ec;
    const auto iso_size = std::filesystem::file_size(opts.iso_path, ec);
    if (ec) {
        return std::unexpected("ISO not found: " + opts.iso_path.string());
    }
    auto iso_hash = sha256_file(opts.iso_path);
    if (!iso_hash) {
        return std::unexpected(iso_hash.error());
    }

    JsonValue report = JsonValue::object();
    report.set("iso_path", opts.iso_path.string());
    report.set("iso_size", static_cast<std::uint64_t>(iso_size));
    report.set("iso_sha256", *iso_hash);

    // 1. El Torito boot catalog & embedded FAT12 UEFI image
    auto et = inspect_iso_eltorito(opts.iso_path);
    if (!et) {
        return std::unexpected(et.error());
    }
    if (!et->bios_lba.has_value() || et->bios_sectors_512 != 8) {
        return std::unexpected("Missing or invalid El Torito BIOS (0x00) entry in " + opts.iso_path.string());
    }
    if (!et->uefi_lba.has_value() || !et->uefi_image.has_value()) {
        return std::unexpected("Missing El Torito UEFI (0xEF) entry in " + opts.iso_path.string());
    }

    auto fat = Fat12Image::from_bytes(*et->uefi_image);
    if (!fat) {
        return std::unexpected(fat.error());
    }
    if (auto v = fat->validate(); !v) {
        return std::unexpected(v.error());
    }
    auto fat_u7_raw = fat->read_file("EFI/BOOT/BOOTX64.EFI");
    if (!fat_u7_raw) {
        return std::unexpected(fat_u7_raw.error());
    }
    auto fat_orig_raw = fat->read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI");
    if (!fat_orig_raw) {
        return std::unexpected(fat_orig_raw.error());
    }
    auto fat_u7 = inspect_pe_efi(*fat_u7_raw);
    auto fat_orig = inspect_pe_efi(*fat_orig_raw);
    if (!fat_u7 || !fat_u7->is_uefi_x64_app()) {
        return std::unexpected("Embedded efisys.bin BOOTX64.EFI is not a valid PE32+ x64 EFI app");
    }
    if (!fat_orig || !fat_orig->is_uefiseven_chainload_compatible()) {
        return std::unexpected("Embedded efisys.bin BOOTX64.ORIGINAL.EFI failed CheckBootMgrGuid");
    }

    auto entries = fat->list_dir("EFI/BOOT");
    if (!entries) {
        return std::unexpected(entries.error());
    }
    std::vector<std::string> fat_files;
    fat_files.reserve(entries->size());
    for (const auto& e : *entries) {
        fat_files.push_back(e.name);
    }
    std::ranges::sort(fat_files);
    JsonValue::Array fat_files_json;
    for (const auto& name : fat_files) {
        fat_files_json.emplace_back(name);
    }

    JsonValue et_json = JsonValue::object();
    et_json.set("catalog_lba", et->catalog_lba);
    et_json.set("bios_lba", *et->bios_lba);
    et_json.set("bios_sha256", et->bios_sha256.value_or(""));
    et_json.set("uefi_lba", *et->uefi_lba);
    et_json.set("uefi_efisys_sha256", et->uefi_sha256().value_or(""));
    et_json.set("fat12_label", fat->label());
    et_json.set("fat12_entries", JsonValue::array(std::move(fat_files_json)));
    et_json.set("bootx64_efi_sha256", fat_u7->sha256);
    et_json.set("bootx64_original_efi_sha256", fat_orig->sha256);
    report.set("eltorito", std::move(et_json));

    // 2. Optional extraction checks via 7z + wimlib
    if (opts.expected_install_wim_sha256.has_value() && !opts.seven_zip.has_value()) {
        return std::unexpected("--expect-install-wim-sha256 requires 7z / 7z.exe to extract sources/install.wim");
    }
    if (opts.seven_zip.has_value()) {
        const auto& seven_zip = *opts.seven_zip;
        TempDirGuard guard;
        std::filesystem::path tmp_parent;
        if (opts.work_dir.has_value()) {
            tmp_parent = *opts.work_dir;
        } else {
            std::optional<std::filesystem::path> base_dir;
            if (is_wsl() && tool_is_windows_exe(seven_zip)) {
                base_dir = std::filesystem::path("/mnt/c/WorkUefiIntegratorTmp");
                guard.prune_parent_if_named = true;
            }
            auto td = create_temp_dir("u7_verify_", base_dir);
            if (!td) {
                return std::unexpected(td.error());
            }
            tmp_parent = *td;
            guard.path = tmp_parent;
            guard.active = true;
        }

        const auto vdir = tmp_parent / "v_extract";
        std::filesystem::create_directories(vdir, ec);

        std::vector<std::string> cmd = {
            seven_zip.string(),
            "x",
            "-y",
            format_path_for(seven_zip, opts.iso_path),
            "-o" + format_path_for(seven_zip, vdir),
            "bootmgr.efi",
            "efi/Boot/*",
            "efi/microsoft/boot/efisys.bin",
            "efi/microsoft/boot/efisys_noprompt.bin",
            "sources/boot.wim",
        };
        if (opts.expected_install_wim_sha256.has_value()) {
            cmd.emplace_back("sources/install.wim");
        }
        if (auto r = run_tool(cmd); !r) {
            return std::unexpected(r.error());
        }

        {
            const std::array<std::string_view, 1> p{"bootmgr.efi"};
            if (auto bootmgr = find_case_insensitive(vdir, p); bootmgr.has_value()) {
                auto bm_raw = read_file_bytes(*bootmgr);
                if (!bm_raw) {
                    return std::unexpected(bm_raw.error());
                }
                auto bm_info = inspect_pe_efi(*bm_raw);
                if (!bm_info) {
                    return std::unexpected(bm_info.error());
                }
                if (bm_info->subsystem != kImageSubsystemWindowsBootApplication) {
                    return std::unexpected(std::format(
                        "bootmgr.efi subsystem is {}, expected untouched {}",
                        bm_info->subsystem, kImageSubsystemWindowsBootApplication));
                }
                report.set("bootmgr_efi_untouched_sha256", bm_info->sha256);
            }
        }

        {
            const std::array<std::string_view, 3> p_u7{"efi", "boot", "bootx64.efi"};
            const std::array<std::string_view, 3> p_orig{"efi", "boot", "bootx64.original.efi"};
            auto usb_u7 = find_case_insensitive(vdir, p_u7);
            auto usb_orig = find_case_insensitive(vdir, p_orig);
            if (!usb_u7.has_value() || !usb_orig.has_value()) {
                return std::unexpected("Missing efi/Boot/bootx64.efi or bootx64.original.efi in ISO");
            }
            auto r_u7 = read_file_bytes(*usb_u7);
            auto r_orig = read_file_bytes(*usb_orig);
            if (!r_u7 || !r_orig) {
                return std::unexpected(!r_u7 ? r_u7.error() : r_orig.error());
            }
            auto i_u7 = inspect_pe_efi(*r_u7);
            auto i_orig = inspect_pe_efi(*r_orig);
            if (!i_u7 || !i_orig || !i_u7->is_uefi_x64_app() || !i_orig->is_uefiseven_chainload_compatible()) {
                return std::unexpected("ISO efi/Boot/* binaries failed PE/GUID validation");
            }
            JsonValue usb_json = JsonValue::object();
            usb_json.set("bootx64_efi_sha256", i_u7->sha256);
            usb_json.set("bootx64_original_efi_sha256", i_orig->sha256);
            report.set("usb_efi_boot", std::move(usb_json));
        }

        if (opts.expected_install_wim_sha256.has_value()) {
            const std::array<std::string_view, 2> p_inst{"sources", "install.wim"};
            auto inst = find_case_insensitive(vdir, p_inst);
            if (!inst.has_value()) {
                return std::unexpected("sources/install.wim missing from output ISO");
            }
            auto actual_inst = sha256_file(*inst);
            if (!actual_inst) {
                return std::unexpected(actual_inst.error());
            }
            if (!iequals_ascii(*actual_inst, *opts.expected_install_wim_sha256)) {
                return std::unexpected(std::format(
                    "install.wim SHA-256 MISMATCH! expected={} actual={}",
                    *opts.expected_install_wim_sha256, *actual_inst));
            }
            report.set("install_wim_verified_sha256", *actual_inst);
        }

        if (opts.wimlib.has_value()) {
            const auto& wimlib = *opts.wimlib;
            const std::array<std::string_view, 2> p_bw{"sources", "boot.wim"};
            auto bw = find_case_insensitive(vdir, p_bw);
            if (!bw.has_value()) {
                return std::unexpected("sources/boot.wim missing from output ISO");
            }
            if (auto r = run_tool({wimlib.string(), "verify", format_path_for(wimlib, *bw)},
                                  wimlib.parent_path());
                !r) {
                return std::unexpected(r.error());
            }
            auto d2 = run_tool(
                {wimlib.string(), "dir", format_path_for(wimlib, *bw), "2", "--path=\\Windows\\System32"},
                wimlib.parent_path());
            if (!d2) {
                return std::unexpected(d2.error());
            }
            const std::string lower_out = ascii_lower(d2->output);
            const bool stage2_present =
                lower_out.contains("winpeshl.ini") && lower_out.contains("uefisevensetup.vbs");
            auto bw_hash = sha256_file(*bw);
            if (!bw_hash) {
                return std::unexpected(bw_hash.error());
            }
            JsonValue bw_json = JsonValue::object();
            bw_json.set("verified", true);
            bw_json.set("size", static_cast<std::uint64_t>(std::filesystem::file_size(*bw, ec)));
            bw_json.set("sha256", *bw_hash);
            bw_json.set("stage2_auto_esp_present", stage2_present);
            report.set("boot_wim", std::move(bw_json));
        }
    }

    return report;
}

std::expected<JsonValue, std::string> integrate_iso(const IntegrateOptions& opts) {
    std::error_code ec;
    const auto input_iso = std::filesystem::weakly_canonical(opts.input_iso, ec);
    if (!std::filesystem::is_regular_file(input_iso, ec)) {
        return std::unexpected("Input ISO not found: " + opts.input_iso.string());
    }
    const auto output_iso = std::filesystem::weakly_canonical(opts.output_iso, ec);
    if (input_iso == output_iso) {
        return std::unexpected("--output must not overwrite --input ISO");
    }
    if (std::filesystem::exists(output_iso, ec) && !opts.overwrite) {
        return std::unexpected("Output ISO already exists (use --overwrite): " + output_iso.string());
    }

    const std::array<std::string_view, 2> kSevenZipCands{"7z", "7z.exe"};
    const std::array<std::string_view, 2> kOscdimgCands{"oscdimg.exe", "oscdimg"};
    const std::array<std::string_view, 2> kWimlibCands{"wimlib-imagex.exe", "wimlib-imagex"};

    auto seven_zip = find_tool(opts.seven_zip, kSevenZipCands);
    if (!seven_zip) {
        return std::unexpected(seven_zip.error());
    }
    const auto extra_oscdimg = default_adk_oscdimg_paths();
    auto oscdimg = find_tool(opts.oscdimg, kOscdimgCands, extra_oscdimg);
    if (!oscdimg) {
        return std::unexpected(oscdimg.error());
    }

    std::optional<std::filesystem::path> wimlib;
    if (opts.mode == IntegrationMode::Full || opts.wimlib.has_value()) {
        auto wl = find_tool(opts.wimlib, kWimlibCands);
        if (!wl) {
            return std::unexpected(wl.error());
        }
        wimlib = std::move(*wl);
    }

    TempDirGuard work_guard;
    std::filesystem::path work_root;
    if (opts.work_dir.has_value()) {
        work_root = std::filesystem::weakly_canonical(*opts.work_dir, ec);
        std::filesystem::create_directories(work_root, ec);
    } else {
        std::optional<std::filesystem::path> base_dir;
        if (is_wsl() && tool_is_windows_exe(*seven_zip)) {
            base_dir = std::filesystem::path("/mnt/c/WorkUefiIntegratorTmp");
            work_guard.prune_parent_if_named = true;
        }
        auto td = create_temp_dir("run_", base_dir);
        if (!td) {
            return std::unexpected(td.error());
        }
        work_root = *td;
        work_guard.path = work_root;
        work_guard.active = !opts.keep_work_dir;
    }

    auto payload = load_uefiseven_payload(
        opts.uefiseven_zip, opts.uefiseven_efi, opts.ini_preset, opts.ini_file, *seven_zip, work_root);
    if (!payload) {
        return std::unexpected(payload.error());
    }
    const auto& [u7_efi, u7_ini] = *payload;
    const std::optional<std::span<const std::uint8_t>> u7_ini_span =
        u7_ini.has_value() ? std::optional<std::span<const std::uint8_t>>(*u7_ini) : std::nullopt;

    std::optional<std::vector<std::uint8_t>> u7gop_sys_bytes;
    if (opts.u7gop_sys.has_value()) {
        auto r = read_file_bytes(*opts.u7gop_sys);
        if (!r) {
            return std::unexpected("Failed reading --u7gop-sys: " + r.error());
        }
        auto pe = inspect_pe_efi(*r);
        if (!pe || pe->machine != 0x8664U || pe->opt_magic != 0x020BU || pe->subsystem != 1U) {
            return std::unexpected("Invalid --u7gop-sys: expected PE32+ x64 NATIVE driver (subsystem=1)");
        }
        u7gop_sys_bytes = std::move(*r);
    }
    std::optional<std::vector<std::uint8_t>> u7gop_cer_bytes;
    if (opts.u7gop_cer.has_value()) {
        auto r = read_file_bytes(*opts.u7gop_cer);
        if (!r) {
            return std::unexpected("Failed reading --u7gop-cer: " + r.error());
        }
        u7gop_cer_bytes = std::move(*r);
    }
    std::optional<std::vector<std::uint8_t>> u7kbd_sys_bytes;
    if (opts.u7kbd_sys.has_value()) {
        auto r = read_file_bytes(*opts.u7kbd_sys);
        if (!r) {
            return std::unexpected("Failed reading --u7kbd-sys: " + r.error());
        }
        auto pe = inspect_pe_efi(*r);
        if (!pe || pe->machine != 0x8664U || pe->opt_magic != 0x020BU || pe->subsystem != 1U) {
            return std::unexpected("Invalid --u7kbd-sys: expected PE32+ x64 NATIVE driver (subsystem=1)");
        }
        u7kbd_sys_bytes = std::move(*r);
    }

    if ((u7gop_sys_bytes.has_value() || u7kbd_sys_bytes.has_value()) && opts.mode == IntegrationMode::Full) {
#ifdef _WIN32
        if (!is_process_elevated()) {
            return std::unexpected(
                "Administrator privileges are required to register --u7gop-sys/--u7kbd-sys into WinPE boot.wim "
                "(run from an elevated prompt, use Drag_ISO_Here.cmd which auto-elevates via UAC, "
                "or omit driver flags / use --mode stage1-only).");
        }
#endif
    }

    const auto iso_dir = work_root / "iso";
    std::filesystem::create_directories(iso_dir, ec);

    std::cout << std::format("[1/5] Extracting ISO -> {}\n", iso_dir.string());
    if (auto r = run_tool({
            seven_zip->string(),
            "x",
            "-y",
            format_path_for(*seven_zip, input_iso),
            "-o" + format_path_for(*seven_zip, iso_dir),
        });
        !r) {
        return std::unexpected(r.error());
    }

    // Record install.wim SHA-256 baseline to prove zero modification
    const std::array<std::string_view, 2> p_inst{"sources", "install.wim"};
    auto install_wim = find_case_insensitive(iso_dir, p_inst);
    if (!install_wim.has_value()) {
        return std::unexpected("sources/install.wim not found in extracted ISO");
    }
    auto install_wim_sha256 = sha256_file(*install_wim);
    if (!install_wim_sha256) {
        return std::unexpected(install_wim_sha256.error());
    }
    std::cout << std::format("      install.wim SHA-256 (untouched baseline): {}\n", *install_wim_sha256);

    // Check bootmgr.efi is NOT touched and verify expected subsystem=16
    const std::array<std::string_view, 1> p_bm{"bootmgr.efi"};
    if (auto bootmgr = find_case_insensitive(iso_dir, p_bm); bootmgr.has_value()) {
        if (auto bm_raw = read_file_bytes(*bootmgr); bm_raw) {
            if (auto bm_info = inspect_pe_efi(*bm_raw); bm_info) {
                if (bm_info->subsystem != kImageSubsystemWindowsBootApplication) {
                    std::cout << std::format(
                        "      WARNING: bootmgr.efi subsystem={} (left untouched)\n",
                        bm_info->subsystem);
                }
            }
        }
    }

    // Stage 1: Patch efisys.bin, efisys_noprompt.bin, and efi/Boot/bootx64.efi
    const DosDateTime fixed_dos_dt = opts.timestamp_utc.to_dos_datetime();
    const std::uint64_t fixed_ft = opts.timestamp_utc.to_windows_filetime();
    std::cout << std::format(
        "[2/5] Patching Stage 1 UEFI bootloaders (pure-C++23 FAT12+LFN & efi/Boot, ts={})\n",
        opts.timestamp_utc.to_iso8601_utc());
    JsonValue::Array efisys_reports;
    bool patched_efisys_bin = false;
    for (std::string_view fn : {std::string_view("efisys.bin"), std::string_view("efisys_noprompt.bin")}) {
        const std::array<std::string_view, 4> p_efisys{"efi", "microsoft", "boot", fn};
        if (auto efisys = find_case_insensitive(iso_dir, p_efisys); efisys.has_value()) {
            auto rep = patch_fat12_efisys(*efisys, u7_efi, u7_ini_span, fixed_dos_dt);
            if (!rep) {
                return std::unexpected(rep.error());
            }
            const std::string h = rep->find("sha256") ? rep->find("sha256")->as_string_or() : "";
            const std::uint64_t fb = rep->find("free_bytes") ? rep->find("free_bytes")->as_u64_or() : 0;
            std::cout << std::format("      Patched {}: sha256={}... free={}B\n", fn, h.substr(0, 16), fb);
            if (iequals_ascii(fn, "efisys.bin")) {
                patched_efisys_bin = true;
            }
            efisys_reports.push_back(std::move(*rep));
        }
    }
    if (!patched_efisys_bin) {
        return std::unexpected("efi/microsoft/boot/efisys.bin not found in ISO");
    }

    const std::array<std::string_view, 3> p_usb_boot{"efi", "boot", "bootx64.efi"};
    const std::array<std::string_view, 3> p_usb_orig{"efi", "boot", "bootx64.original.efi"};
    auto usb_boot = find_case_insensitive(iso_dir, p_usb_boot);
    if (!usb_boot.has_value()) {
        return std::unexpected("efi/Boot/bootx64.efi not found in ISO");
    }
    if (auto usb_existing_orig = find_case_insensitive(iso_dir, p_usb_orig); usb_existing_orig.has_value()) {
        auto orig_bytes = read_file_bytes(*usb_existing_orig);
        if (!orig_bytes) {
            return std::unexpected(orig_bytes.error());
        }
        auto orig_info = inspect_pe_efi(*orig_bytes);
        if (!orig_info || !orig_info->is_uefiseven_chainload_compatible()) {
            return std::unexpected("Existing efi/Boot/bootx64.original.efi failed CheckBootMgrGuid");
        }
        std::cout << "      Existing bootx64.original.efi detected; upgrading loader in place\n";
    } else {
        auto usb_orig_bytes = read_file_bytes(*usb_boot);
        if (!usb_orig_bytes) {
            return std::unexpected(usb_orig_bytes.error());
        }
        auto usb_orig_info = inspect_pe_efi(*usb_orig_bytes);
        if (!usb_orig_info || !usb_orig_info->is_uefiseven_chainload_compatible()) {
            return std::unexpected("efi/Boot/bootx64.efi failed UefiSeven CheckBootMgrGuid");
        }
        const auto usb_orig_dst = usb_boot->parent_path() / "bootx64.original.efi";
        std::filesystem::rename(*usb_boot, usb_orig_dst, ec);
        if (ec) {
            return std::unexpected("Failed renaming efi/Boot/bootx64.efi: " + ec.message());
        }
    }
    if (auto w = write_file_bytes(*usb_boot, u7_efi); !w) {
        return std::unexpected(w.error());
    }
    if (u7_ini.has_value()) {
        if (auto w = write_file_bytes(usb_boot->parent_path() / "UefiSeven.ini", *u7_ini); !w) {
            return std::unexpected(w.error());
        }
    }

    if (!opts.no_recovery_folder) {
        const auto rec_dir = iso_dir / "UefiSeven";
        std::filesystem::create_directories(rec_dir, ec);
        if (auto w = write_file_bytes(rec_dir / "bootx64.efi", u7_efi); !w) {
            return std::unexpected(w.error());
        }
        if (u7_ini.has_value()) {
            if (auto w = write_file_bytes(rec_dir / "UefiSeven.ini", *u7_ini); !w) {
                return std::unexpected(w.error());
            }
        }
        if (u7gop_sys_bytes.has_value()) {
            if (auto w = write_file_bytes(rec_dir / "u7gop.sys", *u7gop_sys_bytes); !w) {
                return std::unexpected(w.error());
            }
        }
        if (u7gop_cer_bytes.has_value()) {
            if (auto w = write_file_bytes(rec_dir / "u7gop.cer", *u7gop_cer_bytes); !w) {
                return std::unexpected(w.error());
            }
        }
        if (u7kbd_sys_bytes.has_value()) {
            if (auto w = write_file_bytes(rec_dir / "u7kbd.sys", *u7kbd_sys_bytes); !w) {
                return std::unexpected(w.error());
            }
        }
        auto readme_norm = normalize_crlf_ascii(
            assets::kReadmeUefiSevenTxt, "README_UefiSeven.txt");
        if (!readme_norm) {
            return std::unexpected(readme_norm.error());
        }
        if (auto w = write_file_bytes(rec_dir / "README_UefiSeven.txt", *readme_norm); !w) {
            return std::unexpected(w.error());
        }
    }

    // Stage 2: Optional automatic ESP patcher inside boot.wim Index 2
    if (opts.mode == IntegrationMode::Full) {
        std::cout << "[3/5] Injecting Stage 2 pre-reboot ESP auto-patcher into boot.wim Index 2\n";
        const std::array<std::string_view, 2> p_bw{"sources", "boot.wim"};
        auto boot_wim = find_case_insensitive(iso_dir, p_bw);
        if (!boot_wim.has_value()) {
            return std::unexpected("sources/boot.wim not found in ISO");
        }

        const auto s2_dir = work_root / "stage2";
        const auto s2_u7 = s2_dir / "UefiSeven";
        const auto s2_u7_empty = s2_dir / "UefiSeven_dir";
        std::filesystem::create_directories(s2_u7, ec);
        std::filesystem::create_directories(s2_u7_empty, ec);

        auto winpeshl_norm = normalize_crlf_ascii(assets::kWinpeshlIni, "winpeshl.ini");
        if (!winpeshl_norm) {
            return std::unexpected(winpeshl_norm.error());
        }
        auto vbs_norm = normalize_crlf_ascii(assets::kUefiSevenSetupVbs, "UefiSevenSetup.vbs");
        if (!vbs_norm) {
            return std::unexpected(vbs_norm.error());
        }

        if (auto w = write_file_bytes(s2_dir / "winpeshl.ini", *winpeshl_norm); !w) {
            return std::unexpected(w.error());
        }
        if (auto w = write_file_bytes(s2_dir / "UefiSevenSetup.vbs", *vbs_norm); !w) {
            return std::unexpected(w.error());
        }
        if (auto w = write_file_bytes(s2_u7 / "bootx64.efi", u7_efi); !w) {
            return std::unexpected(w.error());
        }
        if (u7_ini.has_value()) {
            if (auto w = write_file_bytes(s2_u7 / "UefiSeven.ini", *u7_ini); !w) {
                return std::unexpected(w.error());
            }
        }
        if (u7gop_sys_bytes.has_value()) {
            if (auto w = write_file_bytes(s2_u7 / "u7gop.sys", *u7gop_sys_bytes); !w) {
                return std::unexpected(w.error());
            }
        }
        if (u7gop_cer_bytes.has_value()) {
            if (auto w = write_file_bytes(s2_u7 / "u7gop.cer", *u7gop_cer_bytes); !w) {
                return std::unexpected(w.error());
            }
        }
        if (u7kbd_sys_bytes.has_value()) {
            if (auto w = write_file_bytes(s2_u7 / "u7kbd.sys", *u7kbd_sys_bytes); !w) {
                return std::unexpected(w.error());
            }
        }

        // Freeze timestamps on all staged files & empty target directory before WIM injection.
        // Inject one item per `wimlib-imagex update` call in canonical order so
        // wimlib's sequential-read disk-offset sorter cannot reorder blobs across NTFS runs.
        std::vector<std::pair<std::filesystem::path, std::string>> wim_items = {
            {s2_dir / "winpeshl.ini", "\\Windows\\System32\\winpeshl.ini"},
            {s2_dir / "UefiSevenSetup.vbs", "\\Windows\\System32\\UefiSevenSetup.vbs"},
            {s2_u7_empty, "\\Windows\\System32\\UefiSeven"},
            {s2_u7 / "bootx64.efi", "\\Windows\\System32\\UefiSeven\\bootx64.efi"},
        };
        if (u7_ini.has_value()) {
            wim_items.emplace_back(s2_u7 / "UefiSeven.ini", "\\Windows\\System32\\UefiSeven\\UefiSeven.ini");
        }
        if (u7gop_sys_bytes.has_value()) {
            wim_items.emplace_back(s2_u7 / "u7gop.sys", "\\Windows\\System32\\UefiSeven\\u7gop.sys");
            wim_items.emplace_back(s2_u7 / "u7gop.sys", "\\Windows\\System32\\drivers\\u7gop.sys");
        }
        if (u7kbd_sys_bytes.has_value()) {
            wim_items.emplace_back(s2_u7 / "u7kbd.sys", "\\Windows\\System32\\UefiSeven\\u7kbd.sys");
            wim_items.emplace_back(s2_u7 / "u7kbd.sys", "\\Windows\\System32\\drivers\\u7kbd.sys");
        }
        if (u7gop_sys_bytes.has_value() || u7kbd_sys_bytes.has_value()) {
            // Extract WinPE Index 2 SYSTEM hive, register u7gop.sys / u7kbd.sys + boot-start VMBus/StorVSC, and re-inject
            const auto hive_dir = work_root / "winpe_hive";
            std::filesystem::create_directories(hive_dir, ec);
            if (auto r = run_tool({
                    wimlib->string(),
                    "extract",
                    format_path_for(*wimlib, *boot_wim),
                    "2",
                    "\\Windows\\System32\\config\\SYSTEM",
                    "--dest-dir=" + format_path_for(*wimlib, hive_dir),
                    "--no-acls",
                }, wimlib->parent_path()); !r) {
                return std::unexpected("Failed extracting WinPE SYSTEM hive from boot.wim: " + r.error());
            }
            const auto hive_file = hive_dir / "SYSTEM";
            if (!std::filesystem::is_regular_file(hive_file, ec)) {
                return std::unexpected("Extracted WinPE SYSTEM hive not found at " + hive_file.string());
            }
            std::cout << "      Registering UefiSeven-Next drivers (u7gop/u7kbd) + Hyper-V Gen 2 boot-start in WinPE SYSTEM hive\n";
            if (auto r = configure_winpe_system_hive_for_u7gop(
                    hive_file, u7gop_sys_bytes.has_value(), u7kbd_sys_bytes.has_value()); !r) {
                return std::unexpected(r.error());
            }
            wim_items.emplace_back(hive_file, "\\Windows\\System32\\config\\SYSTEM");

            // Enable testsigning on ISO's UEFI BCD so WinPE winload.efi loads test-signed drivers on Gen 2
            const std::array<std::string_view, 4> p_bcd{"efi", "microsoft", "boot", "bcd"};
            if (auto iso_bcd = find_case_insensitive(iso_dir, p_bcd); iso_bcd.has_value()) {
                std::cout << "      Enabling testsigning on ISO efi/microsoft/boot/bcd for WinPE drivers\n";
                if (auto r = enable_iso_bcd_testsigning(*iso_bcd); !r) {
                    return std::unexpected(r.error());
                }
            }
        }
        if (u7gop_cer_bytes.has_value()) {
            wim_items.emplace_back(s2_u7 / "u7gop.cer", "\\Windows\\System32\\UefiSeven\\u7gop.cer");
        }
        for (const auto& [src_path, dst_wim_path] : wim_items) {
            if (auto t = set_path_timestamps_utc(src_path, fixed_ft); !t) {
                return std::unexpected(t.error());
            }
            const std::string cmd_line = std::format(
                "add --no-acls '{}' '{}'\n",
                format_path_for(*wimlib, src_path),
                dst_wim_path);
            if (auto r = run_tool(
                    {wimlib->string(), "update", format_path_for(*wimlib, *boot_wim), "2"},
                    wimlib->parent_path(), cmd_line);
                !r) {
                return std::unexpected(r.error());
            }
        }
        if (auto r = run_tool(
                {
                    wimlib->string(),
                    "info",
                    format_path_for(*wimlib, *boot_wim),
                    "2",
                    "--image-property",
                    std::format("LASTMODIFICATIONTIME/HIGHPART=0x{:08X}", opts.timestamp_utc.filetime_high()),
                    "--image-property",
                    std::format("LASTMODIFICATIONTIME/LOWPART=0x{:08X}", opts.timestamp_utc.filetime_low()),
                },
                wimlib->parent_path());
            !r) {
            return std::unexpected(r.error());
        }
        if (auto r = run_tool(
                {wimlib->string(), "optimize", format_path_for(*wimlib, *boot_wim), "--check"},
                wimlib->parent_path());
            !r) {
            return std::unexpected(r.error());
        }
        if (auto r = run_tool(
                {wimlib->string(), "verify", format_path_for(*wimlib, *boot_wim)},
                wimlib->parent_path());
            !r) {
            return std::unexpected(r.error());
        }
    } else {
        std::cout << "[3/5] Stage 1 only mode: leaving sources/boot.wim 100% untouched\n";
    }

    // Step 4: Rebuild dual-boot UDF 1.02 ISO with oscdimg
    std::cout << std::format("[4/5] Rebuilding dual-boot UDF 1.02 ISO -> {}\n", output_iso.string());
    const std::array<std::string_view, 2> p_etfs{"boot", "etfsboot.com"};
    const std::array<std::string_view, 4> p_efi_final{"efi", "microsoft", "boot", "efisys.bin"};
    auto etfsboot = find_case_insensitive(iso_dir, p_etfs);
    auto efisys_final = find_case_insensitive(iso_dir, p_efi_final);
    if (!etfsboot.has_value() || !efisys_final.has_value()) {
        return std::unexpected("Missing boot/etfsboot.com or efi/microsoft/boot/efisys.bin");
    }
    if (output_iso.has_parent_path()) {
        std::filesystem::create_directories(output_iso.parent_path(), ec);
    }

    const std::string bootdata = std::format(
        "-bootdata:2#p0,e,b{}#pEF,e,b{}",
        format_path_for(*oscdimg, *etfsboot),
        format_path_for(*oscdimg, *efisys_final));

    if (auto r = run_tool({
            oscdimg->string(),
            "-m",
            "-o",
            "-h",
            "-u2",
            "-udfver102",
            "-g",
            opts.timestamp_utc.to_oscdimg_flag(),
            "-l" + opts.volume_label,
            bootdata,
            format_path_for(*oscdimg, iso_dir),
            format_path_for(*oscdimg, output_iso),
        });
        !r) {
        return std::unexpected(r.error());
    }

    // Step 5: Independent verification on the final ISO
    std::cout << "[5/5] Running independent post-build verification on final ISO\n";
    auto vrep = verify_iso(VerifyOptions{
        .iso_path = output_iso,
        .expected_install_wim_sha256 = *install_wim_sha256,
        .seven_zip = *seven_zip,
        .wimlib = wimlib,
        .work_dir = work_root / "verify",
    });
    if (!vrep) {
        return std::unexpected(vrep.error());
    }

    JsonValue manifest = JsonValue::object();
    manifest.set("tool", "uefiseven-next");
    manifest.set("version", kVersion);
    manifest.set("mode", mode_to_string(opts.mode));
    manifest.set("ini_preset", opts.ini_file.has_value() ? "custom" : preset_to_string(opts.ini_preset));
    manifest.set("volume_label", opts.volume_label);
    manifest.set("timestamp_utc", opts.timestamp_utc.to_iso8601_utc());
    manifest.set("input_iso", input_iso.string());
    manifest.set("uefiseven_efi_sha256", sha256_hex(u7_efi));
    if (u7gop_sys_bytes.has_value()) {
        manifest.set("u7gop_sys_sha256", sha256_hex(*u7gop_sys_bytes));
    } else {
        manifest.set("u7gop_sys_sha256", nullptr);
    }
    if (u7_ini.has_value()) {
        manifest.set("uefiseven_ini_sha256", sha256_hex(*u7_ini));
    } else {
        manifest.set("uefiseven_ini_sha256", nullptr);
    }
    manifest.set("stage1_efisys", JsonValue::array(std::move(efisys_reports)));
    const std::uint64_t final_size = vrep->find("iso_size") ? vrep->find("iso_size")->as_u64_or() : 0;
    const std::string final_hash = vrep->find("iso_sha256") ? vrep->find("iso_sha256")->as_string_or() : "";
    manifest.set("verification", std::move(*vrep));

    if (opts.manifest_path.has_value()) {
        const auto mpath = std::filesystem::weakly_canonical(*opts.manifest_path, ec);
        if (mpath.has_parent_path()) {
            std::filesystem::create_directories(mpath.parent_path(), ec);
        }
        const std::string txt = manifest.dump(2) + "\n";
        const std::span<const std::uint8_t> sp(
            reinterpret_cast<const std::uint8_t*>(txt.data()), txt.size());
        if (auto w = write_file_bytes(mpath, sp); !w) {
            return std::unexpected(w.error());
        }
        std::cout << std::format("      Manifest written -> {}\n", mpath.string());
    }

    std::cout << std::format(
        "DONE: {} ({} bytes, SHA-256: {})\n", output_iso.string(), final_size, final_hash);
    return manifest;
}

} // namespace uefiseven_iso
