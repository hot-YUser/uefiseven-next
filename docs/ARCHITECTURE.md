# Technical Architecture

This document explains every binary invariant, firmware protocol detail, and WinPE 3.1 behavior verified during the design of `uefiseven-iso-integrator`.

---

## 1. Why Windows 7 Freezes on UEFI Class 3

Windows 7 x64 supports UEFI bootloaders (`bootmgfw.efi`, `winload.efi`), but its early graphics stack (`bootvid.dll` / `vga.sys`) invokes legacy real-mode BIOS interrupt **`INT 10h`** (VESA/VGA) during the *"Starting Windows"* boot phase. On **UEFI Class 3** firmware (no Compatibility Support Module / CSM), the Interrupt Vector Table entry at `0x0000:0x0040` (`INT 10h`) is zeroed and no Legacy Video BIOS exists, causing Windows 7 to freeze at *"Starting Windows"* (often with a corrupted horizontal pixel strip along the top edge).

**UefiSeven** intercepts the EFI boot path before Microsoft's bootloader runs:
1. If an `INT 10h` handler already exists (UEFI + CSM) and `force_fakevesa=0`, it skips patching and chainloads `*.original.efi` transparently.
2. Otherwise, it initializes a `1024x768` GOP mode (or engages `ForceVideoModeHack(1024, 768)` when `skiperrors=1`), writes a FakeVESA `INT 10h` stub into `0xC0000`, points IVT `0x0000:0x0040` to the stub, and chainloads `<self_without_.efi>.original.efi`.
3. Before chainloading, `Filesystem.c:CheckBootMgrGuid` enforces:
   - `ImageCodeType == EfiLoaderCode` (PE32+ `Subsystem == 10`, `IMAGE_SUBSYSTEM_EFI_APPLICATION`)
   - An **8-byte aligned** Windows Boot Manager GUID `{9DEA862C-5CDD-4E70-ACC1-F32B344D4795}` (`2c86ea9ddd5c704eacc1f32b344d4795` LE) inside the target binary.

---

## 2. Stage 1: Dual Optical + USB UEFI Integration

| Boot Path | Firmware Entry Point | Target Binary Checked | PE Subsystem | 8-Byte Aligned GUID | Integrated? |
| :--- | :--- | :--- | :---: | :---: | :---: |
| **Optical / ISO / VM** | El Torito Platform `0xEF` → FAT12 `efisys.bin` → `\EFI\BOOT\BOOTX64.EFI` | `cdboot.efi` (`440,832 B`) | `10` | Yes (`0x5CC08`) | **Yes** (`BOOTX64.ORIGINAL.EFI`) |
| **Optical (No-Prompt)** | `efisys_noprompt.bin` → `\EFI\BOOT\BOOTX64.EFI` | `cdboot_noprompt.efi` (`440,832 B`) | `10` | Yes (`0x5CC08`) | **Yes** (`BOOTX64.ORIGINAL.EFI`) |
| **USB / Rufus / Ventoy** | Partition `\efi\Boot\bootx64.efi` | Win7 EFI BootMgr (`672,640 B`) | `10` | Yes (`0x7C238`) | **Yes** (`bootx64.original.efi`) |
| **ISO Root BootMgr** | `\bootmgr.efi` (loaded by `cdboot.efi` over UDF) | `bootmgr.efi` (`669,568 B`) | **`16`** | N/A | **No (MUST stay untouched)** |
| **Legacy BIOS** | El Torito Platform `0x00` → `\boot\etfsboot.com` | `etfsboot.com` (`4,096 B`) | N/A | N/A | **No (100% preserved)** |

### Pure-C++23 Deterministic FAT12 + VFAT LFN Editor (`src/fat12.cpp`)
Both `BOOTX64.ORIGINAL.EFI` (20 chars) and `UefiSeven.ini` (13 chars) exceed 8.3 limits and require **Microsoft VFAT Long File Name (LFN)** entries inside the 1.44 MB FAT12 `efisys.bin`:
- `Fat12Image` (`include/uefiseven_iso/fat12.hpp`, `src/fat12.cpp`) validates the FAT12 BPB, preserves `EFISECTOR` volume label and original timestamps on `BOOTX64.ORIGINAL.EFI`, generates spec-compliant 8.3 short names (`BOOTX6~1.EFI`, `UEFISE~1.INI`) with exact rotating checksums, writes reverse-ordered UTF-16LE LFN directory entries, updates both FAT12 tables identically, and runs a full cross-link/cluster-chain validation pass using `std::expected<T, std::string>`.
- Output images were cross-verified simultaneously by: (1) `Fat12Image` round-trip parser, (2) Windows `7z.exe`, (3) Linux kernel `mount -o loop,ro -t vfat`, and (4) live EDK2 OVMF `Fat.efi` (`FatDxe`).
- WinPE and recovery assets (`assets/*`) are embedded at build time via `cmake/embed_assets.cmake` into `constexpr std::array<std::uint8_t, N>` tables, keeping the final CLI a zero-dependency standalone executable.

