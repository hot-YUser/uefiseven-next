#include "u7_modules.h"

static uint8_t acpi_sum(const void* data, size_t len) {
    const uint8_t* p = (const uint8_t*)data;
    uint8_t s = 0;
    for (size_t i = 0; i < len; ++i) s = (uint8_t)(s + p[i]);
    return s;
}

static void acpi_fix_checksum(ACPI_SDT_HEADER* hdr) {
    hdr->Checksum = 0;
    hdr->Checksum = (uint8_t)(0U - acpi_sum(hdr, hdr->Length));
}

static void* acpi_alloc_reclaim(EFI_BOOT_SERVICES* bs, size_t bytes) {
    const UINTN pages = (bytes + 4095U) / 4096U;
    EFI_PHYSICAL_ADDRESS addr = 0xFFFFFFFFULL; // prefer < 4 GiB for ACPI 1.0 RSDT compatibility
    if (EFI_ERROR(bs->AllocatePages(AllocateMaxAddress, EfiACPIReclaimMemory, pages, &addr))) {
        addr = 0;
        if (EFI_ERROR(bs->AllocatePages(AllocateAnyPages, EfiACPIReclaimMemory, pages, &addr))) {
            return NULL;
        }
    }
    u7_memset((void*)(uintptr_t)addr, 0, pages * 4096U);
    return (void*)(uintptr_t)addr;
}

static BOOLEAN backfill_gas_to_u32(const ACPI_GAS* gas, uint32_t* dst32, uint8_t* dst_len, uint8_t default_len) {
    if (*dst32 != 0) return 0;
    if (gas->AddressSpaceId != 1) return 0; // 1 = System I/O
    if (gas->Address == 0 || gas->Address > 0xFFFFFFFFULL) return 0;
    *dst32 = (uint32_t)gas->Address;
    if (dst_len && *dst_len == 0) {
        const uint8_t bytes = (gas->RegisterBitWidth >= 8) ? (uint8_t)(gas->RegisterBitWidth / 8) : default_len;
        *dst_len = bytes ? bytes : default_len;
    }
    return 1;
}

static BOOLEAN patch_dsdt_vmbus_hid(EFI_BOOT_SERVICES* bs, ACPI_FADT* fadt) {
    const uint64_t dsdt_addr = (fadt->X_Dsdt != 0) ? fadt->X_Dsdt : (uint64_t)fadt->Dsdt;
    if (dsdt_addr == 0) return 0;
    ACPI_SDT_HEADER* orig_dsdt = (ACPI_SDT_HEADER*)(uintptr_t)dsdt_addr;
    if (u7_memcmp(orig_dsdt->Signature, "DSDT", 4) != 0 || orig_dsdt->Length < sizeof(ACPI_SDT_HEADER) + 27U) {
        return 0;
    }

    // Hyper-V Gen 2 DSDT defines VMBS with _HID="MSFT1000" and _CID="VMBus".
    // Windows 7 acpi.sys does not prepend "ACPI\" to _CID strings, so wvmbus.inf / CriticalDeviceDatabase
    // (which match ACPI\VMBus) never bind. Swapping _HID and _CID keeps identical 27-byte AML length!
    static const uint8_t kFrom[27] = {
        0x08, '_', 'H', 'I', 'D', 0x0D, 'M', 'S', 'F', 'T', '1', '0', '0', '0', 0x00,
        0x08, '_', 'C', 'I', 'D', 0x0D, 'V', 'M', 'B', 'u', 's', 0x00
    };
    static const uint8_t kTo[27] = {
        0x08, '_', 'H', 'I', 'D', 0x0D, 'V', 'M', 'B', 'u', 's', 0x00,
        0x08, '_', 'C', 'I', 'D', 0x0D, 'M', 'S', 'F', 'T', '1', '0', '0', '0', 0x00
    };

    const uint8_t* bytes = (const uint8_t*)orig_dsdt;
    size_t match_off = (size_t)-1;
    for (size_t i = sizeof(ACPI_SDT_HEADER); i + sizeof(kFrom) <= orig_dsdt->Length; ++i) {
        if (bytes[i] == 0x08 && u7_memcmp(bytes + i, kFrom, sizeof(kFrom)) == 0) {
            match_off = i;
            break;
        }
    }
    if (match_off == (size_t)-1) return 0;

    ACPI_SDT_HEADER* new_dsdt = (ACPI_SDT_HEADER*)acpi_alloc_reclaim(bs, orig_dsdt->Length);
    if (!new_dsdt) return 0;
    u7_memcpy(new_dsdt, orig_dsdt, orig_dsdt->Length);
    u7_memcpy((uint8_t*)new_dsdt + match_off, kTo, sizeof(kTo));
    acpi_fix_checksum(new_dsdt);

    const uint64_t new_addr = (uint64_t)(uintptr_t)new_dsdt;
    fadt->X_Dsdt = new_addr;
    if (new_addr <= 0xFFFFFFFFULL) {
        fadt->Dsdt = (uint32_t)new_addr;
    }
    return 1;
}

