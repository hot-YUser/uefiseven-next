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

BOOLEAN u7_capture_gop(EFI_BOOT_SERVICES* bs, U7_GOP_INFO* out_gop) {
    u7_memset(out_gop, 0, sizeof(*out_gop));
    if (!bs) return 0;

    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop = NULL;
    if (EFI_ERROR(bs->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, NULL, (void**)&gop)) ||
        !gop || !gop->Mode || !gop->Mode->Info || gop->Mode->FrameBufferBase == 0) {
        return 0;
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
    return 1;
}
