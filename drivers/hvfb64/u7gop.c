#include <stdint.h>
#include <stddef.h>

#include "u7_version.h"

typedef uint8_t  BOOLEAN;
typedef uint8_t  UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef int32_t  NTSTATUS;
typedef uint64_t ULONGLONG;
typedef int64_t  LONGLONG;
typedef void*    PVOID;
typedef ULONG    VP_STATUS;

#define STATUS_SUCCESS             ((NTSTATUS)0x00000000L)
#define NO_ERROR                   0U
#define ERROR_INVALID_FUNCTION     1U
#define ERROR_INVALID_PARAMETER    87U
#define ERROR_INSUFFICIENT_BUFFER  122U
#define ERROR_DEV_NOT_EXIST        55U

#define IOCTL_VIDEO_QUERY_AVAIL_MODES      0x00230400U
#define IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES  0x00230404U
#define IOCTL_VIDEO_QUERY_CURRENT_MODE     0x00230408U
#define IOCTL_VIDEO_SET_CURRENT_MODE       0x0023040CU
#define IOCTL_VIDEO_RESET_DEVICE           0x00230410U
#define IOCTL_VIDEO_MAP_VIDEO_MEMORY       0x00230458U
#define IOCTL_VIDEO_UNMAP_VIDEO_MEMORY     0x0023045CU
#define IOCTL_VIDEO_SHARE_VIDEO_MEMORY     0x00230474U
#define IOCTL_VIDEO_UNSHARE_VIDEO_MEMORY   0x00230478U

#define VIDEO_MODE_COLOR    0x00000001U
#define VIDEO_MODE_GRAPHICS 0x00000002U

// Standard NT SystemFirmwareTableInformation (class 76) query for ACPI "U7FB" table
#define SYSTEM_FIRMWARE_TABLE_INFORMATION_CLASS 76U
#define ACPI_PROVIDER_SIGNATURE                 0x41435049U // 'ACPI' (big-endian provider tag)
#define SYSTEM_FIRMWARE_TABLE_GET               1U
#define ACPI_U7FB_TABLE_ID                      0x42463755U // "U7FB" (little-endian ACPI signature)

// Capability flags encoded in upper 16 bits of ACPI_U7FB_TABLE.Version (backward-compatible with v3 Version==1)
#define U7FB_FLAG_DISPLAY  (1U << 0) // Register as active 32-bpp UEFI GOP Video Miniport (\Device\Video0)
#define U7FB_FLAG_BSOD     (1U << 1) // Register official KeRegisterBugCheckCallback UEFI GOP BSOD renderer

#define U7GOP_MAX_MAP_BYTES (64ULL * 1024ULL * 1024ULL)

#pragma pack(push, 1)
typedef struct {
    char     Signature[4];        // "U7FB"
    uint32_t Length;              // 72
    uint8_t  Revision;            // 1
    uint8_t  Checksum;
    char     OemId[6];
    char     OemTableId[8];
    uint32_t OemRevision;
    uint32_t CreatorId;
    uint32_t CreatorRevision;
    uint32_t Version;             // low16=1, high16=U7FB_FLAG_* (0 in legacy v3 -> DISPLAY|BSOD)
    uint32_t PixelFormat;         // 0 = RGBX, 1 = BGRX
    uint64_t FrameBufferBase;
    uint64_t FrameBufferSize;
    uint32_t Width;
    uint32_t Height;
    uint32_t PixelsPerScanLine;
} ACPI_U7FB_TABLE;
#pragma pack(pop)

_Static_assert(sizeof(ACPI_U7FB_TABLE) == 72, "ACPI_U7FB_TABLE must be 72 bytes");

typedef struct {
    ULONG           ProviderSignature;
    ULONG           Action;
    ULONG           TableID;
    ULONG           TableBufferLength;
    ACPI_U7FB_TABLE Table;
} U7FB_QUERY_BUFFER;

_Static_assert(offsetof(U7FB_QUERY_BUFFER, Table) == 16, "TableBuffer offset must be 16");

typedef struct {
    ULONG     Status;
    ULONG     Pad;
    ULONGLONG Information;
} STATUS_BLOCK;

typedef struct {
    ULONG         IoControlCode;
    ULONG         Pad0;
    STATUS_BLOCK* StatusBlock;
    PVOID         InputBuffer;
    ULONG         InputBufferLength;
    ULONG         Pad1;
    PVOID         OutputBuffer;
    ULONG         OutputBufferLength;
    ULONG         Pad2;
} VIDEO_REQUEST_PACKET;

typedef struct {
    ULONG NumModes;
    ULONG ModeInformationLength;
} VIDEO_NUM_MODES;

typedef struct {
    ULONG Length;
    ULONG ModeIndex;
    ULONG VisScreenWidth;
    ULONG VisScreenHeight;
    ULONG ScreenStride;
    ULONG NumberOfPlanes;
    ULONG BitsPerPlane;
    ULONG Frequency;
    ULONG XMillimeter;
    ULONG YMillimeter;
    ULONG NumberRedBits;
    ULONG NumberGreenBits;
    ULONG NumberBlueBits;
    ULONG RedMask;
    ULONG GreenMask;
    ULONG BlueMask;
    ULONG AttributeFlags;
    ULONG VideoMemoryBitmapWidth;
    ULONG VideoMemoryBitmapHeight;
    ULONG DriverSpecificAttributeFlags;
} VIDEO_MODE_INFORMATION;

_Static_assert(sizeof(VIDEO_MODE_INFORMATION) == 0x50, "VIDEO_MODE_INFORMATION must be 0x50 bytes");

typedef struct {
    PVOID RequestedVirtualAddress;
} VIDEO_MEMORY;

