#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef _MSC_VER
#define EFIAPI __cdecl
#else
#define EFIAPI __attribute__((ms_abi))
#endif

typedef uint8_t  BOOLEAN;
typedef uint16_t CHAR16;
typedef uint64_t UINTN;
typedef int64_t  INTN;
typedef uint64_t EFI_STATUS;
typedef void*    EFI_HANDLE;
typedef void*    EFI_EVENT;
typedef uint64_t EFI_PHYSICAL_ADDRESS;
typedef uint64_t EFI_VIRTUAL_ADDRESS;
typedef UINTN    EFI_TPL;

#define TPL_NOTIFY                        16ULL
#define EVT_SIGNAL_VIRTUAL_ADDRESS_CHANGE 0x60000202U

typedef void (EFIAPI *EFI_EVENT_NOTIFY)(EFI_EVENT Event, void* Context);

typedef enum {
    EfiResetCold,
    EfiResetWarm,
    EfiResetShutdown,
    EfiResetPlatformSpecific
} EFI_RESET_TYPE;

typedef void (EFIAPI *EFI_RESET_SYSTEM)(
    EFI_RESET_TYPE ResetType, EFI_STATUS ResetStatus, UINTN DataSize, void* ResetData);

#define EFI_SUCCESS              0ULL
#define EFI_ERROR_BIT            0x8000000000000000ULL
#define EFI_LOAD_ERROR           (EFI_ERROR_BIT | 1ULL)
#define EFI_INVALID_PARAMETER    (EFI_ERROR_BIT | 2ULL)
#define EFI_UNSUPPORTED          (EFI_ERROR_BIT | 3ULL)
#define EFI_BUFFER_TOO_SMALL     (EFI_ERROR_BIT | 5ULL)
#define EFI_OUT_OF_RESOURCES     (EFI_ERROR_BIT | 9ULL)
#define EFI_NOT_FOUND            (EFI_ERROR_BIT | 14ULL)
#define EFI_ERROR(s)             (((INTN)(s)) < 0)

#define EFI_FILE_MODE_READ       0x0000000000000001ULL

typedef struct {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
} EFI_GUID;

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* This, BOOLEAN ExtendedVerification);
    EFI_STATUS (EFIAPI *OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* This, const CHAR16* String);
    void* TestString;
    void* QueryMode;
    void* SetMode;
    EFI_STATUS (EFIAPI *SetAttribute)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* This, UINTN Attribute);
    EFI_STATUS (EFIAPI *ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* This);
    void* SetCursorPosition;
    void* EnableCursor;
    void* Mode;
};

typedef struct {
    uint8_t Type;
    uint8_t SubType;
    uint8_t Length[2];
} EFI_DEVICE_PATH_PROTOCOL;

typedef struct _EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;
struct _EFI_FILE_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (EFIAPI *Open)(EFI_FILE_PROTOCOL* This, EFI_FILE_PROTOCOL** NewHandle,
                              const CHAR16* FileName, uint64_t OpenMode, uint64_t Attributes);
    EFI_STATUS (EFIAPI *Close)(EFI_FILE_PROTOCOL* This);
    void* Delete;
    EFI_STATUS (EFIAPI *Read)(EFI_FILE_PROTOCOL* This, UINTN* BufferSize, void* Buffer);
    void* Write;
    EFI_STATUS (EFIAPI *GetPosition)(EFI_FILE_PROTOCOL* This, uint64_t* Position);
    EFI_STATUS (EFIAPI *SetPosition)(EFI_FILE_PROTOCOL* This, uint64_t Position);
    void* GetInfo;
    void* SetInfo;
    void* Flush;
};

typedef struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;
struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (EFIAPI *OpenVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* This, EFI_FILE_PROTOCOL** Root);
};

