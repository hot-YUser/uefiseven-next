#include "u7_modules.h"
#include <intrin.h>

BOOLEAN u7_detect_hyperv_cpuid(void) {
    int regs[4] = {0, 0, 0, 0};
    __cpuid(regs, 1);
    if ((regs[2] & (1 << 31)) == 0) return 0; // Hypervisor present bit (ECX bit 31)
    __cpuid(regs, 0x40000000);
    char sig[12];
    u7_memcpy(sig + 0, &regs[1], 4);
    u7_memcpy(sig + 4, &regs[2], 4);
    u7_memcpy(sig + 8, &regs[3], 4);
    return u7_memcmp(sig, "Microsoft Hv", 12) == 0;
}

static EFI_GRAPHICS_OUTPUT_PROTOCOL* locate_active_gop(EFI_SYSTEM_TABLE* st) {
    if (!st || !st->BootServices) return NULL;
    EFI_BOOT_SERVICES* bs = st->BootServices;
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = NULL;

    // Prefer ConsoleOutHandle first (critical on multi-GPU bare-metal iGPU+dGPU UEFI systems)
    if (st->ConsoleOutHandle) {
        if (!EFI_ERROR(bs->HandleProtocol(st->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (void**)&gop)) &&
            gop && gop->Mode && gop->Mode->Info && gop->Mode->FrameBufferBase != 0) {
            return gop;
        }
        gop = NULL;
    }

    if (!EFI_ERROR(bs->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, NULL, (void**)&gop)) &&
        gop && gop->Mode && gop->Mode->Info && gop->Mode->FrameBufferBase != 0) {
        return gop;
    }
    return NULL;
}

static void refresh_gop_info(EFI_GRAPHICS_OUTPUT_PROTOCOL* gop, U7_GOP_INFO* out_gop) {
    u7_memset(out_gop, 0, sizeof(*out_gop));
    if (!gop || !gop->Mode || !gop->Mode->Info || gop->Mode->FrameBufferBase == 0) {
        return;
    }
    out_gop->valid = 1;
    out_gop->fb_base = gop->Mode->FrameBufferBase;
    out_gop->fb_size = gop->Mode->FrameBufferSize;
    out_gop->width = gop->Mode->Info->HorizontalResolution;
    out_gop->height = gop->Mode->Info->VerticalResolution;
    out_gop->pixels_per_scanline = gop->Mode->Info->PixelsPerScanLine
                                 ? gop->Mode->Info->PixelsPerScanLine
                                 : gop->Mode->Info->HorizontalResolution;
    out_gop->pixel_format = gop->Mode->Info->PixelFormat;
}

BOOLEAN u7_capture_gop(EFI_SYSTEM_TABLE* st, U7_GOP_INFO* out_gop) {
    u7_memset(out_gop, 0, sizeof(*out_gop));
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = locate_active_gop(st);
    if (!gop) return 0;
    refresh_gop_info(gop, out_gop);
    return out_gop->valid;
}

BOOLEAN u7_switch_gop_mode(EFI_SYSTEM_TABLE* st, uint32_t width, uint32_t height, U7_GOP_INFO* out_gop) {
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = locate_active_gop(st);
    if (!gop || !gop->Mode || !gop->Mode->Info) return 0;

    // Already at desired resolution and direct 32-bpp RGBX/BGRX pixel format
    if (gop->Mode->Info->HorizontalResolution == width &&
        gop->Mode->Info->VerticalResolution == height &&
        gop->Mode->Info->PixelFormat <= 1U) {
        refresh_gop_info(gop, out_gop);
        return 1;
    }

    if (!gop->QueryMode || !gop->SetMode) {
        refresh_gop_info(gop, out_gop);
        return 0;
    }

    EFI_BOOT_SERVICES* bs = st->BootServices;
    const uint32_t max_mode = gop->Mode->MaxMode;
    BOOLEAN matched = 0;
    for (uint32_t i = 0; i < max_mode; ++i) {
        UINTN sz = 0;
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* info = NULL;
        if (EFI_ERROR(gop->QueryMode(gop, i, &sz, &info)) || !info) {
            continue;
        }
        const BOOLEAN ok = (info->HorizontalResolution == width &&
                            info->VerticalResolution == height &&
                            info->PixelFormat <= 1U);
        if (bs->FreePool) {
            bs->FreePool(info);
        }
        if (ok) {
            if (!EFI_ERROR(gop->SetMode(gop, i))) {
                matched = 1;
                break;
            }
        }
    }

    refresh_gop_info(gop, out_gop);
    if (matched && st->ConOut && st->ConOut->ClearScreen) {
        st->ConOut->ClearScreen(st->ConOut);
    }
    return (out_gop->valid && out_gop->width == width && out_gop->height == height);
}

BOOLEAN u7_force_gop_mode_hack(EFI_SYSTEM_TABLE* st, uint32_t width, uint32_t height, U7_GOP_INFO* out_gop) {
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = locate_active_gop(st);
    if (!gop || !gop->Mode || !gop->Mode->Info || width == 0 || height == 0) return 0;

    // Match manatails/uefiseven ForceVideoModeHack: preserve real hardware stride so winload.efi
    // and vga.sys both see 1024x768 without pitch mismatch or top-of-screen red stripe corruption.
    const uint32_t orig_ppsl = gop->Mode->Info->PixelsPerScanLine
                             ? gop->Mode->Info->PixelsPerScanLine
                             : gop->Mode->Info->HorizontalResolution;
    if (orig_ppsl == 0) return 0;

    uint32_t scale = 1;
    while (orig_ppsl * scale < width && scale < 8) {
        ++scale;
    }
    const uint32_t new_ppsl = orig_ppsl * scale;
    const uint64_t new_fb_size = (uint64_t)new_ppsl * (uint64_t)height * 4ULL;

    gop->Mode->Info->HorizontalResolution = width;
    gop->Mode->Info->VerticalResolution = height;
    gop->Mode->Info->PixelsPerScanLine = new_ppsl;
    gop->Mode->FrameBufferSize = (UINTN)new_fb_size;

    refresh_gop_info(gop, out_gop);
    if (st->ConOut && st->ConOut->ClearScreen) {
        st->ConOut->ClearScreen(st->ConOut);
    }
    return out_gop->valid;
}