typedef struct {
    PVOID VideoRamBase;
    ULONG VideoRamLength;
    ULONG Pad0;
    PVOID FrameBufferBase;
    ULONG FrameBufferLength;
    ULONG Pad1;
} VIDEO_MEMORY_INFORMATION;

_Static_assert(sizeof(VIDEO_MEMORY_INFORMATION) == 0x20, "VIDEO_MEMORY_INFORMATION must be 0x20 bytes");

typedef struct {
    PVOID RequestedVirtualAddress;
    ULONG ViewOffset;
    ULONG ViewSize;
} VIDEO_SHARE_MEMORY;

typedef struct {
    ULONG SharedViewOffset;
    ULONG SharedViewSize;
    PVOID VirtualAddress;
} VIDEO_SHARE_MEMORY_INFORMATION;

typedef struct {
    ULONG   HwInitDataSize;
    ULONG   AdapterInterfaceType;
    PVOID   HwFindAdapter;
    PVOID   HwInitialize;
    PVOID   HwInterrupt;
    PVOID   HwStartIO;
    ULONG   HwDeviceExtensionSize;
    ULONG   StartingDeviceNumber;
    PVOID   HwResetHw;
    PVOID   HwTimer;
    PVOID   HwStartDma;
    PVOID   HwSetPowerState;
    PVOID   HwGetPowerState;
    PVOID   HwGetVideoChildDescriptor;
    PVOID   HwQueryInterface;
    ULONG   HwChildDeviceExtensionSize;
    ULONG   Pad0;
    PVOID   HwLegacyResourceList;
    ULONG   HwLegacyResourceCount;
    ULONG   Pad1;
    PVOID   HwLegacyResourceCallback;
    UCHAR   AllowEarlyEnumeration;
    UCHAR   Pad2[7];
} VIDEO_HW_INITIALIZATION_DATA;

_Static_assert(sizeof(VIDEO_HW_INITIALIZATION_DATA) == 0x90, "VIDEO_HW_INITIALIZATION_DATA must be 0x90 bytes");

typedef struct {
    uint64_t FbBase;
    uint32_t FbSize;
    uint32_t Width;
    uint32_t Height;
    uint32_t Stride;
    uint32_t PixelsPerScanLine;
    uint32_t PixelFormat;
} U7GOP_EXT;

typedef struct {
    USHORT  Length;
    USHORT  MaximumLength;
    USHORT* Buffer;
} UNICODE_STRING;

typedef struct _NT_LIST_ENTRY {
    struct _NT_LIST_ENTRY* Flink;
    struct _NT_LIST_ENTRY* Blink;
} NT_LIST_ENTRY;

typedef void (__stdcall *PKBUGCHECK_CALLBACK_ROUTINE)(PVOID Buffer, ULONG Length);

typedef struct {
    NT_LIST_ENTRY               Entry;            // 0x00
    PKBUGCHECK_CALLBACK_ROUTINE CallbackRoutine;  // 0x10
    PVOID                       Buffer;           // 0x18
    ULONG                       Length;           // 0x20
    ULONG                       Pad0;             // 0x24
    const UCHAR*                Component;        // 0x28
    uint64_t                    Checksum;         // 0x30
    UCHAR                       State;            // 0x38 (0 = BufferEmpty)
    UCHAR                       Pad1[7];          // 0x39..0x3F
} KBUGCHECK_CALLBACK_RECORD;

_Static_assert(sizeof(KBUGCHECK_CALLBACK_RECORD) == 0x40, "KBUGCHECK_CALLBACK_RECORD must be 64 bytes");
_Static_assert(offsetof(KBUGCHECK_CALLBACK_RECORD, State) == 0x38, "KBUGCHECK_CALLBACK_RECORD.State offset");

typedef void (__stdcall *PDRIVER_REINITIALIZE)(PVOID DriverObject, PVOID Context, ULONG Count);

typedef struct {
    LONGLONG RangeStart;
    ULONG    RangeLength;
    UCHAR    RangeInIoSpace;
    UCHAR    RangeVisible;
    UCHAR    RangeShareable;
    UCHAR    RangePassive;
} VIDEO_ACCESS_RANGE;

_Static_assert(sizeof(VIDEO_ACCESS_RANGE) == 0x10, "VIDEO_ACCESS_RANGE must be 16 bytes");

__declspec(dllimport) ULONG __stdcall VideoPortInitialize(
    PVOID Argument1, PVOID Argument2, VIDEO_HW_INITIALIZATION_DATA* HwInitData, PVOID HwContext);
__declspec(dllimport) VP_STATUS __stdcall VideoPortMapMemory(
    PVOID HwDeviceExtension, LONGLONG PhysicalAddress, ULONG* Length, ULONG* InIoSpace, PVOID* VirtualAddress);
__declspec(dllimport) VP_STATUS __stdcall VideoPortUnmapMemory(
    PVOID HwDeviceExtension, PVOID VirtualAddress, PVOID ProcessHandle);
__declspec(dllimport) void __stdcall VideoPortZeroMemory(PVOID Destination, ULONG Length);
__declspec(dllimport) VP_STATUS __stdcall VideoPortSetRegistryParameters(
    PVOID HwDeviceExtension, const uint16_t* ValueName, PVOID ValueData, ULONG ValueDataLength);
__declspec(dllimport) VP_STATUS __stdcall VideoPortVerifyAccessRanges(
    PVOID HwDeviceExtension, ULONG NumAccessRanges, VIDEO_ACCESS_RANGE* AccessRanges);

__declspec(dllimport) void __stdcall IoRegisterBootDriverReinitialization(
    PVOID DriverObject, PDRIVER_REINITIALIZE DriverReinitializationRoutine, PVOID Context);
