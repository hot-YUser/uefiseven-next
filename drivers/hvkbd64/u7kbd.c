// UefiSeven-Next: Clean-Room Hyper-V Gen 2 VMBus Synthetic Keyboard Driver (u7kbd.sys)
// SPDX-License-Identifier: MIT
//
// Zero-WDK, zero-KMDF, freestanding x64 WDM PnP keyboard port driver for Windows 7 SP1.
// Binds to VMBUS\{f912ad6d-2b17-48ea-bd65-f927a61c7684} underneath inbox kbdclass.sys.
// Communicates directly with inbox Win7 vmbus.sys PDO via its native channel interface
// ({73518b7b-7cc5-4631-9884-f8b31383e6d8}) and standard Hyper-V VMBus ring buffers.

#include <stddef.h>
#include <stdint.h>
#include <intrin.h>

#ifdef _MSC_VER
#pragma function(memset)
#pragma function(memcpy)
#endif

void* __cdecl memset(void* dst, int val, size_t len) {
    volatile uint8_t* p = (volatile uint8_t*)dst;
    while (len--) *p++ = (uint8_t)val;
    return dst;
}

void* __cdecl memcpy(void* dst, const void* src, size_t len) {
    uint8_t* d = (uint8_t*)dst;
    const uint8_t* s = (const uint8_t*)src;
    while (len--) *d++ = *s++;
    return dst;
}

// =============================================================================
// Minimal x64 NT WDM Kernel ABI Definitions (Zero WDK Required)
// =============================================================================
typedef int32_t  NTSTATUS;
typedef uint8_t  BOOLEAN;
typedef uint8_t  KIRQL;
typedef int8_t   CCHAR;
typedef uint64_t ULONG_PTR;
typedef uint64_t KSPIN_LOCK;
typedef void*    PVOID;

#define NT_SUCCESS(s)                 ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS                ((NTSTATUS)0x00000000L)
#define STATUS_PENDING                ((NTSTATUS)0x00000103L)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_INVALID_PARAMETER      ((NTSTATUS)0xC000000DL)
#define STATUS_BUFFER_TOO_SMALL       ((NTSTATUS)0xC0000023L)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_NOT_SUPPORTED          ((NTSTATUS)0xC00000BBL)
#define STATUS_UNSUCCESSFUL           ((NTSTATUS)0xC0000001L)

#define PASSIVE_LEVEL                 0
#define DISPATCH_LEVEL                2

#define FILE_DEVICE_KEYBOARD          0x0000000BU
#define DO_BUFFERED_IO                0x00000004U
#define DO_DEVICE_INITIALIZING        0x00000080U
#define DO_POWER_PAGABLE              0x00002000U

#define IRP_MJ_CREATE                 0x00U
#define IRP_MJ_CLOSE                  0x02U
#define IRP_MJ_DEVICE_CONTROL         0x0EU
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0FU
#define IRP_MJ_SHUTDOWN               0x10U
#define IRP_MJ_POWER                  0x16U
#define IRP_MJ_SYSTEM_CONTROL         0x17U
#define IRP_MJ_PNP                    0x1BU
#define IRP_MJ_MAXIMUM_FUNCTION       0x1BU

#define POWER_INFO_STATE_NOTIFY_HANDLER 17U

#define IRP_MN_START_DEVICE           0x00U
#define IRP_MN_QUERY_REMOVE_DEVICE    0x01U
#define IRP_MN_REMOVE_DEVICE          0x02U
#define IRP_MN_CANCEL_REMOVE_DEVICE   0x03U
#define IRP_MN_STOP_DEVICE            0x04U
#define IRP_MN_QUERY_STOP_DEVICE      0x05U
#define IRP_MN_CANCEL_STOP_DEVICE     0x06U
#define IRP_MN_QUERY_INTERFACE        0x08U
#define IRP_MN_SURPRISE_REMOVAL       0x17U

#define SL_INVOKE_ON_CANCEL           0x20U
#define SL_INVOKE_ON_SUCCESS          0x40U
#define SL_INVOKE_ON_ERROR            0x80U

#define IO_NO_INCREMENT               0
#define NonPagedPool                  0
#define NotificationEvent             0
#define Executive                     0
#define KernelMode                    0

// Keyboard IOCTL codes (WDK ntddkbd.h / kbdmou.h)
#define IOCTL_KEYBOARD_QUERY_ATTRIBUTES            0x000B0000U
#define IOCTL_KEYBOARD_SET_TYPEMATIC               0x000B0004U
#define IOCTL_KEYBOARD_SET_INDICATORS              0x000B0008U
#define IOCTL_KEYBOARD_QUERY_TYPEMATIC             0x000B0020U
#define IOCTL_KEYBOARD_QUERY_INDICATORS            0x000B0040U
#define IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION 0x000B0080U
#define IOCTL_INTERNAL_KEYBOARD_CONNECT            0x000B0203U
#define IOCTL_INTERNAL_KEYBOARD_DISCONNECT         0x000B0403U
#define IOCTL_INTERNAL_KEYBOARD_ENABLE             0x000B0803U
#define IOCTL_INTERNAL_KEYBOARD_DISABLE            0x000B1003U

// Win7 vmbus.sys PDO IOCTLs (FILE_DEVICE_VMBUS = 0x3E)
#define IOCTL_VMBUS_SET_RING_BUFFER   0x003EC02EU // METHOD_OUT_DIRECT
#define IOCTL_VMBUS_OPEN_CHANNEL      0x003EC034U // METHOD_BUFFERED (0x88B input)
#define IOCTL_VMBUS_CLOSE_CHANNEL     0x003EC040U // METHOD_BUFFERED

typedef struct _GUID {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
} GUID;

typedef struct _UNICODE_STRING {
    uint16_t Length;
    uint16_t MaximumLength;
    uint32_t _pad;
    uint16_t* Buffer;
} UNICODE_STRING;

typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY* Flink;
    struct _LIST_ENTRY* Blink;
} LIST_ENTRY;

typedef struct _IO_STATUS_BLOCK {
    NTSTATUS  Status;
    uint32_t  _pad;
    ULONG_PTR Information;
} IO_STATUS_BLOCK;

typedef struct _KEVENT {
    uint8_t Opaque[24];
} KEVENT;

typedef struct _DRIVER_OBJECT DRIVER_OBJECT;
typedef struct _DEVICE_OBJECT DEVICE_OBJECT;
typedef struct _IRP IRP;
typedef struct _IO_STACK_LOCATION IO_STACK_LOCATION;

typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(DRIVER_OBJECT* DriverObject, DEVICE_OBJECT* PhysicalDeviceObject);
typedef NTSTATUS (*PDRIVER_DISPATCH)(DEVICE_OBJECT* DeviceObject, IRP* Irp);
typedef void     (*PDRIVER_UNLOAD)(DRIVER_OBJECT* DriverObject);
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(DEVICE_OBJECT* DeviceObject, IRP* Irp, PVOID Context);

typedef struct _DRIVER_EXTENSION {
    DRIVER_OBJECT*     DriverObject;
    PDRIVER_ADD_DEVICE AddDevice;
    uint32_t           Count;
    uint32_t           _pad;
    UNICODE_STRING     ServiceKeyName;
} DRIVER_EXTENSION;

struct _DRIVER_OBJECT {
    int16_t           Type;
    int16_t           Size;
    uint32_t          _pad0;
    DEVICE_OBJECT*    DeviceObject;
    uint32_t          Flags;
    uint32_t          _pad1;
    PVOID             DriverStart;
    uint32_t          DriverSize;
    uint32_t          _pad2;
    PVOID             DriverSection;
    DRIVER_EXTENSION* DriverExtension;
    UNICODE_STRING    DriverName;
    UNICODE_STRING*   HardwareDatabase;
    PVOID             FastIoDispatch;
    PVOID             DriverInit;
    PVOID             DriverStartIo;
    PDRIVER_UNLOAD    DriverUnload;
    PDRIVER_DISPATCH  MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
};

