#include "u7_modules.h"

#pragma pack(push, 1)
typedef struct {
    char     VbeSignature[4];     // "VESA"
    uint16_t VbeVersion;          // 0x0300
    uint16_t OemStringOff;
    uint16_t OemStringSeg;
    uint32_t Capabilities;
    uint16_t VideoModeOff;
    uint16_t VideoModeSeg;
    uint16_t TotalMemory;         // in 64KB blocks
    uint16_t OemSoftwareRev;
    uint16_t OemVendorNameOff;
    uint16_t OemVendorNameSeg;
    uint16_t OemProductNameOff;
    uint16_t OemProductNameSeg;
    uint16_t OemProductRevOff;
    uint16_t OemProductRevSeg;
    uint8_t  Reserved[222];
    uint8_t  OemData[256];
} VBE_INFO_BLOCK;

typedef struct {
    uint16_t ModeAttributes;      // 0x00: 0x009B (supported, color, graphics, linear FB)
    uint8_t  WinAAttributes;      // 0x02
    uint8_t  WinBAttributes;      // 0x03
    uint16_t WinGranularity;      // 0x04
    uint16_t WinSize;             // 0x06
    uint16_t WinASegment;         // 0x08
    uint16_t WinBSegment;         // 0x0A
    uint32_t WinFuncPtr;          // 0x0C
    uint16_t BytesPerScanLine;    // 0x10 (CS:0x0250)
    uint16_t XResolution;         // 0x12 (CS:0x0252)
    uint16_t YResolution;         // 0x14 (CS:0x0254)
    uint8_t  XCharSize;           // 0x16
    uint8_t  YCharSize;           // 0x17
    uint8_t  NumberOfPlanes;      // 0x18
    uint8_t  BitsPerPixel;        // 0x19
    uint8_t  NumberOfBanks;       // 0x1A
    uint8_t  MemoryModel;         // 0x1B (6 = Direct Color)
    uint8_t  BankSize;            // 0x1C
    uint8_t  NumberOfImagePages;  // 0x1D
    uint8_t  Reserved1;           // 0x1E
    uint8_t  RedMaskSize;         // 0x1F
    uint8_t  RedFieldPosition;    // 0x20
    uint8_t  GreenMaskSize;       // 0x21
    uint8_t  GreenFieldPosition;  // 0x22
    uint8_t  BlueMaskSize;        // 0x23
    uint8_t  BlueFieldPosition;   // 0x24
    uint8_t  RsvdMaskSize;        // 0x25
    uint8_t  RsvdFieldPosition;   // 0x26
    uint8_t  DirectColorModeInfo; // 0x27
    uint32_t PhysBasePtr;         // 0x28
    uint32_t OffScreenMemOffset;  // 0x2C
    uint16_t OffScreenMemSize;    // 0x30
    uint16_t LinBytesPerScanLine; // 0x32
    uint8_t  BnkNumberOfImagePages;
    uint8_t  LinNumberOfImagePages;
    uint8_t  LinRedMaskSize;
    uint8_t  LinRedFieldPosition;
    uint8_t  LinGreenMaskSize;
    uint8_t  LinGreenFieldPosition;
    uint8_t  LinBlueMaskSize;
    uint8_t  LinBlueFieldPosition;
    uint8_t  LinRsvdMaskSize;
    uint8_t  LinRsvdFieldPosition;
    uint32_t MaxPixelClock;
    uint8_t  Reserved4[190];
} VBE_MODE_INFO_BLOCK;
#pragma pack(pop)

_Static_assert(sizeof(VBE_INFO_BLOCK) == 512, "VBE_INFO_BLOCK must be 512 bytes");
_Static_assert(sizeof(VBE_MODE_INFO_BLOCK) == 256, "VBE_MODE_INFO_BLOCK must be 256 bytes");
_Static_assert(offsetof(VBE_MODE_INFO_BLOCK, BytesPerScanLine) == 0x10, "VBE BytesPerScanLine offset");
_Static_assert(offsetof(VBE_MODE_INFO_BLOCK, XResolution) == 0x12, "VBE XResolution offset");
_Static_assert(offsetof(VBE_MODE_INFO_BLOCK, YResolution) == 0x14, "VBE YResolution offset");

