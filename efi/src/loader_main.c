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

static BOOLEAN extract_self_dir(const EFI_DEVICE_PATH_PROTOCOL* fp, CHAR16* out, size_t max_chars) {
    if (!fp || max_chars < 32) return 0;
    size_t pos = 0;
    const uint8_t* p = (const uint8_t*)fp;
    for (;;) {
        const uint8_t type = p[0];
        const uint8_t subtype = p[1];
        const uint16_t len = (uint16_t)((uint16_t)p[2] | ((uint16_t)p[3] << 8));
        if (len < 4 || type == 0x7F) break;
        if (type == 0x04 && subtype == 0x04 && len > 4) {
            const size_t nchars = (len - 4) / sizeof(CHAR16);
            const CHAR16* s = (const CHAR16*)(p + 4);
            if (pos == 0 && s[0] != u'\\' && pos + 1 < max_chars) {
                out[pos++] = u'\\';
            } else if (pos > 0 && out[pos - 1] != u'\\' && s[0] != u'\\' && pos + 1 < max_chars) {
                out[pos++] = u'\\';
            }
            for (size_t i = 0; i < nchars && s[i] != 0 && pos + 1 < max_chars; ++i) {
                out[pos++] = s[i];
            }
        }
        p += len;
    }
    if (pos == 0) return 0;
    size_t slash = pos;
    while (slash > 0 && out[slash - 1] != u'\\') --slash;
    if (slash == 0) {
        out[0] = u'\\';
        out[1] = 0;
        return 1;
    }
    out[slash] = 0;
    return 1;
}