__declspec(dllimport) BOOLEAN __stdcall KeRegisterBugCheckCallback(
    KBUGCHECK_CALLBACK_RECORD* CallbackRecord, PKBUGCHECK_CALLBACK_ROUTINE CallbackRoutine,
    PVOID Buffer, ULONG Length, const UCHAR* Component);
__declspec(dllimport) PVOID __stdcall MmMapIoSpace(
    LONGLONG PhysicalAddress, size_t NumberOfBytes, ULONG CacheType);
__declspec(dllimport) void __stdcall MmUnmapIoSpace(PVOID BaseAddress, size_t NumberOfBytes);
__declspec(dllimport) NTSTATUS __stdcall ZwQuerySystemInformation(
    ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength, ULONG* ReturnLength);
__declspec(dllimport) extern uint64_t KiBugCheckData[5];

// =============================================================================
// Clean-room 8x8 ASCII bitmap font (0x20..0x5F + lowercase folded to uppercase)
// Used strictly by the official KeRegisterBugCheckCallback UEFI GOP BSOD renderer
// so Windows 7 renders crisp, readable Stop Codes on ALL UEFI Class 3 displays.
// =============================================================================
static const uint8_t kFont8x8[64][8] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // ' ' 0x20
    {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00}, // '!' 0x21
    {0x36,0x36,0x24,0x00,0x00,0x00,0x00,0x00}, // '"' 0x22
    {0x36,0x36,0x7F,0x36,0x7F,0x36,0x36,0x00}, // '#' 0x23
    {0x0C,0x3E,0x03,0x1E,0x30,0x1F,0x0C,0x00}, // '$' 0x24
    {0x00,0x63,0x33,0x18,0x0C,0x66,0x63,0x00}, // '%' 0x25
    {0x1C,0x36,0x1C,0x6E,0x3B,0x33,0x6E,0x00}, // '&' 0x26
    {0x06,0x06,0x03,0x00,0x00,0x00,0x00,0x00}, // ''' 0x27
    {0x18,0x0C,0x06,0x06,0x06,0x0C,0x18,0x00}, // '(' 0x28
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06,0x00}, // ')' 0x29
    {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00}, // '*' 0x2A
    {0x00,0x0C,0x0C,0x3F,0x0C,0x0C,0x00,0x00}, // '+' 0x2B
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x06}, // ',' 0x2C
    {0x00,0x00,0x00,0x3F,0x00,0x00,0x00,0x00}, // '-' 0x2D
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C,0x00}, // '.' 0x2E
    {0x60,0x30,0x18,0x0C,0x06,0x03,0x01,0x00}, // '/' 0x2F
    {0x3E,0x63,0x73,0x7B,0x6F,0x67,0x3E,0x00}, // '0' 0x30
    {0x0C,0x0E,0x0C,0x0C,0x0C,0x0C,0x3F,0x00}, // '1' 0x31
    {0x1E,0x33,0x30,0x1C,0x06,0x33,0x3F,0x00}, // '2' 0x32
    {0x1E,0x33,0x30,0x1C,0x30,0x33,0x1E,0x00}, // '3' 0x33
    {0x38,0x3C,0x36,0x33,0x7F,0x30,0x78,0x00}, // '4' 0x34
    {0x3F,0x03,0x1F,0x30,0x30,0x33,0x1E,0x00}, // '5' 0x35
    {0x1C,0x06,0x03,0x1F,0x33,0x33,0x1E,0x00}, // '6' 0x36
    {0x3F,0x33,0x30,0x18,0x0C,0x0C,0x0C,0x00}, // '7' 0x37
    {0x1E,0x33,0x33,0x1E,0x33,0x33,0x1E,0x00}, // '8' 0x38
    {0x1E,0x33,0x33,0x3E,0x30,0x18,0x0E,0x00}, // '9' 0x39
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x00}, // ':' 0x3A
    {0x00,0x0C,0x0C,0x00,0x00,0x0C,0x0C,0x06}, // ';' 0x3B
    {0x18,0x0C,0x06,0x03,0x06,0x0C,0x18,0x00}, // '<' 0x3C
    {0x00,0x00,0x3F,0x00,0x00,0x3F,0x00,0x00}, // '=' 0x3D
    {0x06,0x0C,0x18,0x30,0x18,0x0C,0x06,0x00}, // '>' 0x3E
    {0x1E,0x33,0x30,0x18,0x0C,0x00,0x0C,0x00}, // '?' 0x3F
    {0x3E,0x63,0x7B,0x7B,0x7B,0x03,0x1E,0x00}, // '@' 0x40
    {0x0C,0x1E,0x33,0x33,0x3F,0x33,0x33,0x00}, // 'A' 0x41
    {0x3F,0x66,0x66,0x3E,0x66,0x66,0x3F,0x00}, // 'B' 0x42
    {0x3C,0x66,0x03,0x03,0x03,0x66,0x3C,0x00}, // 'C' 0x43
    {0x1F,0x36,0x66,0x66,0x66,0x36,0x1F,0x00}, // 'D' 0x44
    {0x7F,0x46,0x16,0x1E,0x16,0x46,0x7F,0x00}, // 'E' 0x45
    {0x7F,0x46,0x16,0x1E,0x16,0x06,0x0F,0x00}, // 'F' 0x46
    {0x3C,0x66,0x03,0x03,0x73,0x66,0x7C,0x00}, // 'G' 0x47
    {0x33,0x33,0x33,0x3F,0x33,0x33,0x33,0x00}, // 'H' 0x48
    {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, // 'I' 0x49
    {0x78,0x30,0x30,0x30,0x33,0x33,0x1E,0x00}, // 'J' 0x4A
    {0x67,0x66,0x36,0x1E,0x36,0x66,0x67,0x00}, // 'K' 0x4B
    {0x0F,0x06,0x06,0x06,0x46,0x66,0x7F,0x00}, // 'L' 0x4C
    {0x63,0x77,0x7F,0x7F,0x6B,0x63,0x63,0x00}, // 'M' 0x4D
    {0x63,0x67,0x6F,0x7B,0x73,0x63,0x63,0x00}, // 'N' 0x4E
    {0x1C,0x36,0x63,0x63,0x63,0x36,0x1C,0x00}, // 'O' 0x4F
    {0x3F,0x66,0x66,0x3E,0x06,0x06,0x0F,0x00}, // 'P' 0x50
    {0x1E,0x33,0x33,0x33,0x3B,0x1E,0x38,0x00}, // 'Q' 0x51
    {0x3F,0x66,0x66,0x3E,0x36,0x66,0x67,0x00}, // 'R' 0x52
    {0x1E,0x33,0x07,0x0E,0x38,0x33,0x1E,0x00}, // 'S' 0x53
    {0x3F,0x2D,0x0C,0x0C,0x0C,0x0C,0x1E,0x00}, // 'T' 0x54
    {0x33,0x33,0x33,0x33,0x33,0x33,0x3F,0x00}, // 'U' 0x55
    {0x33,0x33,0x33,0x33,0x33,0x1E,0x0C,0x00}, // 'V' 0x56
    {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, // 'W' 0x57
    {0x63,0x63,0x36,0x1C,0x1C,0x36,0x63,0x00}, // 'X' 0x58
    {0x33,0x33,0x33,0x1E,0x0C,0x0C,0x1E,0x00}, // 'Y' 0x59
    {0x7F,0x63,0x31,0x18,0x4C,0x66,0x7F,0x00}, // 'Z' 0x5A
    {0x1E,0x06,0x06,0x06,0x06,0x06,0x1E,0x00}, // '[' 0x5B
    {0x03,0x06,0x0C,0x18,0x30,0x60,0x40,0x00}, // '\' 0x5C
    {0x1E,0x18,0x18,0x18,0x18,0x18,0x1E,0x00}, // ']' 0x5D
    {0x08,0x1C,0x36,0x63,0x00,0x00,0x00,0x00}, // '^' 0x5E
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF}  // '_' 0x5F
};

