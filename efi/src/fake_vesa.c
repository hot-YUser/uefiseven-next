#include "u7_modules.h"
#include <intrin.h>

// Exact VBE 3.0 structures matching manatails/uefiseven 1.30 layout at 0xC0000:
//   0xC000:0000 .. 0xC000:00FF : VBE_INFO (256 bytes: 34B base + 222B inline strings/mode list)
//   0xC000:0100 .. 0xC000:01FF : VBE_MODE_INFO (256 bytes, mode 0x00F1 / 0x40F1, 1024x768x32 LFB)
//   0xC000:0200 .. 0xC000:029C : 16-bit real-mode INT 10h handler (157 bytes)

#pragma pack(push, 1)
typedef struct {
    char     Signature[4];        // 0x00: "VESA"
    uint16_t VesaVersion;         // 0x04: 0x0300
    uint32_t OemNameAddress;      // 0x06: seg:off (0xC000:off)
    uint32_t Capabilities;        // 0x0A: BIT0 (8-bit DAC)
    uint32_t ModeListAddress;     // 0x0E: seg:off -> { 0x00F1, 0xFFFF }
    uint16_t VideoMem64K;         // 0x12: VRAM in 64KB blocks
    uint16_t OemSoftwareVersion;  // 0x14
    uint32_t VendorNameAddress;   // 0x16
    uint32_t ProductNameAddress;  // 0x1A
    uint32_t ProductRevAddress;   // 0x1E
    uint8_t  Buffer[222];         // 0x22..0xFF: inline strings & mode list
} VBE_INFO_256;

typedef struct {
    uint16_t ModeAttributes;      // 0x00: 0x00FB (LFB, no windowed, NOT VGA-compatible, graphics, color, VBE1.2+, supported)
    uint8_t  WinAAttributes;      // 0x02: 0 (windowing disabled)
    uint8_t  WinBAttributes;      // 0x03: 0
    uint16_t WinGranularity;      // 0x04: 0
    uint16_t WinSize;             // 0x06: 0
    uint16_t WinASegment;         // 0x08: 0 (LFB only)
    uint16_t WinBSegment;         // 0x0A: 0
    uint32_t WinFuncPtr;          // 0x0C: 0
    uint16_t BytesPerScanLine;    // 0x10: PixelsPerScanLine * 4
    uint16_t XResolution;         // 0x12: 1024
    uint16_t YResolution;         // 0x14: 768
    uint8_t  XCharSize;           // 0x16: 8
    uint8_t  YCharSize;           // 0x17: 16
    uint8_t  NumberOfPlanes;      // 0x18: 1
    uint8_t  BitsPerPixel;        // 0x19: 32
    uint8_t  NumberOfBanks;       // 0x1A: 1
    uint8_t  MemoryModel;         // 0x1B: 6 (Direct Color)
    uint8_t  BankSize;            // 0x1C: 0
    uint8_t  NumberOfImagePages;  // 0x1D: 0 (number of image pages minus one!)
    uint8_t  Vbe3;                // 0x1E: 1 (reserved, always 1 for VBE 3.0)
    uint8_t  RedMaskSize;         // 0x1F: 8
    uint8_t  RedFieldPosition;    // 0x20
    uint8_t  GreenMaskSize;       // 0x21: 8
    uint8_t  GreenFieldPosition;  // 0x22: 8
    uint8_t  BlueMaskSize;        // 0x23: 8
    uint8_t  BlueFieldPosition;   // 0x24
    uint8_t  RsvdMaskSize;        // 0x25: 8
    uint8_t  RsvdFieldPosition;   // 0x26: 24
    uint8_t  DirectColorModeInfo; // 0x27: 2 (alpha/reserved bit usable)
    uint32_t PhysBasePtr;         // 0x28: 32-bit LFB physical address
    uint32_t OffScreenMemOffset;  // 0x2C: 0
    uint16_t OffScreenMemSize;    // 0x30: 0
    uint16_t LinBytesPerScanLine; // 0x32: PixelsPerScanLine * 4
    uint8_t  BnkNumberOfImagePages; // 0x34: 0
    uint8_t  LinNumberOfImagePages; // 0x35: 0
    uint8_t  LinRedMaskSize;      // 0x36: 8
    uint8_t  LinRedFieldPosition; // 0x37
    uint8_t  LinGreenMaskSize;    // 0x38: 8
    uint8_t  LinGreenFieldPosition; // 0x39: 8
    uint8_t  LinBlueMaskSize;     // 0x3A: 8
    uint8_t  LinBlueFieldPosition;// 0x3B
    uint8_t  LinRsvdMaskSize;     // 0x3C: 8
    uint8_t  LinRsvdFieldPosition;// 0x3D: 24
    uint32_t MaxPixelClock;       // 0x3E: 0
    uint8_t  Reserved4[190];      // 0x42..0xFF
} VBE_MODE_INFO_256;
#pragma pack(pop)

