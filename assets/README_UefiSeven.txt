========================================================================
UefiSeven-Next: Windows 7 x64 on pure UEFI (no CSM) and Hyper-V Gen 2
========================================================================

[Requirements]
- UEFI Secure Boot MUST be Disabled.
- For USB installation when sources\install.wim > 4 GB, write the ISO
  using Rufus (GPT / UEFI, UEFI:NTFS) or Ventoy.

[Manual ESP Recovery]
If a future Windows Update or Startup Repair overwrites the hard drive's
ESP \EFI\Microsoft\Boot\bootmgfw.efi, restore UefiSeven-Next from WinPE
(Shift+F10) or Windows using uefiseven-deploy.exe:
  uefiseven-deploy.exe install --esp S:\

Or manually:
  1. Assign a drive letter (e.g. S:) to the GPT EFI System Partition
     via diskpart.
  2. Back up Microsoft's 6.1.* bootmgfw.efi (>200 KB) to
     S:\EFI\Microsoft\Boot\bootmgfw.original.efi
     (do NOT overwrite .original.efi if bootmgfw.efi is already <120 KB!).
  3. Copy \UefiSeven\bootx64.efi -> S:\EFI\Microsoft\Boot\bootmgfw.efi
  4. Copy \UefiSeven\bootx64.efi -> S:\EFI\BOOT\BOOTX64.EFI
  5. Copy \UefiSeven\UefiSeven.ini to both directories.