typedef struct {
    volatile uint32_t* FbVirt;
    uint64_t           FbPhys;
    uint32_t           Width;
    uint32_t           Height;
    uint32_t           PixelsPerScanLine;
    uint32_t           PixelFormat;
    uint32_t           MappedBytes;
    BOOLEAN            Registered;
} U7_BSOD_CTX;

static KBUGCHECK_CALLBACK_RECORD g_BsodRecord;
static U7_BSOD_CTX               g_BsodCtx;
static const UCHAR               g_BsodComp[] = "U7GOP";

static uint32_t pack_color(uint32_t pixel_format, uint8_t r, uint8_t g, uint8_t b) {
    if (pixel_format == 0U) {
        return ((uint32_t)r) | ((uint32_t)g << 8) | ((uint32_t)b << 16);
    }
    return ((uint32_t)b) | ((uint32_t)g << 8) | ((uint32_t)r << 16);
}

static void bsod_draw_char(
    const U7_BSOD_CTX* ctx, uint32_t px, uint32_t py, uint32_t scale, char ch, uint32_t fg) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ch < 0x20 || ch > 0x5F) ch = '?';
    const uint8_t* glyph = kFont8x8[(uint8_t)(ch - 0x20)];
    for (uint32_t row = 0; row < 8; ++row) {
        const uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < 8; ++col) {
            if ((bits & (1U << col)) == 0) continue;
            for (uint32_t sy = 0; sy < scale; ++sy) {
                const uint32_t y = py + row * scale + sy;
                if (y >= ctx->Height) continue;
                volatile uint32_t* line = ctx->FbVirt + (size_t)y * ctx->PixelsPerScanLine;
                for (uint32_t sx = 0; sx < scale; ++sx) {
                    const uint32_t x = px + col * scale + sx;
                    if (x < ctx->Width) line[x] = fg;
                }
            }
        }
    }
}

static void bsod_draw_str(
    const U7_BSOD_CTX* ctx, uint32_t x, uint32_t y, uint32_t scale, const char* s, uint32_t fg) {
    uint32_t cx = x;
    const uint32_t adv = 8U * scale;
    while (*s) {
        if (cx + adv <= ctx->Width) {
            bsod_draw_char(ctx, cx, y, scale, *s, fg);
        }
        cx += adv;
        ++s;
    }
}

static void bsod_fmt_hex64(uint64_t v, char out[19]) {
    static const char kHex[] = "0123456789ABCDEF";
    out[0] = '0';
    out[1] = 'X';
    for (int i = 0; i < 16; ++i) {
        out[2 + i] = kHex[(v >> ((15 - i) * 4)) & 0xFU];
    }
    out[18] = '\0';
}