---

## 3. Stage 2: Pre-Reboot Automatic HDD ESP Patching (`boot.wim` Index 2)

During Phase 1 installation, Windows 7 Setup copies Microsoft's **unpatched** `bootmgfw.efi` from `install.wim` (`\Windows\Boot\EFI\bootmgfw.efi`) to the target hard drive's GPT ESP. Consequently, **the very first reboot freezes on UEFI Class 3 before Phase 2 or `SetupComplete.cmd` can ever execute**.

### WinPE 3.1 Internals Verified via Binary Analysis & Live VM Testing
1. **`winpeshl.exe` launch order**: Disassembly of Windows 7 `boot.wim` Index 2's `winpeshl.exe` confirmed:
   - `wWinMain` unconditionally initializes WinPE PnP (`CreateThread` inside `0x8308`) **before** checking `winpeshl.ini`.
   - `winpeshl.exe` checks `%SystemRoot%\system32\winpeshl.ini` **first**, overriding its fallback table (`%SystemDrive%\setup.exe`, `cmd.exe /k startnet.cmd`).
   - `[LaunchApps]` is parsed via `SETUPAPI.dll!SetupOpenInfFileW(..., INF_STYLE_OLDNT | INF_STYLE_WIN4)` with 1-based `SetupGetStringFieldW` (`Field[1]` = executable, `Field[2]` = arguments), runs `ExpandEnvironmentStringsW` on both fields, launches via `CreateProcessW`, and blocks on `WaitForSingleObject`. When the last app exits, `winpeshl.exe` exits and WinPE triggers a clean system reboot.
2. **Why `PEFirmwareType` CANNOT be used in WinPE 3.0/3.1**:
   - Live WinPE 3.1 (Build 7601) VM testing and `wpeutil.dll` binary inspection proved that **`HKLM\SYSTEM\CurrentControlSet\Control\PEFirmwareType` does not exist in Windows 7 WinPE 3.x** (it was introduced in Windows 8 / WinPE 4.0).
   - Similarly, `bcdedit /enum {fwbootmgr}` fails with exit code `1` when booted from optical media without a pre-existing ESP.
3. **How `UefiSevenSetup.vbs` v2 Solves Both Cleanly**:
   - Launches `"X:\setup.exe" /noreboot` unconditionally (`autorun.dll` detects the CLI parameter, hides the initial splash, forwards `/noreboot` to `Sources\setup.exe`, and blocks on `WaitForSingleObject`).
   - When Phase 1 finishes, `Sources\setup.exe /noreboot` displays *"Setup will continue after restarting your computer"* (`Close`), **suppresses the hard reboot**, and exits cleanly with code `0`, returning control to `UefiSevenSetup.vbs`.
   - `UefiSevenSetup.vbs` checks `X:\Windows\Panther\setupact.log` for Microsoft `winsetup.dll`'s own `"Detected boot environment: BIOS"` marker (fast-path skip on Legacy BIOS if still present on `X:`; otherwise on BIOS installs, `diskpart` finds zero GPT ESPs and exits in <0.5s).
   - Scans disks via `diskpart` using **100% language-independent** table parsing and GPT EFI System Partition Type GUID **`c12a7328-f81f-11d2-ba4b-00a0c93ec93b`** (safe across `en-US`, `zh-TW`, `ja-JP`, etc.).
   - Enforces five strict safety guards before touching any ESP:
     1. Rejects any volume containing `\sources\install.wim`, `\sources\boot.wim`, or `\UefiSeven\bootx64.efi` (never modifies installer USBs).
     2. Requires both `\EFI\Microsoft\Boot\bootmgfw.efi` and `\EFI\Microsoft\Boot\BCD`.
     3. Requires `GetFileVersion(bootmgfw.efi)` to start with **`6.1.`** AND file size `> 200,000` bytes (never modifies Windows 8/10/11 bootloaders or already-installed 96 KB UefiSeven).
     4. Requires fresh `BCD` (`Abs(DateDiff("s", Now, BCD.DateLastModified)) <= 900s` in Pass 1; Pass 2 fallback `<= 50400s` only if Pass 1 patched 0, not BIOS, and Setup exited `0`/`3010`).
     5. Copies `bootmgfw.efi` → `bootmgfw.original.efi` and **verifies backup integrity (`> 200 KB`)** before installing UefiSeven; also updates/populates `\EFI\Boot\bootx64.efi` only if absent or Win7 `6.1.*` (never overwrites GRUB/rEFInd/Win10 fallback loaders).
   - Persists `<ESP>\EFI\Microsoft\Boot\UefiSeven_AutoInstall.log`, removes any temporary drive letter it assigned, and exits so `winpeshl.exe` triggers a clean WinPE reboot into Phase 2.