typedef struct _EFI_LEGACY_REGION_PROTOCOL EFI_LEGACY_REGION_PROTOCOL;
struct _EFI_LEGACY_REGION_PROTOCOL {
    EFI_STATUS (EFIAPI *Decode)(EFI_LEGACY_REGION_PROTOCOL* This, uint32_t Start, uint32_t Length,
                                BOOLEAN* On);
    EFI_STATUS (EFIAPI *Lock)(EFI_LEGACY_REGION_PROTOCOL* This, uint32_t Start, uint32_t Length,
                              uint32_t* Granularity);
    EFI_STATUS (EFIAPI *BootLock)(EFI_LEGACY_REGION_PROTOCOL* This, uint32_t Start, uint32_t Length,
                                  uint32_t* Granularity);
    EFI_STATUS (EFIAPI *UnLock)(EFI_LEGACY_REGION_PROTOCOL* This, uint32_t Start, uint32_t Length,
                                uint32_t* Granularity);
};

typedef struct _EFI_LEGACY_REGION2_PROTOCOL EFI_LEGACY_REGION2_PROTOCOL;
struct _EFI_LEGACY_REGION2_PROTOCOL {
    EFI_STATUS (EFIAPI *Decode)(EFI_LEGACY_REGION2_PROTOCOL* This, uint32_t Start, uint32_t Length,
                                uint32_t* Granularity, BOOLEAN* On);
    EFI_STATUS (EFIAPI *Lock)(EFI_LEGACY_REGION2_PROTOCOL* This, uint32_t Start, uint32_t Length,
                              uint32_t* Granularity);
    EFI_STATUS (EFIAPI *BootLock)(EFI_LEGACY_REGION2_PROTOCOL* This, uint32_t Start, uint32_t Length,
                                  uint32_t* Granularity);
    EFI_STATUS (EFIAPI *UnLock)(EFI_LEGACY_REGION2_PROTOCOL* This, uint32_t Start, uint32_t Length,
                                uint32_t* Granularity);
    void* GetInfo;
};

typedef enum {
    AllocateAnyPages,
    AllocateMaxAddress,
    AllocateAddress
} EFI_ALLOCATE_TYPE;

typedef enum {
    EfiReservedMemoryType,
    EfiLoaderCode,
    EfiLoaderData,
    EfiBootServicesCode,
    EfiBootServicesData,
    EfiRuntimeServicesCode,
    EfiRuntimeServicesData,
    EfiConventionalMemory,
    EfiUnusableMemory,
    EfiACPIReclaimMemory,
    EfiACPIMemoryNVS
} EFI_MEMORY_TYPE;

typedef enum {
    EFI_NATIVE_INTERFACE
} EFI_INTERFACE_TYPE;

typedef struct {
    EFI_GUID VendorGuid;
    void*    VendorTable;
} EFI_CONFIGURATION_TABLE;