struct _DEVICE_OBJECT {
    int16_t        Type;
    uint16_t       Size;
    int32_t        ReferenceCount;
    DRIVER_OBJECT* DriverObject;
    DEVICE_OBJECT* NextDevice;
    DEVICE_OBJECT* AttachedDevice;
    IRP*           CurrentIrp;
    PVOID          Timer;
    uint32_t       Flags;
    uint32_t       Characteristics;
    PVOID          Vpb;
    PVOID          DeviceExtension;
    uint32_t       DeviceType;
    CCHAR          StackSize;
    uint8_t        _pad[3];
};

struct _IO_STACK_LOCATION {
    uint8_t  MajorFunction;
    uint8_t  MinorFunction;
    uint8_t  Flags;
    uint8_t  Control;
    uint32_t _pad0;
    union {
        struct {
            uint32_t OutputBufferLength;
            uint32_t _pad1;
            uint32_t InputBufferLength;
            uint32_t _pad2;
            uint32_t IoControlCode;
            uint32_t _pad3;
            PVOID    Type3InputBuffer;
        } DeviceIoControl;
        struct {
            const GUID* InterfaceType;
            uint16_t    Size;
            uint16_t    Version;
            uint32_t    _pad1;
            PVOID       Interface;
            PVOID       InterfaceSpecificData;
        } QueryInterface;
        struct {
            uint32_t SystemContext;
            uint32_t _pad1;
            uint32_t Type;
            uint32_t _pad2;
            uint32_t State;
            uint32_t _pad3;
            uint32_t ShutdownType;
            uint32_t _pad4;
        } Power;
        uint64_t Raw[4];
    } Parameters;
    DEVICE_OBJECT*         DeviceObject;
    PVOID                  FileObject;
    PIO_COMPLETION_ROUTINE CompletionRoutine;
    PVOID                  Context;
};

struct _IRP {
    int16_t         Type;
    uint16_t        Size;
    uint32_t        _pad0;
    PVOID           MdlAddress;
    uint32_t        Flags;
    uint32_t        _pad1;
    PVOID           SystemBuffer;
    LIST_ENTRY      ThreadListEntry;
    IO_STATUS_BLOCK IoStatus;
    CCHAR           RequestorMode;
    BOOLEAN         PendingReturned;
    CCHAR           StackCount;
    CCHAR           CurrentLocation;
    BOOLEAN         Cancel;
    KIRQL           CancelIrql;
    CCHAR           ApcEnvironment;
    uint8_t         AllocationFlags;
    uint8_t         _reserved[0x70];
    IO_STACK_LOCATION* CurrentStackLocation;
};

_Static_assert(offsetof(DRIVER_OBJECT, DriverExtension) == 0x30, "DRIVER_OBJECT.DriverExtension");
_Static_assert(offsetof(DRIVER_OBJECT, MajorFunction) == 0x70, "DRIVER_OBJECT.MajorFunction");
_Static_assert(offsetof(DEVICE_OBJECT, Flags) == 0x30, "DEVICE_OBJECT.Flags");
_Static_assert(offsetof(DEVICE_OBJECT, DeviceExtension) == 0x40, "DEVICE_OBJECT.DeviceExtension");
_Static_assert(offsetof(DEVICE_OBJECT, StackSize) == 0x4C, "DEVICE_OBJECT.StackSize");
_Static_assert(sizeof(IO_STACK_LOCATION) == 0x48, "sizeof(IO_STACK_LOCATION)");
_Static_assert(offsetof(IO_STACK_LOCATION, CompletionRoutine) == 0x38, "IO_STACK_LOCATION.CompletionRoutine");
_Static_assert(offsetof(IRP, IoStatus) == 0x30, "IRP.IoStatus");
_Static_assert(offsetof(IRP, CurrentStackLocation) == 0xB8, "IRP.CurrentStackLocation");

// Keyboard class structs (WDK ntddkbd.h / kbdmou.h)
typedef struct _KEYBOARD_INPUT_DATA {
    uint16_t UnitId;
    uint16_t MakeCode;
    uint16_t Flags;
    uint16_t Reserved;
    uint32_t ExtraInformation;
} KEYBOARD_INPUT_DATA;

typedef struct _KEYBOARD_ID {
    uint8_t Type;
    uint8_t Subtype;
} KEYBOARD_ID;

typedef struct _KEYBOARD_TYPEMATIC_PARAMETERS {
    uint16_t UnitId;
    uint16_t Rate;
    uint16_t Delay;
} KEYBOARD_TYPEMATIC_PARAMETERS;

typedef struct _KEYBOARD_INDICATOR_PARAMETERS {
    uint16_t UnitId;
    uint16_t LedFlags;
} KEYBOARD_INDICATOR_PARAMETERS;

typedef struct _KEYBOARD_ATTRIBUTES {
    KEYBOARD_ID                   KeyboardIdentifier;
    uint16_t                      KeyboardMode;
    uint16_t                      NumberOfFunctionKeys;
    uint16_t                      NumberOfIndicators;
    uint16_t                      NumberOfKeysTotal;
    uint32_t                      InputDataQueueLength;
    KEYBOARD_TYPEMATIC_PARAMETERS KeyRepeatMinimum;
    KEYBOARD_TYPEMATIC_PARAMETERS KeyRepeatMaximum;
} KEYBOARD_ATTRIBUTES;

typedef void (*PSERVICE_CALLBACK_ROUTINE)(
    DEVICE_OBJECT* DeviceObject,
    KEYBOARD_INPUT_DATA* InputDataStart,
    KEYBOARD_INPUT_DATA* InputDataEnd,
    uint32_t* InputDataConsumed);

typedef struct _CONNECT_DATA {
    DEVICE_OBJECT*            ClassDeviceObject;
    PSERVICE_CALLBACK_ROUTINE ClassService;
} CONNECT_DATA;

_Static_assert(sizeof(KEYBOARD_INPUT_DATA) == 12, "KEYBOARD_INPUT_DATA");
_Static_assert(sizeof(KEYBOARD_ATTRIBUTES) == 28, "KEYBOARD_ATTRIBUTES");
_Static_assert(sizeof(CONNECT_DATA) == 16, "CONNECT_DATA");

// ntoskrnl.exe imports
__declspec(dllimport) PVOID    ExAllocatePoolWithTag(uint32_t PoolType, size_t NumberOfBytes, uint32_t Tag);
__declspec(dllimport) void     ExFreePoolWithTag(PVOID P, uint32_t Tag);
__declspec(dllimport) IRP*     IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota);
__declspec(dllimport) void     IoFreeIrp(IRP* Irp);
__declspec(dllimport) DEVICE_OBJECT* IoAttachDeviceToDeviceStack(DEVICE_OBJECT* SourceDevice, DEVICE_OBJECT* TargetDevice);
__declspec(dllimport) IRP*     IoBuildDeviceIoControlRequest(
    uint32_t IoControlCode, DEVICE_OBJECT* DeviceObject,
    PVOID InputBuffer, uint32_t InputBufferLength,
    PVOID OutputBuffer, uint32_t OutputBufferLength,
    BOOLEAN InternalDeviceIoControl, KEVENT* Event, IO_STATUS_BLOCK* IoStatusBlock);
