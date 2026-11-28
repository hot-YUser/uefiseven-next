#pragma once

#include "uefi_min.h"

// config.c: UefiSeven.ini loader (reads alongside executing EFI image)
void u7_config_defaults(U7_CONFIG* cfg);
void u7_config_load(EFI_BOOT_SERVICES* bs, EFI_LOADED_IMAGE_PROTOCOL* self_li, U7_CONFIG* cfg);

// platform.c: Hypervisor detection & UEFI GOP capture
BOOLEAN u7_detect_hyperv_cpuid(void);
BOOLEAN u7_capture_gop(EFI_BOOT_SERVICES* bs, U7_GOP_INFO* out_gop);

// fake_vesa.c: Classic UefiSeven 0xC0000 unlock + real-mode VBE 3.0 INT 10h handler
U7_DISPLAY_STRATEGY u7_setup_display_strategy(
    EFI_SYSTEM_TABLE* st, const U7_CONFIG* cfg, const U7_GOP_INFO* gop, BOOLEAN in_hyperv);

// acpi_patch.c: Pure-RAM ACPI MADT/FADT/DSDT normalizer + custom "U7FB" GOP table emitter
ACPI_PATCH_REPORT u7_patch_acpi_tables(
    EFI_SYSTEM_TABLE* st, BOOLEAN force_madt, const U7_GOP_INFO* gop_for_u7fb);

// bootpatch.c: Platform-gated 4-stage bootmgfw -> bootmgr -> winload -> kernel patcher
void u7_bootpatch_init(EFI_SYSTEM_TABLE* st);
void u7_bootpatch_configure(const U7_CONFIG* cfg, BOOLEAN in_hyperv);
void u7_bootpatch_record_acpi(const ACPI_PATCH_REPORT* rep);
EFI_STATUS u7_bootpatch_hook_bootmgfw(void* image_base, uint64_t image_size);
void u7_bootpatch_on_exit_boot_services(void);