_Static_assert(sizeof(VBE_INFO_256) == 256, "VBE_INFO_256 must be 256 bytes");
_Static_assert(sizeof(VBE_MODE_INFO_256) == 256, "VBE_MODE_INFO_256 must be 256 bytes");
_Static_assert(offsetof(VBE_MODE_INFO_256, PhysBasePtr) == 0x28, "VBE PhysBasePtr offset");
_Static_assert(offsetof(VBE_MODE_INFO_256, LinBytesPerScanLine) == 0x32, "VBE LinBytesPerScanLine offset");

// Verified 16-bit real-mode INT 10h VBE 3.0 handler placed at C000:0200 (157 bytes).
// - AX=0x4F00: copies 256 bytes CS:0000 -> ES:DI, returns AX=0x004F
// - AX=0x4F01: accepts (CX & 0xBFFF) == 0x00F1 -> copies 256 bytes CS:0100 -> ES:DI, else AX=0x014F
// - AX=0x4F02: accepts (BX & 0x7FFF) == 0x40F1 -> AX=0x004F, else AX=0x014F
// - AX=0x4F03: returns BX=0x40F1, AX=0x004F
// - AX=0x4F10 / 0x4F15 / unknown VBE: returns AX=0x014F (unsupported, never hangs)
// - AH=0x00: AL=0x03 -> AL=0x30, AL=0x12 -> AL=0x20 (legacy Win7 vga.sys check)
// - AH=0x0F: returns AX=0x5003, BH=0
static const uint8_t kRealModeInt10Handler[] = {
    // 0200: Entry
    0x3D, 0x00, 0x4F,                         // cmp ax, 0x4F00
    0x74, 0x31,                               // je  GetInfo (0236)
    0x3D, 0x01, 0x4F,                         // cmp ax, 0x4F01
    0x74, 0x43,                               // je  GetModeInfo (024D)
    0x3D, 0x02, 0x4F,                         // cmp ax, 0x4F02
    0x74, 0x66,                               // je  SetMode (0275)
    0x3D, 0x03, 0x4F,                         // cmp ax, 0x4F03
    0x74, 0x6F,                               // je  GetMode (0283)
    0x3D, 0x10, 0x4F,                         // cmp ax, 0x4F10
    0x74, 0x19,                               // je  Unsupported (0232)
    0x3D, 0x15, 0x4F,                         // cmp ax, 0x4F15
    0x74, 0x14,                               // je  Unsupported (0232)
    0x80, 0xFC, 0x00,                         // cmp ah, 0x00
    0x74, 0x65,                               // je  SetModeLegacy (0288)
    0x80, 0xFC, 0x0F,                         // cmp ah, 0x0F
    0x74, 0x6F,                               // je  GetModeLegacy (0297)
    0x80, 0xFC, 0x4F,                         // cmp ah, 0x4F
    0x74, 0x05,                               // je  Unsupported (0232)
    0xCF,                                     // iret

    // 022E: Success
    0xB8, 0x4F, 0x00,                         // mov ax, 0x004F
    0xCF,                                     // iret

    // 0232: Unsupported
    0xB8, 0x4F, 0x01,                         // mov ax, 0x014F
    0xCF,                                     // iret

    // 0236: GetInfo (256B CS:0000 -> ES:DI)
    0x06, 0x57, 0x1E, 0x56, 0x51,             // push es, di, ds, si, cx
    0x0E, 0x1F,                               // push cs; pop ds
    0xBE, 0x00, 0x00,                         // mov si, 0x0000
    0xB9, 0x00, 0x01,                         // mov cx, 0x0100
    0xFC, 0xF3, 0xA4,                         // cld; rep movsb
    0x59, 0x5E, 0x1F, 0x5F, 0x07,             // pop cx, si, ds, di, es
    0xEB, 0xE1,                               // jmp Success (022E)

    // 024D: GetModeInfo (256B CS:0100 -> ES:DI if mode 0x00F1)
    0x06, 0x57, 0x1E, 0x56, 0x51,             // push es, di, ds, si, cx
    0x81, 0xE1, 0xFF, 0xBF,                   // and cx, 0xBFFF
    0x81, 0xF9, 0xF1, 0x00,                   // cmp cx, 0x00F1
    0x74, 0x07,                               // je  GetModeInfoOk (0263)
    0x59, 0x5E, 0x1F, 0x5F, 0x07,             // pop cx, si, ds, di, es
    0xEB, 0xCF,                               // jmp Unsupported (0232)

    // 0263: GetModeInfoOk
    0x0E, 0x1F,                               // push cs; pop ds
    0xBE, 0x00, 0x01,                         // mov si, 0x0100
    0xB9, 0x00, 0x01,                         // mov cx, 0x0100
    0xFC, 0xF3, 0xA4,                         // cld; rep movsb
    0x59, 0x5E, 0x1F, 0x5F, 0x07,             // pop cx, si, ds, di, es
    0xEB, 0xB9,                               // jmp Success (022E)

    // 0275: SetMode (accept BX=0x40F1 or 0xC0F1)
    0x53,                                     // push bx
    0x81, 0xE3, 0xFF, 0x7F,                   // and bx, 0x7FFF
    0x81, 0xFB, 0xF1, 0x40,                   // cmp bx, 0x40F1
    0x5B,                                     // pop bx (preserves ZF)
    0x74, 0xAD,                               // je  Success (022E)
    0xEB, 0xAF,                               // jmp Unsupported (0232)

    // 0283: GetMode
    0xBB, 0xF1, 0x40,                         // mov bx, 0x40F1
    0xEB, 0xA6,                               // jmp Success (022E)

    // 0288: SetModeLegacy
    0x3C, 0x03,                               // cmp al, 0x03
    0x74, 0x05,                               // je  Legacy03 (0291)
    0x3C, 0x12,                               // cmp al, 0x12
    0x74, 0x04,                               // je  Legacy12 (0294)
    0xCF,                                     // iret
    // 0291: Legacy03
    0xB0, 0x30,                               // mov al, 0x30
    0xCF,                                     // iret
    // 0294: Legacy12
    0xB0, 0x20,                               // mov al, 0x20
    0xCF,                                     // iret

    // 0297: GetModeLegacy
    0xB8, 0x03, 0x50,                         // mov ax, 0x5003
    0x30, 0xFF,                               // xor bh, bh
    0xCF                                      // iret
};