__declspec(dllimport) NTSTATUS IoCreateDevice(
    DRIVER_OBJECT* DriverObject, uint32_t DeviceExtensionSize,
    UNICODE_STRING* DeviceName, uint32_t DeviceType, uint32_t DeviceCharacteristics,
    BOOLEAN Exclusive, DEVICE_OBJECT** DeviceObject);
__declspec(dllimport) void     IoDeleteDevice(DEVICE_OBJECT* DeviceObject);
__declspec(dllimport) void     IoDetachDevice(DEVICE_OBJECT* TargetDevice);
__declspec(dllimport) NTSTATUS IofCallDriver(DEVICE_OBJECT* DeviceObject, IRP* Irp);
__declspec(dllimport) void     IofCompleteRequest(IRP* Irp, CCHAR PriorityBoost);
__declspec(dllimport) void     KeInitializeEvent(KEVENT* Event, uint32_t Type, BOOLEAN State);
__declspec(dllimport) int32_t  KeSetEvent(KEVENT* Event, int32_t Increment, BOOLEAN Wait);
__declspec(dllimport) NTSTATUS KeWaitForSingleObject(
    PVOID Object, uint32_t WaitReason, CCHAR WaitMode, BOOLEAN Alertable, int64_t* Timeout);
__declspec(dllimport) void     KeAcquireSpinLockAtDpcLevel(KSPIN_LOCK* SpinLock);
__declspec(dllimport) void     KeReleaseSpinLockFromDpcLevel(KSPIN_LOCK* SpinLock);

static __inline void KeInitializeSpinLock(KSPIN_LOCK* SpinLock) {
    *SpinLock = 0;
}
__declspec(dllimport) void     PoStartNextPowerIrp(IRP* Irp);
__declspec(dllimport) NTSTATUS PoCallDriver(DEVICE_OBJECT* DeviceObject, IRP* Irp);
__declspec(dllimport) NTSTATUS IoRegisterShutdownNotification(DEVICE_OBJECT* DeviceObject);
__declspec(dllimport) void     IoUnregisterShutdownNotification(DEVICE_OBJECT* DeviceObject);
__declspec(dllimport) NTSTATUS ZwPowerInformation(
    uint32_t InformationLevel, PVOID InputBuffer, uint32_t InputBufferLength,
    PVOID OutputBuffer, uint32_t OutputBufferLength);

// Inline WDM IRP & x64 CR8 IRQL helpers
static __inline IO_STACK_LOCATION* IoGetCurrentIrpStackLocation(IRP* Irp) {
    return Irp->CurrentStackLocation;
}

static __inline IO_STACK_LOCATION* IoGetNextIrpStackLocation(IRP* Irp) {
    return Irp->CurrentStackLocation - 1;
}

static __inline void IoSkipCurrentIrpStackLocation(IRP* Irp) {
    Irp->CurrentLocation++;
    Irp->CurrentStackLocation++;
}

static __inline void IoCopyCurrentIrpStackLocationToNext(IRP* Irp) {
    IO_STACK_LOCATION* cur = IoGetCurrentIrpStackLocation(Irp);
    IO_STACK_LOCATION* nxt = IoGetNextIrpStackLocation(Irp);
    memcpy(nxt, cur, offsetof(IO_STACK_LOCATION, CompletionRoutine));
    nxt->Control = 0;
}

static __inline void IoSetCompletionRoutine(
    IRP* Irp, PIO_COMPLETION_ROUTINE Routine, PVOID Context,
    BOOLEAN InvokeOnSuccess, BOOLEAN InvokeOnError, BOOLEAN InvokeOnCancel) {
    IO_STACK_LOCATION* nxt = IoGetNextIrpStackLocation(Irp);
    nxt->CompletionRoutine = Routine;
    nxt->Context = Context;
    nxt->Control = 0;
    if (InvokeOnSuccess) nxt->Control |= SL_INVOKE_ON_SUCCESS;
    if (InvokeOnError)   nxt->Control |= SL_INVOKE_ON_ERROR;
    if (InvokeOnCancel)  nxt->Control |= SL_INVOKE_ON_CANCEL;
}

static __inline KIRQL U7RaiseIrql(KIRQL new_irql) {
    KIRQL old_irql = (KIRQL)__readcr8();
    if (new_irql > old_irql) __writecr8(new_irql);
    return old_irql;
}

static __inline void U7LowerIrql(KIRQL old_irql) {
    __writecr8(old_irql);
}

// =============================================================================
// Win7 vmbus.sys Channel Interface & Hyper-V Synthetic Keyboard Wire Protocol
// =============================================================================

// {73518b7b-7cc5-4631-9884-f8b31383e6d8} — Win7 vmbus.sys child PDO channel interface
static const GUID GUID_VMBUS_CHANNEL_INTERFACE = {
    0x73518b7bU, 0x7cc5U, 0x4631U,
    { 0x98, 0x84, 0xf8, 0xb3, 0x13, 0x83, 0xe6, 0xd8 }
};

typedef void     (*FN_VMBUS_EVENT_CALLBACK)(PVOID Context);
typedef void     (*FN_VMBUS_REF_DEREF)(PVOID Context);
typedef NTSTATUS (*FN_VMBUS_REGISTER_CB)(
    PVOID Context, FN_VMBUS_EVENT_CALLBACK Callback, PVOID CbContext,
    PVOID SpinLock, DEVICE_OBJECT* OptionalDeviceObject);
typedef void     (*FN_VMBUS_UNREGISTER_CB)(PVOID Context);
typedef void     (*FN_VMBUS_SIGNAL_CHANNEL)(PVOID Context);

typedef struct _VMBUS_CHANNEL_INTERFACE {
    uint16_t                Size;                       // +0x00 (0x90)
    uint16_t                Version;                    // +0x02 (2)
    uint32_t                _pad;                       // +0x04
    PVOID                   Context;                    // +0x08
    FN_VMBUS_REF_DEREF      InterfaceReference;         // +0x10
    FN_VMBUS_REF_DEREF      InterfaceDereference;       // +0x18
    PVOID                   EstablishGpadl;             // +0x20
    PVOID                   EstablishGpadlFromMdl;      // +0x28
    PVOID                   TeardownGpadl;              // +0x30
    PVOID                   Reserved38;                 // +0x38
    PVOID                   Reserved40;                 // +0x40
    PVOID                   Reserved48;                 // +0x48
    PVOID                   Reserved50;                 // +0x50
    FN_VMBUS_REGISTER_CB    RegisterInterruptCallback;  // +0x58
    FN_VMBUS_UNREGISTER_CB  UnregisterInterruptCallback;// +0x60
    FN_VMBUS_SIGNAL_CHANNEL SignalChannel;              // +0x68
    PVOID                   Reserved70;                 // +0x70
    PVOID                   Reserved78;                 // +0x78
    PVOID                   Reserved80;                 // +0x80
    PVOID                   Reserved88;                 // +0x88
} VMBUS_CHANNEL_INTERFACE;

_Static_assert(sizeof(VMBUS_CHANNEL_INTERFACE) == 0x90, "VMBUS_CHANNEL_INTERFACE size");
_Static_assert(offsetof(VMBUS_CHANNEL_INTERFACE, RegisterInterruptCallback) == 0x58, "RegisterInterruptCallback");
_Static_assert(offsetof(VMBUS_CHANNEL_INTERFACE, UnregisterInterruptCallback) == 0x60, "UnregisterInterruptCallback");
_Static_assert(offsetof(VMBUS_CHANNEL_INTERFACE, SignalChannel) == 0x68, "SignalChannel");

