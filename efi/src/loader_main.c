#include "u7_modules.h"
#include "embedded_dxe.h"

static size_t dp_size(const EFI_DEVICE_PATH_PROTOCOL* dp) {
    size_t total = 0;
    const uint8_t* p = (const uint8_t*)dp;
    for (;;) {
        const uint8_t type = p[0];
        const uint16_t len = (uint16_t)((uint16_t)p[2] | ((uint16_t)p[3] << 8));
        if (len < 4) return 0;
        total += len;
        if (type == 0x7F) break;
        p += len;
    }
    return total;
}

static EFI_DEVICE_PATH_PROTOCOL* build_file_device_path(
    EFI_BOOT_SERVICES* bs, const EFI_DEVICE_PATH_PROTOCOL* dev_dp, const CHAR16* filepath) {
    const size_t base_total = dp_size(dev_dp);
    if (base_total < 4) return NULL;
    const size_t base_prefix = base_total - 4;

    size_t chars = 0;
    while (filepath[chars]) ++chars;
    const uint16_t fp_node_len = (uint16_t)(4 + (chars + 1) * sizeof(CHAR16));
    const size_t total = base_prefix + fp_node_len + 4;

    uint8_t* out = NULL;
    if (EFI_ERROR(bs->AllocatePool(EfiLoaderData, total, (void**)&out))) return NULL;
    u7_memcpy(out, dev_dp, base_prefix);
    uint8_t* n = out + base_prefix;
    n[0] = 0x04; // MEDIA_DEVICE_PATH
    n[1] = 0x04; // MEDIA_FILEPATH_DP
    n[2] = (uint8_t)(fp_node_len & 0xFFU);
    n[3] = (uint8_t)((fp_node_len >> 8) & 0xFFU);
    u7_memcpy(n + 4, filepath, (chars + 1) * sizeof(CHAR16));
    uint8_t* end = n + fp_node_len;
    end[0] = 0x7F;
    end[1] = 0xFF;
    end[2] = 0x04;
    end[3] = 0x00;
    return (EFI_DEVICE_PATH_PROTOCOL*)out;
}

static void log_line(EFI_SYSTEM_TABLE* st, const U7_CONFIG* cfg, const CHAR16* msg) {
    if (cfg->verbose) u7_puts(st, msg);
}