static BOOLEAN is_int10h_handler_defined(void) {
    const volatile uint16_t* ivt10 = (const volatile uint16_t*)(uintptr_t)0x00000040ULL;
    const uint32_t off = ivt10[0];
    const uint32_t seg = ivt10[1];
    const uint32_t linear = (seg << 4) + off;
    if (linear < 0xC0000U || linear >= 0xD0000U) return 0;
    const uint8_t op = *(const volatile uint8_t*)(uintptr_t)linear;
    return (op != 0xFFU && op != 0x00U);
}

static BOOLEAN probe_writable_u8(uintptr_t addr) {
    volatile uint8_t* p = (volatile uint8_t*)addr;
    const uint8_t orig = *p;
    const uint8_t test = (uint8_t)(orig + 1U);
    *p = test;
    const uint8_t readback = *p;
    *p = orig;
    return readback == test;
}

static BOOLEAN mtrr_fixed_supported(void) {
    int regs[4] = {0, 0, 0, 0};
    __cpuid(regs, 1);
    if ((regs[3] & (1 << 12)) == 0) return 0; // CPUID.01H:EDX[12] = MTRR
    const uint64_t cap = __readmsr(0xFEU);    // IA32_MTRRCAP
    if ((cap & (1ULL << 8)) == 0) return 0;   // bit 8 = FIX (fixed-range MTRRs)
    const uint64_t def = __readmsr(0x2FFU);   // IA32_MTRR_DEF_TYPE
    return (def & (1ULL << 11)) != 0;         // bit 11 = E (MTRRs enabled)
}