// Standard Hyper-V VMBus Ring Buffer (1 page control header + N data pages)
#define U7KBD_PAGE_SIZE          4096U
#define U7KBD_RING_PAGES_EACH    4U                                     // 1 hdr + 3 data pages each
#define U7KBD_RING_DATA_BYTES    ((U7KBD_RING_PAGES_EACH - 1U) * U7KBD_PAGE_SIZE) // 12288 bytes
#define U7KBD_RING_TOTAL_BYTES   (U7KBD_RING_PAGES_EACH * 2U * U7KBD_PAGE_SIZE)   // 32768 bytes
#define U7KBD_POOL_TAG           0x646B3755U                            // 'U7kd'

#pragma pack(push, 1)
typedef struct _HV_RING_BUFFER {
    volatile uint32_t WriteIndex;
    volatile uint32_t ReadIndex;
    volatile uint32_t InterruptMask;
    volatile uint32_t PendingSendSize;
    uint8_t           Reserved[U7KBD_PAGE_SIZE - 16U];
    uint8_t           Buffer[U7KBD_RING_DATA_BYTES];
} HV_RING_BUFFER;

typedef struct _VMPACKET_DESCRIPTOR {
    uint16_t Type;    // 6 = VM_PKT_DATA_INBAND
    uint16_t Offset8; // header size in 8-byte units (2 = 16 bytes)
    uint16_t Len8;    // total packet size in 8-byte units
    uint16_t Flags;
    uint64_t TransId;
} VMPACKET_DESCRIPTOR;

// Hyper-V Synthetic Keyboard Protocol (HK_VERSION_WIN8 = 0x00010000)
#define VM_PKT_DATA_INBAND         6U
#define VM_PKT_COMP                11U
#define VMBUS_PKT_FLAG_COMP_REQ    1U
#define HK_VERSION_WIN8            0x00010000U
#define HK_MSG_PROTOCOL_REQUEST    1U
#define HK_MSG_PROTOCOL_RESPONSE   2U
#define HK_MSG_EVENT               3U
#define HK_MSG_SET_LED_INDICATORS  4U

#define HK_INFO_UNICODE            0x00000001U
#define HK_INFO_BREAK              0x00000002U
#define HK_INFO_E0                 0x00000004U
#define HK_INFO_E1                 0x00000008U

typedef struct _HK_PROTOCOL_REQUEST {
    uint32_t Type;
    uint32_t Version;
} HK_PROTOCOL_REQUEST;

typedef struct _HK_PROTOCOL_RESPONSE {
    uint32_t Type;
    uint32_t Status;
} HK_PROTOCOL_RESPONSE;

typedef struct _HK_KEYSTROKE_EVENT {
    uint32_t Type;
    uint16_t MakeCode;
    uint16_t Reserved;
    uint32_t Info;
} HK_KEYSTROKE_EVENT;

typedef struct _HK_LED_INDICATORS {
    uint32_t Type;
    uint32_t LedFlags;
} HK_LED_INDICATORS;
#pragma pack(pop)

_Static_assert(offsetof(HV_RING_BUFFER, Buffer) == U7KBD_PAGE_SIZE, "HV_RING_BUFFER.Buffer");
_Static_assert(sizeof(VMPACKET_DESCRIPTOR) == 16, "VMPACKET_DESCRIPTOR");
_Static_assert(sizeof(HK_PROTOCOL_REQUEST) == 8, "HK_PROTOCOL_REQUEST");
_Static_assert(sizeof(HK_KEYSTROKE_EVENT) == 12, "HK_KEYSTROKE_EVENT");

// =============================================================================
// Device Extension
// =============================================================================
typedef struct _U7KBD_DEVEXT {
    DEVICE_OBJECT*            Self;
    DEVICE_OBJECT*            Pdo;
    DEVICE_OBJECT*            LowerDevice;

    KSPIN_LOCK                RingLock;
    KSPIN_LOCK                OutRingLock;

    VMBUS_CHANNEL_INTERFACE   VmbusIface;
    BOOLEAN                   HaveIface;
    BOOLEAN                   CallbackRegistered;
    BOOLEAN                   ChannelOpen;
    BOOLEAN                   ProtocolAccepted;

    uint8_t*                  RingMemory;   // 32 KiB page-aligned NonPagedPool
    HV_RING_BUFFER*           OutRing;      // [0 .. 16 KiB)
    HV_RING_BUFFER*           InRing;       // [16 KiB .. 32 KiB)
    uint64_t                  NextTransId;

    DEVICE_OBJECT*            ClassDeviceObject;
    PSERVICE_CALLBACK_ROUTINE ClassService;
    KEYBOARD_TYPEMATIC_PARAMETERS Typematic;
    KEYBOARD_INDICATOR_PARAMETERS Indicators;
} U7KBD_DEVEXT;

// =============================================================================
// Ring Buffer Helpers (Standard Hyper-V VMBus Ring Framing)
// =============================================================================
static void RingReadBytes(const uint8_t* ring_buf, uint32_t offset, void* dst, uint32_t len) {
    const uint32_t first = U7KBD_RING_DATA_BYTES - offset;
    if (len <= first) {
        memcpy(dst, ring_buf + offset, len);
    } else {
        memcpy(dst, ring_buf + offset, first);
        memcpy((uint8_t*)dst + first, ring_buf, len - first);
    }
}

static void RingWriteBytes(uint8_t* ring_buf, uint32_t offset, const void* src, uint32_t len) {
    const uint32_t first = U7KBD_RING_DATA_BYTES - offset;
    if (len <= first) {
        memcpy(ring_buf + offset, src, len);
    } else {
        memcpy(ring_buf + offset, src, first);
        memcpy(ring_buf, (const uint8_t*)src + first, len - first);
    }
}

static BOOLEAN U7KbdSendPacket(U7KBD_DEVEXT* ext, const void* payload, uint32_t payload_len, uint16_t flags) {
    if (!ext->ChannelOpen || !ext->OutRing || !ext->HaveIface || payload_len == 0 || payload_len > 256U) {
        return 0;
    }

    const uint32_t aligned_payload = (payload_len + 7U) & ~7U;
    const uint32_t pkt_len = (uint32_t)sizeof(VMPACKET_DESCRIPTOR) + aligned_payload;
    const uint32_t total_len = pkt_len + 8U; // + 8-byte trailing previous write index

    uint8_t pad_buf[256];
    memset(pad_buf, 0, aligned_payload);
    memcpy(pad_buf, payload, payload_len);

    const KIRQL old_irql = U7RaiseIrql(DISPATCH_LEVEL);
    KeAcquireSpinLockAtDpcLevel(&ext->OutRingLock);

    HV_RING_BUFFER* ring = ext->OutRing;
    const uint32_t widx = ring->WriteIndex;
    const uint32_t ridx = ring->ReadIndex;
    const uint32_t used = (widx >= ridx) ? (widx - ridx) : (U7KBD_RING_DATA_BYTES - ridx + widx);
    const uint32_t free_bytes = (U7KBD_RING_DATA_BYTES - 1U) - used;

    BOOLEAN ok = 0;
    BOOLEAN need_signal = 0;
    if (widx < U7KBD_RING_DATA_BYTES && ridx < U7KBD_RING_DATA_BYTES && total_len <= free_bytes) {
        VMPACKET_DESCRIPTOR desc;
        desc.Type    = VM_PKT_DATA_INBAND;
        desc.Offset8 = (uint16_t)(sizeof(VMPACKET_DESCRIPTOR) / 8U);
        desc.Len8    = (uint16_t)(pkt_len / 8U);
        desc.Flags   = flags;
        desc.TransId = ++ext->NextTransId;

        uint32_t pos = widx;
        RingWriteBytes(ring->Buffer, pos, &desc, sizeof(desc));
        pos = (pos + (uint32_t)sizeof(desc)) % U7KBD_RING_DATA_BYTES;

        RingWriteBytes(ring->Buffer, pos, pad_buf, aligned_payload);
        pos = (pos + aligned_payload) % U7KBD_RING_DATA_BYTES;

        const uint64_t footer = ((uint64_t)widx) << 32;
        RingWriteBytes(ring->Buffer, pos, &footer, sizeof(footer));
        pos = (pos + 8U) % U7KBD_RING_DATA_BYTES;

        _mm_sfence();
        ring->WriteIndex = pos;
        _mm_mfence();

        need_signal = (ring->InterruptMask == 0);
        ok = 1;
    }

    KeReleaseSpinLockFromDpcLevel(&ext->OutRingLock);
    U7LowerIrql(old_irql);

    if (need_signal && ext->VmbusIface.SignalChannel) {
        ext->VmbusIface.SignalChannel(ext->VmbusIface.Context);
    }
    return ok;
}