typedef EFI_STATUS (EFIAPI *EFI_EXIT_BOOT_SERVICES)(EFI_HANDLE ImageHandle, UINTN MapKey);

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void* RaiseTPL;                                                                 // 0x18
    void* RestoreTPL;                                                               // 0x20
    EFI_STATUS (EFIAPI *AllocatePages)(EFI_ALLOCATE_TYPE, EFI_MEMORY_TYPE, UINTN, EFI_PHYSICAL_ADDRESS*); // 0x28
    EFI_STATUS (EFIAPI *FreePages)(EFI_PHYSICAL_ADDRESS, UINTN);                    // 0x30
    void* GetMemoryMap;                                                             // 0x38
    EFI_STATUS (EFIAPI *AllocatePool)(EFI_MEMORY_TYPE, UINTN, void**);              // 0x40
    EFI_STATUS (EFIAPI *FreePool)(void*);                                           // 0x48
    EFI_STATUS (EFIAPI *CreateEvent)(uint32_t Type, EFI_TPL NotifyTpl,
                                     EFI_EVENT_NOTIFY NotifyFunction,
                                     void* NotifyContext, EFI_EVENT* Event);        // 0x50
    void* SetTimer;                                                                 // 0x58
    void* WaitForEvent;                                                             // 0x60
    void* SignalEvent;                                                              // 0x68
    void* CloseEvent;                                                               // 0x70
    void* CheckEvent;                                                               // 0x78
    EFI_STATUS (EFIAPI *InstallProtocolInterface)(EFI_HANDLE*, const EFI_GUID*, EFI_INTERFACE_TYPE, void*); // 0x80
    void* ReinstallProtocolInterface;                                               // 0x88
    void* UninstallProtocolInterface;                                               // 0x90
    EFI_STATUS (EFIAPI *HandleProtocol)(EFI_HANDLE, const EFI_GUID*, void**);       // 0x98
    void* Reserved;                                                                 // 0xA0
    void* RegisterProtocolNotify;                                                   // 0xA8
    void* LocateHandle;                                                             // 0xB0
    void* LocateDevicePath;                                                         // 0xB8
    EFI_STATUS (EFIAPI *InstallConfigurationTable)(const EFI_GUID*, void*);         // 0xC0
    EFI_STATUS (EFIAPI *LoadImage)(BOOLEAN, EFI_HANDLE, EFI_DEVICE_PATH_PROTOCOL*, void*, UINTN, EFI_HANDLE*); // 0xC8
    EFI_STATUS (EFIAPI *StartImage)(EFI_HANDLE, UINTN*, CHAR16**);                  // 0xD0
    EFI_STATUS (EFIAPI *Exit)(EFI_HANDLE, EFI_STATUS, UINTN, CHAR16*);              // 0xD8
    void* UnloadImage;                                                              // 0xE0
    EFI_EXIT_BOOT_SERVICES ExitBootServices;                                        // 0xE8
    void* GetNextMonotonicCount;                                                    // 0xF0
    EFI_STATUS (EFIAPI *Stall)(UINTN Microseconds);                                 // 0xF8
    void* SetWatchdogTimer;                                                         // 0x100
    void* ConnectController;                                                        // 0x108
    void* DisconnectController;                                                     // 0x110
    void* OpenProtocol;                                                             // 0x118
    void* CloseProtocol;                                                            // 0x120
    void* OpenProtocolInformation;                                                  // 0x128
    void* ProtocolsPerHandle;                                                       // 0x130
    void* LocateHandleBuffer;                                                       // 0x138
    EFI_STATUS (EFIAPI *LocateProtocol)(const EFI_GUID*, void*, void**);            // 0x140
    void* InstallMultipleProtocolInterfaces;                                        // 0x148
    void* UninstallMultipleProtocolInterfaces;                                      // 0x150
    EFI_STATUS (EFIAPI *CalculateCrc32)(const void*, UINTN, uint32_t*);             // 0x158
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;                                                           // 0x00
    void* GetTime;                                                                  // 0x18
    void* SetTime;                                                                  // 0x20
    void* GetWakeupTime;                                                            // 0x28
    void* SetWakeupTime;                                                            // 0x30
    void* SetVirtualAddressMap;                                                     // 0x38
    EFI_STATUS (EFIAPI *ConvertPointer)(UINTN DebugDisposition, void** Address);    // 0x40
    void* GetVariable;                                                              // 0x48
    void* GetNextVariableName;                                                      // 0x50
    void* SetVariable;                                                              // 0x58
    void* GetNextHighMonotonicCount;                                                // 0x60
    EFI_RESET_SYSTEM ResetSystem;                                                   // 0x68
} EFI_RUNTIME_SERVICES;

