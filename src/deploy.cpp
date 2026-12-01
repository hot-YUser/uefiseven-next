#include "uefiseven_iso/deploy.hpp"
#include "uefiseven_iso/bytes.hpp"
#include "uefiseven_iso/embedded_assets.hpp"
#include "uefiseven_iso/integrator.hpp"
#include "uefiseven_iso/pe_verify.hpp"
#include "uefiseven_iso/process.hpp"
#include "uefiseven_iso/sha256.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#endif

namespace uefiseven_iso {
namespace {

bool contains_ascii_bytes(const std::vector<std::uint8_t>& buf, std::string_view needle) {
    const auto it = std::search(
        buf.begin(), buf.end(),
        reinterpret_cast<const std::uint8_t*>(needle.data()),
        reinterpret_cast<const std::uint8_t*>(needle.data() + needle.size()));
    return it != buf.end();
}

bool is_uefiseven_next_binary(const std::vector<std::uint8_t>& buf) {
    constexpr std::array<std::uint8_t, 26> kIniUtf16{
        'U',0,'e',0,'f',0,'i',0,'S',0,'e',0,'v',0,'e',0,'n',0,'.',0,'i',0,'n',0,'i',0};
    return contains_ascii_bytes(buf, "U7FB") ||
           std::search(buf.begin(), buf.end(), kIniUtf16.begin(), kIniUtf16.end()) != buf.end();
}

struct DeployRegGuard {
    std::filesystem::path reg_exe;
    std::string key;
    bool active{false};

