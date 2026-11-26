========================================================================
UefiSeven Integration Guide (Windows 7 x64 UEFI Class 3 / No-CSM)
========================================================================
Built with: uefiseven-iso-integrator
Upstream:   https://github.com/manatails/uefiseven

[Requirements]
- UEFI Secure Boot MUST be Disabled.
- For USB installation when sources\install.wim > 4 GB, write the ISO
  using Rufus (GPT / UEFI, UEFI:NTFS) or Ventoy.

[Manual ESP Recovery]
If a future Windows Update or Startup Repair overwrites the hard drive's
ESP \EFI\Microsoft\Boot\bootmgfw.efi, restore UefiSeven from WinPE
(Shift+F10) or UEFI Shell:
  1. Assign a drive letter (e.g. S:) to the GPT EFI System Partition
     via diskpart.
  2. Back up Microsoft's 6.1.* bootmgfw.efi (>200 KB) to
     S:\EFI\Microsoft\Boot\bootmgfw.original.efi
     (do NOT overwrite .original.efi if bootmgfw.efi is already ~96 KB!).
  3. Copy \UefiSeven\bootx64.efi -> S:\EFI\Microsoft\Boot\bootmgfw.efi
  4. Copy \UefiSeven\UefiSeven.ini -> S:\EFI\Microsoft\Boot\UefiSeven.ini

To enable debug output or logging, edit UefiSeven.ini on the ESP:
  verbose=1
  logfile=1
