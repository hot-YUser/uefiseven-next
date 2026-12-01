#pragma once

#include "uefiseven_iso/json_writer.hpp"

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace uefiseven_iso {

struct DeployInstallOptions {
    std::filesystem::path esp_root;
    std::filesystem::path efi_path;
    std::optional<std::filesystem::path> ini_path;
    std::optional<std::filesystem::path> windows_dir;
    std::optional<std::filesystem::path> u7gop_sys;
    std::optional<std::filesystem::path> u7kbd_sys;
    bool hyperv_gen2{false};
};

struct DeployUninstallOptions {
    std::filesystem::path esp_root;
    std::optional<std::filesystem::path> windows_dir;
};

// Inspect an ESP directory and report bootloader state (stock-win7, uefiseven-next, classic-uefiseven, non-win7).
std::expected<JsonValue, std::string> deploy_status(const std::filesystem::path& esp_root);

// Atomically back up bootmgfw.efi (idempotently preserving existing bootmgfw.original.efi),
// install UefiSevenNext.efi + UefiSeven.ini, protect \EFI\Boot fallback, and optionally
// configure target Windows 7 OS + BCD for Hyper-V Gen 2 / locked-0xC0000 UEFI GOP.
std::expected<JsonValue, std::string> deploy_install(const DeployInstallOptions& opts);

// Verify bootmgfw.original.efi and cleanly restore original Windows 7 bootloaders & optional target OS state.
std::expected<JsonValue, std::string> deploy_uninstall(const DeployUninstallOptions& opts);

// Inspect live host/guest CPUID hypervisor and ACPI tables (APIC, FACP, U7FB) without requiring admin privileges.
std::expected<JsonValue, std::string> deploy_diagnose();

} // namespace uefiseven_iso