_Static_assert(offsetof(EFI_BOOT_SERVICES, CreateEvent) == 0x50, "EFI_BOOT_SERVICES.CreateEvent offset");
_Static_assert(offsetof(EFI_BOOT_SERVICES, ExitBootServices) == 0xE8, "EFI_BOOT_SERVICES.ExitBootServices offset");
_Static_assert(offsetof(EFI_BOOT_SERVICES, CalculateCrc32) == 0x158, "EFI_BOOT_SERVICES.CalculateCrc32 offset");
_Static_assert(offsetof(EFI_RUNTIME_SERVICES, SetVirtualAddressMap) == 0x38, "EFI_RUNTIME_SERVICES.SetVirtualAddressMap offset");
_Static_assert(offsetof(EFI_RUNTIME_SERVICES, ConvertPointer) == 0x40, "EFI_RUNTIME_SERVICES.ConvertPointer offset");
_Static_assert(offsetof(EFI_RUNTIME_SERVICES, ResetSystem) == 0x68, "EFI_RUNTIME_SERVICES.ResetSystem offset");

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16* FirmwareVendor;                                 // 0x18
    uint32_t FirmwareRevision;                              // 0x20
    EFI_HANDLE ConsoleInHandle;                             // 0x28
    void* ConIn;                                            // 0x30
    EFI_HANDLE ConsoleOutHandle;                            // 0x38
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* ConOut;                // 0x40
    EFI_HANDLE StandardErrorHandle;                         // 0x48
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL* StdErr;                // 0x50
    EFI_RUNTIME_SERVICES* RuntimeServices;                  // 0x58
    EFI_BOOT_SERVICES* BootServices;                        // 0x60
    UINTN NumberOfTableEntries;                             // 0x68
    EFI_CONFIGURATION_TABLE* ConfigurationTable;            // 0x70
} EFI_SYSTEM_TABLE;

typedef struct {
    uint32_t Revision;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE* SystemTable;
    EFI_HANDLE DeviceHandle;
    EFI_DEVICE_PATH_PROTOCOL* FilePath;
    void* Reserved;
    uint32_t LoadOptionsSize;
    void* LoadOptions;
    void* ImageBase;
    uint64_t ImageSize;
    EFI_MEMORY_TYPE ImageCodeType;
    EFI_MEMORY_TYPE ImageDataType;
    void* Unload;
} EFI_LOADED_IMAGE_PROTOCOL;

typedef struct {
    uint32_t Version;
    uint32_t HorizontalResolution;
    uint32_t VerticalResolution;
    uint32_t PixelFormat;
    uint32_t RedMask;
    uint32_t GreenMask;
    uint32_t BlueMask;
    uint32_t ReservedMask;
    uint32_t PixelsPerScanLine;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    uint32_t MaxMode;
    uint32_t Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* Info;
    UINTN SizeOfInfo;
    EFI_PHYSICAL_ADDRESS FrameBufferBase;
    UINTN FrameBufferSize;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

typedef struct _EFI_GRAPHICS_OUTPUT_PROTOCOL EFI_GRAPHICS_OUTPUT_PROTOCOL;
struct _EFI_GRAPHICS_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL* This, uint32_t ModeNumber,
                                   UINTN* SizeOfInfo, EFI_GRAPHICS_OUTPUT_MODE_INFORMATION** Info);
    EFI_STATUS (EFIAPI *SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL* This, uint32_t ModeNumber);
    void* Blt;
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE* Mode;
};

// Well-known UEFI GUIDs
static const EFI_GUID gEfiLoadedImageProtocolGuid = {
    0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};
static const EFI_GUID gEfiDevicePathProtocolGuid = {
    0x09576E91, 0x6D3F, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};
static const EFI_GUID gEfiSimpleFileSystemProtocolGuid = {
    0x0964E5B22, 0x6459, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};
static const EFI_GUID gEfiGraphicsOutputProtocolGuid = {
    0x9042A9DE, 0x23DC, 0x4A38, {0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A}
};
static const EFI_GUID gEfiLegacyRegionProtocolGuid = {
    0x0FC9013A, 0x0568, 0x4BA9, {0x9B, 0x7E, 0xC9, 0xC3, 0x90, 0xA6, 0x60, 0x9B}
};
static const EFI_GUID gEfiLegacyRegion2ProtocolGuid = {
    0x70101EAF, 0x85DF, 0x440C, {0xB3, 0x56, 0x8E, 0xE3, 0x6F, 0xEF, 0x24, 0xF0}
};
static const EFI_GUID gEfiAcpi20TableGuid = {
    0x8868E871, 0xE4F1, 0x11D3, {0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81}
};
static const EFI_GUID gEfiAcpi10TableGuid = {
    0xEB9D2D30, 0x2D88, 0x11D3, {0x9A, 0x16, 0x00, 0x90, 0x27, 0x3F, 0xC1, 0x4D}
};