// Translate printable US-ASCII (and CR/LF/Tab/BS) from Hyper-V HK_INFO_UNICODE
// ("Type clipboard text" / Msvm_Keyboard.TypeText) into PS/2 Set-1 MakeCode + Shift.
static BOOLEAN U7AsciiToSet1(uint16_t ch, uint16_t* make_out, BOOLEAN* need_shift) {
    static const uint8_t kTable[96][2] = {
        /* 0x20 ' ' */ {0x39,0}, /* '!' */ {0x02,1}, /* '"' */ {0x28,1}, /* '#' */ {0x04,1},
        /* 0x24 '$' */ {0x05,1}, /* '%' */ {0x06,1}, /* '&' */ {0x08,1}, /* ''' */ {0x28,0},
        /* 0x28 '(' */ {0x0A,1}, /* ')' */ {0x0B,1}, /* '*' */ {0x09,1}, /* '+' */ {0x0D,1},
        /* 0x2C ',' */ {0x33,0}, /* '-' */ {0x0C,0}, /* '.' */ {0x34,0}, /* '/' */ {0x35,0},
        /* 0x30 '0' */ {0x0B,0}, /* '1' */ {0x02,0}, /* '2' */ {0x03,0}, /* '3' */ {0x04,0},
        /* 0x34 '4' */ {0x05,0}, /* '5' */ {0x06,0}, /* '6' */ {0x07,0}, /* '7' */ {0x08,0},
        /* 0x38 '8' */ {0x09,0}, /* '9' */ {0x0A,0}, /* ':' */ {0x27,1}, /* ';' */ {0x27,0},
        /* 0x3C '<' */ {0x33,1}, /* '=' */ {0x0D,0}, /* '>' */ {0x34,1}, /* '?' */ {0x35,1},
        /* 0x40 '@' */ {0x03,1}, /* 'A' */ {0x1E,1}, /* 'B' */ {0x30,1}, /* 'C' */ {0x2E,1},
        /* 0x44 'D' */ {0x20,1}, /* 'E' */ {0x12,1}, /* 'F' */ {0x21,1}, /* 'G' */ {0x22,1},
        /* 0x48 'H' */ {0x23,1}, /* 'I' */ {0x17,1}, /* 'J' */ {0x24,1}, /* 'K' */ {0x25,1},
        /* 0x4C 'L' */ {0x26,1}, /* 'M' */ {0x32,1}, /* 'N' */ {0x31,1}, /* 'O' */ {0x18,1},
        /* 0x50 'P' */ {0x19,1}, /* 'Q' */ {0x10,1}, /* 'R' */ {0x13,1}, /* 'S' */ {0x1F,1},
        /* 0x54 'T' */ {0x14,1}, /* 'U' */ {0x16,1}, /* 'V' */ {0x2F,1}, /* 'W' */ {0x11,1},
        /* 0x58 'X' */ {0x2D,1}, /* 'Y' */ {0x15,1}, /* 'Z' */ {0x2C,1}, /* '[' */ {0x1A,0},
        /* 0x5C '\' */ {0x2B,0}, /* ']' */ {0x1B,0}, /* '^' */ {0x07,1}, /* '_' */ {0x0C,1},
        /* 0x60 '`' */ {0x29,0}, /* 'a' */ {0x1E,0}, /* 'b' */ {0x30,0}, /* 'c' */ {0x2E,0},
        /* 0x64 'd' */ {0x20,0}, /* 'e' */ {0x12,0}, /* 'f' */ {0x21,0}, /* 'g' */ {0x22,0},
        /* 0x68 'h' */ {0x23,0}, /* 'i' */ {0x17,0}, /* 'j' */ {0x24,0}, /* 'k' */ {0x25,0},
        /* 0x6C 'l' */ {0x26,0}, /* 'm' */ {0x32,0}, /* 'n' */ {0x31,0}, /* 'o' */ {0x18,0},
        /* 0x70 'p' */ {0x19,0}, /* 'q' */ {0x10,0}, /* 'r' */ {0x13,0}, /* 's' */ {0x1F,0},
        /* 0x74 't' */ {0x14,0}, /* 'u' */ {0x16,0}, /* 'v' */ {0x2F,0}, /* 'w' */ {0x11,0},
        /* 0x78 'x' */ {0x2D,0}, /* 'y' */ {0x15,0}, /* 'z' */ {0x2C,0}, /* '{' */ {0x1A,1},
        /* 0x7C '|' */ {0x2B,1}, /* '}' */ {0x1B,1}, /* '~' */ {0x29,1}, /* DEL */ {0x00,0}
    };
    if (ch == '\r' || ch == '\n') { *make_out = 0x1CU; *need_shift = 0; return 1; }
    if (ch == '\t')               { *make_out = 0x0FU; *need_shift = 0; return 1; }
    if (ch == '\b')               { *make_out = 0x0EU; *need_shift = 0; return 1; }
    if (ch >= 0x20U && ch <= 0x7EU) {
        const uint8_t sc = kTable[ch - 0x20U][0];
        if (sc != 0) {
            *make_out   = sc;
            *need_shift = kTable[ch - 0x20U][1];
            return 1;
        }
    }
    return 0;
}

static void U7AppendKey(KEYBOARD_INPUT_DATA* batch, uint32_t* count, uint16_t make, uint16_t flags) {
    batch[*count].UnitId           = 0;
    batch[*count].MakeCode         = make;
    batch[*count].Flags            = flags;
    batch[*count].Reserved         = 0;
    batch[*count].ExtraInformation = 0;
    ++(*count);
}

