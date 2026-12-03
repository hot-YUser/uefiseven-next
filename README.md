# UefiSeven-Next

[![CI](https://github.com/hot-YUser/uefiseven-next/actions/workflows/ci.yml/badge.svg)](https://github.com/hot-YUser/uefiseven-next/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)

Install and boot Windows 7 x64 on pure UEFI PCs (no CSM, "UEFI Class 3") and Hyper-V Generation 2 VMs. `sources\install.wim` is never modified, and Legacy BIOS boot keeps working.

讓 Windows 7 x64 能在純 UEFI（無 CSM）電腦與 Hyper-V 第 2 代虛擬機上安裝與開機；不修改 `sources\install.wim`，傳統 BIOS 開機照常可用。

## Quick Start / 快速開始

1. Turn **Secure Boot off**. The UefiSeven-Next loader is not Microsoft-signed, so firmware with Secure Boot on refuses it.
2. Download `UefiSeven-Next-*-windows-x64.zip` from [Releases](https://github.com/hot-YUser/uefiseven-next/releases) and unzip it.
3. Drag a Windows 7 x64 ISO onto `Drag_ISO_Here.cmd`. It asks for administrator rights, fetches 7-Zip, wimlib and oscdimg (pinned SHA-256), and writes `<name>_UefiSevenNext.iso` next to your ISO.
4. Boot that ISO (for USB, write it with Rufus in GPT/UEFI mode, or Ventoy) and install Windows as usual. Setup patches the hard disk's EFI partition before its first reboot.

## Supported Machines / 支援平台

The loader picks a path at every boot:

| Machine | Display | Kernel patches (in memory only) | Test signing |
| --- | --- | --- | --- |
| Legacy BIOS / CSM | Native VGA BIOS | None (loader not used) | Off |
| UEFI with writable `0xC0000` and framebuffer below 4 GiB (most PCs, VMware, VirtualBox, QEMU) | FakeVESA `INT 10h` | ESU `IBRS` guard¹ | Off |
| UEFI with locked `0xC0000` or framebuffer at/above 4 GiB | `u7gop.sys` | `IBRS`, `bootvid`, SMP warm-reset guards¹ | On |
| Hyper-V Gen 2 | `u7gop.sys` + `u7kbd.sys` keyboard | Gen 2 set (ACPI, Dynamic Memory, SMP, power-off) | On |

¹ Hardware-Reduced ACPI firmware also gets the `acpi.sys` and `hal.dll` power-off guards. Kernel files on disk are never changed.

Tested on Hyper-V Gen 2 and QEMU (OVMF and SeaBIOS). Physical machines with a locked `0xC0000` region have not been tested yet.

## Other Tools / 其他工具

### Patch an existing ESP (`uefiseven-deploy`)

```powershell
uefiseven-deploy.exe status    --esp S:\
uefiseven-deploy.exe install   --esp S:\
uefiseven-deploy.exe uninstall --esp S:\    # restores the original bootmgfw.efi
uefiseven-deploy.exe diag                   # shows live ACPI / CPUID state
```

For Hyper-V Gen 2 or locked-`0xC0000` machines, also install the test-signed drivers (`Drag_ISO_Here.cmd` leaves signed copies in `tools\drivers_signed\`):

```powershell
uefiseven-deploy.exe install --esp S:\ --windows W:\Windows --u7gop-sys u7gop.sys --u7kbd-sys u7kbd.sys --hyperv-gen2
```

### Build an ISO from the command line (`uefiseven-iso`)

```powershell
uefiseven-iso.exe --input Win7.iso --output Win7_UefiSevenNext.iso
```

Run `uefiseven-iso.exe --help` for every option.

### Boot options (`UefiSeven.ini`)

Place `UefiSeven.ini` next to the loader (`bootmgfw.efi` / `bootx64.efi`). Defaults:

```ini
[config]
skiperrors=1       ; keep booting after non-fatal errors
verbose=0          ; 1 = print diagnostics before Windows starts
force_fakevesa=0   ; use FakeVESA even when a CSM video BIOS exists
force_u7fb=0       ; use u7gop.sys instead of FakeVESA
gop_acpi=1         ; publish the U7FB table (display and stop screen for u7gop.sys)
hyperv_patches=1   ; Hyper-V Gen 2 patches (ignored elsewhere)
smp_patch=1        ; multi-CPU warm-reset guard
ibrs_patch=1       ; ESU 0x5D 'IBRS' guard
crashmsr=0         ; debug: report bugchecks to Hyper-V
```

## Build from Source / 從原始碼建置

Requires Visual Studio 2022 or later (MSVC x64) and CMake 3.25+. No EDK2 or WDK.

```cmd
scripts\build_release.cmd
```

The bundle lands in `dist\`. On Linux only the two CLI tools build:

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## Learn More / 深入

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains how each component works.

## License

MIT, see [LICENSE](LICENSE). No Microsoft binaries are included.