// Custom protocol exposed by UefiSevenNextDxe.efi to UefiSevenNext.efi loader
static const EFI_GUID gUefiSevenNextProtocolGuid = {
    0x7A5E1102, 0x2026, 0x4E58, {0x97, 0x55, 0x45, 0x46, 0x49, 0x37, 0x4E, 0x58}
};

// Runtime configuration parsed from UefiSeven.ini (100% compatible with classic UefiSeven 1.30)
typedef struct {
    BOOLEAN verbose;           // default 0 (silent boot)
    BOOLEAN skiperrors;        // default 1 (unattended boot)
    BOOLEAN force_fakevesa;    // default 0 (auto: FakeVESA if C0000 unlockable & non-Hyper-V, else GOP U7FB)
    BOOLEAN force_u7fb;        // default 0 (1 = skip FakeVESA and force ACPI U7FB GOP path for u7gop.sys)
    BOOLEAN gop_acpi_table;    // default 1 (emit read-only ACPI "U7FB" table for u7gop.sys)
    BOOLEAN hyperv_patches;    // default 1 (enable platform-gated Gen 2 patches ONLY when Hyper-V Gen 2 detected)
    BOOLEAN smp_patch;         // default 1 (fix HalStartNextProcessor [reg+0x467] for multi-vCPU Gen 2)
    BOOLEAN ibrs_patch;        // default 1 (fix Win7 ESU spurious 0x5D 'IBRS' on asymmetric/Gen 2 APs)
    BOOLEAN crash_msr;         // default 0 (debug-only Hyper-V Crash MSR hook in KeBugCheckEx)
    BOOLEAN loaded_from_ini;   // 1 if UefiSeven.ini was found & parsed
} U7_CONFIG;

#define U7FB_FLAG_DISPLAY (1U << 0) // u7gop.sys owns primary 32-bpp UEFI GOP display
#define U7FB_FLAG_BSOD    (1U << 1) // u7gop.sys registers official UEFI GOP BSOD renderer

typedef struct {
    BOOLEAN  valid;
    uint64_t fb_base;
    uint64_t fb_size;
    uint32_t width;
    uint32_t height;
    uint32_t pixels_per_scanline;
    uint32_t pixel_format;     // 0 = RGBX, 1 = BGRX
    uint32_t u7fb_flags;       // U7FB_FLAG_* encoded into ACPI U7FB Version high16
} U7_GOP_INFO;

typedef enum {
    U7_DISPLAY_NONE = 0,
    U7_DISPLAY_NATIVE_VBIOS = 1,
    U7_DISPLAY_FAKE_VESA = 2,
    U7_DISPLAY_UEFI_GOP_U7FB = 3
} U7_DISPLAY_STRATEGY;

typedef struct {
    BOOLEAN patched_madt;
    BOOLEAN patched_fadt;
    BOOLEAN patched_dsdt;
    BOOLEAN installed_u7fb;
    BOOLEAN acpi_no_pm1a;      // Hardware-Reduced ACPI / missing PM1a_CNT_BLK (requires EnterAcpiMode guard)
    uint16_t sleep_ctrl_port;  // ACPI 5.0 FADT SLEEP_CONTROL_REG (System I/O) or PM1a_CNT_BLK+1
    uint8_t  s5_slp_typ;       // DSDT \_S5 SLP_TYPa value (0..7)
    uint8_t  _pad_rep;
    uint32_t madt_flags_before;
    uint32_t madt_flags_after;
    uint32_t pm_tmr_before;
    uint32_t pm_tmr_after;
    uint32_t pm1a_cnt_before;
    uint32_t pm1a_cnt_after;
} ACPI_PATCH_REPORT;