static void write_c0000_fixed_mtrr(uint64_t val_c0000, uint64_t val_c8000) {
    _disable();
    const uint64_t cr0 = __readcr0();
    __writecr0((cr0 | (1ULL << 30)) & ~(1ULL << 29)); // CD=1, NW=0
    __wbinvd();
    const uint64_t def = __readmsr(0x2FFU);
    __writemsr(0x2FFU, def & ~(1ULL << 11));          // disable MTRR
    __writemsr(0x268U, val_c0000);                    // IA32_MTRR_FIX4K_C0000
    __writemsr(0x269U, val_c8000);                    // IA32_MTRR_FIX4K_C8000
    __wbinvd();
    __writemsr(0x2FFU, def | (1ULL << 11) | (1ULL << 10)); // re-enable MTRR + Fixed
    __writecr0(cr0);
    _enable();
}

typedef enum {
    UNLOCK_NONE = 0,
    UNLOCK_ALREADY_WRITABLE = 1,
    UNLOCK_LEGACY_REGION_V1 = 2,
    UNLOCK_LEGACY_REGION_V2 = 3,
    UNLOCK_FIXED_MTRR = 4
} C0000_UNLOCK_METHOD;

static void sanitize_broken_ivt10(void) {
    // When falling back to ACPI U7FB on bare-metal without a working INT 10h handler,
    // NEVER leave IVT[0x10] pointing at 0000:0000 (Win7 hal!x86BiosCall executes 00 00
    // at 0000:0000 in an infinite 100% CPU spinloop on real PCIe GPU machines).
    // Install a 5-byte safe real-mode stub at 0000:0600 (`mov ax, 0x014F; stc; iret`)
    // inside Page 0 so any legacy INT 10h returns "unsupported" cleanly in nanoseconds.
    if (!is_int10h_handler_defined() &&
        probe_writable_u8(0x00000040ULL) &&
        probe_writable_u8(0x00000600ULL)) {
        static const uint8_t kSafeInt10Stub[5] = {
            0xB8, 0x4F, 0x01, // mov ax, 0x014F (VBE unsupported)
            0xF9,             // stc
            0xCF              // iret
        };
        u7_memcpy((void*)(uintptr_t)0x00000600ULL, kSafeInt10Stub, sizeof(kSafeInt10Stub));
        volatile uint16_t* ivt10 = (volatile uint16_t*)(uintptr_t)0x00000040ULL;
        ivt10[0] = 0x0600U;
        ivt10[1] = 0x0000U;
    }
}

