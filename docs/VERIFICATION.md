# Live & Static Verification Report — UefiSeven-Next v3.0.0

All live VM tests and automated checks below were executed directly against binaries built from source by `scripts/build_release.cmd` (MSVC 19.52 x64, zero EDK2, zero WDK, zero warnings).

---

## 1. Automated Build, Static & Unit Test Suite (6/6 CTest PASS)

- **Toolchain**: MSVC 19.52 x64 (`/W4 /WX` for freestanding C11 EFI/driver targets, `/W4 /permissive- /utf-8 /std:c++23 /MT` for C++23 CLI tools) and GCC / Clang C++23 on Linux CI.
- **Bootloader XMM/SSE Invariant**: `dumpbin /DISASM bootpatch.obj` verified **`0` XMM instructions** (`BOOTPATCH_XMM_COUNT = 0`), ensuring complete safety inside `bootmgfw.efi` / `winload.efi` when `CR0.TS=1`.
- **CTest Matrix (`ctest --output-on-failure`, 6/6 PASS in 0.40s)**:
  1. `sha256` — NIST FIPS 180-4 test vectors & streaming chunk boundary checks.
  2. `fat12` — VFAT LFN checksums, 8.3 short-name collisions, cluster growth, determinism & round-trip validation.
  3. `pe_and_eltorito` — PE32+ EFI Subsystem `10` vs `16`, 8-byte aligned BootMgr GUID, El Torito `0x00` + `0xEF` parsing.
  4. `assets_and_vbs` — Pure 7-bit ASCII asset verification, `winpeshl.ini` syntax, and live Windows `cscript.exe //NoLogo UefiSevenSetup.vbs --selftest`.
  5. `deploy` — `uefiseven-deploy` end-to-end synthetic ESP verification: non-Win7 safety refusal, fresh install, status classification (`stock-win7` → `uefiseven-next`), idempotent upgrade preserving original backup, bit-for-bit `uninstall` rollback, and live `diag`.
  6. `uefiseven_next_artifacts` — Validates `UefiSevenNext.efi` (`Subsystem 10`, FakeVESA `INT 10h` VBE handler, UTF-16LE `UefiSeven.ini` loader), `UefiSevenNextDxe.efi` (`Subsystem 12`, ACPI `"U7FB"` emitter), and `u7gop.sys` (`Subsystem 1`, `ZwQuerySystemInformation` import, zero legacy `.data` stamping).

---

## 2. Hyper-V Generation 2 Live Verification Matrix (Pure UEFI Class 3, Zero CSM)

- **Host / Guest Configuration**: Windows 11 Hyper-V Generation 2, **8 vCPUs**, **4 GB Dynamic Memory**, **Secure Boot Disabled**, **Zero CSM / Zero PCI bus**, GPT VHDX.

| # | Scenario | Payload / Tool Tested | Observed Outcome | Result |
| :-: | :--- | :--- | :--- | :-: |
| **1** | **Silent Cold Boot to Desktop via `uefiseven-deploy.exe`** | `uefiseven-deploy.exe install --esp <ESP> --windows <WIN> --u7gop-sys u7gop_signed.sys --hyperv-gen2` deployed to GPT Windows 7 Ultimate SP1 x64 (`7601.28117`) VHDX | Silent UEFI handoff (zero console clutter via `UefiSeven.ini` `verbose=0`) → **34s cold boot** straight to `1024x768` 32-bit Desktop (`CPU=0%`, 31 processes, 8 vCPUs online, VMBus synthetic networking active, **all 6 Hyper-V Integration Services `OK`**: Guest Service Interface, Heartbeat, KVP, Shutdown, Time Synchronization, VSS) → clean `SHUTDOWN=GRACEFUL_OK` | **PASS** |
| **2** | **Out-of-the-Box Integrated ISO → WinPE 3.1 Setup GUI** | Real 5.0 GB ISO produced directly by `uefiseven-iso.exe --uefiseven-efi UefiSevenNext.efi --u7gop-sys u7gop_signed.sys` (idempotent upgrade + automatic WinPE `SYSTEM` hive `u7gop.sys` registration + ISO BCD `testsigning`) | All 5 integrator stages + independent `install.wim` SHA-256 invariance verification passed; ISO booted directly on Hyper-V Gen 2 into crisp `1024x768` 32-bit Traditional Chinese Windows 7 Setup GUI (`安裝 Windows`) in **33s** with zero manual tweaks | **PASS** |
| **3** | **Runtime `UefiSeven.ini` Diagnostics** | Toggling `verbose=1` and `crashmsr=1` in `UefiSeven.ini` on ESP without recompiling | Printed clean Pre-ExitBootServices summary confirming `MADT PCAT_COMPAT=PATCHED`, `FADT 32b Backfill=PATCHED`, `DSDT VMBus _HID=PATCHED`, `ACPI U7FB GOP Table=INSTALLED`, `ntoskrnl DynPart=PATCHED (INIT)`, `ntoskrnl IBRS 0x5D=PATCHED`, `acpi.sys EnterAcpi=PATCHED`, `hal.dll SMP WarmReset=PATCHED` | **PASS** |
| **4** | **Live `uefiseven-deploy.exe diag`** | Executed unprivileged on Windows host | Clean JSON report outputting CPUID `"Microsoft Hv"` signature, ACPI `APIC` (`PCAT_COMPAT`), `FACP` (`PM1a_CNT_BLK`/`PM_TMR_BLK`), `U7FB` status, and recommended display engine | **PASS** |