// Parse DSDT AML `Name (_S5, Package (...) { slp_typ_a, ... })` to recover the platform's
// true S5 SLP_TYP value (0..7). Defaults to 5 (standard Hyper-V / PIIX4 / ICH S5 sleep type).
static uint8_t parse_dsdt_s5_slp_typ(const ACPI_FADT* fadt) {
    const uint64_t dsdt_addr = (fadt->X_Dsdt != 0) ? fadt->X_Dsdt : (uint64_t)fadt->Dsdt;
    if (dsdt_addr == 0) return 5U;
    const ACPI_SDT_HEADER* dsdt = (const ACPI_SDT_HEADER*)(uintptr_t)dsdt_addr;
    if (u7_memcmp(dsdt->Signature, "DSDT", 4) != 0 || dsdt->Length < sizeof(ACPI_SDT_HEADER) + 8U) {
        return 5U;
    }
    const uint8_t* p = (const uint8_t*)dsdt;
    const size_t len = dsdt->Length;
    for (size_t i = sizeof(ACPI_SDT_HEADER); i + 8U <= len; ++i) {
        if (p[i] == '_' && p[i + 1] == 'S' && p[i + 2] == '5' && p[i + 3] == '_' && p[i + 4] == 0x12U) {
            // Skip PackageOp (0x12) + PkgLength (1..4 bytes) + NumElements (1 byte)
            const uint8_t lead = p[i + 5];
            const size_t pkg_len_bytes = 1U + (size_t)((lead >> 6) & 3U);
            const size_t val_off = i + 5U + pkg_len_bytes + 1U;
            if (val_off + 2U <= len) {
                const uint8_t op = p[val_off];
                if (op == 0x00U) return 0U;                     // ZeroOp
                if (op == 0x01U) return 1U;                     // OneOp
                if (op == 0x0AU) return (uint8_t)(p[val_off + 1U] & 7U); // BytePrefix
                if (op == 0x0BU && val_off + 3U <= len) return (uint8_t)(p[val_off + 1U] & 7U);
            }
        }
    }
    return 5U;
}

static ACPI_U7FB_TABLE* build_u7fb_table(EFI_BOOT_SERVICES* bs, const U7_GOP_INFO* gop) {
    if (!gop || !gop->valid || gop->fb_base == 0 || gop->width == 0 || gop->height == 0) {
        return NULL;
    }
    ACPI_U7FB_TABLE* tbl = (ACPI_U7FB_TABLE*)acpi_alloc_reclaim(bs, sizeof(ACPI_U7FB_TABLE));
    if (!tbl) return NULL;
    u7_memcpy(tbl->Hdr.Signature, "U7FB", 4);
    tbl->Hdr.Length = (uint32_t)sizeof(ACPI_U7FB_TABLE);
    tbl->Hdr.Revision = 1U;
    u7_memcpy(tbl->Hdr.OemId, "U7NEXT", 6);
    u7_memcpy(tbl->Hdr.OemTableId, "UEFIGOP ", 8);
    tbl->Hdr.OemRevision = 1U;
    tbl->Hdr.CreatorId = 0x54584E37U; // "7NXT"
    tbl->Hdr.CreatorRevision = 0x00040000U;
    tbl->Version = 1U | ((gop->u7fb_flags & 0xFFFFU) << 16);
    tbl->PixelFormat = gop->pixel_format;
    tbl->FrameBufferBase = gop->fb_base;
    tbl->FrameBufferSize = gop->fb_size;
    tbl->Width = gop->width;
    tbl->Height = gop->height;
    tbl->PixelsPerScanLine = gop->pixels_per_scanline;
    acpi_fix_checksum(&tbl->Hdr);
    return tbl;
}

