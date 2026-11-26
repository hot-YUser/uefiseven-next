# Live & Static Verification Report

All tests below were executed directly against ISOs built by `integrate.py` (`uefiseven-iso-integrator v1.0.0`) from an untouched Windows 7 Ultimate SP1 x64 (`zh-TW`) source ISO using official `UefiSeven_1.30.zip` (`SHA-256: 893c21ea6400cae8376d556625971b319923f41afbb2f720302e6cb07da4e6da`).

---

## 1. Test Environment

- **Hypervisor / Emulator**: QEMU `11.1.0` (Windows x64) with hardware acceleration `-accel whpx`, `-machine q35`, `-cpu Nehalem`, `-smp 1`, `-m 3072`, `-vga std`
- **UEFI Class 3 Firmware**: EDK2 OVMF `edk2-x86_64-code.fd` (`edk2-stable202408`, **no CSM**, Secure Boot disabled)
  - *OVMF Q35 Shadow RAM Note*: Stock EDK2 OVMF leaves Q35 MCH PAM1/PAM2 (`00:00.0` registers `0x91`/`0x92`) at `0x00` (PCI hole) and does not expose `EFI_LEGACY_REGION2_PROTOCOL`, causing upstream UefiSeven 1.30 to abort with `Unable to unlock VGA ROM memory at C0000`. To reproduce a real UEFI Class 3 motherboard with writable shadow RAM (and **zero CSM / zero INT 10h**), the test harness unlocks Q35 PAM1/PAM2 (`mm 00000091 33 -w 1 -pci -n` and `mm 00000092 33 -w 1 -pci -n`) in OVMF's EFI Shell prior to launching the unmodified ISO/HDD bootloader. Control Test #1 proves the unmodified ISO still freezes at *"Starting Windows"* under the exact same PAM1/PAM2 state.
- **Legacy BIOS Firmware**: QEMU SeaBIOS (`-machine q35,accel=whpx`, no OVMF pflash)

---

## 2. Live VM Verification Matrix