---

## 3. QEMU OVMF (UEFI Class 3) & SeaBIOS (Legacy BIOS) Verification Matrix

Verified against deterministic dual-boot ISOs built with `uefiseven-iso` (QEMU `11.1.0`, `-accel whpx -machine q35`, EDK2 OVMF `edk2-stable202408` with no CSM, and QEMU SeaBIOS):

| # | Scenario | Firmware / Media | Observed Outcome | Result |
| :-: | :--- | :--- | :--- | :-: |
| **1** | **Control (Unmodified Source ISO)** | Pure UEFI Class 3 OVMF (PAM1/2 unlocked, no CSM) + Optical ISO | Loads `boot.wim`, **freezes indefinitely at `Starting Windows`** | **Confirmed Baseline** |
| **2** | **Stage 1 Optical Boot (Pure-C++23 FAT12 LFN)** | Pure UEFI Class 3 OVMF + Integrated ISO | OVMF `Fat.efi` loads `\EFI\BOOT\BOOTX64.EFI`, `UefiSeven.ini`, `BOOTX64.ORIGINAL.EFI`; reaches `1024x768` Windows 7 Setup GUI in ~25s | **PASS** |
| **3** | **Stage 2 Phase 1 Install + Auto ESP Patch** | Pure UEFI Class 3 OVMF + Integrated ISO + Blank 24 GB GPT disk (+ secondary MBR disk) | `X:\setup.exe /noreboot` completes Phase 1 (`rc=0`); `UefiSevenSetup.vbs` detects GPT ESP via GUID, verifies Win7 `6.1.*` `bootmgfw.efi`, backs up `bootmgfw.original.efi`, deploys loader + fallback `\EFI\Boot\bootx64.efi`, writes `UefiSeven_AutoInstall.log` | **PASS** |
| **4** | **Post-Install HDD Boot (Zero ISO)** | Pure UEFI Class 3 OVMF + Installed GPT HDD only | Boots past *"正在啟動 Windows"* into `1024x768` Phase 2 Win32 Setup GUI | **PASS** |
| **5** | **Simulated UEFI USB Boot (Zero CD-ROM)** | Pure UEFI Class 3 OVMF + FAT32 USB tree | Loads `\EFI\BOOT\BOOTX64.EFI` → `BOOTX64.ORIGINAL.EFI` → Windows 7 Setup GUI | **PASS** |
| **6** | **Dual-Boot Win10/11 ESP Safety Guard** | Pure UEFI Class 3 OVMF + host Windows 10/11 `10.0.*` `bootmgfw.efi` ESP | Win10/11 `bootmgfw.efi` SHA-256 **100% identical**; zero `.original.efi` or `.ini` written | **PASS** |
| **7** | **Legacy BIOS Compatibility** | QEMU SeaBIOS + Integrated ISO | Boots via El Torito `0x00` (`etfsboot.com`), reaches `800x600` Setup GUI in 25s | **PASS** |