// Verified 16-bit real-mode INT 10h VBE 3.0 stub placed at C000:0340.
// Reads VbeInfoBlock from CS:0x0040 and VbeModeInfoBlock from CS:0x0240.
static const uint8_t kRealModeInt10Handler[] = {
    // 0x00: check AH == 0x4F (VBE)
    0x80, 0xFC, 0x4F,                         // cmp ah, 0x4F
    0x74, 0x0B,                               // je  +0x0B (0x10)
    // 0x05: legacy INT 10h AH=0x0F (Get video mode)
    0x80, 0xFC, 0x0F,                         // cmp ah, 0x0F
    0x75, 0x05,                               // jne +0x05 (0x0F)
    0xB8, 0x03, 0x50,                         // mov ax, 0x5003 (80 cols, mode 3)
    0x30, 0xFF,                               // xor bh, bh
    // 0x0F:
    0xCF,                                     // iret

    // 0x10: vbe_dispatch
    0x3C, 0x00,                               // cmp al, 0x00 (4F00)
    0x74, 0x1F,                               // je  +0x1F (0x33)
    0x3C, 0x01,                               // cmp al, 0x01 (4F01)
    0x74, 0x32,                               // je  +0x32 (0x4A)
    0x3C, 0x02,                               // cmp al, 0x02 (4F02)
    0x74, 0x49,                               // je  +0x49 (0x65)
    0x3C, 0x03,                               // cmp al, 0x03 (4F03)
    0x74, 0x41,                               // je  +0x41 (0x61)
    0x3C, 0x06,                               // cmp al, 0x06 (4F06)
    0x74, 0x45,                               // je  +0x45 (0x69)
    0x3C, 0x07,                               // cmp al, 0x07 (4F07)
    0x74, 0x3D,                               // je  +0x3D (0x65)
    0x3C, 0x15,                               // cmp al, 0x15 (4F15 DDC unsupported)
    0x74, 0x03,                               // je  +0x03 (0x2F)
    0xEB, 0x37,                               // jmp +0x37 (0x65)
    0x90,                                     // nop (0x2E)

    // 0x2F: fn_fail
    0xB8, 0x4F, 0x01,                         // mov ax, 0x014F
    0xCF,                                     // iret

    // 0x33: fn_4f00 (copy 512 bytes CS:0x0040 -> ES:DI)
    0x1E, 0x56, 0x57, 0x51,                   // push ds; push si; push di; push cx
    0x0E, 0x1F,                               // push cs; pop ds
    0xBE, 0x40, 0x00,                         // mov si, 0x0040
    0xB9, 0x00, 0x02,                         // mov cx, 0x0200
    0xFC, 0xF3, 0xA4,                         // cld; rep movsb
    0x59, 0x5F, 0x5E, 0x1F,                   // pop cx; pop di; pop si; pop ds
    0xB8, 0x4F, 0x00,                         // mov ax, 0x004F
    0xCF,                                     // iret

    // 0x4A: fn_4f01 (copy 256 bytes CS:0x0240 -> ES:DI)
    0x1E, 0x56, 0x57, 0x51,                   // push ds; push si; push di; push cx
    0x0E, 0x1F,                               // push cs; pop ds
    0xBE, 0x40, 0x02,                         // mov si, 0x0240
    0xB9, 0x00, 0x01,                         // mov cx, 0x0100
    0xFC, 0xF3, 0xA4,                         // cld; rep movsb
    0x59, 0x5F, 0x5E, 0x1F,                   // pop cx; pop di; pop si; pop ds
    0xB8, 0x4F, 0x00,                         // mov ax, 0x004F
    0xCF,                                     // iret

    // 0x61: fn_4f03 (Get current mode -> 0x4118 linear)
    0xBB, 0x18, 0x41,                         // mov bx, 0x4118
    0x90,                                     // nop

    // 0x65: fn_ok
    0xB8, 0x4F, 0x00,                         // mov ax, 0x004F
    0xCF,                                     // iret

    // 0x69: fn_4f06 (Get logical scan line length from CS:0x0250..0x0254)
    0x2E, 0x8B, 0x1E, 0x50, 0x02,             // mov bx, cs:[0x0250] (BytesPerScanLine)
    0x2E, 0x8B, 0x0E, 0x52, 0x02,             // mov cx, cs:[0x0252] (XResolution)
    0x2E, 0x8B, 0x16, 0x54, 0x02,             // mov dx, cs:[0x0254] (YResolution)
    0xB8, 0x4F, 0x00,                         // mov ax, 0x004F
    0xCF                                      // iret
};