U7_DISPLAY_STRATEGY u7_setup_display_strategy(
    EFI_SYSTEM_TABLE* st, const U7_CONFIG* cfg, U7_GOP_INFO* gop, BOOLEAN in_hyperv, BOOLEAN ivt_claimed) {
    (void)ivt_claimed;
    if (!gop || !gop->valid) {
        return U7_DISPLAY_NONE;
    }

    // Hyper-V Gen 2 or explicit force_u7fb=1 -> use pure read-only ACPI U7FB GOP handoff
    if (in_hyperv || cfg->force_u7fb) {
        if (!in_hyperv) sanitize_broken_ivt10();
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    // Bare-metal / VMware / QEMU: first prefer native 1024x768 GOP mode for Windows 7 compatibility
    const BOOLEAN is_1024x768 = u7_switch_gop_mode(st, 1024U, 768U, gop);

    // Respect existing CSM VBIOS on bare-metal unless force_fakevesa=1 is requested.
    if (!cfg->force_fakevesa && is_int10h_handler_defined()) {
        return U7_DISPLAY_NATIVE_VBIOS;
    }

    // 32-bit VBE PhysBasePtr cannot address framebuffers >= 4 GiB (Above 4G Decoding / ReBAR)
    // or non-RGBX/BGRX pixel formats -> fall back seamlessly to 64-bit ACPI U7FB + u7gop.sys!
    if (gop->fb_base > 0xFFFFFFFFULL || gop->pixel_format > 1U) {
        sanitize_broken_ivt10();
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    // Attempt all 3 standard methods to unlock 0xC0000..0xCFFFF (exact manatails/uefiseven parity):
    //   1) Already writable RAM
    //   2) EFI_LEGACY_REGION_PROTOCOL (v1)
    //   3) EFI_LEGACY_REGION2_PROTOCOL (v2)
    //   4) Fixed MTRR (IA32_MTRR_FIX4K_C0000/C8000 -> UC)
    C0000_UNLOCK_METHOD unlock = UNLOCK_NONE;
    EFI_LEGACY_REGION_PROTOCOL*  lr1 = NULL;
    EFI_LEGACY_REGION2_PROTOCOL* lr2 = NULL;
    uint32_t gran = 0;
    uint64_t saved_mtrr_c0 = 0, saved_mtrr_c8 = 0;

    if (probe_writable_u8(0x000C0000ULL)) {
        unlock = UNLOCK_ALREADY_WRITABLE;
    }
    if (unlock == UNLOCK_NONE && st && st->BootServices &&
        !EFI_ERROR(st->BootServices->LocateProtocol(&gEfiLegacyRegionProtocolGuid, NULL, (void**)&lr1)) &&
        lr1 && lr1->UnLock) {
        lr1->UnLock(lr1, 0xC0000U, 0x10000U, &gran);
        if (probe_writable_u8(0x000C0000ULL)) {
            unlock = UNLOCK_LEGACY_REGION_V1;
        }
    }
    if (unlock == UNLOCK_NONE && st && st->BootServices &&
        !EFI_ERROR(st->BootServices->LocateProtocol(&gEfiLegacyRegion2ProtocolGuid, NULL, (void**)&lr2)) &&
        lr2 && lr2->UnLock) {
        lr2->UnLock(lr2, 0xC0000U, 0x10000U, &gran);
        if (probe_writable_u8(0x000C0000ULL)) {
            unlock = UNLOCK_LEGACY_REGION_V2;
        }
    }
    if (unlock == UNLOCK_NONE && mtrr_fixed_supported()) {
        saved_mtrr_c0 = __readmsr(0x268U);
        saved_mtrr_c8 = __readmsr(0x269U);
        write_c0000_fixed_mtrr(0x0000000000000000ULL, 0x0000000000000000ULL); // CacheUncacheable
        if (probe_writable_u8(0x000C0000ULL)) {
            unlock = UNLOCK_FIXED_MTRR;
        } else {
            // Hardware PAM lock ignored MTRR: restore original MSRs cleanly
            write_c0000_fixed_mtrr(saved_mtrr_c0, saved_mtrr_c8);
        }
    }

    if (unlock == UNLOCK_NONE || !probe_writable_u8(0x00000040ULL)) {
        if (unlock == UNLOCK_LEGACY_REGION_V1 && lr1 && lr1->Lock) {
            lr1->Lock(lr1, 0xC0000U, 0x10000U, &gran);
        } else if (unlock == UNLOCK_LEGACY_REGION_V2 && lr2 && lr2->Lock) {
            lr2->Lock(lr2, 0xC0000U, 0x10000U, &gran);
        } else if (unlock == UNLOCK_FIXED_MTRR) {
            write_c0000_fixed_mtrr(saved_mtrr_c0, saved_mtrr_c8);
        }
        sanitize_broken_ivt10();
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    // If the monitor did not list a native 1024x768 GOP mode (very common on 16:9 eDP/HDMI panels),
    // apply manatails/uefiseven's ForceVideoModeHack so winload.efi and vga.sys share an exact
    // 1024x768 geometry with the real hardware PixelsPerScanLine stride (eliminates top red bar!).
    if (!is_1024x768) {
        u7_force_gop_mode_hack(st, 1024U, 768U, gop);
    }

    // Check 32-bit physical address & 16-bit stride safety after any mode update
    const uint64_t stride64 = (uint64_t)gop->pixels_per_scanline * 4ULL;
    if (gop->fb_base > 0xFFFFFFFFULL || stride64 == 0 || stride64 > 0xFFFFULL) {
        if (unlock == UNLOCK_LEGACY_REGION_V1 && lr1 && lr1->Lock) {
            lr1->Lock(lr1, 0xC0000U, 0x10000U, &gran);
        } else if (unlock == UNLOCK_LEGACY_REGION_V2 && lr2 && lr2->Lock) {
            lr2->Lock(lr2, 0xC0000U, 0x10000U, &gran);
        } else if (unlock == UNLOCK_FIXED_MTRR) {
            write_c0000_fixed_mtrr(saved_mtrr_c0, saved_mtrr_c8);
        }
        sanitize_broken_ivt10();
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    uint8_t* rom = (uint8_t*)(uintptr_t)0x000C0000ULL;
    u7_memset(rom, 0, 0x1000U);

    // 0xC000:0000 (256B): VBE_INFO_256
    VBE_INFO_256* vi = (VBE_INFO_256*)rom;
    vi->Signature[0] = 'V';
    vi->Signature[1] = 'E';
    vi->Signature[2] = 'S';
    vi->Signature[3] = 'A';
    vi->VesaVersion = 0x0300U;
    vi->Capabilities = 0x00000001U; // 8-bit DAC width

    uint8_t* cur = vi->Buffer;
    static const char kVendor[]  = "UefiSeven-Next";
    static const char kProduct[] = "UEFI GOP VBE3 Shim";
    static const char kRev[]     = "3.0";

    vi->OemNameAddress = 0xC0000000U | (uint16_t)(uintptr_t)(cur - rom);
    u7_memcpy(cur, kVendor, sizeof(kVendor));
    cur += sizeof(kVendor);

    vi->ModeListAddress = 0xC0000000U | (uint16_t)(uintptr_t)(cur - rom);
    {
        const uint16_t modes[2] = { 0x00F1U, 0xFFFFU };
        u7_memcpy(cur, modes, sizeof(modes));
        cur += sizeof(modes);
    }

    uint64_t blocks64k = (gop->fb_size + 65535ULL) / 65536ULL;
    if (blocks64k == 0) blocks64k = 64;
    if (blocks64k > 0xFFFFULL) blocks64k = 0xFFFFULL;
    vi->VideoMem64K = (uint16_t)blocks64k;
    vi->OemSoftwareVersion = 0x0000U;

    vi->VendorNameAddress = 0xC0000000U | (uint16_t)(uintptr_t)(cur - rom);
    u7_memcpy(cur, kVendor, sizeof(kVendor));
    cur += sizeof(kVendor);

    vi->ProductNameAddress = 0xC0000000U | (uint16_t)(uintptr_t)(cur - rom);
    u7_memcpy(cur, kProduct, sizeof(kProduct));
    cur += sizeof(kProduct);

    vi->ProductRevAddress = 0xC0000000U | (uint16_t)(uintptr_t)(cur - rom);
    u7_memcpy(cur, kRev, sizeof(kRev));

    // 0xC000:0100 (256B): VBE_MODE_INFO_256 (exact 0x00FB flags: non-VGA, LFB-only, zero WinA/B!)
    VBE_MODE_INFO_256* vm = (VBE_MODE_INFO_256*)(rom + 0x0100U);
    const uint16_t stride = (uint16_t)stride64;
    const uint32_t out_w = (gop->width >= 1024U) ? 1024U : gop->width;
    const uint32_t out_h = (gop->height >= 768U) ? 768U : gop->height;
    const uint32_t h_off = (gop->width > out_w) ? ((gop->width - out_w) / 2U) : 0U;
    const uint32_t v_off = (gop->height > out_h) ? (((gop->height - out_h) / 2U) * gop->pixels_per_scanline) : 0U;
    const uint64_t fb_with_off = gop->fb_base + ((uint64_t)v_off + (uint64_t)h_off) * 4ULL;

    // BIT7 (LFB) | BIT6 (no windowed) | BIT5 (not VGA-compatible) | BIT4 (graphics) | BIT3 (color) | BIT1 | BIT0
    vm->ModeAttributes = 0x00FBU;
    vm->BytesPerScanLine = stride;
    vm->XResolution = (uint16_t)out_w;
    vm->YResolution = (uint16_t)out_h;
    vm->XCharSize = 8U;
    vm->YCharSize = 16U;
    vm->NumberOfPlanes = 1U;
    vm->BitsPerPixel = 32U;
    vm->NumberOfBanks = 1U;
    vm->MemoryModel = 6U; // Direct Color
    vm->BankSize = 0U;
    vm->NumberOfImagePages = 0U; // VBE spec: count minus one (0 = 1 page)
    vm->Vbe3 = 1U;
    vm->RedMaskSize = 8U;
    vm->GreenMaskSize = 8U;
    vm->BlueMaskSize = 8U;
    vm->RsvdMaskSize = 8U;
    vm->RsvdFieldPosition = 24U;
    if (gop->pixel_format == 0U) {
        // PixelRedGreenBlueReserved8BitPerColor
        vm->RedFieldPosition = 0U;
        vm->GreenFieldPosition = 8U;
        vm->BlueFieldPosition = 16U;
    } else {
        // PixelBlueGreenRedReserved8BitPerColor (standard UEFI GOP)
        vm->RedFieldPosition = 16U;
        vm->GreenFieldPosition = 8U;
        vm->BlueFieldPosition = 0U;
    }
    vm->DirectColorModeInfo = 0x02U;
    vm->PhysBasePtr = (uint32_t)fb_with_off;
    vm->LinBytesPerScanLine = stride;
    vm->BnkNumberOfImagePages = 0U;
    vm->LinNumberOfImagePages = 0U;
    vm->LinRedMaskSize = vm->RedMaskSize;
    vm->LinRedFieldPosition = vm->RedFieldPosition;
    vm->LinGreenMaskSize = vm->GreenMaskSize;
    vm->LinGreenFieldPosition = vm->GreenFieldPosition;
    vm->LinBlueMaskSize = vm->BlueMaskSize;
    vm->LinBlueFieldPosition = vm->BlueFieldPosition;
    vm->LinRsvdMaskSize = vm->RsvdMaskSize;
    vm->LinRsvdFieldPosition = vm->RsvdFieldPosition;

    // 0xC000:0200: Install verified 16-bit real-mode INT 10h handler
    u7_memcpy(rom + 0x0200U, kRealModeInt10Handler, sizeof(kRealModeInt10Handler));

    // Re-lock 0xC0000 using the same method that unlocked it
    if (unlock == UNLOCK_LEGACY_REGION_V1 && lr1 && lr1->Lock) {
        lr1->Lock(lr1, 0xC0000U, 0x10000U, &gran);
    } else if (unlock == UNLOCK_LEGACY_REGION_V2 && lr2 && lr2->Lock) {
        lr2->Lock(lr2, 0xC0000U, 0x10000U, &gran);
    } else if (unlock == UNLOCK_FIXED_MTRR) {
        write_c0000_fixed_mtrr(0x0505050505050505ULL, 0x0505050505050505ULL); // CacheWriteProtected
    }

    // Point real-mode IVT INT 10h (0x0000:0040) -> C000:0200
    volatile uint16_t* ivt10 = (volatile uint16_t*)(uintptr_t)0x00000040ULL;
    ivt10[0] = 0x0200U;
    ivt10[1] = 0xC000U;

    // Final sanity check: if the firmware prevented persisting IVT or ROM, fall back to U7FB
    if (!is_int10h_handler_defined()) {
        sanitize_broken_ivt10();
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    return U7_DISPLAY_FAKE_VESA;
}
