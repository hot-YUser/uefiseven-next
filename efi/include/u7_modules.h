#pragma once

#include "uefi_min.h"

// config.c: UefiSeven.ini loader (reads alongside executing EFI image)
void u7_config_defaults(U7_CONFIG* cfg);
void u7_config_load(EFI_BOOT_SERVICES* bs, EFI_LOADED_IMAGE_PROTOCOL* self_li, U7_CONFIG* cfg);

// platform.c: Hypervisor detection & UEFI GOP capture / 1024x768 mode management
BOOLEAN u7_detect_hyperv_cpuid(void);
BOOLEAN u7_capture_gop(EFI_SYSTEM_TABLE* st, U7_GOP_INFO* out_gop);
BOOLEAN u7_switch_gop_mode(EFI_SYSTEM_TABLE* st, uint32_t width, uint32_t height, U7_GOP_INFO* out_gop);
BOOLEAN u7_force_gop_mode_hack(EFI_SYSTEM_TABLE* st, uint32_t width, uint32_t height, U7_GOP_INFO* out_gop);

// fake_vesa.c: Classic UefiSeven 0xC0000 unlock (v1/v2/MTRR) + real-mode VBE 3.0 INT 10h handler
U7_DISPLAY_STRATEGY u7_setup_display_strategy(
    EFI_SYSTEM_TABLE* st, const U7_CONFIG* cfg, U7_GOP_INFO* gop, BOOLEAN in_hyperv, BOOLEAN ivt_claimed);

// acpi_patch.c: Pure-RAM ACPI MADT/FADT/DSDT normalizer + custom "U7FB" GOP table emitter
ACPI_PATCH_REPORT u7_patch_acpi_tables(
    EFI_SYSTEM_TABLE* st, BOOLEAN force_madt, const U7_GOP_INFO* gop_for_u7fb);

// bootpatch.c: Platform-gated 4-stage bootmgfw -> bootmgr -> winload -> kernel patcher
void u7_bootpatch_init(EFI_SYSTEM_TABLE* st);
void u7_bootpatch_configure(const U7_CONFIG* cfg, BOOLEAN in_hyperv, BOOLEAN u7fb_display);
void u7_bootpatch_record_acpi(const ACPI_PATCH_REPORT* rep);
EFI_STATUS u7_bootpatch_hook_bootmgfw(void* image_base, uint64_t image_size);
void u7_bootpatch_on_exit_boot_services(void);