| # | Scenario | Firmware / Media | Observed Outcome | Result |
| :-: | :--- | :--- | :--- | :-: |
| **1** | **Control (Unmodified Source ISO)** | Pure UEFI Class 3 OVMF (PAM1/2 unlocked, no CSM) + Optical ISO | Loads `boot.wim`, **freezes indefinitely at `Starting Windows`** | **Confirmed Baseline** |
| **2** | **Stage 1 Optical Boot (Pure-Python FAT12 LFN)** | Pure UEFI Class 3 OVMF (PAM1/2 unlocked, no CSM) + Integrated ISO | OVMF `Fat.efi` opens `\EFI\BOOT\BOOTX64.EFI`, `UefiSeven.ini`, `BOOTX64.original.efi` (`cdboot.efi`); reaches `1024x768` Windows 7 Setup GUI cleanly in ~25s | **PASS** |
| **3** | **Stage 2 Full Phase 1 Install + Auto ESP Patch** | Pure UEFI Class 3 OVMF + Integrated ISO + Blank 24 GB GPT disk (+ second MBR disk attached) | `X:\setup.exe /noreboot` completes Phase 1 (`exit code 0`), suppresses hard reboot; `UefiSevenSetup.vbs` v2 detects `Disk 0 Partition 1` via GPT ESP GUID, verifies `bootmgfw.efi` `6.1.7601.27515` (`745,392 B`, `bcdAge=11s`), backs up `bootmgfw.original.efi`, deploys UefiSeven + `UefiSeven.ini` to both `EFI\Microsoft\Boot\` and `EFI\Boot\`, writes `UefiSeven_AutoInstall.log` in ~1s | **PASS** |
| **4** | **Post-Install HDD Boot (Zero ISO Attached)** | Pure UEFI Class 3 OVMF + Installed 24 GB GPT HDD only (both `\EFI\Boot\bootx64.efi` fallback & `\EFI\Microsoft\Boot\bootmgfw.efi` paths tested) | OVMF loads auto-patched UefiSeven → `bootmgfw.original.efi`; Windows 7 animates the 4-color glowing orb past *"正在啟動 Windows"* into *"安裝程式正在更新登錄設定"* and reaches the `1024x768` Phase 2 Win32 GUI | **PASS** |
| **5** | **Stage 1 Simulated UEFI USB Boot (Zero CD-ROM)** | Pure UEFI Class 3 OVMF + FAT32 disk containing `\efi\Boot\*`, `\boot\*`, `\sources\boot.wim` | OVMF opens `\EFI\BOOT\BOOTX64.EFI` → `UefiSeven.ini` → `BOOTX64.original.efi` (`672,640 B`); reaches Windows 7 Setup GUI (`安裝程式正在啟動...`) | **PASS** |
| **6** | **Dual-Boot Win10/11 ESP Safety Guard + Cancel** | Pure UEFI Class 3 OVMF + USB boot + real host Windows 10/11 `10.0.*` `bootmgfw.efi` GPT ESP with fresh `BCD`; canceled Setup (`Alt+F4` → `Alt+Y`) | Post-test inspection confirmed Win10/11 `bootmgfw.efi` SHA-256 (`3f8a4cbbc...`) **100% identical**; zero `.original.efi`, `.ini`, or `.log` files created | **PASS** |
| **7** | **Legacy BIOS Compatibility** | QEMU SeaBIOS (`-machine q35`, no OVMF) + Integrated ISO | Boots via El Torito Platform `0x00` (`etfsboot.com`), reaches `800x600` Windows 7 Setup GUI (`安裝程式正在啟動...`) in 25s | **PASS** |

---

## 3. Verbatim Stage 2 Log Captured from Installed Virtual HDD

Captured directly from `0.EFI system partition.img\EFI\Microsoft\Boot\UefiSeven_AutoInstall.log` after Test #3:

```text
2026/11/26 下午 04:05:36 | === UefiSevenSetup.vbs v2 starting ===
2026/11/26 下午 04:05:36 | sysDrive=X:, sysRoot=X:\windows
2026/11/26 下午 04:05:36 | Executing: "X:\setup.exe" /noreboot
2026/11/26 下午 04:15:39 | Setup exited with code 0
2026/11/26 下午 04:15:39 | Panther boot environment=UNKNOWN (exists=False)
2026/11/26 下午 04:15:39 | Post-setup checkNow=2026/11/26 下午 04:15:39
2026/11/26 下午 04:15:40 | Found 2 disk(s).
2026/11/26 下午 04:15:40 | GPT ESP detected: Disk 0 Partition 1
2026/11/26 下午 04:15:40 | ESP already mounted as E:\
2026/11/26 下午 04:15:40 | Candidate Win7 ESP at E:: bootmgfw ver=6.1.7601.27515, size=745392, bcdAge=11s
2026/11/26 下午 04:15:40 | SUCCESS: Patched E:\EFI\Microsoft\Boot\bootmgfw.efi (backup -> bootmgfw.original.efi)
2026/11/26 下午 04:15:40 | SUCCESS: Patched fallback E:\EFI\Boot\bootx64.efi
```

---

## 4. Static & Unit Verification

- `python3 -m unittest discover -s tests -v`:
  - `test_fat12.py`: LFN checksums, 8.3 short-name generation, subdirectory cluster growth, round-trip determinism.
  - `test_pe_and_eltorito.py`: PE32+ EFI Subsystem `10` vs `16`, 8-byte aligned vs unaligned BootMgr GUID, El Torito `0x00` + `0xEF` parsing.
  - `test_vbs_selftest.py`: Pure 7-bit ASCII enforcement, `winpeshl.ini` comma syntax, live Windows `cscript.exe //NoLogo UefiSevenSetup.vbs --selftest`.
- Cross-verification of pure-Python FAT12 `efisys.bin` with Windows `7z.exe l`, Linux kernel `mount -o loop,ro -t vfat`, and EDK2 OVMF `Fat.efi`.
- `install.wim` bit-for-bit SHA-256 invariance verified before and after ISO rebuild (`a69f2d2f5f60686fef9066bd199222f29788988b12b0f4d46155a9cae4eac90f`).
