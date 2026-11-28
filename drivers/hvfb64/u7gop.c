#include <stdint.h>
#include <stddef.h>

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
#define VIDEO_ENUM_NO_MORE_DEVICES 1248U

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
    uint32_t Version;             // 1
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

typedef void (__stdcall *PDRIVER_REINITIALIZE)(PVOID DriverObject, PVOID Context, ULONG Count);

__declspec(dllimport) ULONG __stdcall VideoPortInitialize(
    PVOID Argument1, PVOID Argument2, VIDEO_HW_INITIALIZATION_DATA* HwInitData, PVOID HwContext);
__declspec(dllimport) VP_STATUS __stdcall VideoPortMapMemory(
    PVOID HwDeviceExtension, LONGLONG PhysicalAddress, ULONG* Length, ULONG* InIoSpace, PVOID* VirtualAddress);
__declspec(dllimport) VP_STATUS __stdcall VideoPortUnmapMemory(
    PVOID HwDeviceExtension, PVOID VirtualAddress, PVOID ProcessHandle);
__declspec(dllimport) void __stdcall VideoPortZeroMemory(PVOID Destination, ULONG Length);
__declspec(dllimport) VP_STATUS __stdcall VideoPortSetRegistryParameters(
    PVOID HwDeviceExtension, const uint16_t* ValueName, PVOID ValueData, ULONG ValueDataLength);

__declspec(dllimport) void __stdcall IoRegisterBootDriverReinitialization(
    PVOID DriverObject, PDRIVER_REINITIALIZE DriverReinitializationRoutine, PVOID Context);
__declspec(dllimport) NTSTATUS __stdcall ZwQuerySystemInformation(
    ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength, ULONG* ReturnLength);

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
    if (t->Length < sizeof(ACPI_U7FB_TABLE) || t->Version != 1U) return 0;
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

    U7GOP_EXT* ext = (U7GOP_EXT*)HwDeviceExtension;
    ext->FbBase = tbl.FrameBufferBase;
    ext->Width = tbl.Width;
    ext->Height = tbl.Height;
    ext->PixelsPerScanLine = tbl.PixelsPerScanLine ? tbl.PixelsPerScanLine : tbl.Width;
    ext->Stride = ext->PixelsPerScanLine * 4U;
    uint64_t min_sz = (uint64_t)ext->Stride * (uint64_t)ext->Height;
    uint64_t sz = tbl.FrameBufferSize;
    if (sz < min_sz) sz = min_sz;
    sz = (sz + 4095ULL) & ~4095ULL;
    ext->FbSize = (uint32_t)sz;
    ext->PixelFormat = tbl.PixelFormat;

    static const uint16_t kAdapter[] = u"UefiSeven-Next GOP Framebuffer";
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

static ULONG init_videoport(PVOID DriverObject, PVOID RegistryPath) {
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
    (void)init_videoport(DriverObject, Context);
}

ULONG __stdcall DriverEntry(PVOID DriverObject, PVOID RegistryPath) {
    // If ACPI firmware table provider is already online (Start=1 System-Start / manual), initialize now.
    ACPI_U7FB_TABLE probe;
    if (query_u7fb_acpi(&probe)) {
        return init_videoport(DriverObject, RegistryPath);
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
        return 0;
    }
    return init_videoport(DriverObject, RegistryPath);
}