// =============================================================================
// VMBus Incoming Channel Interrupt Callback (Drains Keystrokes -> kbdclass.sys)
// =============================================================================
static void U7KbdOnChannelEvent(PVOID Context) {
    U7KBD_DEVEXT* ext = (U7KBD_DEVEXT*)Context;
    if (!ext || !ext->InRing) return;

    const KIRQL old_irql = U7RaiseIrql(DISPATCH_LEVEL);

    for (;;) {
        KEYBOARD_INPUT_DATA batch[32];
        uint32_t batch_count = 0;
        BOOLEAN more = 0;

        KeAcquireSpinLockAtDpcLevel(&ext->RingLock);
        HV_RING_BUFFER* ring = ext->InRing;
        uint32_t ridx = ring->ReadIndex;
        const uint32_t widx = ring->WriteIndex;
        _mm_lfence();

        if (ridx < U7KBD_RING_DATA_BYTES && widx < U7KBD_RING_DATA_BYTES && ridx != widx) {
            uint32_t avail = (widx >= ridx) ? (widx - ridx) : (U7KBD_RING_DATA_BYTES - ridx + widx);

            while (avail >= (uint32_t)sizeof(VMPACKET_DESCRIPTOR) + 8U && batch_count <= 28U) {
                VMPACKET_DESCRIPTOR desc;
                RingReadBytes(ring->Buffer, ridx, &desc, sizeof(desc));

                const uint32_t pkt_len = (uint32_t)desc.Len8 * 8U;
                const uint32_t hdr_len = (uint32_t)desc.Offset8 * 8U;
                const uint32_t total_len = pkt_len + 8U;
                if (pkt_len < 16U || hdr_len < 16U || hdr_len > pkt_len ||
                    total_len > avail || total_len > U7KBD_RING_DATA_BYTES) {
                    ridx = widx;
                    break;
                }

                const uint32_t payload_len = pkt_len - hdr_len;
                if ((desc.Type == VM_PKT_DATA_INBAND || desc.Type == VM_PKT_COMP) && payload_len >= 8U) {
                    uint8_t msg[16];
                    const uint32_t copy_len = (payload_len < sizeof(msg)) ? payload_len : (uint32_t)sizeof(msg);
                    RingReadBytes(ring->Buffer, (ridx + hdr_len) % U7KBD_RING_DATA_BYTES, msg, copy_len);

                    uint32_t msg_type = 0;
                    memcpy(&msg_type, msg, 4);

                    if (msg_type == HK_MSG_PROTOCOL_RESPONSE && copy_len >= sizeof(HK_PROTOCOL_RESPONSE)) {
                        HK_PROTOCOL_RESPONSE resp;
                        memcpy(&resp, msg, sizeof(resp));
                        ext->ProtocolAccepted = (BOOLEAN)((resp.Status & 1U) != 0);
                    } else if (msg_type == HK_MSG_EVENT && copy_len >= sizeof(HK_KEYSTROKE_EVENT)) {
                        HK_KEYSTROKE_EVENT ev;
                        memcpy(&ev, msg, sizeof(ev));
                        if ((ev.Info & HK_INFO_UNICODE) == 0) {
                            uint16_t flags = 0;
                            if (ev.Info & HK_INFO_BREAK) flags |= 0x0001U; // KEY_BREAK
                            if (ev.Info & HK_INFO_E0)    flags |= 0x0002U; // KEY_E0
                            if (ev.Info & HK_INFO_E1)    flags |= 0x0004U; // KEY_E1
                            U7AppendKey(batch, &batch_count, ev.MakeCode, flags);
                        } else if ((ev.Info & HK_INFO_BREAK) == 0) {
                            uint16_t sc = 0;
                            BOOLEAN sh = 0;
                            if (U7AsciiToSet1(ev.MakeCode, &sc, &sh)) {
                                if (sh) U7AppendKey(batch, &batch_count, 0x2AU, 0);
                                U7AppendKey(batch, &batch_count, sc, 0);
                                U7AppendKey(batch, &batch_count, sc, 0x0001U);
                                if (sh) U7AppendKey(batch, &batch_count, 0x2AU, 0x0001U);
                            }
                        }
                    }
                }

                ridx = (ridx + total_len) % U7KBD_RING_DATA_BYTES;
                avail -= total_len;
            }

            _mm_mfence();
            ring->ReadIndex = ridx;
            _mm_mfence();
            more = (ridx != ring->WriteIndex);
        }

        DEVICE_OBJECT* cls_dev = ext->ClassDeviceObject;
        PSERVICE_CALLBACK_ROUTINE cls_cb = ext->ClassService;
        KeReleaseSpinLockFromDpcLevel(&ext->RingLock);

        if (batch_count > 0 && cls_cb && cls_dev) {
            uint32_t consumed = 0;
            cls_cb(cls_dev, batch, batch + batch_count, &consumed);
        }

        if (!more) break;
    }

    U7LowerIrql(old_irql);
}

// =============================================================================
// Synchronous Lower-Driver Helpers (vmbus.sys PDO)
// =============================================================================
static NTSTATUS U7SyncCompletion(DEVICE_OBJECT* DeviceObject, IRP* Irp, PVOID Context) {
    (void)DeviceObject;
    (void)Irp;
    KeSetEvent((KEVENT*)Context, IO_NO_INCREMENT, 0);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS U7ForwardPnpSync(DEVICE_OBJECT* LowerDevice, IRP* Irp) {
    KEVENT ev;
    KeInitializeEvent(&ev, NotificationEvent, 0);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, U7SyncCompletion, &ev, 1, 1, 1);

    NTSTATUS st = IofCallDriver(LowerDevice, Irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, 0, NULL);
        st = Irp->IoStatus.Status;
    }
    return st;
}

static NTSTATUS U7QueryVmbusInterface(U7KBD_DEVEXT* ext) {
    IRP* irp = IoAllocateIrp(ext->LowerDevice->StackSize, 0);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;

    KEVENT ev;
    KeInitializeEvent(&ev, NotificationEvent, 0);

    memset(&ext->VmbusIface, 0, sizeof(ext->VmbusIface));
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp->IoStatus.Information = 0;

    IO_STACK_LOCATION* sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_PNP;
    sp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    sp->Parameters.QueryInterface.InterfaceType         = &GUID_VMBUS_CHANNEL_INTERFACE;
    sp->Parameters.QueryInterface.Size                  = (uint16_t)sizeof(VMBUS_CHANNEL_INTERFACE);
    sp->Parameters.QueryInterface.Version               = 2;
    sp->Parameters.QueryInterface.Interface             = &ext->VmbusIface;
    sp->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    IoSetCompletionRoutine(irp, U7SyncCompletion, &ev, 1, 1, 1);
    NTSTATUS st = IofCallDriver(ext->LowerDevice, irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, 0, NULL);
        st = irp->IoStatus.Status;
    }
    IoFreeIrp(irp);

    if (NT_SUCCESS(st) && ext->VmbusIface.Context != NULL) {
        ext->HaveIface = 1;
    }
    return st;
}

static NTSTATUS U7SendVmbusIoctl(
    DEVICE_OBJECT* LowerDevice, uint32_t IoctlCode,
    PVOID InBuf, uint32_t InLen, PVOID OutBuf, uint32_t OutLen) {
    KEVENT ev;
    IO_STATUS_BLOCK iosb;
    KeInitializeEvent(&ev, NotificationEvent, 0);
    memset(&iosb, 0, sizeof(iosb));

    IRP* irp = IoBuildDeviceIoControlRequest(
        IoctlCode, LowerDevice, InBuf, InLen, OutBuf, OutLen, 0, &ev, &iosb);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;

    NTSTATUS st = IofCallDriver(LowerDevice, irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, 0, NULL);
        st = iosb.Status;
    }
    return st;
}

static void U7TeardownChannel(U7KBD_DEVEXT* ext) {
    if (ext->CallbackRegistered && ext->HaveIface && ext->VmbusIface.UnregisterInterruptCallback) {
        ext->VmbusIface.UnregisterInterruptCallback(ext->VmbusIface.Context);
        ext->CallbackRegistered = 0;
    }
    if (ext->ChannelOpen) {
        ext->ChannelOpen = 0;
        (void)U7SendVmbusIoctl(ext->LowerDevice, IOCTL_VMBUS_CLOSE_CHANNEL, NULL, 0, NULL, 0);
    }
    if (ext->HaveIface) {
        if (ext->VmbusIface.InterfaceDereference) {
            ext->VmbusIface.InterfaceDereference(ext->VmbusIface.Context);
        }
        ext->HaveIface = 0;
    }
    if (ext->RingMemory) {
        ExFreePoolWithTag(ext->RingMemory, U7KBD_POOL_TAG);
        ext->RingMemory = NULL;
        ext->OutRing = NULL;
        ext->InRing = NULL;
    }
}

