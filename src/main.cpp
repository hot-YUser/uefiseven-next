#include "uefiseven_iso/integrator.hpp"
#include "uefiseven_iso/process.hpp"

#include <array>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

void print_help() {
    std::cout
        << "UefiSeven-Next ISO Integrator " << uefiseven_iso::kVersion << " (C++23)\n\n"
        << "Deterministically integrate UefiSeven-Next (default, Hyper-V Gen 2 + Pure UEFI Class 3)\n"
        << "or classic UefiSeven into a Windows 7 x64 ISO without touching install.wim or Legacy BIOS.\n\n"
        << "Usage:\n"
        << "  uefiseven-iso --input <src.iso> --output <out.iso> [options]\n"
        << "  uefiseven-iso --verify-only <integrated.iso> [--expect-install-wim-sha256 <hex>]\n\n"
        << "Options:\n"
        << "  -i, --input <ISO>                 Path to source Windows 7 x64 ISO (never modified)\n"
        << "  -o, --output <ISO>                Path for integrated output ISO\n"
        << "      --overwrite                   Overwrite --output if it exists\n"
        << "      --mode <full|stage1-only>     'full' (default) or 'stage1-only' (boot.wim untouched)\n"
        << "      --uefiseven-efi <EFI>         Path to UefiSevenNext.efi or custom bootx64.efi\n"
        << "                                    (default: auto-detect sibling UefiSevenNext.efi)\n"
        << "      --uefiseven-zip <ZIP>         Path to classic UefiSeven_1.30.zip (legacy compatibility)\n"
        << "      --u7gop-sys <SYS>             Path to signed u7gop.sys GOP video miniport (Hyper-V Gen 2 / locked C0000)\n"
        << "      --u7gop-cer <CER>             Optional test-signing .cer to trust in offline target OS\n"
        << "      --u7kbd-sys <SYS>             Path to signed u7kbd.sys Hyper-V Gen 2 VMBus keyboard driver\n"
        << "      --ini-preset <preset>         'unattended' (default), 'upstream', or 'none'\n"
        << "      --ini-file <INI>              Path to custom UefiSeven.ini (overrides --ini-preset)\n"
        << "      --label <LABEL>               UDF volume label (default: Win_7_Ultimate_x64)\n"
        << "      --timestamp <UTC>             Deterministic UTC timestamp (default: 2021-10-04T00:00:00Z)\n"
        << "      --no-recovery-folder          Do not add \\UefiSeven\\ helper folder to ISO root\n"
        << "      --manifest <JSON>             Write JSON build & verification manifest\n"
        << "      --verify-only <ISO>           Audit an existing integrated ISO without building\n"
        << "      --expect-install-wim-sha256 <HEX>\n"
        << "                                    Expected sources/install.wim SHA-256 during --verify-only\n"
        << "      --7z <PATH>                   Explicit path to 7z / 7z.exe\n"
        << "      --wimlib <PATH>               Explicit path to wimlib-imagex / wimlib-imagex.exe\n"
        << "      --oscdimg <PATH>              Explicit path to oscdimg.exe\n"
        << "      --work-dir <DIR>              Explicit working directory\n"
        << "      --keep-work-dir               Keep temporary working directory after build\n"
        << "      --version                     Show version and exit\n"
        << "  -h, --help                        Show this help message and exit\n";
}

#ifdef _WIN32
std::vector<std::string> get_utf8_args(int argc, char** argv) {
    int wargc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (!wargv) {
        return std::vector<std::string>(argv, argv + argc);
    }
    std::vector<std::string> out;
    out.reserve(static_cast<std::size_t>(wargc));
    for (int i = 0; i < wargc; ++i) {
        const std::wstring_view ws(wargv[i]);
        const int needed = WideCharToMultiByte(
            CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
        std::string s(needed > 0 ? static_cast<std::size_t>(needed) : 0, '\0');
        if (needed > 0) {
            WideCharToMultiByte(
                CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), s.data(), needed, nullptr, nullptr);
        }
        out.push_back(std::move(s));
    }
    LocalFree(wargv);
    return out;
}

std::filesystem::path path_from_utf8(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return std::filesystem::path(s);
    }
    std::wstring ws(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), ws.data(), needed);
    return std::filesystem::path(std::move(ws));
}
#else
std::vector<std::string> get_utf8_args(int argc, char** argv) {
    return std::vector<std::string>(argv, argv + argc);
}

