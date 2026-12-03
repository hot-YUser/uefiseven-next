# Technical Architecture — UefiSeven-Next

This document details every firmware invariant, ACPI normalization, in-memory boot hook, display strategy, and WinPE 3.1 mechanism implemented in **UefiSeven-Next**.

---

## 1. Why Windows 7 Fails on Modern UEFI Class 3 & Hyper-V Generation 2

Windows 7 x64 ships native UEFI bootloaders (`bootmgfw.efi`, `winload.efi`), but hits two distinct classes of incompatibility on modern pure-UEFI systems (no CSM):

### A. Bare-Metal UEFI Class 3 (`INT 10h` / `0xC0000`)
- Windows 7's early graphics path (`bootvid.dll` / `vga.sys`) invokes legacy real-mode BIOS interrupt **`INT 10h`** (`0x0000:0x0040`). On UEFI Class 3 firmware, IVT `INT 10h` is empty and no Legacy VBIOS exists, causing an indefinite freeze at *"Starting Windows"*.
- Classic `UefiSeven 1.30` fixes this by writing a FakeVESA `INT 10h` stub into `0xC0000`, which works well when legacy VGA shadow RAM is unlockable — **but fails completely on locked-`0xC0000` UEFI Class 3 laptops, stock QEMU OVMF, and Hyper-V Generation 2**.

### B. Hyper-V Generation 2 (Pure UEFI, Zero Legacy PC Chipset, VMBus-Only)
Even beyond the absence of `0xC0000`/VGA, Hyper-V Gen 2 removes the 8259 PIC, 8254 PIT, CMOS/RTC timer, PCI bus, and legacy ACPI 1.0 registers, exposing five sequential blockers in Windows 7 x64:

| # | Blocker | Root Cause | UefiSeven-Next Resolution |
| :-: | :--- | :--- | :--- |
| **1** | `BugCheck 0x79` (`MISMATCHED_HAL`) | ACPI `MADT.Flags` bit 0 (`PCAT_COMPAT`) is `0` | Pure-RAM `MADT` copy in `EfiACPIReclaimMemory` with `PCAT_COMPAT = 1` |
| **2** | Infinite hang in `HalpScaleTimers` | ACPI `FADT` 32-bit `PM_TMR_BLK` / `PM1a_CNT_BLK` are `0` (values only in 64-bit `X_*` GAS) | Pure-RAM `FADT` copy backfilling 32-bit fields from 64-bit `X_*` GAS |
| **3** | Missing VMBus / `BugCheck 0x7B` | Gen 2 `DSDT` defines `VMBS` with `_HID="MSFT1000"`, `_CID="VMBus"`; Win7 `acpi.sys` never prepends `ACPI\` to `_CID` | **Zero-size-change 27-byte AML swap** (`_HID ↔ _CID`) in `DSDT` copy — stock `acpi.sys` & `wvmbus.inf` bind all 14 VMBus devices natively |
| **4** | `MiInitFailure=14`, `0xA5 (0x11, 6)`, `0x50` (SMP AP), `0x5D ('IBRS')` | Dynamic Memory policy in `ntoskrnl`, HW-reduced ACPI enable loop in `acpi.sys`, obsolete `[reg+0x467]` warm-reset vector in `hal.dll`, asymmetric ESU `IBRS` check | **Strictly platform-gated** 4-stage in-memory boot hook (`bootmgfw → bootmgr → winload!OslFwpKernelSetupPhase1`), leaving bare-metal/VMware 100% unhooked |
| **5** | No display (no VGA, no Gen 1 PCI S3 for `VMBusVideoM.sys`) | Gen 2 exposes UEFI GOP linear framebuffer (`0xF8000000`) only | Read-only ACPI **`"U7FB"`** table + freestanding `u7gop.sys` miniport driving inbox `framebuf.dll` in 32-bit True Color + UEFI GOP BSOD renderer |
| **6** | No keyboard input on Hyper-V Gen 2 | Gen 2 drops PS/2 i8042 and exposes VMBus Synthetic Keyboard (`{f912ad6d-2b17-48ea-bd65-f927a61c7684}`), which Windows 7 predates (`hyperkbd.sys` arrived in Win8) | Clean-room freestanding WDM port driver **`u7kbd.sys`** (`drivers/hvkbd64/`, zero WDK/KMDF) binding directly to Win7 `vmbus.sys` channel interface `{73518b7b-7cc5-4631-9884-f8b31383e6d8}` underneath `kbdclass.sys` (supports both Set-1 scancodes and VMConnect Unicode clipboard typing) |
| **7** | Guest shutdown immediately reboots instead of powering off | Two stacked causes: (a) Inbox `amdppm.sys`/`intelppm.sys` register `PpmPowerActionCallback` via `ZwPowerInformation(17)` in `DriverEntry` but never unregister it in `DriverUnload` when PnP unloads them on virtualized CPUs → `STOP 0xD1` (`EXECUTE` at unloaded `base+0x1CD0`) in `PopShutdownSystem`; (b) Win7 `hal!HalpPowerOff` lacks ACPI 5.0 `SLEEP_CONTROL_REG` + DSDT `\_S5` fallback on Gen 2 | (a) `u7kbd.sys` registers a dedicated unattached shutdown control device (only when Hyper-V Gen 2 keyboard is present) that clears `SystemPowerStateNotifyHandler` via `ZwPowerInformation(17, {NULL, NULL})` during `IoShutdownSystem(0)`; (b) `bootpatch.c` patches `hal!HalpPowerOff` with a zero-XMM ACPI S5 stub (at most 21 bytes) using live DSDT `\_S5` `SLP_TYP` + FADT `PM1a_CNT_BLK` (`0x0404`) + `SLEEP_CONTROL_REG` (`0x0405`) |

---

## 2. Modular UEFI Pre-loader & Runtime DXE (`efi/`)

Compiled directly as freestanding C11 with MSVC x64 (**zero EDK2 dependency**):

```text
efi/
├── include/
│   ├── uefi_min.h       # UEFI 2.x, ACPI SDT/MADT/FADT/U7FB, NT LoaderBlock ABI + integer-only __movsb/__stosb
│   └── u7_modules.h     # Internal module boundaries
└── src/
    ├── efi_crt.c        # Freestanding CRT primitives
    ├── config.c         # UefiSeven.ini parser (silent by default; 100% compatible with UefiSeven 1.30 keys)
    ├── platform.c       # CPUID 0x40000000 Hyper-V detection & live UEFI GOP capture
    ├── fake_vesa.c      # EFI_LEGACY_REGION2 unlock + safe 0xC0000 probe + 16-bit VBE 3.0 INT 10h handler
    ├── acpi_patch.c     # EfiACPIReclaimMemory (<4 GiB) MADT/FADT/DSDT normalizer + custom "U7FB" emitter
    ├── bootpatch.c      # Platform-gated 4-stage boot hook (build fails if any XMM/SSE instruction appears)
    ├── dxe_main.c       # Thin EFI_RUNTIME_DRIVER (Subsystem 12 -> EfiRuntimeServicesCode)
    └── loader_main.c    # Thin EFI_APPLICATION (Subsystem 10, embeds DXE via cmake/embed_dxe.cmake)