static EFI_STATUS try_load_candidate(
    EFI_BOOT_SERVICES* bs,
    EFI_HANDLE parent_handle,
    EFI_HANDLE dev_handle,
    const EFI_DEVICE_PATH_PROTOCOL* dev_dp,
    EFI_FILE_PROTOCOL* root,
    const CHAR16* path,
    EFI_HANDLE* out_child) {
    *out_child = NULL;
    EFI_DEVICE_PATH_PROTOCOL* full_dp = build_file_device_path(bs, dev_dp, path);
    if (!full_dp) return EFI_OUT_OF_RESOURCES;

    EFI_STATUS st = bs->LoadImage(0, parent_handle, full_dp, NULL, 0, out_child);
    if (!EFI_ERROR(st) && *out_child) {
        bs->FreePool(full_dp);
        return EFI_SUCCESS;
    }

    // Fallback for third-party UEFI filesystem drivers (e.g., Rufus UEFI:NTFS) where
    // SimpleFileSystem->Open succeeds even when firmware LoadImage(FilePath) fails.
    if (root && root->Open && root->Read && root->Close && root->GetPosition && root->SetPosition) {
        EFI_FILE_PROTOCOL* f = NULL;
        const CHAR16* rel = (path[0] == u'\\') ? (path + 1) : path;
        EFI_STATUS ost = root->Open(root, &f, path, EFI_FILE_MODE_READ, 0);
        if (EFI_ERROR(ost) || !f) {
            ost = root->Open(root, &f, rel, EFI_FILE_MODE_READ, 0);
        }
        if (!EFI_ERROR(ost) && f) {
            uint64_t fsize = 0;
            if (!EFI_ERROR(f->SetPosition(f, 0xFFFFFFFFFFFFFFFFULL)) &&
                !EFI_ERROR(f->GetPosition(f, &fsize)) &&
                !EFI_ERROR(f->SetPosition(f, 0ULL)) &&
                fsize >= 4096ULL && fsize <= (16ULL * 1024ULL * 1024ULL)) {
                uint8_t* buf = NULL;
                if (!EFI_ERROR(bs->AllocatePool(EfiLoaderData, (size_t)fsize, (void**)&buf)) && buf) {
                    size_t got = 0;
                    BOOLEAN read_ok = 1;
                    while (got < (size_t)fsize) {
                        UINTN chunk = (UINTN)((size_t)fsize - got);
                        if (EFI_ERROR(f->Read(f, &chunk, buf + got)) || chunk == 0) {
                            read_ok = 0;
                            break;
                        }
                        got += (size_t)chunk;
                    }
                    if (read_ok && got == (size_t)fsize) {
                        st = bs->LoadImage(0, parent_handle, full_dp, buf, (UINTN)fsize, out_child);
                        if (!EFI_ERROR(st) && *out_child) {
                            EFI_LOADED_IMAGE_PROTOCOL* cli = NULL;
                            if (!EFI_ERROR(bs->HandleProtocol(*out_child, &gEfiLoadedImageProtocolGuid, (void**)&cli)) &&
                                cli && !cli->DeviceHandle) {
                                cli->DeviceHandle = dev_handle;
                            }
                        }
                    }
                    bs->FreePool(buf);
                }
            }
            f->Close(f);
        }
    }

    bs->FreePool(full_dp);
    return (*out_child) ? EFI_SUCCESS : st;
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
        u7_puts(SystemTable, u"UefiSeven-Next v4.2.0 (Universal UEFI Class 3 Windows 7 Loader)\r\n");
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
        u7_puts(SystemTable, u"UefiSeven-Next v4.2.0\r\n");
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

    // Open volume once for SimpleFileSystem fallback (handles case-sensitive / third-party FS like Rufus UEFI:NTFS)
    EFI_FILE_PROTOCOL* root = NULL;
    {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* fs = NULL;
        if (!EFI_ERROR(bs->HandleProtocol(self_li->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (void**)&fs)) && fs) {
            (void)fs->OpenVolume(fs, &root);
        }
    }

    EFI_HANDLE child_handle = NULL;
    const CHAR16* loaded_path = NULL;
    CHAR16 sibling_buf[260];
    CHAR16 self_dir[200];
    if (extract_self_dir(self_li->FilePath, self_dir, sizeof(self_dir) / sizeof(self_dir[0]))) {
        static const CHAR16* kSiblingNames[] = {
            u"bootx64.original.efi",
            u"BOOTX64.ORIGINAL.EFI",
            u"bootmgfw.original.efi",
            u"BOOTMGFW.ORIGINAL.EFI"
        };
        size_t dir_len = 0;
        while (self_dir[dir_len]) ++dir_len;
        for (size_t i = 0; i < (sizeof(kSiblingNames) / sizeof(kSiblingNames[0])); ++i) {
            size_t nlen = 0;
            while (kSiblingNames[i][nlen]) ++nlen;
            if (dir_len + nlen + 1 >= (sizeof(sibling_buf) / sizeof(sibling_buf[0]))) continue;
            u7_memcpy(sibling_buf, self_dir, dir_len * sizeof(CHAR16));
            u7_memcpy(sibling_buf + dir_len, kSiblingNames[i], (nlen + 1) * sizeof(CHAR16));
            st = try_load_candidate(bs, ImageHandle, self_li->DeviceHandle, dev_dp, root, sibling_buf, &child_handle);
            if (!EFI_ERROR(st) && child_handle) {
                loaded_path = sibling_buf;
                break;
            }
        }
    }

    if (!child_handle) {
        static const CHAR16* kCandidates[] = {
            u"\\EFI\\Microsoft\\Boot\\bootmgfw.original.efi",
            u"\\efi\\microsoft\\boot\\bootmgfw.original.efi",
            u"\\EFI\\BOOT\\BOOTX64.ORIGINAL.EFI",
            u"\\EFI\\Boot\\bootx64.original.efi",
            u"\\efi\\Boot\\bootx64.original.efi",
            u"\\efi\\boot\\bootx64.original.efi"
        };
        for (size_t i = 0; i < (sizeof(kCandidates) / sizeof(kCandidates[0])); ++i) {
            st = try_load_candidate(bs, ImageHandle, self_li->DeviceHandle, dev_dp, root, kCandidates[i], &child_handle);
            if (!EFI_ERROR(st) && child_handle) {
                loaded_path = kCandidates[i];
                break;
            }
        }
    }
    if (root) root->Close(root);

    if (EFI_ERROR(st) || !child_handle) {
        report_fatal(SystemTable, &cfg, u"Could not load bootmgfw.original.efi / BOOTX64.ORIGINAL.EFI", st);
        return st;
    }
    if (cfg.verbose && loaded_path) {
        u7_puts(SystemTable, u"[BOOT] Loaded ");
        u7_puts(SystemTable, loaded_path);
        u7_puts(SystemTable, u"\r\n");
    }

    // 7. Install 4-stage runtime boot hook whenever platform needs universal UEFI Class 3 / modern CPU guards:
    //    - Pure UEFI GOP (U7_DISPLAY_UEFI_GOP_U7FB): bootvid.dll VGA guard + hal.dll SMP [reg+0x467] + IBRS 0x5D
    //    - Non-CSM UEFI with ibrs_patch=1: Win7 ESU IBRS 0x5D guard (0 bytes touched on 2011 RTM kernels)
    //    - Hyper-V Gen 2 / Hardware-Reduced ACPI: DynPart + acpi.sys EnterAcpi + hal.dll S5 PowerOff
    const BOOLEAN u7fb_display = (disp == U7_DISPLAY_UEFI_GOP_U7FB) ? 1 : 0;
    const BOOLEAN need_boot_hook =
        (in_hv && cfg.hyperv_patches) || u7fb_display ||
        (disp != U7_DISPLAY_NATIVE_VBIOS && cfg.ibrs_patch) ||
        acpi_rep.patched_fadt || acpi_rep.acpi_no_pm1a || cfg.crash_msr;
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