static void bsod_fmt_u32(uint32_t v, char out[12]) {
    char tmp[12];
    int n = 0;
    if (v == 0) {
        out[0] = '0';
        out[1] = '\0';
        return;
    }
    while (v > 0 && n < 11) {
        tmp[n++] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    for (int i = 0; i < n; ++i) out[i] = tmp[n - 1 - i];
    out[n] = '\0';
}

static const char* bugcheck_name(uint64_t code) {
    switch (code) {
        case 0x0000001EU: return "KMODE_EXCEPTION_NOT_HANDLED";
        case 0x0000003BU: return "SYSTEM_SERVICE_EXCEPTION";
        case 0x00000050U: return "PAGE_FAULT_IN_NONPAGED_AREA";
        case 0x0000005DU: return "UNSUPPORTED_PROCESSOR";
        case 0x00000079U: return "MISMATCHED_HAL";
        case 0x0000007BU: return "INACCESSIBLE_BOOT_DEVICE";
        case 0x0000007EU: return "SYSTEM_THREAD_EXCEPTION_NOT_HANDLED";
        case 0x000000A5U: return "ACPI_BIOS_ERROR";
        case 0x000000D1U: return "DRIVER_IRQL_NOT_LESS_OR_EQUAL";
        case 0x00000109U: return "CRITICAL_STRUCTURE_CORRUPTION";
        default:          return "KERNEL_STOP_ERROR";
    }
}

static void __stdcall u7gop_bugcheck_callback(PVOID Buffer, ULONG Length) {
    if (!Buffer || Length < sizeof(U7_BSOD_CTX)) return;
    const U7_BSOD_CTX* ctx = (const U7_BSOD_CTX*)Buffer;
    if (!ctx->FbVirt || ctx->Width < 320 || ctx->Height < 200 || ctx->PixelsPerScanLine < ctx->Width) {
        return;
    }

    const uint32_t bg = pack_color(ctx->PixelFormat, 0x00, 0x5A, 0xB5);
    const uint32_t fg = pack_color(ctx->PixelFormat, 0xFF, 0xFF, 0xFF);
    const uint32_t accent = pack_color(ctx->PixelFormat, 0xFF, 0xE0, 0x66);

    for (uint32_t y = 0; y < ctx->Height; ++y) {
        volatile uint32_t* line = ctx->FbVirt + (size_t)y * ctx->PixelsPerScanLine;
        for (uint32_t x = 0; x < ctx->Width; ++x) {
            line[x] = bg;
        }
    }

    const uint32_t scale = (ctx->Width >= 1920U) ? 3U : 2U;
    const uint32_t margin_x = 32U * scale;
    const uint32_t line_h = 12U * scale;
    uint32_t y = 28U * scale;

    bsod_draw_str(ctx, margin_x, y, scale + 1U, ":(", fg);
    y += 16U * (scale + 1U);

    bsod_draw_str(ctx, margin_x, y, scale, "WINDOWS 7 UEFI CLASS 3 STOP SCREEN [UEFISEVEN-NEXT V" U7_VERSION "]", accent);
    y += line_h * 2U;

    const uint64_t code = KiBugCheckData[0];
    const uint64_t p1   = KiBugCheckData[1];
    const uint64_t p2   = KiBugCheckData[2];
    const uint64_t p3   = KiBugCheckData[3];
    const uint64_t p4   = KiBugCheckData[4];

    char hex[19];
    bsod_draw_str(ctx, margin_x, y, scale, "STOP CODE : ", fg);
    bsod_fmt_hex64(code, hex);
    bsod_draw_str(ctx, margin_x + 12U * 8U * scale, y, scale, hex, accent);
    y += line_h;

    bsod_draw_str(ctx, margin_x, y, scale, "REASON    : ", fg);
    bsod_draw_str(ctx, margin_x + 12U * 8U * scale, y, scale, bugcheck_name(code), accent);
    y += line_h * 2U;

    const char* labels[4] = { "PARAM 1   : ", "PARAM 2   : ", "PARAM 3   : ", "PARAM 4   : " };
    const uint64_t params[4] = { p1, p2, p3, p4 };
    for (int i = 0; i < 4; ++i) {
        bsod_draw_str(ctx, margin_x, y, scale, labels[i], fg);
        bsod_fmt_hex64(params[i], hex);
        bsod_draw_str(ctx, margin_x + 12U * 8U * scale, y, scale, hex, fg);
        y += line_h;
    }

    y += line_h;
    bsod_draw_str(ctx, margin_x, y, scale, "GOP FB    : ", fg);
    bsod_fmt_hex64(ctx->FbPhys, hex);
    bsod_draw_str(ctx, margin_x + 12U * 8U * scale, y, scale, hex, fg);
    y += line_h;

    char num_w[12], num_h[12];
    bsod_fmt_u32(ctx->Width, num_w);
    bsod_fmt_u32(ctx->Height, num_h);
    bsod_draw_str(ctx, margin_x, y, scale, "GOP MODE  : ", fg);
    bsod_draw_str(ctx, margin_x + 12U * 8U * scale, y, scale, num_w, fg);
    uint32_t nw = 0;
    while (num_w[nw]) ++nw;
    bsod_draw_str(ctx, margin_x + (12U + nw) * 8U * scale, y, scale, " X ", fg);
    bsod_draw_str(ctx, margin_x + (15U + nw) * 8U * scale, y, scale, num_h, fg);
}

static uint32_t u7fb_get_flags(const ACPI_U7FB_TABLE* t) {
    const uint32_t hi = (t->Version >> 16) & 0xFFFFU;
    if (hi == 0U) {
        // Backward-compatible with v3.0.x UefiSevenNext.efi (Version == 1 -> display + BSOD)
        return U7FB_FLAG_DISPLAY | U7FB_FLAG_BSOD;
    }
    return hi;
}

static uint32_t compute_safe_fb_bytes(const ACPI_U7FB_TABLE* t) {
    const uint32_t ppsl = t->PixelsPerScanLine ? t->PixelsPerScanLine : t->Width;
    const uint64_t stride = (uint64_t)ppsl * 4ULL;
    const uint64_t min_sz = stride * (uint64_t)t->Height;
    uint64_t sz = t->FrameBufferSize;
    if (sz < min_sz || sz > U7GOP_MAX_MAP_BYTES) {
        sz = min_sz;
    }
    if (sz > U7GOP_MAX_MAP_BYTES) {
        sz = U7GOP_MAX_MAP_BYTES;
    }
    sz = (sz + 4095ULL) & ~4095ULL;
    return (uint32_t)sz;
}

static BOOLEAN query_u7fb_acpi(ACPI_U7FB_TABLE* out_tbl) {
    U7FB_QUERY_BUFFER q;
    VideoPortZeroMemory(&q, sizeof(q));
    q.ProviderSignature = ACPI_PROVIDER_SIGNATURE;
    q.Action = SYSTEM_FIRMWARE_TABLE_GET;
    q.TableID = ACPI_U7FB_TABLE_ID;
    q.TableBufferLength = (ULONG)sizeof(ACPI_U7FB_TABLE);

    ULONG ret_len = 0;
    const NTSTATUS st = ZwQuerySystemInformation(
        SYSTEM_FIRMWARE_TABLE_INFORMATION_CLASS, &q, (ULONG)sizeof(q), &ret_len);
    if (st != STATUS_SUCCESS) return 0;
    if (q.TableBufferLength < sizeof(ACPI_U7FB_TABLE)) return 0;

    const ACPI_U7FB_TABLE* t = &q.Table;
    if (t->Signature[0] != 'U' || t->Signature[1] != '7' ||
        t->Signature[2] != 'F' || t->Signature[3] != 'B') {
        return 0;
    }
    if (t->Length < sizeof(ACPI_U7FB_TABLE) || (t->Version & 0xFFFFU) != 1U) return 0;
    if (t->FrameBufferBase == 0 || t->Width == 0 || t->Height == 0) return 0;

    // Verify ACPI table byte checksum
    const uint8_t* raw = (const uint8_t*)t;
    uint8_t sum = 0;
    for (size_t i = 0; i < sizeof(ACPI_U7FB_TABLE); ++i) {
        sum = (uint8_t)(sum + raw[i]);
    }
    if (sum != 0) return 0;

    *out_tbl = *t;
    return 1;
}

static void ensure_bsod_renderer_registered(const ACPI_U7FB_TABLE* t) {
    if (g_BsodCtx.Registered) return;
    if ((u7fb_get_flags(t) & U7FB_FLAG_BSOD) == 0U) return;

    const uint32_t ppsl = t->PixelsPerScanLine ? t->PixelsPerScanLine : t->Width;
    const uint32_t map_bytes = compute_safe_fb_bytes(t);
    if (map_bytes == 0U || ppsl < t->Width) return;

    // Pre-map GOP framebuffer at PASSIVE_LEVEL so BugCheck callback (HIGH_LEVEL IRQL)
    // can safely write pixels without ever touching paging or MmMapIoSpace!
    PVOID va = MmMapIoSpace((LONGLONG)t->FrameBufferBase, (size_t)map_bytes, 0U /* MmNonCached */);
    if (!va) return;

    VideoPortZeroMemory(&g_BsodRecord, sizeof(g_BsodRecord));
    g_BsodCtx.FbVirt = (volatile uint32_t*)va;
    g_BsodCtx.FbPhys = t->FrameBufferBase;
    g_BsodCtx.Width = t->Width;
    g_BsodCtx.Height = t->Height;
    g_BsodCtx.PixelsPerScanLine = ppsl;
    g_BsodCtx.PixelFormat = t->PixelFormat;
    g_BsodCtx.MappedBytes = map_bytes;

    if (KeRegisterBugCheckCallback(
            &g_BsodRecord, u7gop_bugcheck_callback, &g_BsodCtx, (ULONG)sizeof(g_BsodCtx), g_BsodComp)) {
        g_BsodCtx.Registered = 1;
    } else {
        MmUnmapIoSpace(va, (size_t)map_bytes);
        g_BsodCtx.FbVirt = NULL;
    }
}

static void fill_mode_info(const U7GOP_EXT* ext, VIDEO_MODE_INFORMATION* m) {
    VideoPortZeroMemory(m, sizeof(*m));
    m->Length = sizeof(*m);
    m->ModeIndex = 0;
    m->VisScreenWidth = ext->Width;
    m->VisScreenHeight = ext->Height;
    m->ScreenStride = ext->Stride;
    m->NumberOfPlanes = 1;
    m->BitsPerPlane = 32;
    m->Frequency = 60;
    m->XMillimeter = (ext->Width * 254U) / 960U;
    m->YMillimeter = (ext->Height * 254U) / 960U;
    m->NumberRedBits = 8;
    m->NumberGreenBits = 8;
    m->NumberBlueBits = 8;
    if (ext->PixelFormat == 0U) {
        m->RedMask   = 0x000000FFU;
        m->GreenMask = 0x0000FF00U;
        m->BlueMask  = 0x00FF0000U;
    } else {
        m->RedMask   = 0x00FF0000U;
        m->GreenMask = 0x0000FF00U;
        m->BlueMask  = 0x000000FFU;
    }
    m->AttributeFlags = VIDEO_MODE_COLOR | VIDEO_MODE_GRAPHICS;
    m->VideoMemoryBitmapWidth = ext->PixelsPerScanLine;
    m->VideoMemoryBitmapHeight = ext->Height;
    m->DriverSpecificAttributeFlags = 0;
}

static VP_STATUS __stdcall u7gop_find_adapter(
    PVOID HwDeviceExtension, PVOID HwContext, const uint16_t* ArgumentString,
    PVOID ConfigInfo, UCHAR* Again) {
    (void)HwContext; (void)ArgumentString; (void)ConfigInfo;
    if (Again) *Again = 0;

    ACPI_U7FB_TABLE tbl;
    if (!query_u7fb_acpi(&tbl)) {
        return ERROR_DEV_NOT_EXIST;
    }

    ensure_bsod_renderer_registered(&tbl);
    if ((u7fb_get_flags(&tbl) & U7FB_FLAG_DISPLAY) == 0U) {
        return ERROR_DEV_NOT_EXIST;
    }

    // Claim legacy VGA ranges exclusively (without ever touching those ports) so inbox
    // VgaSave (vga.sys, Start=1) cleanly aborts on bare-metal PCIe GPU systems instead of
    // poking 0x3C4/0x3D4 or calling INT 10h and blanking the UEFI GOP display.
    VIDEO_ACCESS_RANGE vga_ranges[3];
    VideoPortZeroMemory(vga_ranges, sizeof(vga_ranges));
    vga_ranges[0].RangeStart = 0x3B0LL;   vga_ranges[0].RangeLength = 0x0CU;    vga_ranges[0].RangeInIoSpace = 1; vga_ranges[0].RangeVisible = 1;
    vga_ranges[1].RangeStart = 0x3C0LL;   vga_ranges[1].RangeLength = 0x20U;    vga_ranges[1].RangeInIoSpace = 1; vga_ranges[1].RangeVisible = 1;
    vga_ranges[2].RangeStart = 0xA0000LL; vga_ranges[2].RangeLength = 0x20000U; vga_ranges[2].RangeInIoSpace = 0; vga_ranges[2].RangeVisible = 1;
    (void)VideoPortVerifyAccessRanges(HwDeviceExtension, 3U, vga_ranges);

    U7GOP_EXT* ext = (U7GOP_EXT*)HwDeviceExtension;
    ext->FbBase = tbl.FrameBufferBase;
    ext->Width = tbl.Width;
    ext->Height = tbl.Height;
    ext->PixelsPerScanLine = tbl.PixelsPerScanLine ? tbl.PixelsPerScanLine : tbl.Width;
    ext->Stride = ext->PixelsPerScanLine * 4U;
    ext->FbSize = compute_safe_fb_bytes(&tbl);
    ext->PixelFormat = tbl.PixelFormat;

    static const uint16_t kAdapter[] = u"UefiSeven-Next v4 GOP Framebuffer";
    static const uint16_t kChip[]    = u"UEFI GOP Linear Framebuffer (ACPI U7FB)";
    static const uint16_t kDac[]     = u"Internal";
    static const uint16_t kBios[]    = u"UEFI GOP";
    VideoPortSetRegistryParameters(HwDeviceExtension, u"HardwareInformation.AdapterString", (PVOID)kAdapter, sizeof(kAdapter));
    VideoPortSetRegistryParameters(HwDeviceExtension, u"HardwareInformation.ChipType",      (PVOID)kChip,    sizeof(kChip));
    VideoPortSetRegistryParameters(HwDeviceExtension, u"HardwareInformation.DacType",       (PVOID)kDac,     sizeof(kDac));
    VideoPortSetRegistryParameters(HwDeviceExtension, u"HardwareInformation.BiosString",    (PVOID)kBios,    sizeof(kBios));
    VideoPortSetRegistryParameters(HwDeviceExtension, u"HardwareInformation.MemorySize",    &ext->FbSize,    sizeof(ext->FbSize));
    return NO_ERROR;
}

static BOOLEAN __stdcall u7gop_initialize(PVOID HwDeviceExtension) {
    (void)HwDeviceExtension;
    return 1;
}

static BOOLEAN __stdcall u7gop_start_io(PVOID HwDeviceExtension, VIDEO_REQUEST_PACKET* Vrp) {
    U7GOP_EXT* ext = (U7GOP_EXT*)HwDeviceExtension;
    STATUS_BLOCK* sb = Vrp->StatusBlock;
    sb->Status = NO_ERROR;
    sb->Information = 0;

    switch (Vrp->IoControlCode) {
        case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES: {
            if (Vrp->OutputBufferLength < sizeof(VIDEO_NUM_MODES)) {
                sb->Status = ERROR_INSUFFICIENT_BUFFER;
                return 1;
            }
            VIDEO_NUM_MODES* nm = (VIDEO_NUM_MODES*)Vrp->OutputBuffer;
            nm->NumModes = 1;
            nm->ModeInformationLength = sizeof(VIDEO_MODE_INFORMATION);
            sb->Information = sizeof(VIDEO_NUM_MODES);
            return 1;
        }
        case IOCTL_VIDEO_QUERY_AVAIL_MODES:
        case IOCTL_VIDEO_QUERY_CURRENT_MODE: {
            if (Vrp->OutputBufferLength < sizeof(VIDEO_MODE_INFORMATION)) {
                sb->Status = ERROR_INSUFFICIENT_BUFFER;
                return 1;
            }
            fill_mode_info(ext, (VIDEO_MODE_INFORMATION*)Vrp->OutputBuffer);
            sb->Information = sizeof(VIDEO_MODE_INFORMATION);
            return 1;
        }
        case IOCTL_VIDEO_SET_CURRENT_MODE:
        case IOCTL_VIDEO_RESET_DEVICE: {
            return 1;
        }
        case IOCTL_VIDEO_MAP_VIDEO_MEMORY: {
            if (Vrp->InputBufferLength < sizeof(VIDEO_MEMORY) ||
                Vrp->OutputBufferLength < sizeof(VIDEO_MEMORY_INFORMATION)) {
                sb->Status = ERROR_INSUFFICIENT_BUFFER;
                return 1;
            }
            VIDEO_MEMORY* req = (VIDEO_MEMORY*)Vrp->InputBuffer;
            VIDEO_MEMORY_INFORMATION* info = (VIDEO_MEMORY_INFORMATION*)Vrp->OutputBuffer;
            VideoPortZeroMemory(info, sizeof(*info));

            ULONG len = ext->FbSize;
            ULONG in_io_space = 0;
            PVOID va = req->RequestedVirtualAddress;
            VP_STATUS st = VideoPortMapMemory(HwDeviceExtension, (LONGLONG)ext->FbBase, &len, &in_io_space, &va);
            if (st != NO_ERROR) {
                sb->Status = st;
                return 1;
            }
            info->VideoRamBase = va;
            info->VideoRamLength = len;
            info->FrameBufferBase = va;
            info->FrameBufferLength = len;
            sb->Information = sizeof(VIDEO_MEMORY_INFORMATION);
            return 1;
        }
        case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY: {
            if (Vrp->InputBufferLength < sizeof(VIDEO_MEMORY)) {
                sb->Status = ERROR_INSUFFICIENT_BUFFER;
                return 1;
            }
            VIDEO_MEMORY* req = (VIDEO_MEMORY*)Vrp->InputBuffer;
            sb->Status = VideoPortUnmapMemory(HwDeviceExtension, req->RequestedVirtualAddress, NULL);
            return 1;
        }
        case IOCTL_VIDEO_SHARE_VIDEO_MEMORY: {
            if (Vrp->InputBufferLength < sizeof(VIDEO_SHARE_MEMORY) ||
                Vrp->OutputBufferLength < sizeof(VIDEO_SHARE_MEMORY_INFORMATION)) {
                sb->Status = ERROR_INSUFFICIENT_BUFFER;
                return 1;
            }
            VIDEO_SHARE_MEMORY* req = (VIDEO_SHARE_MEMORY*)Vrp->InputBuffer;
            VIDEO_SHARE_MEMORY_INFORMATION* info = (VIDEO_SHARE_MEMORY_INFORMATION*)Vrp->OutputBuffer;
            ULONG len = req->ViewSize ? req->ViewSize : ext->FbSize;
            if (req->ViewOffset + len > ext->FbSize) {
                sb->Status = ERROR_INVALID_PARAMETER;
                return 1;
            }
            ULONG in_io_space = 0;
            PVOID va = req->RequestedVirtualAddress;
            VP_STATUS st = VideoPortMapMemory(
                HwDeviceExtension, (LONGLONG)(ext->FbBase + req->ViewOffset), &len, &in_io_space, &va);
            if (st != NO_ERROR) {
                sb->Status = st;
                return 1;
            }
            info->SharedViewOffset = req->ViewOffset;
            info->SharedViewSize = len;
            info->VirtualAddress = va;
            sb->Information = sizeof(VIDEO_SHARE_MEMORY_INFORMATION);
            return 1;
        }
        case IOCTL_VIDEO_UNSHARE_VIDEO_MEMORY: {
            if (Vrp->InputBufferLength < sizeof(VIDEO_SHARE_MEMORY)) {
                sb->Status = ERROR_INSUFFICIENT_BUFFER;
                return 1;
            }
            VIDEO_SHARE_MEMORY* req = (VIDEO_SHARE_MEMORY*)Vrp->InputBuffer;
            sb->Status = VideoPortUnmapMemory(HwDeviceExtension, req->RequestedVirtualAddress, NULL);
            return 1;
        }
        default:
            sb->Status = ERROR_INVALID_FUNCTION;
            return 1;
    }
}

static USHORT g_RegPathBuf[260];
static UNICODE_STRING g_RegPath;

static ULONG init_u7gop_online(PVOID DriverObject, PVOID RegistryPath) {
    ACPI_U7FB_TABLE tbl;
    if (!query_u7fb_acpi(&tbl)) {
        return STATUS_SUCCESS;
    }

    // Always install UEFI GOP BSOD renderer when U7FB_FLAG_BSOD is set (even on FakeVESA!)
    ensure_bsod_renderer_registered(&tbl);

    // Only register VideoPort display miniport when U7FB_FLAG_DISPLAY is requested
    if ((u7fb_get_flags(&tbl) & U7FB_FLAG_DISPLAY) == 0U) {
        return STATUS_SUCCESS;
    }

    VIDEO_HW_INITIALIZATION_DATA init;
    VideoPortZeroMemory(&init, sizeof(init));
    init.HwInitDataSize = sizeof(init);
    init.AdapterInterfaceType = 0; // Internal
    init.HwFindAdapter = (PVOID)u7gop_find_adapter;
    init.HwInitialize = (PVOID)u7gop_initialize;
    init.HwStartIO = (PVOID)u7gop_start_io;
    init.HwDeviceExtensionSize = sizeof(U7GOP_EXT);
    return VideoPortInitialize(DriverObject, RegistryPath, &init, NULL);
}

static void __stdcall u7gop_reinit(PVOID DriverObject, PVOID Context, ULONG Count) {
    (void)Count;
    (void)init_u7gop_online(DriverObject, Context);
}

ULONG __stdcall DriverEntry(PVOID DriverObject, PVOID RegistryPath) {
    // If ACPI firmware table provider is already online (Start=1 System-Start / manual), initialize now.
    ACPI_U7FB_TABLE probe;
    if (query_u7fb_acpi(&probe)) {
        return init_u7gop_online(DriverObject, RegistryPath);
    }

    // Otherwise we are in early Start=0 Boot-Start: defer cleanly until after Phase 1 init.
    if (RegistryPath) {
        const UNICODE_STRING* src = (const UNICODE_STRING*)RegistryPath;
        USHORT bytes = src->Length;
        if (bytes > (USHORT)(sizeof(g_RegPathBuf) - sizeof(USHORT))) {
            bytes = (USHORT)(sizeof(g_RegPathBuf) - sizeof(USHORT));
        }
        const USHORT chars = (USHORT)(bytes / sizeof(USHORT));
        for (USHORT i = 0; i < chars; ++i) g_RegPathBuf[i] = src->Buffer[i];
        g_RegPathBuf[chars] = 0;
        g_RegPath.Length = (USHORT)(chars * sizeof(USHORT));
        g_RegPath.MaximumLength = (USHORT)sizeof(g_RegPathBuf);
        g_RegPath.Buffer = g_RegPathBuf;
        IoRegisterBootDriverReinitialization(DriverObject, u7gop_reinit, &g_RegPath);
        return STATUS_SUCCESS;
    }
    return init_u7gop_online(DriverObject, RegistryPath);
}