static NTSTATUS U7StartChannel(U7KBD_DEVEXT* ext) {
    if (ext->ChannelOpen) return STATUS_SUCCESS;

    // 1. Allocate 32 KiB page-aligned NonPagedPool (4 pages OutRing + 4 pages InRing)
    ext->RingMemory = (uint8_t*)ExAllocatePoolWithTag(NonPagedPool, U7KBD_RING_TOTAL_BYTES, U7KBD_POOL_TAG);
    if (!ext->RingMemory) {
        U7TeardownChannel(ext);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    memset(ext->RingMemory, 0, U7KBD_RING_TOTAL_BYTES);
    ext->OutRing = (HV_RING_BUFFER*)ext->RingMemory;
    ext->InRing  = (HV_RING_BUFFER*)(ext->RingMemory + (U7KBD_RING_PAGES_EACH * U7KBD_PAGE_SIZE));

    // 2. Register ring buffer GPADL with Win7 vmbus.sys PDO (offset = 4 pages)
    uint32_t downstream_offset_pages = U7KBD_RING_PAGES_EACH;
    NTSTATUS st = U7SendVmbusIoctl(
        ext->LowerDevice, IOCTL_VMBUS_SET_RING_BUFFER,
        &downstream_offset_pages, sizeof(downstream_offset_pages),
        ext->RingMemory, U7KBD_RING_TOTAL_BYTES);
    if (!NT_SUCCESS(st)) {
        U7TeardownChannel(ext);
        return st;
    }

    // 3. Query VMBus channel interface (matches Win7 storvsc.sys startup sequence)
    st = U7QueryVmbusInterface(ext);
    if (!NT_SUCCESS(st)) {
        U7TeardownChannel(ext);
        return st;
    }

    // 4. Open VMBus channel (0x88-byte zeroed open payload) BEFORE registering callback
    uint8_t open_payload[0x88];
    memset(open_payload, 0, sizeof(open_payload));
    st = U7SendVmbusIoctl(
        ext->LowerDevice, IOCTL_VMBUS_OPEN_CHANNEL,
        open_payload, sizeof(open_payload), NULL, 0);
    if (!NT_SUCCESS(st)) {
        U7TeardownChannel(ext);
        return st;
    }
    ext->ChannelOpen = 1;

    // 5. Register incoming-ring interrupt callback (after channel is open)
    if (!ext->VmbusIface.RegisterInterruptCallback) {
        U7TeardownChannel(ext);
        return STATUS_NOT_SUPPORTED;
    }
    st = ext->VmbusIface.RegisterInterruptCallback(
        ext->VmbusIface.Context, U7KbdOnChannelEvent, ext, NULL, ext->Self);
    if (!NT_SUCCESS(st)) {
        U7TeardownChannel(ext);
        return st;
    }
    ext->CallbackRegistered = 1;

    // 6. Initiate Hyper-V Synthetic Keyboard Win8 protocol handshake (0x00010000)
    HK_PROTOCOL_REQUEST req;
    req.Type    = HK_MSG_PROTOCOL_REQUEST;
    req.Version = HK_VERSION_WIN8;
    (void)U7KbdSendPacket(ext, &req, sizeof(req), VMBUS_PKT_FLAG_COMP_REQ);

    return STATUS_SUCCESS;
}

// =============================================================================
// WDM Dispatch Routines
// =============================================================================
static NTSTATUS U7DispatchCreateClose(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    (void)DeviceObject;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS U7DispatchInternalIoctl(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    U7KBD_DEVEXT* ext = (U7KBD_DEVEXT*)DeviceObject->DeviceExtension;
    IO_STACK_LOCATION* sp = IoGetCurrentIrpStackLocation(Irp);
    const uint32_t code = sp->Parameters.DeviceIoControl.IoControlCode;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG_PTR info = 0;

    switch (code) {
        case IOCTL_INTERNAL_KEYBOARD_CONNECT: {
            if (sp->Parameters.DeviceIoControl.InputBufferLength < sizeof(CONNECT_DATA) ||
                !sp->Parameters.DeviceIoControl.Type3InputBuffer) {
                st = STATUS_INVALID_PARAMETER;
            } else {
                const CONNECT_DATA* cd = (const CONNECT_DATA*)sp->Parameters.DeviceIoControl.Type3InputBuffer;
                const KIRQL old_irql = U7RaiseIrql(DISPATCH_LEVEL);
                KeAcquireSpinLockAtDpcLevel(&ext->RingLock);
                ext->ClassDeviceObject = cd->ClassDeviceObject;
                ext->ClassService      = cd->ClassService;
                KeReleaseSpinLockFromDpcLevel(&ext->RingLock);
                U7LowerIrql(old_irql);
            }
            break;
        }
        case IOCTL_INTERNAL_KEYBOARD_DISCONNECT: {
            const KIRQL old_irql = U7RaiseIrql(DISPATCH_LEVEL);
            KeAcquireSpinLockAtDpcLevel(&ext->RingLock);
            ext->ClassDeviceObject = NULL;
            ext->ClassService      = NULL;
            KeReleaseSpinLockFromDpcLevel(&ext->RingLock);
            U7LowerIrql(old_irql);
            break;
        }
        case IOCTL_INTERNAL_KEYBOARD_ENABLE:
        case IOCTL_INTERNAL_KEYBOARD_DISABLE:
            st = STATUS_SUCCESS;
            break;

        case IOCTL_KEYBOARD_QUERY_ATTRIBUTES: {
            if (sp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(KEYBOARD_ATTRIBUTES) ||
                !Irp->SystemBuffer) {
                st = STATUS_BUFFER_TOO_SMALL;
            } else {
                KEYBOARD_ATTRIBUTES attr;
                memset(&attr, 0, sizeof(attr));
                attr.KeyboardIdentifier.Type    = 4;    // Enhanced 101/102-key keyboard
                attr.KeyboardIdentifier.Subtype = 0;
                attr.KeyboardMode               = 1;    // Scan code set 1
                attr.NumberOfFunctionKeys       = 12;
                attr.NumberOfIndicators         = 3;
                attr.NumberOfKeysTotal          = 101;
                attr.InputDataQueueLength       = 100U * (uint32_t)sizeof(KEYBOARD_INPUT_DATA);
                attr.KeyRepeatMinimum.Rate      = 2;
                attr.KeyRepeatMinimum.Delay     = 250;
                attr.KeyRepeatMaximum.Rate      = 30;
                attr.KeyRepeatMaximum.Delay     = 1000;
                memcpy(Irp->SystemBuffer, &attr, sizeof(attr));
                info = sizeof(attr);
            }
            break;
        }
        case IOCTL_KEYBOARD_QUERY_TYPEMATIC: {
            if (sp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(KEYBOARD_TYPEMATIC_PARAMETERS) ||
                !Irp->SystemBuffer) {
                st = STATUS_BUFFER_TOO_SMALL;
            } else {
                memcpy(Irp->SystemBuffer, &ext->Typematic, sizeof(ext->Typematic));
                info = sizeof(ext->Typematic);
            }
            break;
        }
        case IOCTL_KEYBOARD_SET_TYPEMATIC: {
            if (sp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(KEYBOARD_TYPEMATIC_PARAMETERS) &&
                Irp->SystemBuffer) {
                memcpy(&ext->Typematic, Irp->SystemBuffer, sizeof(ext->Typematic));
            }
            break;
        }
        case IOCTL_KEYBOARD_QUERY_INDICATORS: {
            if (sp->Parameters.DeviceIoControl.OutputBufferLength < sizeof(KEYBOARD_INDICATOR_PARAMETERS) ||
                !Irp->SystemBuffer) {
                st = STATUS_BUFFER_TOO_SMALL;
            } else {
                memcpy(Irp->SystemBuffer, &ext->Indicators, sizeof(ext->Indicators));
                info = sizeof(ext->Indicators);
            }
            break;
        }
        case IOCTL_KEYBOARD_SET_INDICATORS: {
            if (sp->Parameters.DeviceIoControl.InputBufferLength >= sizeof(KEYBOARD_INDICATOR_PARAMETERS) &&
                Irp->SystemBuffer) {
                memcpy(&ext->Indicators, Irp->SystemBuffer, sizeof(ext->Indicators));
                HK_LED_INDICATORS led;
                led.Type     = HK_MSG_SET_LED_INDICATORS;
                led.LedFlags = ext->Indicators.LedFlags;
                (void)U7KbdSendPacket(ext, &led, sizeof(led), 0);
            }
            break;
        }
        case IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION:
            st = STATUS_NOT_SUPPORTED;
            break;

        default:
            st = STATUS_NOT_SUPPORTED;
            break;
    }

    Irp->IoStatus.Status = st;
    Irp->IoStatus.Information = info;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS U7DispatchPnp(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    U7KBD_DEVEXT* ext = (U7KBD_DEVEXT*)DeviceObject->DeviceExtension;
    IO_STACK_LOCATION* sp = IoGetCurrentIrpStackLocation(Irp);
    const uint8_t minor = sp->MinorFunction;

    switch (minor) {
        case IRP_MN_START_DEVICE: {
            NTSTATUS st = U7ForwardPnpSync(ext->LowerDevice, Irp);
            if (NT_SUCCESS(st)) {
                st = U7StartChannel(ext);
            }
            Irp->IoStatus.Status = st;
            IofCompleteRequest(Irp, IO_NO_INCREMENT);
            return st;
        }
        case IRP_MN_SURPRISE_REMOVAL:
            U7TeardownChannel(ext);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            return IofCallDriver(ext->LowerDevice, Irp);

        case IRP_MN_REMOVE_DEVICE: {
            U7TeardownChannel(ext);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            NTSTATUS st = IofCallDriver(ext->LowerDevice, Irp);
            IoDetachDevice(ext->LowerDevice);
            IoDeleteDevice(DeviceObject);
            return st;
        }
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            return IofCallDriver(ext->LowerDevice, Irp);

        default:
            IoSkipCurrentIrpStackLocation(Irp);
            return IofCallDriver(ext->LowerDevice, Irp);
    }
}

// Standalone unattached control device object for IRP_MJ_SHUTDOWN.
// IoShutdownSystem delivers IRP_MJ_SHUTDOWN to the top of the device stack;
// attaching kbdclass.sys on top of our FDO would intercept IRP_MJ_SHUTDOWN.
// Keeping a dedicated unattached control device guarantees U7DispatchShutdown
// runs at PASSIVE_LEVEL during IoShutdownSystem(0) before PopShutdownSystem.
static DEVICE_OBJECT* g_ShutdownDevice = NULL;

typedef struct _U7_POWER_STATE_NOTIFY_HANDLER {
    PVOID Handler;
    PVOID Context;
} U7_POWER_STATE_NOTIFY_HANDLER;

static void U7ClearDanglingPowerNotifyHandler(void) {
    if ((KIRQL)__readcr8() != PASSIVE_LEVEL) return;
    U7_POWER_STATE_NOTIFY_HANDLER clear_handler;
    clear_handler.Handler = NULL;
    clear_handler.Context = NULL;
    (void)ZwPowerInformation(
        POWER_INFO_STATE_NOTIFY_HANDLER,
        &clear_handler, sizeof(clear_handler), NULL, 0);
}

static NTSTATUS U7DispatchShutdown(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    (void)DeviceObject;
    U7ClearDanglingPowerNotifyHandler();
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS U7DispatchPower(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    if (DeviceObject == g_ShutdownDevice) {
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IofCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }
    U7KBD_DEVEXT* ext = (U7KBD_DEVEXT*)DeviceObject->DeviceExtension;
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(ext->LowerDevice, Irp);
}

static NTSTATUS U7DispatchSystemControl(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    U7KBD_DEVEXT* ext = (U7KBD_DEVEXT*)DeviceObject->DeviceExtension;
    IoSkipCurrentIrpStackLocation(Irp);
    return IofCallDriver(ext->LowerDevice, Irp);
}

static NTSTATUS U7DispatchUnsupported(DEVICE_OBJECT* DeviceObject, IRP* Irp) {
    (void)DeviceObject;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS U7AddDevice(DRIVER_OBJECT* DriverObject, DEVICE_OBJECT* PhysicalDeviceObject) {
    DEVICE_OBJECT* fdo = NULL;
    NTSTATUS st = IoCreateDevice(
        DriverObject, sizeof(U7KBD_DEVEXT), NULL, FILE_DEVICE_KEYBOARD, 0, 0, &fdo);
    if (!NT_SUCCESS(st) || !fdo) return st;

    U7KBD_DEVEXT* ext = (U7KBD_DEVEXT*)fdo->DeviceExtension;
    memset(ext, 0, sizeof(*ext));
    ext->Self = fdo;
    ext->Pdo  = PhysicalDeviceObject;
    KeInitializeSpinLock(&ext->RingLock);
    KeInitializeSpinLock(&ext->OutRingLock);
    ext->Typematic.Rate  = 30;
    ext->Typematic.Delay = 250;

    ext->LowerDevice = IoAttachDeviceToDeviceStack(fdo, PhysicalDeviceObject);
    if (!ext->LowerDevice) {
        IoDeleteDevice(fdo);
        return STATUS_UNSUCCESSFUL;
    }

    fdo->Flags |= (DO_BUFFERED_IO | DO_POWER_PAGABLE);
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;

    // Create standalone unattached control device for Hyper-V Gen 2 shutdown cleanup
    // (only created inside U7AddDevice when VMBUS\{f912ad6d-...} is genuinely present).
    if (!g_ShutdownDevice) {
        DEVICE_OBJECT* sdev = NULL;
        if (NT_SUCCESS(IoCreateDevice(DriverObject, 0, NULL, FILE_DEVICE_KEYBOARD, 0, 0, &sdev)) && sdev) {
            sdev->Flags &= ~DO_DEVICE_INITIALIZING;
            if (NT_SUCCESS(IoRegisterShutdownNotification(sdev))) {
                g_ShutdownDevice = sdev;
            } else {
                IoDeleteDevice(sdev);
            }
        }
    }
    return STATUS_SUCCESS;
}

static void U7DriverUnload(DRIVER_OBJECT* DriverObject) {
    (void)DriverObject;
    if (g_ShutdownDevice) {
        IoUnregisterShutdownNotification(g_ShutdownDevice);
        IoDeleteDevice(g_ShutdownDevice);
        g_ShutdownDevice = NULL;
    }
}

NTSTATUS DriverEntry(DRIVER_OBJECT* DriverObject, UNICODE_STRING* RegistryPath) {
    (void)RegistryPath;
    for (uint32_t i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i) {
        DriverObject->MajorFunction[i] = U7DispatchUnsupported;
    }
    DriverObject->MajorFunction[IRP_MJ_CREATE]                  = U7DispatchCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE]                   = U7DispatchCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL]          = U7DispatchInternalIoctl;
    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = U7DispatchInternalIoctl;
    DriverObject->MajorFunction[IRP_MJ_SHUTDOWN]                = U7DispatchShutdown;
    DriverObject->MajorFunction[IRP_MJ_POWER]                   = U7DispatchPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL]          = U7DispatchSystemControl;
    DriverObject->MajorFunction[IRP_MJ_PNP]                     = U7DispatchPnp;
    DriverObject->DriverUnload                                  = U7DriverUnload;
    DriverObject->DriverExtension->AddDevice                    = U7AddDevice;
    return STATUS_SUCCESS;
}