typedef struct {
    uint32_t Version;
    uint32_t Flags;
    EFI_STATUS (EFIAPI *Configure)(const U7_CONFIG* Config, const U7_GOP_INFO* Gop, BOOLEAN InHyperV);
    EFI_STATUS (EFIAPI *PatchAcpi)(BOOLEAN ForceMadt, ACPI_PATCH_REPORT* OutReport);
    EFI_STATUS (EFIAPI *HookBootManager)(void* ImageBase, uint64_t ImageSize);
} UEFISEVEN_NEXT_PROTOCOL;

// ACPI packed structures
#pragma pack(push, 1)
typedef struct {
    char     Signature[8];   // "RSD PTR "
    uint8_t  Checksum;
    char     OemId[6];
    uint8_t  Revision;
    uint32_t RsdtAddress;
    uint32_t Length;
    uint64_t XsdtAddress;
    uint8_t  ExtendedChecksum;
    uint8_t  Reserved[3];
} ACPI_RSDP;

typedef struct {
    char     Signature[4];
    uint32_t Length;
    uint8_t  Revision;
    uint8_t  Checksum;
    char     OemId[6];
    char     OemTableId[8];
    uint32_t OemRevision;
    uint32_t CreatorId;
    uint32_t CreatorRevision;
} ACPI_SDT_HEADER;

typedef struct {
    uint8_t  AddressSpaceId; // 0=SystemMemory, 1=SystemIO
    uint8_t  RegisterBitWidth;
    uint8_t  RegisterBitOffset;
    uint8_t  AccessSize;
    uint64_t Address;
} ACPI_GAS;

typedef struct {
    ACPI_SDT_HEADER Hdr;           // 0x00..0x23
    uint32_t LocalApicAddress;     // 0x24
    uint32_t Flags;                // 0x28 (bit 0 = PCAT_COMPAT)
} ACPI_MADT;

typedef struct {
    ACPI_SDT_HEADER Hdr;           // 0x00..0x23
    uint32_t FirmwareCtrl;         // 0x24
    uint32_t Dsdt;                 // 0x28
    uint8_t  Reserved0;            // 0x2C
    uint8_t  PreferredPmProfile;   // 0x2D
    uint16_t SciInt;               // 0x2E
    uint32_t SmiCmd;               // 0x30
    uint8_t  AcpiEnable;           // 0x34
    uint8_t  AcpiDisable;          // 0x35
    uint8_t  S4BiosReq;            // 0x36
    uint8_t  PstateCnt;            // 0x37
    uint32_t Pm1aEvtBlk;           // 0x38
    uint32_t Pm1bEvtBlk;           // 0x3C
    uint32_t Pm1aCntBlk;           // 0x40
    uint32_t Pm1bCntBlk;           // 0x44
    uint32_t Pm2CntBlk;            // 0x48
    uint32_t PmTmrBlk;             // 0x4C
    uint32_t Gpe0Blk;              // 0x50
    uint32_t Gpe1Blk;              // 0x54
    uint8_t  Pm1EvtLen;            // 0x58
    uint8_t  Pm1CntLen;            // 0x59
    uint8_t  Pm2CntLen;            // 0x5A
    uint8_t  PmTmrLen;             // 0x5B
    uint8_t  Gpe0BlkLen;           // 0x5C
    uint8_t  Gpe1BlkLen;           // 0x5D
    uint8_t  Gpe1Base;             // 0x5E
    uint8_t  CstCnt;               // 0x5F
    uint16_t PLvl2Lat;             // 0x60
    uint16_t PLvl3Lat;             // 0x62
    uint16_t FlushSize;            // 0x64
    uint16_t FlushStride;          // 0x66
    uint8_t  DutyOffset;           // 0x68
    uint8_t  DutyWidth;            // 0x69
    uint8_t  DayAlrm;              // 0x6A
    uint8_t  MonAlrm;              // 0x6B
    uint8_t  Century;              // 0x6C
    uint16_t IapcBootArch;         // 0x6D
    uint8_t  Reserved1;            // 0x6F
    uint32_t Flags;                // 0x70
    ACPI_GAS ResetReg;             // 0x74
    uint8_t  ResetValue;           // 0x80
    uint16_t ArmBootArch;          // 0x81
    uint8_t  FadtMinorVersion;     // 0x83
    uint64_t X_FirmwareCtrl;       // 0x84
    uint64_t X_Dsdt;               // 0x8C
    ACPI_GAS X_Pm1aEvtBlk;         // 0x94
    ACPI_GAS X_Pm1bEvtBlk;         // 0xA0
    ACPI_GAS X_Pm1aCntBlk;         // 0xAC
    ACPI_GAS X_Pm1bCntBlk;         // 0xB8
    ACPI_GAS X_Pm2CntBlk;          // 0xC4
    ACPI_GAS X_PmTmrBlk;           // 0xD0
    ACPI_GAS X_Gpe0Blk;            // 0xDC
    ACPI_GAS X_Gpe1Blk;            // 0xE8
} ACPI_FADT;