static void report_fatal(EFI_SYSTEM_TABLE* st, const U7_CONFIG* cfg, const CHAR16* msg, EFI_STATUS code) {
    u7_puts(st, u"[UefiSeven-Next ERROR] ");
    u7_puts(st, msg);
    if (code != EFI_SUCCESS) {
        u7_puts(st, u" (");
        u7_put_hex64(st, code);
        u7_puts(st, u")");
    }
    u7_puts(st, u"\r\n");
    if (!cfg->skiperrors && st->BootServices && st->BootServices->Stall) {
        st->BootServices->Stall(5000000);
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE* SystemTable) {
    EFI_BOOT_SERVICES* bs = SystemTable->BootServices;

    // 0. Detect hypervisor first; on bare-metal/non-Hyper-V, claim Page 0 (real-mode IVT 0x00000000)
    //    before any UEFI pool/page allocations can take it (exact manatails/uefiseven 1.30 behavior).
    const BOOLEAN in_hv = u7_detect_hyperv_cpuid();
    BOOLEAN ivt_claimed = 0;
    if (!in_hv && bs && bs->FreePages && bs->AllocatePages) {
        bs->FreePages(0ULL, 1);
        EFI_PHYSICAL_ADDRESS ivt_addr = 0ULL;
        if (!EFI_ERROR(bs->AllocatePages(AllocateAddress, EfiBootServicesCode, 1, &ivt_addr))) {
            ivt_claimed = 1;
        }
    }

    // 1. Inspect own LoadedImage and read UefiSeven.ini (silent by default unless verbose=1)
    EFI_LOADED_IMAGE_PROTOCOL* self_li = NULL;
    EFI_STATUS st = bs->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (void**)&self_li);
    U7_CONFIG cfg;
    u7_config_defaults(&cfg);
    if (!EFI_ERROR(st) && self_li) {
        u7_config_load(bs, self_li, &cfg);
    }

    if (cfg.verbose && SystemTable->ConOut && SystemTable->ConOut->ClearScreen) {
        SystemTable->ConOut->ClearScreen(SystemTable->ConOut);
        u7_puts(SystemTable, u"UefiSeven-Next v4.0.0 (Universal UEFI Class 3 Windows 7 Loader)\r\n");
        u7_puts(SystemTable, cfg.loaded_from_ini ? u"[CONF] Loaded UefiSeven.ini\r\n"
                                                 : u"[CONF] Using built-in defaults\r\n");
    }

    // 2. Capture active UEFI GOP framebuffer (prefers ConsoleOutHandle on multi-GPU systems)
    U7_GOP_INFO gop;
    u7_capture_gop(SystemTable, &gop);

    if (cfg.verbose) {
        u7_puts(SystemTable, in_hv ? u"[PLAT] Microsoft Hyper-V Gen 2 detected\r\n"
                                   : u"[PLAT] Standard UEFI x64 platform\r\n");
        if (gop.valid) {
            u7_puts(SystemTable, u"[GOP ] FB=");
            u7_put_hex64(SystemTable, gop.fb_base);
            u7_puts(SystemTable, u" Size=");
            u7_put_hex64(SystemTable, gop.fb_size);
            u7_puts(SystemTable, u" W=");
            u7_put_hex32(SystemTable, gop.width);
            u7_puts(SystemTable, u" H=");
            u7_put_hex32(SystemTable, gop.height);
            u7_puts(SystemTable, u" PPSL=");
            u7_put_hex32(SystemTable, gop.pixels_per_scanline);
            u7_puts(SystemTable, u"\r\n");
        }
    }

    // 3. Dual display engine:
    //    - Bare-metal unlockable 0xC0000 + FB<4G: 1024x768 GOP + VBE 3.0 INT 10h FakeVESA
    //    - Hyper-V Gen 2 / locked 0xC0000 / FB>=4G: clean 64-bit ACPI U7FB GOP handoff for u7gop.sys
    const U7_DISPLAY_STRATEGY disp = u7_setup_display_strategy(SystemTable, &cfg, &gop, in_hv, ivt_claimed);
    if (cfg.verbose) {
        u7_puts(SystemTable, u"UefiSeven-Next v4.0.0\r\n");
        u7_puts(SystemTable, in_hv ? u"[PLAT] Microsoft Hyper-V Gen 2\r\n"
                                   : u"[PLAT] Standard UEFI x64\r\n");
        if (gop.valid) {
            u7_puts(SystemTable, u"[GOP ] FB=");
            u7_put_hex64(SystemTable, gop.fb_base);
            u7_puts(SystemTable, u" W=");
            u7_put_hex32(SystemTable, gop.width);
            u7_puts(SystemTable, u" H=");
            u7_put_hex32(SystemTable, gop.height);
            u7_puts(SystemTable, u" PPSL=");
            u7_put_hex32(SystemTable, gop.pixels_per_scanline);
            u7_puts(SystemTable, u" PF=");
            u7_put_hex32(SystemTable, gop.pixel_format);
            u7_puts(SystemTable, u"\r\n");
        }
        switch (disp) {
            case U7_DISPLAY_NATIVE_VBIOS:  u7_puts(SystemTable, u"[DISP] Native CSM VBIOS preserved\r\n"); break;
            case U7_DISPLAY_FAKE_VESA:     u7_puts(SystemTable, u"[DISP] FakeVESA INT 10h installed at C000:0200\r\n"); break;
            case U7_DISPLAY_UEFI_GOP_U7FB: u7_puts(SystemTable, u"[DISP] UEFI GOP handoff via ACPI U7FB table\r\n"); break;
            default:                       u7_puts(SystemTable, u"[DISP] No GOP available\r\n"); break;
        }
    }

    // 4. Load embedded UefiSevenNextDxe.efi into EfiRuntimeServicesCode
#pragma pack(push, 1)
    struct {
        uint8_t  type;
        uint8_t  subtype;
        uint16_t length;
        uint32_t mem_type;
        uint64_t start_addr;
        uint64_t end_addr;
        uint8_t  end_type;
        uint8_t  end_subtype;
        uint16_t end_length;
    } mem_dp;
#pragma pack(pop)
    mem_dp.type = 0x01;
    mem_dp.subtype = 0x03;
    mem_dp.length = 24;
    mem_dp.mem_type = (uint32_t)EfiLoaderData;
    mem_dp.start_addr = (uint64_t)(uintptr_t)kEmbeddedDxeBytes;
    mem_dp.end_addr = mem_dp.start_addr + sizeof(kEmbeddedDxeBytes) - 1ULL;
    mem_dp.end_type = 0x7F;
    mem_dp.end_subtype = 0xFF;
    mem_dp.end_length = 4;

    EFI_HANDLE dxe_handle = NULL;
    st = bs->LoadImage(0, ImageHandle, (EFI_DEVICE_PATH_PROTOCOL*)&mem_dp,
                       (void*)kEmbeddedDxeBytes, sizeof(kEmbeddedDxeBytes), &dxe_handle);
    if (EFI_ERROR(st)) {
        report_fatal(SystemTable, &cfg, u"LoadImage(DXE) failed", st);
        return st;
    }
    st = bs->StartImage(dxe_handle, NULL, NULL);
    if (EFI_ERROR(st)) {
        report_fatal(SystemTable, &cfg, u"StartImage(DXE) failed", st);
        return st;
    }

    UEFISEVEN_NEXT_PROTOCOL* proto = NULL;
    st = bs->LocateProtocol(&gUefiSevenNextProtocolGuid, NULL, (void**)&proto);
    if (EFI_ERROR(st) || !proto) {
        report_fatal(SystemTable, &cfg, u"LocateProtocol(UefiSevenNext) failed", st);
        return EFI_NOT_FOUND;
    }

    // 5. Configure DXE & normalize ACPI (MADT/FADT/DSDT + read-only "U7FB" GOP table).
    //    - U7_DISPLAY_UEFI_GOP_U7FB: set U7FB_FLAG_DISPLAY | U7FB_FLAG_BSOD (u7gop owns display + BSOD)
    //    - FakeVESA / Native VBIOS:  set U7FB_FLAG_BSOD only (u7gop leaves display untouched, provides UEFI GOP BSOD!)
    U7_GOP_INFO gop_for_u7fb = gop;
    if (disp == U7_DISPLAY_UEFI_GOP_U7FB) {
        gop_for_u7fb.u7fb_flags = U7FB_FLAG_DISPLAY | U7FB_FLAG_BSOD;
    } else if (gop_for_u7fb.valid) {
        gop_for_u7fb.u7fb_flags = U7FB_FLAG_BSOD;
    } else {
        gop_for_u7fb.valid = 0;
    }
    proto->Configure(&cfg, &gop_for_u7fb, in_hv);
    ACPI_PATCH_REPORT acpi_rep;
    u7_memset(&acpi_rep, 0, sizeof(acpi_rep));
    proto->PatchAcpi(in_hv, &acpi_rep);

    if (cfg.verbose) {
        u7_puts(SystemTable, u"[ACPI] MADT=");
        u7_put_hex32(SystemTable, acpi_rep.madt_flags_before);
        u7_puts(SystemTable, u"->");
        u7_put_hex32(SystemTable, acpi_rep.madt_flags_after);
        u7_puts(SystemTable, u" PM_TMR=");
        u7_put_hex32(SystemTable, acpi_rep.pm_tmr_before);
        u7_puts(SystemTable, u"->");
        u7_put_hex32(SystemTable, acpi_rep.pm_tmr_after);
        u7_puts(SystemTable, acpi_rep.installed_u7fb ? u" U7FB=OK\r\n" : u" U7FB=off\r\n");
    }

    // 6. Chainload original Windows Boot Manager
    if (!self_li) {
        report_fatal(SystemTable, &cfg, u"LoadedImage unavailable", EFI_LOAD_ERROR);
        return EFI_LOAD_ERROR;
    }
    EFI_DEVICE_PATH_PROTOCOL* dev_dp = NULL;
    st = bs->HandleProtocol(self_li->DeviceHandle, &gEfiDevicePathProtocolGuid, (void**)&dev_dp);
    if (EFI_ERROR(st) || !dev_dp) {
        report_fatal(SystemTable, &cfg, u"HandleProtocol(DevicePath) failed", st);
        return st;
    }

    static const CHAR16* kCandidates[] = {
        u"\\EFI\\Microsoft\\Boot\\bootmgfw.original.efi",
        u"\\EFI\\BOOT\\BOOTX64.ORIGINAL.EFI"
    };
    EFI_HANDLE child_handle = NULL;
    for (size_t i = 0; i < 2; ++i) {
        EFI_DEVICE_PATH_PROTOCOL* full_dp = build_file_device_path(bs, dev_dp, kCandidates[i]);
        if (!full_dp) continue;
        st = bs->LoadImage(0, ImageHandle, full_dp, NULL, 0, &child_handle);
        bs->FreePool(full_dp);
        if (!EFI_ERROR(st)) {
            if (cfg.verbose) {
                u7_puts(SystemTable, u"[BOOT] Loaded ");
                u7_puts(SystemTable, kCandidates[i]);
                u7_puts(SystemTable, u"\r\n");
            }
            break;
        }
    }
    if (EFI_ERROR(st) || !child_handle) {
        report_fatal(SystemTable, &cfg, u"Could not load bootmgfw.original.efi / BOOTX64.ORIGINAL.EFI", st);
        return st;
    }

    // 7. Install 4-stage runtime boot hook ONLY when platform needs it (zero overhead on standard bare-metal!)
    const BOOLEAN need_boot_hook =
        (in_hv && cfg.hyperv_patches) || acpi_rep.patched_fadt || acpi_rep.acpi_no_pm1a || cfg.crash_msr;
    if (need_boot_hook) {
        EFI_LOADED_IMAGE_PROTOCOL* child_li = NULL;
        if (!EFI_ERROR(bs->HandleProtocol(child_handle, &gEfiLoadedImageProtocolGuid, (void**)&child_li)) && child_li) {
            EFI_STATUS hst = proto->HookBootManager(child_li->ImageBase, child_li->ImageSize);
            log_line(SystemTable, &cfg, !EFI_ERROR(hst) ? u"[HOOK] bootmgfw hooked\r\n"
                                                        : u"[WARN] bootmgfw hook skipped\r\n");
        }
    } else {
        log_line(SystemTable, &cfg, u"[HOOK] Not required on this platform (zero-patch boot)\r\n");
    }

    if (cfg.verbose) {
        u7_puts(SystemTable, u"[BOOT] Starting Windows Boot Manager...\r\n");
        bs->Stall(1200000);
    }
    return bs->StartImage(child_handle, NULL, NULL);
}
