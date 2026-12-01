#include "uefiseven_iso/deploy.hpp"
#include "uefiseven_iso/integrator.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

void print_usage() {
    std::cout <<
        "uefiseven-deploy " << uefiseven_iso::kVersion << " (UefiSeven-Next ESP & Diagnostics CLI)\n\n"
        "Usage:\n"
        "  uefiseven-deploy status    --esp <ESP_ROOT> [--json]\n"
        "  uefiseven-deploy install   --esp <ESP_ROOT> [--efi <UefiSevenNext.efi>] [--ini <UefiSeven.ini>]\n"
        "                             [--windows <W:\\Windows>] [--u7gop-sys <u7gop.sys>] [--u7kbd-sys <u7kbd.sys>] [--hyperv-gen2] [--json]\n"
        "  uefiseven-deploy uninstall --esp <ESP_ROOT> [--json]\n"
        "  uefiseven-deploy diag      [--json]\n";
}

std::filesystem::path exe_dir(const char* argv0) {
    std::error_code ec;
    if (argv0 && argv0[0] != '\0') {
        auto p = std::filesystem::weakly_canonical(argv0, ec);
        if (!ec && p.has_parent_path()) return p.parent_path();
    }
    return std::filesystem::current_path(ec);
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }

    const std::string_view cmd = argv[1];
    if (cmd == "--help" || cmd == "-h") {
        print_usage();
        return 0;
    }
    if (cmd == "--version" || cmd == "-v") {
        std::cout << "uefiseven-deploy " << uefiseven_iso::kVersion << "\n";
        return 0;
    }

    std::optional<std::filesystem::path> esp_root;
    std::optional<std::filesystem::path> efi_path;
    std::optional<std::filesystem::path> ini_path;
    std::optional<std::filesystem::path> windows_dir;
    std::optional<std::filesystem::path> u7gop_sys;
    std::optional<std::filesystem::path> u7kbd_sys;
    bool hyperv_gen2 = false;
    bool json_out = false;

    auto next_arg = [&](int& i, std::string_view flag) -> std::optional<std::string> {
        if (i + 1 >= argc) {
            std::cerr << "Error: missing value for " << flag << "\n";
            return std::nullopt;
        }
        return std::string(argv[++i]);
    };

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--esp") {
            auto v = next_arg(i, arg);
            if (!v) return 2;
            esp_root = *v;
        } else if (arg == "--efi") {
            auto v = next_arg(i, arg);
            if (!v) return 2;
            efi_path = *v;
        } else if (arg == "--ini") {
            auto v = next_arg(i, arg);
            if (!v) return 2;
            ini_path = *v;
        } else if (arg == "--windows") {
            auto v = next_arg(i, arg);
            if (!v) return 2;
            windows_dir = *v;
        } else if (arg == "--u7gop-sys") {
            auto v = next_arg(i, arg);
            if (!v) return 2;
            u7gop_sys = *v;
        } else if (arg == "--u7kbd-sys") {
            auto v = next_arg(i, arg);
            if (!v) return 2;
            u7kbd_sys = *v;
        } else if (arg == "--hyperv-gen2") {
            hyperv_gen2 = true;
        } else if (arg == "--json") {
            json_out = true;
        } else {
            std::cerr << "Error: unknown argument '" << arg << "'\n";
            return 2;
        }
    }

    const auto self_dir = exe_dir(argv[0]);
    std::error_code ec;

    if (cmd == "status") {
        if (!esp_root) {
            std::cerr << "Error: --esp is required for status\n";
            return 2;
        }
        auto res = uefiseven_iso::deploy_status(*esp_root);
        if (!res) {
            std::cerr << "ERROR: " << res.error() << "\n";
            return 1;
        }
        std::cout << res->dump(2) << "\n";
        return 0;
    }

    if (cmd == "install") {
        if (!esp_root) {
            std::cerr << "Error: --esp is required for install\n";
            return 2;
        }
        if (!efi_path) {
            const auto sib = self_dir / "UefiSevenNext.efi";
            if (std::filesystem::is_regular_file(sib, ec)) {
                efi_path = sib;
            } else {
                std::cerr << "Error: provide --efi or place UefiSevenNext.efi beside uefiseven-deploy.exe\n";
                return 2;
            }
        }
        if (!u7gop_sys && windows_dir.has_value()) {
            const auto sib_sys = self_dir / "u7gop.sys";
            if (std::filesystem::is_regular_file(sib_sys, ec)) {
                u7gop_sys = sib_sys;
            }
        }
        if (!u7kbd_sys && windows_dir.has_value()) {
            const auto sib_kbd = self_dir / "u7kbd.sys";
            if (std::filesystem::is_regular_file(sib_kbd, ec)) {
                u7kbd_sys = sib_kbd;
            }
        }
        uefiseven_iso::DeployInstallOptions opts{
            .esp_root = *esp_root,
            .efi_path = *efi_path,
            .ini_path = ini_path,
            .windows_dir = windows_dir,
            .u7gop_sys = u7gop_sys,
            .u7kbd_sys = u7kbd_sys,
            .hyperv_gen2 = hyperv_gen2,
        };
        auto res = uefiseven_iso::deploy_install(opts);
        if (!res) {
            std::cerr << "INSTALL FAILED: " << res.error() << "\n";
            return 1;
        }
        if (json_out) {
            std::cout << res->dump(2) << "\n";
        } else {
            std::cout << "INSTALLED UefiSeven-Next cleanly to " << esp_root->string() << "\n"
                      << res->dump(2) << "\n";
        }
        return 0;
    }

    if (cmd == "uninstall") {
        if (!esp_root) {
            std::cerr << "Error: --esp is required for uninstall\n";
            return 2;
        }
        auto res = uefiseven_iso::deploy_uninstall(uefiseven_iso::DeployUninstallOptions{
            .esp_root = *esp_root,
            .windows_dir = windows_dir,
        });
        if (!res) {
            std::cerr << "UNINSTALL FAILED: " << res.error() << "\n";
            return 1;
        }
        std::cout << res->dump(2) << "\n";
        return 0;
    }

    if (cmd == "diag") {
        auto res = uefiseven_iso::deploy_diagnose();
        if (!res) {
            std::cerr << "DIAG FAILED: " << res.error() << "\n";
            return 1;
        }
        std::cout << res->dump(2) << "\n";
        return 0;
    }

    std::cerr << "Error: unknown command '" << cmd << "'\n";
    print_usage();
    return 2;
}