static BOOLEAN is_native_vbios_present(void) {
    const volatile uint16_t* ivt10 = (const volatile uint16_t*)(uintptr_t)0x00000040ULL;
    const uint32_t off = ivt10[0];
    const uint32_t seg = ivt10[1];
    const uint32_t linear = (seg << 4) + off;
    if (linear < 0xC0000U || linear >= 0xD0000U) return 0;
    const volatile uint8_t* rom = (const volatile uint8_t*)(uintptr_t)0x000C0000ULL;
    return (rom[0] == 0x55U && rom[1] == 0xAAU);
}

static BOOLEAN probe_writable_u16(uintptr_t addr) {
    volatile uint16_t* p = (volatile uint16_t*)addr;
    const uint16_t orig = *p;
    const uint16_t test = (uint16_t)(orig ^ 0xA55AU);
    *p = test;
    const uint16_t readback = *p;
    *p = orig;
    return readback == test;
}

U7_DISPLAY_STRATEGY u7_setup_display_strategy(
    EFI_SYSTEM_TABLE* st, const U7_CONFIG* cfg, const U7_GOP_INFO* gop, BOOLEAN in_hyperv) {
    if (!gop || !gop->valid) {
        return U7_DISPLAY_NONE;
    }

    // Hyper-V Gen 2 has no legacy VGA ROM window (0xC0000 is unmapped) and VBE PhysBasePtr is 32-bit.
    if (in_hyperv || gop->fb_base > 0xFFFFFFFFULL || gop->width > 0xFFFFU || gop->height > 0xFFFFU) {
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    // Respect existing CSM VBIOS on bare-metal unless force_fakevesa=1 is requested.
    if (!cfg->force_fakevesa && is_native_vbios_present()) {
        return U7_DISPLAY_NATIVE_VBIOS;
    }

    // Attempt to unlock legacy VGA shadow region 0xC0000..0xCFFFF via EFI_LEGACY_REGION2_PROTOCOL
    EFI_LEGACY_REGION2_PROTOCOL* lr2 = NULL;
    BOOLEAN unlocked_by_lr2 = 0;
    uint32_t gran = 0;
    if (st && st->BootServices &&
        !EFI_ERROR(st->BootServices->LocateProtocol(&gEfiLegacyRegion2ProtocolGuid, NULL, (void**)&lr2)) &&
        lr2 && lr2->UnLock) {
        if (!EFI_ERROR(lr2->UnLock(lr2, 0xC0000U, 0x10000U, &gran))) {
            unlocked_by_lr2 = 1;
        }
    }

    // Safely test if both 0xC0000 and IVT 0x0040 are writable RAM
    if (!probe_writable_u16(0x000C0000ULL) || !probe_writable_u16(0x00000040ULL)) {
        if (unlocked_by_lr2 && lr2->Lock) {
            lr2->Lock(lr2, 0xC0000U, 0x10000U, &gran);
        }
        return U7_DISPLAY_UEFI_GOP_U7FB;
    }

    uint8_t* rom = (uint8_t*)(uintptr_t)0x000C0000ULL;
    u7_memset(rom, 0, 0x1000U);

    // 0xC0000: Minimal VGA Option ROM header (55 AA, 2 * 512B = 1KB)
    rom[0] = 0x55;
    rom[1] = 0xAA;
    rom[2] = 0x02;

    // 0xC0020: OEM string
    static const char kOem[] = "UefiSeven-Next";
    u7_memcpy(rom + 0x0020, kOem, sizeof(kOem));

    // 0xC0030: Supported mode list { 0x0118, 0xFFFF }
    uint16_t modes[2] = { 0x0118U, 0xFFFFU };
    u7_memcpy(rom + 0x0030, modes, sizeof(modes));

    // 0xC0040: VbeInfoBlock (512 bytes)
    VBE_INFO_BLOCK* vi = (VBE_INFO_BLOCK*)(rom + 0x0040);
    vi->VbeSignature[0] = 'V';
    vi->VbeSignature[1] = 'E';
    vi->VbeSignature[2] = 'S';
    vi->VbeSignature[3] = 'A';
    vi->VbeVersion = 0x0300U;
    vi->OemStringOff = 0x0020U;
    vi->OemStringSeg = 0xC000U;
    vi->Capabilities = 0x00000001U;
    vi->VideoModeOff = 0x0030U;
    vi->VideoModeSeg = 0xC000U;
    uint64_t blocks64k = (gop->fb_size + 65535ULL) / 65536ULL;
    if (blocks64k == 0) blocks64k = 64;
    if (blocks64k > 0xFFFFULL) blocks64k = 0xFFFFULL;
    vi->TotalMemory = (uint16_t)blocks64k;
    vi->OemSoftwareRev = 0x0300U;
    vi->OemVendorNameOff = 0x0020U;
    vi->OemVendorNameSeg = 0xC000U;
    vi->OemProductNameOff = 0x0020U;
    vi->OemProductNameSeg = 0xC000U;
    vi->OemProductRevOff = 0x0020U;
    vi->OemProductRevSeg = 0xC000U;

    // 0xC0240: VbeModeInfoBlock (256 bytes)
    VBE_MODE_INFO_BLOCK* vm = (VBE_MODE_INFO_BLOCK*)(rom + 0x0240);
    const uint16_t stride = (uint16_t)(gop->pixels_per_scanline * 4U);
    vm->ModeAttributes = 0x009BU;
    vm->WinAAttributes = 0x07U;
    vm->WinGranularity = 64U;
    vm->WinSize = 64U;
    vm->WinASegment = 0xA000U;
    vm->BytesPerScanLine = stride;
    vm->XResolution = (uint16_t)gop->width;
    vm->YResolution = (uint16_t)gop->height;
    vm->XCharSize = 8U;
    vm->YCharSize = 16U;
    vm->NumberOfPlanes = 1U;
    vm->BitsPerPixel = 32U;
    vm->NumberOfBanks = 1U;
    vm->MemoryModel = 6U; // Direct Color
    vm->NumberOfImagePages = 1U;
    vm->Reserved1 = 1U;
    vm->RedMaskSize = 8U;
    vm->GreenMaskSize = 8U;
    vm->BlueMaskSize = 8U;
    vm->RsvdMaskSize = 8U;
    vm->RsvdFieldPosition = 24U;
    if (gop->pixel_format == 0U) {
        // RGBX
        vm->RedFieldPosition = 0U;
        vm->GreenFieldPosition = 8U;
        vm->BlueFieldPosition = 16U;
    } else {
        // BGRX (standard UEFI GOP)
        vm->RedFieldPosition = 16U;
        vm->GreenFieldPosition = 8U;
        vm->BlueFieldPosition = 0U;
    }
    vm->DirectColorModeInfo = 0x02U;
    vm->PhysBasePtr = (uint32_t)gop->fb_base;
    vm->LinBytesPerScanLine = stride;
    vm->LinRedMaskSize = vm->RedMaskSize;
    vm->LinRedFieldPosition = vm->RedFieldPosition;
    vm->LinGreenMaskSize = vm->GreenMaskSize;
    vm->LinGreenFieldPosition = vm->GreenFieldPosition;
    vm->LinBlueMaskSize = vm->BlueMaskSize;
    vm->LinBlueFieldPosition = vm->BlueFieldPosition;
    vm->LinRsvdMaskSize = vm->RsvdMaskSize;
    vm->LinRsvdFieldPosition = vm->RsvdFieldPosition;

    // 0xC0340: Install 16-bit real-mode INT 10h handler
    u7_memcpy(rom + 0x0340, kRealModeInt10Handler, sizeof(kRealModeInt10Handler));

    // Point real-mode IVT INT 10h (0x0040) -> C000:0340
    volatile uint16_t* ivt10 = (volatile uint16_t*)(uintptr_t)0x00000040ULL;
    ivt10[0] = 0x0340U;
    ivt10[1] = 0xC000U;

    if (unlocked_by_lr2 && lr2->Lock) {
        lr2->Lock(lr2, 0xC0000U, 0x10000U, &gran);
    }

    return U7_DISPLAY_FAKE_VESA;
}
