# uefiseven-iso-integrator

[![CI](https://github.com/hot-YUser/uefiseven-iso-integrator/actions/workflows/ci.yml/badge.svg)](https://github.com/hot-YUser/uefiseven-iso-integrator/actions/workflows/ci.yml)
![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

Deterministically integrate [**UefiSeven**](https://github.com/manatails/uefiseven) into any Windows 7 x64 ISO so it boots and installs cleanly on **UEFI Class 3 (no CSM)** hardware while preserving **100% Legacy BIOS**, **UEFI + CSM**, and **bit-for-bit untouched `sources\install.wim`** integrity.

Written in **modern C++23** with **zero third-party library dependencies**, compiling into a single static standalone executable (~680 KB on Windows MSVC `/MT`) with all WinPE and recovery assets embedded at build time.

以 **純 C++23（零第三方函式庫依賴、單一靜態執行檔）** 實作的標準化、可位元複現 [**UefiSeven**](https://github.com/manatails/uefiseven) Windows 7 x64 ISO 整合工具：讓純 UEFI（無 CSM / UEFI Class 3）環境開箱即用，同時 100% 保留 Legacy BIOS、UEFI + CSM 相容性，且**完全不動 `sources\install.wim`**。

---

## Key Features / 核心特色

- **Pure C++23, Zero Library Dependencies**:
  - Self-contained **FAT12 + VFAT Long File Name (LFN)** image editor (`src/fat12.cpp`) with deterministic DOS timestamps, FAT copy sync checks, and round-trip verification — no Linux `mount -o loop` or `mtools` required.
  - Built-in FIPS 180-4 **SHA-256** (`src/sha256.cpp`), **PE32+ EFI** verifier (`src/pe_verify.cpp`), **El Torito** inspector (`src/eltorito.cpp`), and deterministic **JSON** manifest serializer (`src/json_writer.cpp`).
  - WinPE & recovery assets (`assets/*`) are embedded directly into the executable via pure CMake (`cmake/embed_assets.cmake`) — no Python or script runtime needed.
- **Strict Upstream Fidelity Options**:
  - `--mode full` *(default)*: Integrates **Stage 1** (optical `efisys.bin` / `efisys_noprompt.bin` + USB `\efi\Boot\`) **AND Stage 2** (`boot.wim` Index 2 pre-reboot automatic GPT ESP patcher via `winpeshl.ini` + `UefiSevenSetup.vbs`).
  - `--mode stage1-only`: Wraps Stage 1 UEFI loaders **only**, leaving both `sources\boot.wim` and `sources\install.wim` **100% bit-for-bit untouched** (for users who prefer manual UEFI Shell HDD patching per upstream README).
  - `--ini-preset {unattended,upstream,none}` & `--uefiseven-efi`: Supports official `manatails/uefiseven` v1.30 or any compatible fork (e.g., `shinandri/uefiseven`, `3q5i/uefiseven_am5`) with your choice of `UefiSeven.ini`.
- **Fail-Closed Binary & Safety Verification**:
  - Pre-validates every wrapped `.original.efi` binary against UefiSeven's exact `CheckBootMgrGuid` requirements (`PE32+ x64`, `Subsystem == 10`, 8-byte aligned `{9DEA862C-5CDD-4E70-ACC1-F32B344D4795}`).
  - Explicitly refuses to touch `\bootmgr.efi` (`Subsystem == 16`) or `sources\install.wim` (asserts identical SHA-256 before and after ISO rebuild).
  - Stage 2 ESP patcher is pure 7-bit ASCII, language-independent (matches GPT ESP GUID `c12a7328-f81f-11d2-ba4b-00a0c93ec93b`), refuses to touch installer USBs or Windows 10/11 (`10.0.*`) bootloaders, verifies backup before overwrite, and writes `UefiSeven_AutoInstall.log`.
- **Full-ISO Bit-for-Bit Reproducibility**: Locks UTC timestamps (default `2021-10-04T00:00:00Z`, customizable via `--timestamp`) across FAT12 `efisys.bin`, Stage 2 `boot.wim` (canonical single-item `--no-acls --threads=1` updates + `SetFileTime` + WIM XML `LASTMODIFICATIONTIME`), and `oscdimg` (`-g -t`), so identical inputs always produce the **exact same 5 GB output `.iso` SHA-256** across runs, compilers, machines, and timezones.
- **Independent Auditing (`--verify-only`)**: Inspects any ISO's El Torito `0x00` BIOS & `0xEF` UEFI catalog, embedded FAT12 LFN image, PE/GUID headers, and WIM integrity, outputting a JSON manifest.

---

## One-Click Usage (Windows Release — Zero Install) / 一鍵傻瓜式使用（推薦）

1. Download `uefiseven-iso-<version>-windows-x64.zip` from [**GitHub Releases**](https://github.com/hot-YUser/uefiseven-iso-integrator/releases) and extract it anywhere.
2. **Drag and drop** any Windows 7 x64 `.iso` onto **`Drag_ISO_Here.cmd`** (or simply double-click `Drag_ISO_Here.cmd` to browse for your ISO).
3. On first run, `Drag_ISO_Here.cmd` automatically fetches and **SHA-256 verifies** all required official tools directly from their upstream vendor CDNs into a local `tools\` cache — **zero manual installs and zero admin rights required**:
   - `UefiSeven 1.30` (`github.com/manatails/uefiseven`)
   - `wimlib 1.14.5` (`wimlib.net`)
   - Portable `7-Zip 23.01` (`7-zip.org`, reused if already installed)
   - Microsoft ADK `oscdimg.exe` (`download.microsoft.com`, 76 KB CAB, reused if ADK is already installed)
4. Outputs `<OriginalName>_UefiSeven.iso` and `<OriginalName>_UefiSeven.manifest.json` next to your source ISO, verified end-to-end.

---

## Build from Source / 從原始碼建置

### Build Requirements
- **CMake 3.25+**
- **C++23 compiler**: MSVC 19.38+ (Visual Studio 2022/2026), GCC 13+, or Clang 17+

### Windows (MSVC — Static Single-File `.exe`)
```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```
*(Or with the Visual Studio multi-config generator: `cmake -S . -B build && cmake --build build --config Release && ctest --test-dir build -C Release --output-on-failure`.)*

### Windows (MSYS2 UCRT64 / MinGW-w64) or Linux
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

---

## Runtime Tool Requirements / 執行期外部工具需求

- **7-Zip / NanaZip** (`7z` or `7z.exe`)
- **Microsoft ADK `oscdimg.exe`** (for dual-boot UDF 1.02 ISO creation)
- **`wimlib-imagex`** (required for `--mode full`; not required for `--mode stage1-only`)
- **Upstream UefiSeven archive or binary** (e.g. [`UefiSeven_1.30.zip`](https://github.com/manatails/uefiseven/releases/tag/1.30), SHA-256 `893c21ea6400cae8376d556625971b319923f41afbb2f720302e6cb07da4e6da`)

---

## Quick Start / 快速使用

### 1. Full Automated Mode (Stage 1 + Stage 2 Auto ESP Patcher)
```powershell
uefiseven-iso.exe `
  --input  "Win7_x64_Source.iso" `
  --output "Win7_x64_UefiSeven.iso" `
  --mode full `
  --uefiseven-zip "UefiSeven_1.30.zip" `
  --ini-preset unattended `
  --manifest "build-manifest.json"
```

### 2. Pure Stage 1 Mode (`boot.wim` & `install.wim` 100% Untouched)
```powershell
uefiseven-iso.exe `
  --input  "Win7_x64_Source.iso" `
  --output "Win7_x64_UefiSeven_Stage1Only.iso" `
  --mode stage1-only `
  --uefiseven-zip "UefiSeven_1.30.zip" `
  --ini-preset upstream
```

### 3. Using an Alternative UefiSeven Fork (e.g. AM5 / Custom GOP Resolution)
```powershell
uefiseven-iso.exe `
  --input  "Win7_x64_Source.iso" `
  --output "Win7_x64_UefiSeven_Fork.iso" `
  --uefiseven-efi "path\to\fork\bootx64.efi" `
  --ini-file "path\to\custom\UefiSeven.ini"
```

### 4. Standalone Audit of an Integrated ISO
```powershell
uefiseven-iso.exe `
  --verify-only "Win7_x64_UefiSeven.iso" `
  --expect-install-wim-sha256 "<original_install_wim_sha256>"
```

---

## Important Hardware & Deployment Notes / 使用須知與已知限制

1. **Secure Boot must be Disabled**: Neither Windows 7 nor UefiSeven supports factory UEFI Secure Boot on UEFI Class 3 hardware. *(Heard media claims that "KB5017361 added native Secure Boot to Windows 7"? Read our primary-source debunking and 2026 DBX/CA analysis in [`docs/SECURE_BOOT_RESEARCH.md`](docs/SECURE_BOOT_RESEARCH.md).)*
2. **USB Creation when `install.wim` > 4 GB**: Write the ISO using **Rufus** (GPT / UEFI, automatic UEFI:NTFS) or **Ventoy**.
3. **Interactive UI Difference in `--mode full`**: Because Stage 2 launches `X:\setup.exe /noreboot`, Windows 7's `autorun.dll` automatically skips the initial *"Install Now / Repair your computer"* splash and opens `Sources\setup.exe` directly on the Language selection screen. At the end of Phase 1, Setup shows *"Setup will continue after restarting your computer"* with a `Close` button, exits cleanly with code `0`, `UefiSevenSetup.vbs` patches the target GPT ESP in ~1 second, and WinPE automatically reboots into Phase 2. *(To access Startup Repair, press `Shift+F10` and run `X:\sources\recovery\RecEnv.exe`, or use `--mode stage1-only`.)*
4. **Hardware Requiring Writable `0xC0000` Shadow RAM**: Upstream UefiSeven 1.30 installs its FakeVESA INT 10h stub at `0xC0000`. Firmware that permanently locks `0xC0000` without `EFI_LEGACY_REGION(2)_PROTOCOL` or writable MTRR (including stock QEMU OVMF unless Q35 PAM1/PAM2 is unlocked, and certain AMD/OEM laptops — see upstream Issues #7, #22, #72) will print `Unable to unlock VGA ROM memory at C0000, aborting`. This is an upstream UefiSeven/firmware constraint, not an ISO integration defect.
5. **Dual-Boot Shared ESP with Windows 10/11**: By design, `UefiSevenSetup.vbs` **refuses** to overwrite any `bootmgfw.efi` whose version is not `6.1.*` (Windows 7). Dual-booting Windows 7 on a shared Windows 10/11 ESP (`10.0.*`) will never corrupt Windows 10/11, but Windows 7 will require a dedicated ESP or manual UefiSeven configuration.
6. **Future Windows Updates**: If a future Windows Boot Manager update overwrites `<ESP>\EFI\Microsoft\Boot\bootmgfw.efi`, use the bundled `\UefiSeven\README_UefiSeven.txt` on the ISO to restore UefiSeven in 3 commands.

---

## Documentation / 深入文件

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — Binary & protocol architecture (El Torito, pure-C++23 FAT12 LFN, PE/GUID, WinPE 3.1 `winpeshl.exe` & `/noreboot` internals).
- [`docs/VERIFICATION.md`](docs/VERIFICATION.md) — Reproducible live QEMU + WHPX + OVMF (UEFI Class 3) & SeaBIOS (Legacy BIOS) end-to-end test procedures and observed results.
- [`docs/SECURE_BOOT_RESEARCH.md`](docs/SECURE_BOOT_RESEARCH.md) — Windows 7 Secure Boot & **KB5017361** primary-source research report (debunking media myths, Authenticode/PE evidence, UEFI Class 3 `vga.sys` bottleneck, and 2024–2026 BlackLotus DBX / 2011 CA expiration impact).

## License

MIT License — see [`LICENSE`](LICENSE). Does not bundle or redistribute any Microsoft binaries or UefiSeven binaries.