std::filesystem::path path_from_utf8(std::string_view s) {
    return std::filesystem::path(s);
}
#endif

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    const auto args = get_utf8_args(argc, argv);

    uefiseven_iso::IntegrateOptions opts;
    std::optional<std::filesystem::path> verify_only_iso;
    std::optional<std::string> expect_install_sha;

    auto require_value = [&](std::size_t& idx, std::string_view flag) -> std::optional<std::string> {
        if (idx + 1 >= args.size()) {
            std::cerr << std::format("Error: {} requires a value\n", flag);
            return std::nullopt;
        }
        return args[++idx];
    };

    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view a = args[i];
        if (a == "-h" || a == "--help") {
            print_help();
            return 0;
        } else if (a == "--version") {
            std::cout << "UefiSeven-Next " << uefiseven_iso::kVersion << " (uefiseven-iso)\n";
            return 0;
        } else if (a == "-i" || a == "--input") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.input_iso = path_from_utf8(*v);
        } else if (a == "-o" || a == "--output") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.output_iso = path_from_utf8(*v);
        } else if (a == "--overwrite") {
            opts.overwrite = true;
        } else if (a == "--mode") {
            auto v = require_value(i, a);
            if (!v) return 2;
            if (*v == "full") {
                opts.mode = uefiseven_iso::IntegrationMode::Full;
            } else if (*v == "stage1-only") {
                opts.mode = uefiseven_iso::IntegrationMode::Stage1Only;
            } else {
                std::cerr << std::format("Error: invalid --mode '{}' (expected 'full' or 'stage1-only')\n", *v);
                return 2;
            }
        } else if (a == "--uefiseven-zip") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.uefiseven_zip = path_from_utf8(*v);
        } else if (a == "--uefiseven-efi") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.uefiseven_efi = path_from_utf8(*v);
        } else if (a == "--u7gop-sys") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.u7gop_sys = path_from_utf8(*v);
        } else if (a == "--u7gop-cer") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.u7gop_cer = path_from_utf8(*v);
        } else if (a == "--u7kbd-sys") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.u7kbd_sys = path_from_utf8(*v);
        } else if (a == "--ini-preset") {
            auto v = require_value(i, a);
            if (!v) return 2;
            if (*v == "unattended") {
                opts.ini_preset = uefiseven_iso::IniPreset::Unattended;
            } else if (*v == "upstream") {
                opts.ini_preset = uefiseven_iso::IniPreset::Upstream;
            } else if (*v == "none") {
                opts.ini_preset = uefiseven_iso::IniPreset::None;
            } else {
                std::cerr << std::format("Error: invalid --ini-preset '{}'\n", *v);
                return 2;
            }
        } else if (a == "--ini-file") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.ini_file = path_from_utf8(*v);
        } else if (a == "--label") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.volume_label = std::move(*v);
        } else if (a == "--timestamp") {
            auto v = require_value(i, a);
            if (!v) return 2;
            auto ts = uefiseven_iso::parse_utc_timestamp(*v);
            if (!ts) {
                std::cerr << std::format("Error: {}\n", ts.error());
                return 2;
            }
            opts.timestamp_utc = *ts;
        } else if (a == "--no-recovery-folder") {
            opts.no_recovery_folder = true;
        } else if (a == "--manifest") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.manifest_path = path_from_utf8(*v);
        } else if (a == "--verify-only") {
            auto v = require_value(i, a);
            if (!v) return 2;
            verify_only_iso = path_from_utf8(*v);
        } else if (a == "--expect-install-wim-sha256") {
            auto v = require_value(i, a);
            if (!v) return 2;
            expect_install_sha = std::move(*v);
        } else if (a == "--7z") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.seven_zip = std::move(*v);
        } else if (a == "--wimlib") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.wimlib = std::move(*v);
        } else if (a == "--oscdimg") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.oscdimg = std::move(*v);
        } else if (a == "--work-dir") {
            auto v = require_value(i, a);
            if (!v) return 2;
            opts.work_dir = path_from_utf8(*v);
        } else if (a == "--keep-work-dir") {
            opts.keep_work_dir = true;
        } else {
            std::cerr << std::format("Error: unknown argument '{}'\nUse --help for usage.\n", a);
            return 2;
        }
    }

    if (verify_only_iso.has_value()) {
        std::error_code ec;
        const std::array<std::string_view, 2> k7z{"7z", "7z.exe"};
        const std::array<std::string_view, 2> kWim{"wimlib-imagex.exe", "wimlib-imagex"};

        uefiseven_iso::VerifyOptions vopts;
        vopts.iso_path = std::filesystem::weakly_canonical(*verify_only_iso, ec);
        vopts.expected_install_wim_sha256 = expect_install_sha;
        if (auto sz = uefiseven_iso::find_tool(opts.seven_zip, k7z); sz) {
            vopts.seven_zip = *sz;
        }
        if (auto wl = uefiseven_iso::find_tool(opts.wimlib, kWim); wl) {
            vopts.wimlib = *wl;
        }
        if (opts.work_dir.has_value()) {
            vopts.work_dir = opts.work_dir;
        }

        auto rep = uefiseven_iso::verify_iso(vopts);
        if (!rep) {
            std::cerr << "Verification FAILED: " << rep.error() << "\n";
            return 1;
        }
        std::cout << rep->dump(2) << "\n";
        return 0;
    }

    if (opts.input_iso.empty() || opts.output_iso.empty()) {
        std::cerr << "Error: --input and --output are required (or use --verify-only <ISO>).\n";
        return 2;
    }
    if (!opts.uefiseven_zip.has_value() && !opts.uefiseven_efi.has_value()) {
        // Default to sibling UefiSevenNext.efi when built as part of the UefiSeven-Next suite
        std::error_code ec;
        const auto exe_dir = path_from_utf8(args[0]).parent_path();
        const auto sibling_efi = exe_dir.empty()
            ? std::filesystem::path("UefiSevenNext.efi")
            : (exe_dir / "UefiSevenNext.efi");
        if (std::filesystem::is_regular_file(sibling_efi, ec)) {
            opts.uefiseven_efi = sibling_efi;
            if (!opts.u7gop_sys.has_value()) {
                const auto sibling_sys = sibling_efi.parent_path() / "u7gop.sys";
                if (std::filesystem::is_regular_file(sibling_sys, ec)) {
                    opts.u7gop_sys = sibling_sys;
                }
            }
        } else {
            std::cerr << "Error: provide --uefiseven-efi (e.g. UefiSevenNext.efi) or --uefiseven-zip.\n";
            return 2;
        }
    }

    auto res = uefiseven_iso::integrate_iso(opts);
    if (!res) {
        std::cerr << "Integration FAILED: " << res.error() << "\n";
        return 1;
    }
    return 0;
}