```

### Dual Display Engine
1. **Unlockable `0xC0000` with `FB < 4 GiB` (Bare-metal UEFI Class 3 / VMware / VirtualBox)**:
   - `platform.c` prefers `SystemTable->ConsoleOutHandle` GOP (critical on multi-GPU iGPU+dGPU UEFI hardware) and attempts native `1024×768` mode switching; if unavailable on 16:9 panels, `ForceVideoModeHack` aligns `GOP->Mode->Info` to `1024×768` while preserving the real hardware `PixelsPerScanLine` stride.
   - `loader_main.c` claims real-mode IVT Page 0 (`0x00000000`) upfront. `fake_vesa.c` unlocks `0xC0000..0xCFFFF` via `already-writable → EFI_LEGACY_REGION_PROTOCOL (v1) → EFI_LEGACY_REGION2_PROTOCOL (v2) → Fixed MTRR (0x268/0x269)` and installs exact VBE 3.0 structures (`VBE_INFO` 256B at `C000:0000`, `VBE_MODE_INFO` 256B at `C000:0100` with `ModeAttributes = 0x00FB` non-VGA LFB-only & zero `WinA/B`, verified 157-byte 16-bit `INT 10h` handler at `C000:0200`, IVT `0x0040 → C000:0200`).
   - `loader_main.c` sets `U7FB_FLAG_BSOD` only (omitting `U7FB_FLAG_DISPLAY`). The boot hook is still installed for the ESU `IBRS` guard (`ibrs_patch=1`; no bytes change on RTM kernels). When the FADT needed a 32-bit backfill or ACPI is Hardware-Reduced (`acpi_no_pm1a`), the `acpi.sys` `ACPIEnableEnterACPIMode` guard (and, for Hardware-Reduced ACPI, the `hal.dll` S5 stub) is applied too. Machines with a native CSM VBIOS skip the `IBRS` guard.
2. **Hyper-V Gen 2, Hardware-Locked `0xC0000`, Above-4G/ReBAR (`FB >= 4 GiB`), or `force_u7fb=1` (Universal Win8/10-Style Pure UEFI Class 3 Path)**:
   - `fake_vesa.c` installs a 5-byte safe real-mode `INT 10h` stub (`mov ax, 0x014F; stc; iret`) at `0000:0600` inside Page 0 (never `0000:0000`) so any legacy `hal!x86BiosCall(0x10)` returns `"unsupported"` in nanoseconds instead of spinning at 100% CPU.
   - `acpi_patch.c` appends a 72-byte read-only **`"U7FB"`** table (with `U7FB_FLAG_DISPLAY | U7FB_FLAG_BSOD` encoded in the upper 16 bits of `Version`) to rebuilt XSDT and RSDT.
   - `u7gop.sys` (`Start=0`, `Group="Video Init"`) claims legacy VGA ranges (`0x3B0..0x3BB`, `0x3C0..0x3DF`, `0xA0000..0xBFFFF`) exclusively via official `VideoPortVerifyAccessRanges` without writing to any VGA port, causing inbox `VgaSave` (`vga.sys`, `Start=1`) to cleanly abort on bare-metal PCIe GPU systems instead of blanking the GOP panel.
   - `bootpatch.c` hooks `bootmgfw` (`ImgArchEfiStartBootApplication`, exact 4-arg Vista/Win7 ABI) → `bootmgr` (WIM/WinPE) → `winload!OslFwpKernelSetupPhase1` using integer-only `__movsb`/`__stosb` (no XMM instructions, safe under `CR0.TS=1` inside Windows Boot Manager; the build checks `bootpatch.obj` and `efi_crt.obj` with `dumpbin`). `winresume.efi` is recognized by its version resource and never hooked, since a resumed kernel already carries its patches:
     - Patches `bootvid.dll!VidInitialize` (resolved via PE Export Table) to `xor eax, eax; ret` when `U7FB_FLAG_DISPLAY` is active so legacy `bootvid.dll` never pokes 1987 VGA ports `0x3C4`/`0x3D4`/`0x3CE` or calls `INT 10h`.
     - Guards the `ntoskrnl.exe` ESU `IBRS` check (`0x5D`) for hybrid/asymmetric x64 CPUs (no bytes change on 2011 RTM kernels) and NOPs the 3 obsolete `[reg+0x467]` warm-reset accesses in `hal.dll!HalStartNextProcessor` (`smp_patch=1`); both are verified within `.pdata` bounds.
     - On Hyper-V Gen 2 only: `ntoskrnl.exe!InitializeDynamicPartitioningPolicy` (verified in the discardable `INIT` section). On Hyper-V Gen 2 or Hardware-Reduced ACPI (`acpi_no_pm1a`): `acpi.sys!ACPIEnableEnterACPIMode` and `hal.dll!HalpPowerOff` (DSDT `\_S5` + FADT S5 stub).

---

## 3. Universal UEFI GOP Miniport & Official UEFI BSOD Renderer (`drivers/hvfb64/u7gop.c`)

Compiled directly as freestanding C11 with MSVC x64 (no WDK, PE32+ `Subsystem == 1` NATIVE):
- Imports only `videoprt.sys` (`VideoPortInitialize`, `VideoPortMapMemory`, `VideoPortUnmapMemory`, `VideoPortZeroMemory`, `VideoPortSetRegistryParameters`) and official `ntoskrnl.exe` exports (`IoRegisterBootDriverReinitialization`, `KeRegisterBugCheckCallback`, `KiBugCheckData`, `MmMapIoSpace`, `MmUnmapIoSpace`, `ZwQuerySystemInformation`).
- Uses its own dedicated **`VideoID` GUID `{7A5E1102-2026-4E58-9755-5537474F5034}`** across `uefiseven-iso`, `uefiseven-deploy`, and `UefiSevenSetup.vbs` — never colliding with `VgaSave` (`{23A77BF7-ED96-40EC-AF06-9B1F4867732A}`).
- Queries the read-only ACPI **`"U7FB"`** table via `ZwQuerySystemInformation(76, 'ACPI', 'U7FB')`, caps `MmMapIoSpace` / `VideoPortMapMemory` safely at the visible framebuffer size (<= 64 MiB, protecting against huge ReBAR GPU BARs), and supports **64-bit `FrameBufferBase >= 4 GiB`** and arbitrary resolutions.
- **Official PatchGuard-Safe UEFI Class 3 BSOD Renderer**: Windows 7 SP1 statically links VGA-only (`0xA0000`/`0x3C4`) `Vid*` routines inside `ntoskrnl.exe`, making kernel BSODs invisible on pure UEFI Class 3 hardware. When `U7FB_FLAG_BSOD` is set, `u7gop.sys` pre-maps the GOP framebuffer at `PASSIVE_LEVEL` and registers an official `KeRegisterBugCheckCallback` routine with a clean-room 8×8 bitmap font. If any kernel stop error occurs (`0xA5`, `0x7B`, `0x79`, `0x50`, `0x5D`, etc.), `u7gop.sys` immediately renders a crisp, high-DPI blue stop screen displaying `KiBugCheckData[0..4]`, human-readable stop reason, and GOP geometry.
- **Zero PE image tampering**: `u7gop.sys` stays 100% unmodified in RAM and on disk. When `U7FB_FLAG_DISPLAY == 0` (FakeVESA / native VBIOS), `u7gop.sys` skips `VideoPortInitialize` completely so native/vendor display drivers own the screen undisturbed.

---

## 4. Clean-Room Hyper-V Gen 2 VMBus Synthetic Keyboard & Shutdown Guard (`drivers/hvkbd64/u7kbd.c`)

Compiled directly as freestanding C11 with MSVC x64 (no WDK or KMDF, PE32+ `Subsystem == 1` NATIVE):
- Registered as **Boot-Start (`Start = 0`)** alongside `u7gop.sys` and `vmbus.sys` via `CriticalDeviceDatabase\vmbus#{f912ad6d-2b17-48ea-bd65-f927a61c7684}` (`ClassGUID = {4D36E96B-E325-11CE-BFC1-08002BE10318}`) so `winload.efi` pre-loads it cleanly under `testsigning=on` in both WinPE and installed Windows 7. On non-Hyper-V hardware, the VMBus keyboard PDO never exists, so `U7AddDevice` is never called (100% inert).
- Implements the native Win7 `vmbus.sys` child PDO startup protocol (`IOCTL_VMBUS_SET_RING_BUFFER` `0x3EC02E` → `IRP_MN_QUERY_INTERFACE` `{73518b7b-7cc5-4631-9884-f8b31383e6d8}` v2 → `IOCTL_VMBUS_OPEN_CHANNEL` `0x3EC034` → `RegisterInterruptCallback` → `HK_PROTOCOL_REQUEST` `0x00010000`) over a 32 KiB page-aligned NonPagedPool dual ring buffer.
- Feeds both physical Set-1 scancodes (`KEY_BREAK`, `KEY_E0`, `KEY_E1`) and translated US-ASCII `HK_INFO_UNICODE` events (Hyper-V VMConnect *"Type clipboard text"* / `Msvm_Keyboard.TypeText`) directly into `kbdclass.sys`'s `CONNECT_DATA.ClassService` callback.
- **Hyper-V Gen 2 Shutdown `0xD1` Guard**: Inside `U7AddDevice` (guaranteed Hyper-V Gen 2 only), creates an unattached control `DEVICE_OBJECT` registered with `IoRegisterShutdownNotification` (bypassing `kbdclass.sys`, which sits above the FDO and intercepts `IRP_MJ_SHUTDOWN`). During `IoShutdownSystem(0)` at `PASSIVE_LEVEL`, `U7DispatchShutdown` calls `ZwPowerInformation(17, &{NULL, NULL}, 16, NULL, 0)` to atomically clear any dangling `amdppm.sys`/`intelppm.sys` `SystemPowerStateNotifyHandler` pointer before `PopShutdownSystem` runs and hands off to the patched ACPI S5 `HalpPowerOff` stub.