ACPI_PATCH_REPORT u7_patch_acpi_tables(
    EFI_SYSTEM_TABLE* st, BOOLEAN force_madt, const U7_GOP_INFO* gop_for_u7fb) {
    ACPI_PATCH_REPORT rep;
    u7_memset(&rep, 0, sizeof(rep));

    EFI_BOOT_SERVICES* bs = st->BootServices;
    ACPI_RSDP* orig_rsdp = NULL;
    BOOLEAN is_acpi20 = 0;

    for (UINTN i = 0; i < st->NumberOfTableEntries; ++i) {
        if (u7_guid_eq(&st->ConfigurationTable[i].VendorGuid, &gEfiAcpi20TableGuid)) {
            orig_rsdp = (ACPI_RSDP*)st->ConfigurationTable[i].VendorTable;
            is_acpi20 = 1;
            break;
        }
    }
    if (!orig_rsdp) {
        for (UINTN i = 0; i < st->NumberOfTableEntries; ++i) {
            if (u7_guid_eq(&st->ConfigurationTable[i].VendorGuid, &gEfiAcpi10TableGuid)) {
                orig_rsdp = (ACPI_RSDP*)st->ConfigurationTable[i].VendorTable;
                break;
            }
        }
    }
    if (!orig_rsdp || u7_memcmp(orig_rsdp->Signature, "RSD PTR ", 8) != 0) {
        return rep;
    }
    if (orig_rsdp->Revision < 2 || orig_rsdp->XsdtAddress == 0) {
        return rep;
    }

    ACPI_SDT_HEADER* orig_xsdt = (ACPI_SDT_HEADER*)(uintptr_t)orig_rsdp->XsdtAddress;
    if (u7_memcmp(orig_xsdt->Signature, "XSDT", 4) != 0 || orig_xsdt->Length < sizeof(ACPI_SDT_HEADER)) {
        return rep;
    }

    const size_t orig_count = (orig_xsdt->Length - sizeof(ACPI_SDT_HEADER)) / sizeof(uint64_t);
    const uint64_t* orig_entries = (const uint64_t*)((const uint8_t*)orig_xsdt + sizeof(ACPI_SDT_HEADER));

    // Check if an existing U7FB slot is already present (re-entrancy safety)
    size_t existing_u7fb_idx = (size_t)-1;
    for (size_t i = 0; i < orig_count; ++i) {
        const ACPI_SDT_HEADER* tbl = (const ACPI_SDT_HEADER*)(uintptr_t)orig_entries[i];
        if (tbl && u7_memcmp(tbl->Signature, "U7FB", 4) == 0) {
            existing_u7fb_idx = i;
            break;
        }
    }

    ACPI_U7FB_TABLE* u7fb = build_u7fb_table(bs, gop_for_u7fb);
    const BOOLEAN append_u7fb = (u7fb != NULL && existing_u7fb_idx == (size_t)-1);
    const size_t new_xsdt_len = orig_xsdt->Length + (append_u7fb ? sizeof(uint64_t) : 0U);

    ACPI_SDT_HEADER* new_xsdt = (ACPI_SDT_HEADER*)acpi_alloc_reclaim(bs, new_xsdt_len);
    if (!new_xsdt) {
        return rep;
    }
    u7_memcpy(new_xsdt, orig_xsdt, orig_xsdt->Length);
    new_xsdt->Length = (uint32_t)new_xsdt_len;
    uint64_t* new_entries = (uint64_t*)((uint8_t*)new_xsdt + sizeof(ACPI_SDT_HEADER));

    for (size_t i = 0; i < orig_count; ++i) {
        ACPI_SDT_HEADER* tbl = (ACPI_SDT_HEADER*)(uintptr_t)orig_entries[i];
        if (!tbl || tbl->Length < sizeof(ACPI_SDT_HEADER)) continue;

        if (u7_memcmp(tbl->Signature, "APIC", 4) == 0 && tbl->Length >= sizeof(ACPI_MADT)) {
            ACPI_MADT* orig_madt = (ACPI_MADT*)tbl;
            rep.madt_flags_before = orig_madt->Flags;
            rep.madt_flags_after = orig_madt->Flags;
            if ((orig_madt->Flags & 1U) == 0 || force_madt) {
                ACPI_MADT* copy = (ACPI_MADT*)acpi_alloc_reclaim(bs, tbl->Length);
                if (copy) {
                    u7_memcpy(copy, orig_madt, tbl->Length);
                    copy->Flags |= 1U; // PCAT_COMPAT
                    acpi_fix_checksum(&copy->Hdr);
                    new_entries[i] = (uint64_t)(uintptr_t)copy;
                    rep.patched_madt = 1;
                    rep.madt_flags_after = copy->Flags;
                }
            }
        } else if (u7_memcmp(tbl->Signature, "FACP", 4) == 0 && tbl->Length >= sizeof(ACPI_FADT)) {
            ACPI_FADT* orig_fadt = (ACPI_FADT*)tbl;
            rep.pm_tmr_before = orig_fadt->PmTmrBlk;
            rep.pm1a_cnt_before = orig_fadt->Pm1aCntBlk;
            rep.pm_tmr_after = orig_fadt->PmTmrBlk;
            rep.pm1a_cnt_after = orig_fadt->Pm1aCntBlk;

            ACPI_FADT* copy = (ACPI_FADT*)acpi_alloc_reclaim(bs, tbl->Length);
            if (copy) {
                u7_memcpy(copy, orig_fadt, tbl->Length);
                BOOLEAN changed = 0;
                changed |= backfill_gas_to_u32(&copy->X_Pm1aEvtBlk, &copy->Pm1aEvtBlk, &copy->Pm1EvtLen, 4);
                changed |= backfill_gas_to_u32(&copy->X_Pm1bEvtBlk, &copy->Pm1bEvtBlk, NULL, 4);
                changed |= backfill_gas_to_u32(&copy->X_Pm1aCntBlk, &copy->Pm1aCntBlk, &copy->Pm1CntLen, 2);
                changed |= backfill_gas_to_u32(&copy->X_Pm1bCntBlk, &copy->Pm1bCntBlk, NULL, 2);
                changed |= backfill_gas_to_u32(&copy->X_Pm2CntBlk, &copy->Pm2CntBlk, &copy->Pm2CntLen, 1);
                changed |= backfill_gas_to_u32(&copy->X_PmTmrBlk,   &copy->PmTmrBlk,   &copy->PmTmrLen,  4);
                changed |= backfill_gas_to_u32(&copy->X_Gpe0Blk,    &copy->Gpe0Blk,    &copy->Gpe0BlkLen, 0);
                changed |= backfill_gas_to_u32(&copy->X_Gpe1Blk,    &copy->Gpe1Blk,    &copy->Gpe1BlkLen, 0);
                if (copy->Dsdt == 0 && copy->X_Dsdt != 0 && copy->X_Dsdt <= 0xFFFFFFFFULL) {
                    copy->Dsdt = (uint32_t)copy->X_Dsdt;
                    changed = 1;
                }
                if (patch_dsdt_vmbus_hid(bs, copy)) {
                    rep.patched_dsdt = 1;
                    changed = 1;
                }
                // Detect Hardware-Reduced ACPI (ACPI 5.0+ FADT Flags bit 20) or missing PM1a_CNT_BLK
                // (both Hyper-V Gen 2 and modern bare-metal UEFI Class 3 S0ix/Reduced-HW platforms)
                if (((copy->Flags & (1U << 20)) != 0U) ||
                    (copy->Pm1aCntBlk == 0U && copy->X_Pm1aCntBlk.Address == 0ULL)) {
                    rep.acpi_no_pm1a = 1;
                }
                // Extract ACPI 5.0+ SLEEP_CONTROL_REG (FADT offset 0xF4, 12-byte GAS) + DSDT \_S5
                // for clean S5 hardware power-off on Hyper-V Gen 2 / Hardware-Reduced UEFI platforms.
                rep.s5_slp_typ = parse_dsdt_s5_slp_typ(copy);
                if (tbl->Length >= 0x100U) {
                    ACPI_GAS sleep_ctrl;
                    u7_memcpy(&sleep_ctrl, (const uint8_t*)copy + 0xF4U, sizeof(sleep_ctrl));
                    if (sleep_ctrl.AddressSpaceId == 1U &&
                        sleep_ctrl.Address > 0ULL && sleep_ctrl.Address <= 0xFFFFULL) {
                        rep.sleep_ctrl_port = (uint16_t)sleep_ctrl.Address;
                    }
                }
                if (rep.sleep_ctrl_port == 0U && copy->Pm1aCntBlk > 0U && copy->Pm1aCntBlk <= 0xFFFEU) {
                    rep.sleep_ctrl_port = (uint16_t)(copy->Pm1aCntBlk + 1U);
                }
                if (changed) {
                    acpi_fix_checksum(&copy->Hdr);
                    new_entries[i] = (uint64_t)(uintptr_t)copy;
                    rep.patched_fadt = 1;
                    rep.pm_tmr_after = copy->PmTmrBlk;
                    rep.pm1a_cnt_after = copy->Pm1aCntBlk;
                }
            }
        }
    }

    if (u7fb) {
        if (append_u7fb) {
            new_entries[orig_count] = (uint64_t)(uintptr_t)u7fb;
        } else {
            new_entries[existing_u7fb_idx] = (uint64_t)(uintptr_t)u7fb;
        }
        rep.installed_u7fb = 1;
    }

    if (!rep.patched_madt && !rep.patched_fadt && !rep.patched_dsdt && !rep.installed_u7fb) {
        return rep;
    }

    acpi_fix_checksum(new_xsdt);
    const size_t new_count = orig_count + (append_u7fb ? 1U : 0U);

    // Also update RSDT if present and below 4 GiB
    uint32_t new_rsdt_addr = orig_rsdp->RsdtAddress;
    if (orig_rsdp->RsdtAddress != 0) {
        ACPI_SDT_HEADER* orig_rsdt = (ACPI_SDT_HEADER*)(uintptr_t)orig_rsdp->RsdtAddress;
        if (u7_memcmp(orig_rsdt->Signature, "RSDT", 4) == 0 && orig_rsdt->Length >= sizeof(ACPI_SDT_HEADER)) {
            const size_t orig_rcnt = (orig_rsdt->Length - sizeof(ACPI_SDT_HEADER)) / sizeof(uint32_t);
            const BOOLEAN append_rsdt_u7fb =
                (append_u7fb && (uint64_t)(uintptr_t)u7fb <= 0xFFFFFFFFULL);
            const size_t new_rsdt_len = orig_rsdt->Length + (append_rsdt_u7fb ? sizeof(uint32_t) : 0U);
            ACPI_SDT_HEADER* new_rsdt = (ACPI_SDT_HEADER*)acpi_alloc_reclaim(bs, new_rsdt_len);
            if (new_rsdt && (uint64_t)(uintptr_t)new_rsdt <= 0xFFFFFFFFULL) {
                u7_memcpy(new_rsdt, orig_rsdt, orig_rsdt->Length);
                new_rsdt->Length = (uint32_t)new_rsdt_len;
                uint32_t* rentries = (uint32_t*)((uint8_t*)new_rsdt + sizeof(ACPI_SDT_HEADER));
                for (size_t i = 0; i < orig_rcnt && i < orig_count; ++i) {
                    if (new_entries[i] <= 0xFFFFFFFFULL) {
                        rentries[i] = (uint32_t)new_entries[i];
                    }
                }
                if (append_rsdt_u7fb) {
                    rentries[orig_rcnt] = (uint32_t)(uintptr_t)u7fb;
                }
                (void)new_count;
                acpi_fix_checksum(new_rsdt);
                new_rsdt_addr = (uint32_t)(uintptr_t)new_rsdt;
            }
        }
    }

    const size_t rsdp_len = (orig_rsdp->Length >= sizeof(ACPI_RSDP)) ? orig_rsdp->Length : sizeof(ACPI_RSDP);
    ACPI_RSDP* new_rsdp = (ACPI_RSDP*)acpi_alloc_reclaim(bs, rsdp_len);
    if (!new_rsdp) {
        return rep;
    }
    u7_memcpy(new_rsdp, orig_rsdp, rsdp_len);
    new_rsdp->RsdtAddress = new_rsdt_addr;
    new_rsdp->XsdtAddress = (uint64_t)(uintptr_t)new_xsdt;
    new_rsdp->Checksum = 0;
    new_rsdp->Checksum = (uint8_t)(0U - acpi_sum(new_rsdp, 20));
    new_rsdp->ExtendedChecksum = 0;
    new_rsdp->ExtendedChecksum = (uint8_t)(0U - acpi_sum(new_rsdp, new_rsdp->Length));

    if (is_acpi20) {
        bs->InstallConfigurationTable(&gEfiAcpi20TableGuid, new_rsdp);
    }
    for (UINTN i = 0; i < st->NumberOfTableEntries; ++i) {
        if (u7_guid_eq(&st->ConfigurationTable[i].VendorGuid, &gEfiAcpi10TableGuid)) {
            bs->InstallConfigurationTable(&gEfiAcpi10TableGuid, new_rsdp);
            break;
        }
    }
    return rep;
}
