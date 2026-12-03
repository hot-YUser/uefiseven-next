#include "u7_modules.h"

static EFI_SYSTEM_TABLE* g_st = NULL;
static EFI_BOOT_SERVICES* g_bs = NULL;
static EFI_EXIT_BOOT_SERVICES g_orig_ebs = NULL;
static U7_CONFIG g_cfg;
static U7_GOP_INFO g_gop;
static BOOLEAN g_in_hyperv = 0;

static EFI_STATUS EFIAPI hooked_exit_boot_services(EFI_HANDLE ImageHandle, UINTN MapKey) {
    u7_bootpatch_on_exit_boot_services();
    return g_orig_ebs(ImageHandle, MapKey);
}

static EFI_STATUS EFIAPI proto_configure(const U7_CONFIG* Config, const U7_GOP_INFO* Gop, BOOLEAN InHyperV) {
    if (Config) g_cfg = *Config;
    if (Gop) g_gop = *Gop;
    g_in_hyperv = InHyperV;
    const BOOLEAN u7fb_display = (g_gop.valid && ((g_gop.u7fb_flags & U7FB_FLAG_DISPLAY) != 0U)) ? 1 : 0;
    u7_bootpatch_configure(&g_cfg, g_in_hyperv, u7fb_display);
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI proto_patch_acpi(BOOLEAN ForceMadt, ACPI_PATCH_REPORT* OutReport) {
    const U7_GOP_INFO* gop_ptr = (g_cfg.gop_acpi_table && g_gop.valid) ? &g_gop : NULL;
    ACPI_PATCH_REPORT rep = u7_patch_acpi_tables(g_st, ForceMadt, gop_ptr);
    u7_bootpatch_record_acpi(&rep);
    if (OutReport) *OutReport = rep;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI proto_hook_boot_manager(void* ImageBase, uint64_t ImageSize) {
    return u7_bootpatch_hook_bootmgfw(ImageBase, ImageSize);
}

static UEFISEVEN_NEXT_PROTOCOL g_proto = {
    0x00020000U,
    0U,
    proto_configure,
    proto_patch_acpi,
    proto_hook_boot_manager
};

EFI_STATUS EFIAPI dxe_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    g_st = SystemTable;
    g_bs = SystemTable->BootServices;
    u7_config_defaults(&g_cfg);
    u7_memset(&g_gop, 0, sizeof(g_gop));
    g_in_hyperv = u7_detect_hyperv_cpuid();
    u7_capture_gop(g_st, &g_gop);

    u7_bootpatch_init(SystemTable);
    u7_bootpatch_configure(&g_cfg, g_in_hyperv, 0);

    g_orig_ebs = g_bs->ExitBootServices;
    g_bs->ExitBootServices = hooked_exit_boot_services;
    // Keep the Boot Services table header valid after changing an entry (UEFI spec 4.2).
    uint32_t crc = 0;
    g_bs->Hdr.CRC32 = 0;
    if (!EFI_ERROR(g_bs->CalculateCrc32(g_bs, g_bs->Hdr.HeaderSize, &crc))) {
        g_bs->Hdr.CRC32 = crc;
    }

    return g_bs->InstallProtocolInterface(
        &ImageHandle, &gUefiSevenNextProtocolGuid, EFI_NATIVE_INTERFACE, &g_proto);
}