---

## 5. Direct ESP Deployment & Diagnostics CLI (`uefiseven-deploy`)

Implemented in `include/uefiseven_iso/deploy.hpp`, `src/deploy.cpp`, and `src/deploy_main.cpp`:
- `status --esp <path>`: Classifies ESP state (`stock-win7`, `uefiseven-next`, `classic-uefiseven`, `non-win7`) using shared PE32+ `CheckBootMgrGuid` verification.
- `install --esp <path> [--windows <W:\Windows>] [--u7gop-sys <path>] [--hyperv-gen2]`: Enforces Win7 `CheckBootMgrGuid` safety guards, performs idempotent upgrades preserving verified `bootmgfw.original.efi`, protects `\EFI\Boot\bootx64.efi`, and optionally registers `u7gop.sys` (`VgaCompatible=0`, `Attach.ToDesktop=1`), boot-start `vmbus`/`storvsc`, and Gen 2 `SynthVid` disable (`Start=4`) using an RAII `DeployRegGuard`.
- `uninstall --esp <path>`: Verifies `bootmgfw.original.efi` integrity and restores the exact original Microsoft Windows 7 bootloader bit-for-bit.
- `diag`: Zero-privilege live host/guest diagnostics reporting CPUID hypervisor signature and live ACPI `APIC` (`PCAT_COMPAT`), `FACP` (`PM1a_CNT_BLK`/`PM_TMR_BLK`), and `U7FB` framebuffer fields.