    ~DeployRegGuard() {
        if (active && !reg_exe.empty() && !key.empty()) {
            (void)run_tool({reg_exe.string(), "unload", key});
        }
    }
};

std::expected<void, std::string> configure_target_os_u7gop(
    const std::filesystem::path& windows_dir,
    const std::optional<std::filesystem::path>& u7gop_sys,
    const std::optional<std::filesystem::path>& u7kbd_sys,
    const std::filesystem::path& bcd_path,
    bool disable_synthvid) {
    std::error_code ec;
    const auto sys_hive = windows_dir / "System32" / "config" / "SYSTEM";
    if (!std::filesystem::is_regular_file(sys_hive, ec)) {
        return std::unexpected("Target Windows SYSTEM hive not found: " + sys_hive.string());
    }
    if (!std::filesystem::is_regular_file(windows_dir / "System32" / "winload.efi", ec)) {
        return std::unexpected("Target Windows directory lacks System32/winload.efi: " + windows_dir.string());
    }

    if (u7gop_sys.has_value()) {
        auto drv_bytes = read_file_bytes(*u7gop_sys);
        if (!drv_bytes) {
            return std::unexpected("Failed reading u7gop.sys: " + drv_bytes.error());
        }
        auto pe = inspect_pe_efi(*drv_bytes);
        if (!pe || pe->machine != 0x8664U || pe->opt_magic != 0x020BU || pe->subsystem != 1U) {
            return std::unexpected("Invalid u7gop.sys: expected PE32+ x64 NATIVE driver (subsystem=1)");
        }
        const auto dst_drv = windows_dir / "System32" / "drivers" / "u7gop.sys";
        if (auto w = write_file_bytes(dst_drv, *drv_bytes); !w) {
            return std::unexpected("Failed writing u7gop.sys to target OS: " + w.error());
        }
    }

    if (u7kbd_sys.has_value()) {
        auto kbd_bytes = read_file_bytes(*u7kbd_sys);
        if (!kbd_bytes) {
            return std::unexpected("Failed reading u7kbd.sys: " + kbd_bytes.error());
        }
        auto pe = inspect_pe_efi(*kbd_bytes);
        if (!pe || pe->machine != 0x8664U || pe->opt_magic != 0x020BU || pe->subsystem != 1U) {
            return std::unexpected("Invalid u7kbd.sys: expected PE32+ x64 NATIVE driver (subsystem=1)");
        }
        const auto dst_kbd = windows_dir / "System32" / "drivers" / "u7kbd.sys";
        if (auto w = write_file_bytes(dst_kbd, *kbd_bytes); !w) {
            return std::unexpected("Failed writing u7kbd.sys to target OS: " + w.error());
        }
    }

    const std::array<std::string_view, 1> kRegCands{"reg.exe"};
    auto reg_exe = find_tool(std::nullopt, kRegCands);
    if (!reg_exe) {
        return std::unexpected("reg.exe not found (required to register u7gop.sys on target OS)");
    }

    const std::string mount_key = "HKLM\\U7DEPLOY_SYS";
    if (auto r = run_tool({reg_exe->string(), "load", mount_key, format_path_for(*reg_exe, sys_hive)}); !r) {
        return std::unexpected("Failed loading target SYSTEM hive (run as Administrator): " + r.error());
    }

    DeployRegGuard guard{*reg_exe, mount_key, true};
    const std::string cs = mount_key + "\\ControlSet001";
    // Dedicated VideoID GUID for u7gop (never collides with VgaSave's {23A77BF7-ED96-40EC-AF06-9B1F4867732A})
    const std::string vid_guid = "{7A5E1102-2026-4E58-9755-5537474F5034}";

    auto reg_add = [&](std::string k, std::string v, std::string t, std::string d)
        -> std::expected<void, std::string> {
        auto r = run_tool({reg_exe->string(), "add", std::move(k), "/v", std::move(v),
                           "/t", std::move(t), "/d", std::move(d), "/f"});
        if (!r) return std::unexpected(r.error());
        return {};
    };

    if (run_tool({reg_exe->string(), "query", cs + "\\Services\\vmbus"}).has_value()) {
        if (auto r = reg_add(cs + "\\Services\\vmbus", "Start", "REG_DWORD", "0"); !r) return r;
        if (disable_synthvid &&
            run_tool({reg_exe->string(), "query", cs + "\\Services\\SynthVid"}).has_value()) {
            if (auto r = reg_add(cs + "\\Services\\SynthVid", "Start", "REG_DWORD", "4"); !r) return r;
        }
    }
    if (run_tool({reg_exe->string(), "query", cs + "\\Services\\storvsc"}).has_value()) {
        if (auto r = reg_add(cs + "\\Services\\storvsc", "Start", "REG_DWORD", "0"); !r) return r;
    }

    if (u7gop_sys.has_value()) {
        if (auto r = reg_add(cs + "\\Services\\u7gop", "Type", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "Start", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "ErrorControl", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "Group", "REG_SZ", "Video Init"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop", "ImagePath", "REG_EXPAND_SZ",
                             "\\SystemRoot\\System32\\drivers\\u7gop.sys"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Device0", "InstalledDisplayDrivers", "REG_MULTI_SZ", "framebuf"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Device0", "VgaCompatible", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Device0", "Attach.ToDesktop", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Video", "Service", "REG_SZ", "u7gop"); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Video", "VideoID", "REG_SZ", vid_guid); !r) return r;
        if (auto r = reg_add(cs + "\\Services\\u7gop\\Video", "InstalledDisplayDrivers", "REG_MULTI_SZ", "framebuf"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\0000", "InstalledDisplayDrivers", "REG_MULTI_SZ", "framebuf"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\0000", "VgaCompatible", "REG_DWORD", "0"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\0000", "Attach.ToDesktop", "REG_DWORD", "1"); !r) return r;
        if (auto r = reg_add(cs + "\\Control\\Video\\" + vid_guid + "\\Video", "Service", "REG_SZ", "u7gop"); !r) return r;
    }

    if (u7kbd_sys.has_value()) {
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

    if (auto r = run_tool({reg_exe->string(), "unload", mount_key}); !r) {
        return std::unexpected("Failed cleanly unloading target SYSTEM hive: " + r.error());
    }
    guard.active = false;

    if (std::filesystem::is_regular_file(bcd_path, ec)) {
        const std::array<std::string_view, 1> kBcdCands{"bcdedit.exe"};
        if (auto bcd_exe = find_tool(std::nullopt, kBcdCands); bcd_exe.has_value()) {
            if (auto r = run_tool({bcd_exe->string(), "/store", format_path_for(*bcd_exe, bcd_path),
                                   "/set", "{default}", "testsigning", "on"}); !r) {
                return std::unexpected("Failed enabling testsigning in ESP BCD: " + r.error());
            }
        }
    }
    return {};
}

} // namespace

std::expected<JsonValue, std::string> deploy_status(const std::filesystem::path& esp_root) {
    std::error_code ec;
    if (!std::filesystem::is_directory(esp_root, ec)) {
        return std::unexpected("ESP directory does not exist: " + esp_root.string());
    }

    const auto ms_dir = esp_root / "EFI" / "Microsoft" / "Boot";
    const auto bootmgfw = ms_dir / "bootmgfw.efi";
    const auto bootmgfw_orig = ms_dir / "bootmgfw.original.efi";
    const auto ini = ms_dir / "UefiSeven.ini";
    const auto fb_efi = esp_root / "EFI" / "Boot" / "bootx64.efi";

    JsonValue rep = JsonValue::object();
    rep.set("esp_root", esp_root.string());
    rep.set("has_bootmgfw", std::filesystem::is_regular_file(bootmgfw, ec));
    rep.set("has_bootmgfw_original", std::filesystem::is_regular_file(bootmgfw_orig, ec));
    rep.set("has_ini", std::filesystem::is_regular_file(ini, ec));
    rep.set("has_fallback_bootx64", std::filesystem::is_regular_file(fb_efi, ec));

    std::string state = "missing";
    if (std::filesystem::is_regular_file(bootmgfw, ec)) {
        auto raw = read_file_bytes(bootmgfw);
        if (!raw) {
            return std::unexpected("Failed reading bootmgfw.efi: " + raw.error());
        }
        auto info = inspect_pe_efi(*raw);
        rep.set("bootmgfw_size", static_cast<std::uint64_t>(raw->size()));
        rep.set("bootmgfw_sha256", sha256_hex(*raw));
        if (info && info->is_uefiseven_chainload_compatible()) {
            state = "stock-win7";
        } else if (info && info->is_uefi_x64_app()) {
            state = is_uefiseven_next_binary(*raw) ? "uefiseven-next" : "classic-uefiseven";
        } else {
            state = "non-win7";
        }
    }

    if (std::filesystem::is_regular_file(bootmgfw_orig, ec)) {
        auto raw_orig = read_file_bytes(bootmgfw_orig);
        if (raw_orig) {
            auto info_orig = inspect_pe_efi(*raw_orig);
            rep.set("original_size", static_cast<std::uint64_t>(raw_orig->size()));
            rep.set("original_sha256", sha256_hex(*raw_orig));
            rep.set("original_valid_win7", info_orig && info_orig->is_uefiseven_chainload_compatible());
        }
    }

    rep.set("state", state);
    return rep;
}

std::expected<JsonValue, std::string> deploy_install(const DeployInstallOptions& opts) {
    std::error_code ec;
    if (!std::filesystem::is_directory(opts.esp_root, ec)) {
        return std::unexpected("ESP directory does not exist: " + opts.esp_root.string());
    }

    auto efi_bytes = read_file_bytes(opts.efi_path);
    if (!efi_bytes) {
        return std::unexpected("Failed reading --efi: " + efi_bytes.error());
    }
    auto efi_info = inspect_pe_efi(*efi_bytes);
    if (!efi_info || !efi_info->is_uefi_x64_app()) {
        return std::unexpected("Invalid --efi payload: expected PE32+ x64 EFI_APPLICATION (subsystem=10)");
    }

    std::vector<std::uint8_t> ini_bytes;
    if (opts.ini_path.has_value()) {
        auto r = read_file_bytes(*opts.ini_path);
        if (!r) return std::unexpected("Failed reading --ini: " + r.error());
        ini_bytes = std::move(*r);
    } else {
        auto norm = normalize_crlf_ascii(assets::kUefiSevenUnattendedIni, "UefiSeven.unattended.ini");
        if (!norm) return std::unexpected(norm.error());
        ini_bytes = std::move(*norm);
    }

    const auto ms_dir = opts.esp_root / "EFI" / "Microsoft" / "Boot";
    const auto bootmgfw = ms_dir / "bootmgfw.efi";
    const auto bootmgfw_orig = ms_dir / "bootmgfw.original.efi";
    if (!std::filesystem::is_regular_file(bootmgfw, ec)) {
        return std::unexpected("Missing ESP bootloader: " + bootmgfw.string());
    }

    // Safety guard & idempotent backup
    std::string orig_sha;
    bool upgraded_in_place = false;
    if (std::filesystem::is_regular_file(bootmgfw_orig, ec)) {
        auto existing_orig = read_file_bytes(bootmgfw_orig);
        if (!existing_orig) return std::unexpected(existing_orig.error());
        auto orig_info = inspect_pe_efi(*existing_orig);
        if (!orig_info || !orig_info->is_uefiseven_chainload_compatible()) {
            return std::unexpected("Existing bootmgfw.original.efi failed Win7 CheckBootMgrGuid validation");
        }
        orig_sha = orig_info->sha256;
        upgraded_in_place = true;
    } else {
        auto stock = read_file_bytes(bootmgfw);
        if (!stock) return std::unexpected(stock.error());
        auto stock_info = inspect_pe_efi(*stock);
        if (!stock_info || !stock_info->is_uefiseven_chainload_compatible()) {
            return std::unexpected(
                "Refusing to patch: ESP bootmgfw.efi is not an unpatched Windows 7 boot manager");
        }
        if (auto w = write_file_bytes(bootmgfw_orig, *stock); !w) {
            return std::unexpected("Failed backing up bootmgfw.original.efi: " + w.error());
        }
        auto verify_bak = sha256_file(bootmgfw_orig);
        if (!verify_bak || *verify_bak != stock_info->sha256) {
            return std::unexpected("Backup verification mismatch on bootmgfw.original.efi; aborting");
        }
        orig_sha = stock_info->sha256;
    }

    // Install UefiSevenNext.efi + UefiSeven.ini to \EFI\Microsoft\Boot
    if (auto w = write_file_bytes(bootmgfw, *efi_bytes); !w) {
        return std::unexpected("Failed writing bootmgfw.efi: " + w.error());
    }
    if (auto w = write_file_bytes(ms_dir / "UefiSeven.ini", ini_bytes); !w) {
        return std::unexpected("Failed writing UefiSeven.ini: " + w.error());
    }

    // Populate / upgrade UEFI fallback \EFI\Boot\bootx64.efi
    const auto fb_dir = opts.esp_root / "EFI" / "Boot";
    std::filesystem::create_directories(fb_dir, ec);
    const auto fb_efi = fb_dir / "bootx64.efi";
    const auto fb_orig = fb_dir / "bootx64.original.efi";
    if (!std::filesystem::is_regular_file(fb_orig, ec)) {
        auto orig_bytes = read_file_bytes(bootmgfw_orig);
        if (orig_bytes) {
            (void)write_file_bytes(fb_orig, *orig_bytes);
        }
    }
    if (auto w = write_file_bytes(fb_efi, *efi_bytes); !w) {
        return std::unexpected("Failed writing fallback bootx64.efi: " + w.error());
    }
    (void)write_file_bytes(fb_dir / "UefiSeven.ini", ini_bytes);

    bool configured_os = false;
    if (opts.windows_dir.has_value() && (opts.u7gop_sys.has_value() || opts.u7kbd_sys.has_value())) {
        if (auto r = configure_target_os_u7gop(
                *opts.windows_dir, opts.u7gop_sys, opts.u7kbd_sys, ms_dir / "BCD", opts.hyperv_gen2); !r) {
            return std::unexpected(r.error());
        }
        configured_os = true;
    }

    JsonValue rep = JsonValue::object();
    rep.set("action", "install");
    rep.set("esp_root", opts.esp_root.string());
    rep.set("upgraded_in_place", upgraded_in_place);
    rep.set("efi_sha256", efi_info->sha256);
    rep.set("original_bootmgfw_sha256", orig_sha);
    rep.set("configured_target_os", configured_os);
    return rep;
}

std::expected<JsonValue, std::string> deploy_uninstall(const DeployUninstallOptions& opts) {
    std::error_code ec;
    const auto ms_dir = opts.esp_root / "EFI" / "Microsoft" / "Boot";
    const auto bootmgfw = ms_dir / "bootmgfw.efi";
    const auto bootmgfw_orig = ms_dir / "bootmgfw.original.efi";

    if (!std::filesystem::is_regular_file(bootmgfw_orig, ec)) {
        return std::unexpected("Cannot rollback: bootmgfw.original.efi not found in " + ms_dir.string());
    }
    auto orig_bytes = read_file_bytes(bootmgfw_orig);
    if (!orig_bytes) return std::unexpected(orig_bytes.error());
    auto orig_info = inspect_pe_efi(*orig_bytes);
    if (!orig_info || !orig_info->is_uefiseven_chainload_compatible()) {
        return std::unexpected("Refusing rollback: bootmgfw.original.efi failed Win7 CheckBootMgrGuid");
    }

    if (auto w = write_file_bytes(bootmgfw, *orig_bytes); !w) {
        return std::unexpected("Failed restoring bootmgfw.efi: " + w.error());
    }
    auto chk = sha256_file(bootmgfw);
    if (!chk || *chk != orig_info->sha256) {
        return std::unexpected("Restored bootmgfw.efi SHA-256 verification failed");
    }
    std::filesystem::remove(bootmgfw_orig, ec);
    std::filesystem::remove(ms_dir / "UefiSeven.ini", ec);

    // Restore fallback \EFI\Boot\bootx64.efi if backup exists
    const auto fb_dir = opts.esp_root / "EFI" / "Boot";
    const auto fb_orig = fb_dir / "bootx64.original.efi";
    if (std::filesystem::is_regular_file(fb_orig, ec)) {
        if (auto fb_bytes = read_file_bytes(fb_orig); fb_bytes) {
            (void)write_file_bytes(fb_dir / "bootx64.efi", *fb_bytes);
            std::filesystem::remove(fb_orig, ec);
            std::filesystem::remove(fb_dir / "UefiSeven.ini", ec);
        }
    }

    JsonValue rep = JsonValue::object();
    rep.set("action", "uninstall");
    rep.set("esp_root", opts.esp_root.string());
    rep.set("restored_bootmgfw_sha256", orig_info->sha256);
    return rep;
}

std::expected<JsonValue, std::string> deploy_diagnose() {
    JsonValue rep = JsonValue::object();

#ifdef _WIN32
    bool in_hyperv = false;
    std::string hv_sig;
#ifdef _MSC_VER
    int regs[4] = {0, 0, 0, 0};
    __cpuid(regs, 1);
    if ((regs[2] & (1 << 31)) != 0) {
        __cpuid(regs, 0x40000000);
        char sig[13]{};
        std::memcpy(sig + 0, &regs[1], 4);
        std::memcpy(sig + 4, &regs[2], 4);
        std::memcpy(sig + 8, &regs[3], 4);
        hv_sig = sig;
        in_hyperv = (hv_sig == "Microsoft Hv");
    }
#endif
    rep.set("in_hyperv", in_hyperv);
    rep.set("hypervisor_signature", hv_sig);

    auto read_acpi = [](DWORD table_id) -> std::vector<std::uint8_t> {
        const DWORD need = GetSystemFirmwareTable('ACPI', table_id, nullptr, 0);
        if (need == 0) return {};
        std::vector<std::uint8_t> buf(need);
        if (GetSystemFirmwareTable('ACPI', table_id, buf.data(), need) != need) return {};
        return buf;
    };

    // MADT ("APIC" little-endian = 0x43495041)
    if (auto madt = read_acpi(0x43495041U); madt.size() >= 0x2C) {
        std::uint32_t flags = 0;
        std::memcpy(&flags, madt.data() + 0x28, 4);
        rep.set("acpi_madt_flags", static_cast<std::uint64_t>(flags));
        rep.set("acpi_madt_pcat_compat", (flags & 1U) != 0);
    }

    // FADT ("FACP" little-endian = 0x50434146)
    if (auto fadt = read_acpi(0x50434146U); fadt.size() >= 0x50) {
        std::uint32_t pm1a = 0, pmtmr = 0;
        std::memcpy(&pm1a, fadt.data() + 0x40, 4);
        std::memcpy(&pmtmr, fadt.data() + 0x4C, 4);
        rep.set("acpi_fadt_pm1a_cnt_blk", static_cast<std::uint64_t>(pm1a));
        rep.set("acpi_fadt_pm_tmr_blk", static_cast<std::uint64_t>(pmtmr));
    }

    // U7FB ("U7FB" little-endian = 0x42463755)
    if (auto u7fb = read_acpi(0x42463755U); u7fb.size() >= 72) {
        std::uint64_t fb_base = 0, fb_size = 0;
        std::uint32_t ver = 0, pfmt = 0, w = 0, h = 0, ppsl = 0;
        std::memcpy(&ver,     u7fb.data() + 0x24, 4);
        std::memcpy(&pfmt,    u7fb.data() + 0x28, 4);
        std::memcpy(&fb_base, u7fb.data() + 0x2C, 8);
        std::memcpy(&fb_size, u7fb.data() + 0x34, 8);
        std::memcpy(&w,       u7fb.data() + 0x3C, 4);
        std::memcpy(&h,       u7fb.data() + 0x40, 4);
        std::memcpy(&ppsl,    u7fb.data() + 0x44, 4);
        JsonValue fb = JsonValue::object();
        fb.set("version", static_cast<std::uint64_t>(ver));
        fb.set("pixel_format", static_cast<std::uint64_t>(pfmt));
        fb.set("framebuffer_base", std::format("0x{:016x}", fb_base));
        fb.set("framebuffer_size", static_cast<std::uint64_t>(fb_size));
        fb.set("width", static_cast<std::uint64_t>(w));
        fb.set("height", static_cast<std::uint64_t>(h));
        fb.set("pixels_per_scanline", static_cast<std::uint64_t>(ppsl));
        rep.set("acpi_u7fb", std::move(fb));
    } else {
        rep.set("acpi_u7fb", nullptr);
    }

    rep.set("recommended_display_engine",
            in_hyperv ? "uefi-gop-u7fb (Hyper-V Gen 2)" : "auto (FakeVESA if 0xC0000 unlockable, else UEFI GOP U7FB)");
#else
    rep.set("note", "Live ACPI/CPUID diagnostics are supported on Windows hosts/guests");
#endif
    return rep;
}

} // namespace uefiseven_iso
