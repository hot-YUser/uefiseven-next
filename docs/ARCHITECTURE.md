# Technical Architecture — UefiSeven-Next v3.0.0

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
| **5** | No display (no VGA, no Gen 1 PCI S3 for `VMBusVideoM.sys`) | Gen 2 exposes UEFI GOP linear framebuffer (`0xF8000000`) only | Read-only ACPI **`"U7FB"`** table + 5.6 KB read-only `u7gop.sys` miniport driving inbox `framebuf.dll` in 32-bit True Color |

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
    ├── bootpatch.c      # Platform-gated 4-stage boot hook (zero XMM/SSE instructions verified)
    ├── dxe_main.c       # Thin EFI_RUNTIME_DRIVER (Subsystem 12 -> EfiRuntimeServicesCode)
    └── loader_main.c    # Thin EFI_APPLICATION (Subsystem 10, embeds DXE via cmake/embed_dxe.cmake)
```

### Dual Display Engine & Zero-Collateral Bare-Metal Guarantee
1. **Unlockable `0xC0000` (Bare-metal UEFI Class 3 / VMware / VirtualBox)**:
   - `fake_vesa.c` installs the 16-bit real-mode VBE 3.0 handler at `C000:0340` (`VbeInfoBlock` at `C000:0040`, `VbeModeInfoBlock` at `C000:0240`, IVT `0x0040 → C000:0340`).
   - `loader_main.c` omits the `"U7FB"` ACPI table and skips hooking `bootmgfw.original.efi`.
   - Windows 7 boots with **zero kernel hooks, zero unsigned drivers, and `testsigning` OFF**.
2. **Hyper-V Gen 2 & Locked-`0xC0000` UEFI Class 3**:
   - `acpi_patch.c` appends a 72-byte read-only **`"U7FB"`** table (standard 36-byte `ACPI_SDT_HEADER` + 36-byte framebuffer descriptor, valid checksum) to rebuilt XSDT and RSDT.
   - `bootpatch.c` hooks `bootmgfw` (`ImgArchEfiStartBootApplication`, exact 4-arg Vista/Win7 ABI) → `bootmgr` (WIM/WinPE) → `winload!OslFwpKernelSetupPhase1` using integer-only `__movsb`/`__stosb` (**`0` XMM instructions**, immune to `CR0.TS=1` inside Windows Boot Manager):
     - Verifies `ntoskrnl.exe!InitializeDynamicPartitioningPolicy` resides in a discardable `INIT` section (`IMAGE_SCN_MEM_DISCARDABLE`, PatchGuard-immune) before writing `0xC3`.
     - Verifies `acpi.sys!ACPIEnableEnterACPIMode` and `ntoskrnl.exe` ESU `IBRS` check within exact `.pdata` function bounds.
     - Uses a register-agnostic x64 decoder (`match_warmreset467_insn`) within a single `.pdata` function to NOP the 3 legacy `[reg+0x467]` warm-reset accesses in `hal.dll!HalStartNextProcessor`.

---

## 3. Read-Only UEFI GOP Video Miniport (`drivers/hvfb64/u7gop.c`)

Compiled directly as freestanding C11 with MSVC x64 (**zero WDK dependency**, `5,632 B`, PE32+ `Subsystem == 1` NATIVE):
- Imports only `videoprt.sys` (`VideoPortInitialize`, `VideoPortMapMemory`, `VideoPortUnmapMemory`, `VideoPortZeroMemory`, `VideoPortSetRegistryParameters`) and `ntoskrnl.exe` (`IoRegisterBootDriverReinitialization`, `ZwQuerySystemInformation`).
- Queries the read-only ACPI **`"U7FB"`** table via `ZwQuerySystemInformation(76 /*SystemFirmwareTableInformation*/, 'ACPI', 'U7FB')`, verifying signature `"U7FB"`, version `1`, non-zero framebuffer base/dimensions, and ACPI byte checksum.
- **Zero PE image tampering**: `u7gop.sys` stays 100% unmodified in RAM and on disk.
- Works cleanly as `Start=0` (Boot-Start via `IoRegisterBootDriverReinitialization`) or `Start=1` (System-Start).
- Returns `ERROR_DEV_NOT_EXIST` immediately when `"U7FB"` is absent (Legacy BIOS or FakeVESA systems), remaining completely dormant.

---

## 4. Direct ESP Deployment & Diagnostics CLI (`uefiseven-deploy`)

Implemented in `include/uefiseven_iso/deploy.hpp`, `src/deploy.cpp`, and `src/deploy_main.cpp`:
- `status --esp <path>`: Classifies ESP state (`stock-win7`, `uefiseven-next`, `classic-uefiseven`, `non-win7`) using shared PE32+ `CheckBootMgrGuid` verification.
- `install --esp <path> [--windows <W:\Windows>] [--u7gop-sys <path>] [--hyperv-gen2]`: Enforces Win7 `CheckBootMgrGuid` safety guards, performs idempotent upgrades preserving verified `bootmgfw.original.efi`, protects `\EFI\Boot\bootx64.efi`, and optionally registers `u7gop.sys` (`VgaCompatible=0`, `Attach.ToDesktop=1`), boot-start `vmbus`/`storvsc`, and Gen 2 `SynthVid` disable (`Start=4`) using an RAII `DeployRegGuard`.
- `uninstall --esp <path>`: Verifies `bootmgfw.original.efi` integrity and restores the exact original Microsoft Windows 7 bootloader bit-for-bit.
- `diag`: Zero-privilege live host/guest diagnostics reporting CPUID hypervisor signature and live ACPI `APIC` (`PCAT_COMPAT`), `FACP` (`PM1a_CNT_BLK`/`PM_TMR_BLK`), and `U7FB` framebuffer fields.

---

## 5. Deterministic ISO Integrator (`uefiseven-iso`) & WinPE Stage 2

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
