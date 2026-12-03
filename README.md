# UefiSeven-Next

[![CI](https://github.com/hot-YUser/uefiseven-next/actions/workflows/ci.yml/badge.svg)](https://github.com/hot-YUser/uefiseven-next/actions/workflows/ci.yml)
![C11 / C++23](https://img.shields.io/badge/C11%20%7C%20C%2B%2B23-00599C?logo=cplusplus&logoColor=white)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

**Pure-UEFI x64 Windows 7 compatibility suite with first-class, default support for modern UEFI Class 3 hardware (both unlockable and locked-`0xC0000`) and Hyper-V Generation 2 (Pure UEFI, VMBus-only, Dynamic Memory, Multi-vCPU)** — while keeping **`sources\install.wim` 100% untouched** and preserving full Legacy BIOS & classic UefiSeven compatibility.

**UefiSeven-Next** 是一套專為 **純 UEFI x64（無 CSM / UEFI Class 3）與 Hyper-V 第 2 代（Gen 2）** 打造的優雅 Windows 7 相容套件：包含雙顯示引擎 UEFI 預載器與執行期 DXE 修補引擎、100% 唯讀 ACPI `U7FB` 通用 GOP 顯示驅動（`u7gop.sys`）、100% 淨室 MIT Hyper-V Gen 2 VMBus 鍵盤驅動與關機修復模組（`u7kbd.sys`）、獨立 ESP 部署與診斷工具（`uefiseven-deploy`），以及可位元複現的純 C++23 ISO 整合工具（`uefiseven-iso`），**全程不修改 `sources\install.wim`**。

---

## Architecture Overview / 套件架構（五大核心模組）

| Component | Source | Output | Purpose |
| --- | --- | --- | --- |
| **1. Modular UEFI Pre-loader & Runtime DXE** | [`efi/`](efi/) | `UefiSevenNext.efi` (~36 KB)<br>`UefiSevenNextDxe.efi` (~18 KB) | Freestanding C11 (zero EDK2, zero XMM/SSE in boot hooks). Reads `UefiSeven.ini` (silent by default), prefers `ConsoleOutHandle` GOP on multi-GPU systems, switches GOP to `1024×768` (or `ForceVideoModeHack` preserving real hardware stride), unlocks `0xC0000` via `LegacyRegion v1/v2 + Fixed MTRR` for full VBE 3.0 `FakeVESA` (`ModeAttributes=0x00FB`), seamlessly falls back to **64-bit read-only ACPI `"U7FB"`** on locked `0xC0000`, Above-4G/ReBAR (`FB >= 4 GiB`), Hardware-Reduced ACPI, and Hyper-V Gen 2, and patches `hal!HalpPowerOff` with a 20-byte DSDT `\_S5` + FADT `PM1a_CNT_BLK`/`SLEEP_CONTROL_REG` ACPI S5 power-off stub on Hyper-V Gen 2. |
| **2. Universal UEFI GOP Miniport + UEFI BSOD Renderer** | [`drivers/hvfb64/`](drivers/hvfb64/) | `u7gop.sys` (~10 KB) | Freestanding C11 (zero WDK). Queries read-only ACPI `"U7FB"` via `ZwQuerySystemInformation(76)` (zero PE tampering) with dedicated `VideoID` `{7A5E1102-2026-4E58-9755-5537474F5034}` (never collides with `VgaSave`). Drives **32-bit True Color** on 64-bit framebuffers (even >4 GiB) when `U7FB_FLAG_DISPLAY` is set, AND embeds an official, PatchGuard-safe **`KeRegisterBugCheckCallback` UEFI GOP Stop Screen Renderer** (`KiBugCheckData[0..4]` + built-in bitmap font) so Windows 7 renders crisp, readable BSOD Stop Codes on **all** UEFI Class 3 displays! |
| **3. Hyper-V Gen 2 VMBus Synthetic Keyboard & Shutdown Guard** | [`drivers/hvkbd64/`](drivers/hvkbd64/) | `u7kbd.sys` (~11 KB) | Clean-room freestanding C11 WDM driver (zero WDK, zero KMDF, MIT licensed). Binds natively to `VMBUS\{f912ad6d-2b17-48ea-bd65-f927a61c7684}` underneath inbox `kbdclass.sys` via Win7 `vmbus.sys` channel interface `{73518b7b-7cc5-4631-9884-f8b31383e6d8}` and VMBus ring buffers (supporting both physical Set-1 scancodes and Hyper-V VMConnect Unicode clipboard typing). Also registers an unattached shutdown control device (only when Hyper-V Gen 2 keyboard is present) that clears any dangling `SystemPowerStateNotifyHandler` left by unloaded `amdppm.sys`/`intelppm.sys` via `ZwPowerInformation(17, {NULL, NULL})`, fixing the `STOP 0xD1` reboot-on-shutdown bug cleanly without touching bare-metal hosts. |
| **4. ESP Deployment & Diagnostics CLI** | [`src/deploy.cpp`](src/deploy.cpp) | `uefiseven-deploy.exe` | Zero-DLL C++23 CLI for direct ESP / USB / VHDX `install`, `status`, bit-for-bit verified `uninstall` rollback, and live zero-privilege ACPI/CPUID `diag`. |
| **5. Reproducible ISO Integrator** | [`src/integrator.cpp`](src/integrator.cpp), [`assets/`](assets/) | `uefiseven-iso.exe` | Zero-DLL C++23 ISO integrator with pure-C++23 FAT12 LFN editor, PE32+ verifier, El Torito auditor, idempotent upgrade from classic UefiSeven 1.30 ISOs, automatic WinPE `boot.wim` `u7gop.sys` + `u7kbd.sys` boot-start registration, and Stage 2 `UefiSevenSetup.vbs`. |

---

## How One Universal Binary Elegantly Handles Every Platform

| Hardware / Firmware Class | Display Engine Selected | Kernel Hooks Installed | Target OS `testsigning` |
| --- | --- | --- | --- |
| **Legacy BIOS / CSM** | Native VGA BIOS | None (`UefiSevenNext.efi` never runs) | OFF (100% stock) |
| **Bare-metal UEFI Class 3 / VMware / VirtualBox (`0xC0000` unlockable, `FB < 4 GiB`)** | **FakeVESA `INT 10h`** (`1024×768` GOP + `LegacyRegion v1/v2 + Fixed MTRR` + `0x00FB` VBE 3.0) + optional `U7FB_FLAG_BSOD` | **None** (unless Hardware-Reduced ACPI lacks `PM1a_CNT`) | **OFF** (100% Microsoft-signed, zero watermark) |
| **Locked-`0xC0000` / Above-4G ReBAR (`FB >= 4 GiB`) UEFI Class 3 / QEMU OVMF** | **Read-only 64-bit ACPI `"U7FB"` + `u7gop.sys`** (`U7FB_FLAG_DISPLAY \| U7FB_FLAG_BSOD`, exclusive VGA-range claim blocking `VgaSave`) | **Universal UEFI Class 3 guards** (`bootvid.dll` VGA guard, `hal.dll` SMP `[reg+0x467]`, `ntoskrnl` ESU `IBRS 0x5D`, safe `0000:0600` `INT 10h` stub, plus Hardware-Reduced ACPI when needed) | ON (for `u7gop.sys`) |
| **Hyper-V Generation 2 (VMBus-only, Dynamic Memory, Multi-vCPU)** | **Read-only 64-bit ACPI `"U7FB"` + `u7gop.sys`** (`U7FB_FLAG_DISPLAY \| U7FB_FLAG_BSOD`) + **`u7kbd.sys`** (VMBus keyboard & clean shutdown) | **Platform-gated Gen 2 patches** (verified via `.pdata` & PE section flags, incl. ACPI S5 `HalpPowerOff`) | ON (for `u7gop.sys` / `u7kbd.sys`) |

### What UefiSeven-Next Normalizes on Hyper-V Gen 2 (All Strictly In-RAM)

1. **ACPI `MADT` (`PCAT_COMPAT`)**: Sets `MADT.Flags |= 1` in an `EfiACPIReclaimMemory` copy to eliminate `BugCheck 0x79 (MISMATCHED_HAL)`.
2. **ACPI `FADT` 32-bit I/O Backfill**: Populates 32-bit `PM_TMR_BLK` (`0x408`) / `PM1a_CNT_BLK` (`0x404`) from 64-bit `X_*` GAS fields so `HalpScaleTimers` never hangs on missing legacy CMOS/8254 timers.
3. **ACPI `DSDT` VMBus `_HID`/`_CID` Swap (Zero AML Size Change)**: Swaps `Name(_HID,"MSFT1000") + Name(_CID,"VMBus")` ↔ `Name(_HID,"VMBus") + Name(_CID,"MSFT1000")` in-place (identical 27-byte AML length) so stock Windows 7 `acpi.sys` and `wvmbus.inf` natively bind all Gen 2 VMBus devices (`storvsc`, `netvsc`, `hyperkbd`, `VMBusHID`, Dynamic Memory, and all 6 Integration Services).
4. **ACPI `"U7FB"` Custom Table**: Appends a 72-byte read-only ACPI `"U7FB"` table (with valid ACPI checksum) into XSDT/RSDT so `u7gop.sys` retrieves live GOP parameters via standard `ZwQuerySystemInformation(SystemFirmwareTableInformation)` without modifying its own image.
5. **Platform-Gated 4-Stage Boot Hook (`bootmgfw` → `bootmgr` → `winload!OslFwpKernelSetupPhase1`)**:
   - `ntoskrnl.exe!InitializeDynamicPartitioningPolicy` → verified in discardable `INIT` section (100% PatchGuard-immune) → `0xC3` (`ret`) for Hyper-V Dynamic Memory.
   - `acpi.sys!ACPIEnableEnterACPIMode` → verified inside `.pdata` bounds → fixes `BugCheck 0xA5 (0x11, 6)`.
   - `hal.dll!HalStartNextProcessor` → register-agnostic decoder inside `.pdata` bounds NOPing the 3 obsolete `[reg+0x467]` warm-reset accesses → fixes `BugCheck 0x50` on multi-vCPU AP startup (optional via `smp_patch=1`).
   - `hal.dll!HalpPowerOff` → 20-byte zero-XMM ACPI S5 stub using live DSDT `\_S5` `SLP_TYP` + FADT `PM1a_CNT_BLK` (`0x0404`) + ACPI 5.0 `SLEEP_CONTROL_REG` (`0x0405`), leaving `HalReturnToFirmware(3)` (Restart) untouched.
   - `ntoskrnl.exe` ESU (2020–2026) `IBRS` check → verified inside `.pdata` bounds → fixes `BugCheck 0x5D ('IBRS')` on asymmetric/hybrid multi-vCPU hosts (optional via `ibrs_patch=1`).
   - Runtime diagnostics (`verbose=0`, `crashmsr=0` by default) controlled cleanly via `UefiSeven.ini` with zero recompilation.

---

## Verified Live End-to-End Matrix / 實機驗證紀錄

Verified autonomously on **Windows 11 + Hyper-V Generation 2** (**Secure Boot Off**, **Zero CSM**):

- **v4.1.0 Live Keyboard (`u7kbd.sys`) + Clean Guest Power-Off (`wpeutil shutdown`)**:
  - Clean diskless Hyper-V Gen 2 VM booted from a `Drag_ISO_Here.cmd`-integrated ISO (`u7gop.sys` + `u7kbd.sys` auto test-signed & boot-start registered) → `Id=18601` clean WinPE Setup GUI → real `Msvm_Keyboard` scancodes (`Shift+F10` → `cmd.exe` → `echo U7KBD_LIVE_OK_V41`) and Unicode clipboard typing (`Msvm_Keyboard.TypeText`) both verified live → typing `wpeutil shutdown` powered off the VM cleanly in **1 second** (`State == Off`, stayed `Off` 5s later, Hyper-V Worker Event **`Id=18508`** *"was shut down by the guest operating system"*, zero `Id=18514` Guest Reset, zero `Id=18602` BugCheck).
- **Silent Cold Boot to Desktop (`7 Final`, Windows 7 Ultimate SP1 x64 Build 7601.28117 on GPT VHDX, 8 vCPUs, 4 GB Dynamic Memory)**:
  - Silent UEFI handoff (zero console clutter via `UefiSeven.ini` `verbose=0`) → 34-second cold boot straight to 1024×768 32-bit Desktop (`CPU=0%`, `31 processes`) via read-only ACPI `"U7FB"` `u7gop.sys`, with all 8 vCPUs online, VMBus synthetic networking connected, and **all 6 Hyper-V Integration Services reporting `OK`**.

---

## Build from Source / 固定腳本建置（零 EDK2、零 WDK）

### One-Click Fixed Release Script (Windows MSVC x64)
```cmd
scripts\build_release.cmd
```
Builds the entire suite (`UefiSevenNext.efi`, `UefiSevenNextDxe.efi`, `u7gop.sys`, `u7kbd.sys`, `uefiseven-iso.exe`, `uefiseven-deploy.exe`), runs all **6 CTest suites**, and stages a portable release bundle under `dist\UefiSeven-Next-v4.2.0-win64\`.

### Manual CMake + Ninja (Windows x64 / Linux)
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure -V
```

---

## Quick Start / 快速使用

### 1. Build a Universal Windows 7 UEFI ISO (`uefiseven-iso`)
```powershell
uefiseven-iso.exe `
  --input  "Win7_x64_Source.iso" `
  --output "Win7_x64_UefiSevenNext.iso" `
  --manifest "build-manifest.json"
```
*(Or drag and drop any Windows 7 x64 `.iso` — fresh or previously built with classic UefiSeven 1.30 — onto [`scripts/Drag_ISO_Here.cmd`](scripts/Drag_ISO_Here.cmd).)*

### 2. Deploy Directly to an Existing ESP / USB / Mounted VHDX (`uefiseven-deploy`)
```powershell
# Inspect ESP state
uefiseven-deploy.exe status --esp S:\

# Install on bare-metal / VMware UEFI Class 3 (FakeVESA, zero drivers, zero testsigning)
uefiseven-deploy.exe install --esp S:\

# Install on Hyper-V Gen 2 / locked-0xC0000 (ESP + read-only u7gop.sys + u7kbd.sys + VMBus boot-start)
uefiseven-deploy.exe install --esp S:\ --windows W:\Windows --u7gop-sys u7gop_signed.sys --u7kbd-sys u7kbd_signed.sys --hyperv-gen2

# Clean bit-for-bit verified rollback to stock Windows 7 bootmgfw.efi
uefiseven-deploy.exe uninstall --esp S:\

# Live zero-privilege ACPI (APIC / FACP / U7FB) & CPUID diagnostics
uefiseven-deploy.exe diag
```

### 3. Runtime Configuration (`UefiSeven.ini`)
Place `UefiSeven.ini` alongside `bootmgfw.efi` / `bootx64.efi`:
```ini
[config]
skiperrors=1       ; unattended boot (default: 1)
verbose=0          ; silent boot (default: 0; set 1 for UEFI diagnostic output)
force_fakevesa=0   ; force FakeVESA INT 10h even if native CSM VBIOS exists
force_u7fb=0       ; force 64-bit ACPI "U7FB" + u7gop.sys display mode (skip FakeVESA)
gop_acpi=1         ; publish read-only ACPI "U7FB" table (display + UEFI GOP BSOD renderer)
hyperv_patches=1   ; enable platform-gated Hyper-V Gen 2 patches (ignored on bare-metal)
smp_patch=1        ; fix HalStartNextProcessor [reg+0x467] for multi-vCPU Gen 2
ibrs_patch=1       ; fix Win7 ESU spurious 0x5D 'IBRS' on asymmetric/Gen 2 APs
crashmsr=0         ; debug-only Hyper-V Crash MSR hook in KeBugCheckEx (default: 0)
```

---

## Documentation / 深入文件

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — Binary & protocol architecture (El Torito, pure-C++23 FAT12 LFN, PE/GUID, WinPE 3.1 `winpeshl.exe` & `/noreboot` internals).
- [`docs/VERIFICATION.md`](docs/VERIFICATION.md) — Reproducible live QEMU / OVMF / SeaBIOS & Hyper-V Gen 2 verification procedures.
- [`docs/SECURE_BOOT_RESEARCH.md`](docs/SECURE_BOOT_RESEARCH.md) — Windows 7 Secure Boot & **KB5017361** primary-source research report.

## License

MIT License — see [`LICENSE`](LICENSE). Does not bundle or redistribute any Microsoft binaries.