---

## 6. Deterministic ISO Integrator (`uefiseven-iso`) & WinPE Stage 2

### Stage 1: Dual Optical + USB UEFI Integration
| Boot Path | Firmware Entry Point | Target Binary Checked | PE Subsystem | Integrated? |
| :--- | :--- | :--- | :---: | :---: |
| **Optical / ISO / VM** | El Torito `0xEF` → FAT12 `efisys.bin` → `\EFI\BOOT\BOOTX64.EFI` | `cdboot.efi` | `10` | **Yes** (`BOOTX64.ORIGINAL.EFI`, idempotent upgrade) |
| **Optical (No-Prompt)** | `efisys_noprompt.bin` → `\EFI\BOOT\BOOTX64.EFI` | `cdboot_noprompt.efi` | `10` | **Yes** (`BOOTX64.ORIGINAL.EFI`, idempotent upgrade) |
| **USB / Rufus / Ventoy** | Partition `\efi\Boot\bootx64.efi` | Win7 EFI BootMgr | `10` | **Yes** (`bootx64.original.efi`, idempotent upgrade) |
| **ISO Root BootMgr** | `\bootmgr.efi` | `bootmgr.efi` | `16` | **No (MUST stay untouched)** |
| **Legacy BIOS** | El Torito `0x00` → `\boot\etfsboot.com` | `etfsboot.com` | N/A | **No (100% preserved)** |

- **Pure-C++23 FAT12 + VFAT LFN Editor** (`src/fat12.cpp`): Deterministic 8.3 short-name generation, rotating LFN checksums, dual-FAT sync, cluster cross-link validation, and round-trip verification.
- **Automatic WinPE `u7gop.sys` Registration**: When `--u7gop-sys` is supplied in `--mode full`, `integrator.cpp` copies `u7gop.sys` into `boot.wim` Index 2 `\Windows\System32\drivers\`, registers `Services\u7gop` (`VgaCompatible=1` for WinPE) and `vmbus`/`storvsc` Boot-Start in WinPE's offline `SYSTEM` hive (RAII-guarded), and enables `testsigning on` in the ISO's `efi\microsoft\boot\bcd`. `sources\install.wim` remains **100% SHA-256 unchanged**.

### Stage 2: Pre-Reboot Automatic HDD ESP Patching (`assets/UefiSevenSetup.vbs`)
- Launched silently via `winpeshl.ini` inside `boot.wim` Index 2 (`X:\setup.exe /noreboot`), returning control before the first reboot.
- Pure 7-bit ASCII (safe across all localized WinPE 3.0/3.1 codepages); language-independent `diskpart` GPT ESP GUID (`c12a7328-f81f-11d2-ba4b-00a0c93ec93b`) matching; five strict safety guards protecting installer media and Windows 8/10/11 dual-boot ESPs (`6.1.*` version + `> 200 KB` + fresh BCD + backup verification).
- **Platform-aware target OS setup (`IsUefiGopOrHyperVActive`)**: Checks `DEVICEMAP\VIDEO` for active `u7gop` or active `vmbus` before deploying `u7gop.sys` (`VgaCompatible=0`) and `testsigning on` — leaving bare-metal/VMware FakeVESA installations 100% Microsoft-signed with zero watermark.