// Custom read-only ACPI table "U7FB" published in XSDT/RSDT for u7gop.sys (zero PE tampering!)
typedef struct {
    ACPI_SDT_HEADER Hdr;           // 0x00..0x23 (Signature="U7FB", Length=68, Revision=1)
    uint32_t Version;              // 0x24 (1)
    uint32_t PixelFormat;          // 0x28 (0=RGBX, 1=BGRX)
    uint64_t FrameBufferBase;      // 0x2C
    uint64_t FrameBufferSize;      // 0x34
    uint32_t Width;                // 0x3C
    uint32_t Height;               // 0x40
    uint32_t PixelsPerScanLine;    // 0x44
} ACPI_U7FB_TABLE;
#pragma pack(pop)

// Compile-time ABI offset checks
_Static_assert(offsetof(EFI_BOOT_SERVICES, InstallConfigurationTable) == 0xC0, "BS.InstallConfigurationTable");
_Static_assert(offsetof(EFI_BOOT_SERVICES, LoadImage) == 0xC8, "BS.LoadImage");
_Static_assert(offsetof(EFI_BOOT_SERVICES, StartImage) == 0xD0, "BS.StartImage");
_Static_assert(offsetof(EFI_BOOT_SERVICES, ExitBootServices) == 0xE8, "BS.ExitBootServices");
_Static_assert(offsetof(EFI_BOOT_SERVICES, LocateProtocol) == 0x140, "BS.LocateProtocol");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, ConOut) == 0x40, "ST.ConOut");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, BootServices) == 0x60, "ST.BootServices");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, ConfigurationTable) == 0x70, "ST.ConfigurationTable");
_Static_assert(offsetof(ACPI_MADT, Flags) == 0x28, "MADT.Flags");
_Static_assert(offsetof(ACPI_FADT, PmTmrBlk) == 0x4C, "FADT.PmTmrBlk");
_Static_assert(offsetof(ACPI_FADT, X_PmTmrBlk) == 0xD0, "FADT.X_PmTmrBlk");
_Static_assert(offsetof(ACPI_FADT, X_Pm1aCntBlk) == 0xAC, "FADT.X_Pm1aCntBlk");
_Static_assert(sizeof(ACPI_U7FB_TABLE) == 72, "ACPI_U7FB_TABLE must be 72 bytes");

// NT x64 LOADER_PARAMETER_BLOCK / KLDR_DATA_TABLE_ENTRY (Windows 7 SP1 x64)
typedef struct _NT_LIST_ENTRY {
    struct _NT_LIST_ENTRY* Flink;
    struct _NT_LIST_ENTRY* Blink;
} NT_LIST_ENTRY;

typedef struct {
    uint16_t Length;
    uint16_t MaximumLength;
    uint32_t _pad;
    CHAR16*  Buffer;
} NT_UNICODE_STRING;

typedef struct {
    NT_LIST_ENTRY     InLoadOrderLinks;  // 0x00
    void*             ExceptionTable;    // 0x10
    uint32_t          ExceptionTableSize;// 0x18
    uint32_t          _pad0;             // 0x1C
    void*             GpValue;           // 0x20
    void*             NonPagedDebugInfo; // 0x28
    void*             DllBase;           // 0x30
    void*             EntryPoint;        // 0x38
    uint32_t          SizeOfImage;       // 0x40
    uint32_t          _pad1;             // 0x44
    NT_UNICODE_STRING FullDllName;       // 0x48
    NT_UNICODE_STRING BaseDllName;       // 0x58
} NT_KLDR_DATA_TABLE_ENTRY;

typedef struct {
    uint32_t      OsMajorVersion;        // 0x00
    uint32_t      OsMinorVersion;        // 0x04
    uint32_t      Size;                  // 0x08
    uint32_t      Reserved;              // 0x0C
    NT_LIST_ENTRY LoadOrderListHead;     // 0x10
} NT_LOADER_PARAMETER_BLOCK;

_Static_assert(offsetof(NT_KLDR_DATA_TABLE_ENTRY, DllBase) == 0x30, "KLDR.DllBase");
_Static_assert(offsetof(NT_KLDR_DATA_TABLE_ENTRY, SizeOfImage) == 0x40, "KLDR.SizeOfImage");
_Static_assert(offsetof(NT_KLDR_DATA_TABLE_ENTRY, BaseDllName) == 0x58, "KLDR.BaseDllName");
_Static_assert(offsetof(NT_LOADER_PARAMETER_BLOCK, LoadOrderListHead) == 0x10, "LPB.LoadOrderListHead");

#ifdef _MSC_VER
#include <intrin.h>
#endif

// Minimal freestanding helpers (strictly integer/string ops -- NEVER emit XMM/SSE inside bootmgr/winload!)
static inline void u7_memcpy(void* dst, const void* src, size_t n) {
#ifdef _MSC_VER
    __movsb((unsigned char*)dst, (const unsigned char*)src, n);
#else
    volatile uint8_t* d = (volatile uint8_t*)dst;
    const volatile uint8_t* s = (const volatile uint8_t*)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
#endif
}

static inline void u7_memset(void* dst, uint8_t val, size_t n) {
#ifdef _MSC_VER
    __stosb((unsigned char*)dst, val, n);
#else
    volatile uint8_t* d = (volatile uint8_t*)dst;
    for (size_t i = 0; i < n; ++i) d[i] = val;
#endif
}

static inline int u7_memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* x = (const uint8_t*)a;
    const uint8_t* y = (const uint8_t*)b;
    for (size_t i = 0; i < n; ++i) {
        if (x[i] != y[i]) return (int)x[i] - (int)y[i];
    }
    return 0;
}

static inline BOOLEAN u7_guid_eq(const EFI_GUID* a, const EFI_GUID* b) {
    return u7_memcmp(a, b, sizeof(EFI_GUID)) == 0;
}

static inline void u7_puts(EFI_SYSTEM_TABLE* st, const CHAR16* s) {
    if (st && st->ConOut && st->ConOut->OutputString) {
        st->ConOut->OutputString(st->ConOut, s);
    }
}

static inline void u7_put_hex64(EFI_SYSTEM_TABLE* st, uint64_t v) {
    static const CHAR16 kHex[] = u"0123456789ABCDEF";
    CHAR16 buf[19];
    buf[0] = u'0';
    buf[1] = u'x';
    for (int i = 0; i < 16; ++i) {
        buf[2 + i] = kHex[(v >> ((15 - i) * 4)) & 0xFU];
    }
    buf[18] = 0;
    u7_puts(st, buf);
}

static inline void u7_put_hex32(EFI_SYSTEM_TABLE* st, uint32_t v) {
    static const CHAR16 kHex[] = u"0123456789ABCDEF";
    CHAR16 buf[11];
    buf[0] = u'0';
    buf[1] = u'x';
    for (int i = 0; i < 8; ++i) {
        buf[2 + i] = kHex[(v >> ((7 - i) * 4)) & 0xFU];
    }
    buf[10] = 0;
    u7_puts(st, buf);
}
