"""CLI and deterministic build/verify pipeline for uefiseven-iso-integrator."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from . import __version__
from .eltorito import inspect_iso_eltorito
from .fat12 import Fat12Image
from .pe_verify import (
    IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION,
    inspect_pe_efi,
)

ASSETS_DIR = Path(__file__).resolve().parent / "assets"
OFFICIAL_UEFISEVEN_130_URL = (
    "https://github.com/manatails/uefiseven/releases/download/1.30/UefiSeven_1.30.zip"
)
OFFICIAL_UEFISEVEN_130_ZIP_SHA256 = (
    "893c21ea6400cae8376d556625971b319923f41afbb2f720302e6cb07da4e6da"
)


def is_wsl() -> bool:
    if os.name == "nt":
        return False
    return "microsoft" in platform.release().lower() or Path("/proc/sys/fs/binfmt_misc/WSLInterop").exists()


def to_win_path(p: Path) -> str:
    """Convert a WSL /mnt/<drive>/... path to Windows <DRIVE>:\\... when invoking Windows .exe tools."""
    s = str(p.resolve())
    if os.name == "nt":
        return s
    parts = Path(s).parts
    if len(parts) >= 3 and parts[0] == "/" and parts[1] == "mnt" and len(parts[2]) == 1:
        drive = parts[2].upper()
        rest = "\\".join(parts[3:])
        return f"{drive}:\\{rest}" if rest else f"{drive}:\\"
    return s


def sha256_file(path: Path) -> str:
    # Fast native Windows hashing when reading large files across WSL2 9p (/mnt/<drive>)
    if is_wsl() and str(path.resolve()).startswith("/mnt/") and path.stat().st_size > 100 * 1024 * 1024:
        certutil = shutil.which("certutil.exe")
        if certutil:
            proc = subprocess.run(
                [certutil, "-hashfile", to_win_path(path), "SHA256"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                check=False,
            )
            if proc.returncode == 0:
                for line in proc.stdout.decode("latin1", "ignore").splitlines():
                    cleaned = line.strip().replace(" ", "").lower()
                    if len(cleaned) == 64 and all(c in "0123456789abcdef" for c in cleaned):
                        return cleaned
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(4 * 1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def run_tool(
    cmd: List[str],
    cwd: Optional[Path] = None,
    stdin_text: Optional[str] = None,
    check: bool = True,
) -> subprocess.CompletedProcess:
    proc = subprocess.run(
        cmd,
        cwd=str(cwd) if cwd else None,
        input=stdin_text.encode("utf-8") if stdin_text is not None else b"",
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        check=False,
    )
    if check and proc.returncode != 0:
        out = proc.stdout.decode("utf-8", "replace")
        raise RuntimeError(f"Command failed (rc={proc.returncode}): {' '.join(cmd)}\n{out}")
    return proc


def find_tool(explicit: Optional[str], candidates: List[str], extra_paths: Optional[List[Path]] = None) -> Path:
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return p.resolve()
        found = shutil.which(explicit)
        if found:
            return Path(found).resolve()
        raise FileNotFoundError(f"Specified tool not found: {explicit}")

    for name in candidates:
        found = shutil.which(name)
        if found:
            return Path(found).resolve()

    for p in extra_paths or []:
        if p.is_file():
            return p.resolve()

    raise FileNotFoundError(f"Required tool not found. Tried: {candidates}")


def default_adk_oscdimg_paths() -> List[Path]:
    roots = [Path("C:/Program Files (x86)"), Path("C:/Program Files")] if os.name == "nt" else [
        Path("/mnt/c/Program Files (x86)"),
        Path("/mnt/c/Program Files"),
    ]
    out: List[Path] = []
    for root in roots:
        out.append(
            root
            / "Windows Kits/10/Assessment and Deployment Kit/Deployment Tools/amd64/Oscdimg/oscdimg.exe"
        )
        out.append(
            root
            / "Windows Kits/10/Assessment and Deployment Kit/Deployment Tools/x86/Oscdimg/oscdimg.exe"
        )
    return out


def tool_is_windows_exe(tool: Path) -> bool:
    return os.name == "nt" or tool.suffix.lower() == ".exe"


def format_path_for(tool: Path, path: Path) -> str:
    return to_win_path(path) if tool_is_windows_exe(tool) else str(path.resolve())


def load_uefiseven_payload(
    uefiseven_zip: Optional[Path],
    uefiseven_efi: Optional[Path],
    ini_preset: str,
    ini_file: Optional[Path],
) -> Tuple[bytes, Optional[bytes]]:
    upstream_ini: Optional[bytes] = None
    if uefiseven_efi:
        efi_bytes = uefiseven_efi.read_bytes()
    elif uefiseven_zip:
        with zipfile.ZipFile(uefiseven_zip, "r") as zf:
            efi_name = next((n for n in zf.namelist() if n.lower().endswith("bootx64.efi")), None)
            if not efi_name:
                raise ValueError(f"No bootx64.efi found inside {uefiseven_zip}")
            efi_bytes = zf.read(efi_name)
            ini_name = next((n for n in zf.namelist() if n.lower().endswith("uefiseven.ini")), None)
            if ini_name:
                upstream_ini = zf.read(ini_name)
    else:
        raise ValueError("Provide either --uefiseven-zip or --uefiseven-efi")

    efi_info = inspect_pe_efi(efi_bytes)
    if not efi_info.is_uefi_x64_app:
        raise ValueError(
            f"UefiSeven binary is not a valid PE32+ x64 EFI application "
            f"(machine={hex(efi_info.machine)}, opt={hex(efi_info.opt_magic)}, subsys={efi_info.subsystem})"
        )

    ini_bytes: Optional[bytes]
    if ini_file is not None:
        ini_bytes = ini_file.read_bytes()
    elif ini_preset == "none":
        ini_bytes = None
    elif ini_preset == "upstream":
        if upstream_ini is not None:
            ini_bytes = upstream_ini
        else:
            # Synthesize exact upstream default (skiperrors=0)
            ini_bytes = (
                (ASSETS_DIR / "UefiSeven.unattended.ini")
                .read_bytes()
                .replace(b"skiperrors=1", b"skiperrors=0", 1)
            )
    elif ini_preset == "unattended":
        ini_bytes = (ASSETS_DIR / "UefiSeven.unattended.ini").read_bytes()
    else:
        raise ValueError(f"Unknown --ini-preset: {ini_preset}")

    return efi_bytes, ini_bytes


def patch_fat12_efisys(
    efisys_path: Path,
    u7_efi: bytes,
    u7_ini: Optional[bytes],
) -> Dict[str, object]:
    """Deterministically patch a FAT12 efisys.bin / efisys_noprompt.bin in pure Python."""
    img = Fat12Image(efisys_path.read_bytes())
    orig_boot = img.read_file("EFI/BOOT/BOOTX64.EFI")
    orig_info = inspect_pe_efi(orig_boot)
    if not orig_info.is_uefiseven_chainload_compatible:
        raise ValueError(
            f"{efisys_path.name} EFI/BOOT/BOOTX64.EFI failed UefiSeven CheckBootMgrGuid "
            f"(subsys={orig_info.subsystem}, guid_aligned8={orig_info.bootmgr_guid_aligned8})"
        )

    img.rename_file("EFI/BOOT", "BOOTX64.EFI", "BOOTX64.ORIGINAL.EFI")
    img.write_file("EFI/BOOT/BOOTX64.EFI", u7_efi)
    if u7_ini is not None:
        img.write_file("EFI/BOOT/UefiSeven.ini", u7_ini)

    patched_bytes = img.to_bytes()
    if len(patched_bytes) != efisys_path.stat().st_size:
        raise RuntimeError(f"FAT12 size unexpectedly changed for {efisys_path.name}")

    # Round-trip verification through fresh parser
    verify_img = Fat12Image(patched_bytes)
    verify_img.validate()
    assert verify_img.read_file("EFI/BOOT/BOOTX64.EFI") == u7_efi
    assert verify_img.read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI") == orig_boot
    if u7_ini is not None:
        assert verify_img.read_file("EFI/BOOT/UefiSeven.ini") == u7_ini

    efisys_path.write_bytes(patched_bytes)
    return {
        "file": efisys_path.name,
        "size": len(patched_bytes),
        "sha256": hashlib.sha256(patched_bytes).hexdigest(),
        "label": verify_img.label,
        "free_bytes": verify_img.free_bytes(),
        "original_bootx64_sha256": orig_info.sha256,
        "original_bootx64_size": orig_info.size,
        "original_guid_offset": orig_info.bootmgr_guid_offset,
    }


def normalize_crlf_ascii(data: bytes, name: str) -> bytes:
    bad = [b for b in data if b >= 0x80]
    if bad:
        raise ValueError(f"{name} contains non-ASCII byte(s): {bad[:8]}")
    txt = data.decode("ascii").replace("\r\n", "\n").replace("\n", "\r\n")
    return txt.encode("ascii")


def find_case_insensitive(base: Path, rel_parts: List[str]) -> Optional[Path]:
    cur = base
    for part in rel_parts:
        if not cur.is_dir():
            return None
        match = next((c for c in cur.iterdir() if c.name.lower() == part.lower()), None)
        if match is None:
            return None
        cur = match
    return cur


def verify_iso(
    iso_path: Path,
    expected_install_wim_sha256: Optional[str] = None,
    seven_zip: Optional[Path] = None,
    wimlib: Optional[Path] = None,
    work_dir: Optional[Path] = None,
) -> Dict[str, object]:
    """Independently audit an integrated ISO for El Torito, FAT12 LFN, PE/GUID, and WIM integrity."""
    report: Dict[str, object] = {
        "iso_path": str(iso_path),
        "iso_size": iso_path.stat().st_size,
        "iso_sha256": sha256_file(iso_path),
    }

    # 1. El Torito boot catalog & embedded FAT12 UEFI image
    et = inspect_iso_eltorito(iso_path)
    if et.bios_lba is None or et.bios_sectors_512 != 8:
        raise ValueError(f"Missing or invalid El Torito BIOS (0x00) entry in {iso_path}")
    if et.uefi_lba is None or et.uefi_image is None:
        raise ValueError(f"Missing El Torito UEFI (0xEF) entry in {iso_path}")

    fat = Fat12Image(et.uefi_image)
    fat.validate()
    fat_u7 = inspect_pe_efi(fat.read_file("EFI/BOOT/BOOTX64.EFI"))
    fat_orig = inspect_pe_efi(fat.read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI"))
    if not fat_u7.is_uefi_x64_app:
        raise ValueError("Embedded efisys.bin BOOTX64.EFI is not a valid PE32+ x64 EFI app")
    if not fat_orig.is_uefiseven_chainload_compatible:
        raise ValueError("Embedded efisys.bin BOOTX64.ORIGINAL.EFI failed CheckBootMgrGuid")

    fat_files = sorted(e.name for e in fat.list_dir("EFI/BOOT"))
    report["eltorito"] = {
        "catalog_lba": et.catalog_lba,
        "bios_lba": et.bios_lba,
        "bios_sha256": et.bios_sha256,
        "uefi_lba": et.uefi_lba,
        "uefi_efisys_sha256": et.uefi_sha256,
        "fat12_label": fat.label,
        "fat12_entries": fat_files,
        "bootx64_efi_sha256": fat_u7.sha256,
        "bootx64_original_efi_sha256": fat_orig.sha256,
    }

    # 2. Optional extraction checks via 7z + wimlib
    if seven_zip is not None:
        tmp_parent = work_dir
        cleanup_tmp = False
        if tmp_parent is None:
            if is_wsl() and tool_is_windows_exe(seven_zip):
                base_tmp = Path("/mnt/c/WorkUefiIntegratorTmp")
                base_tmp.mkdir(parents=True, exist_ok=True)
                tmp_parent = Path(tempfile.mkdtemp(prefix="u7_verify_", dir=str(base_tmp)))
            else:
                tmp_parent = Path(tempfile.mkdtemp(prefix="u7_verify_"))
            cleanup_tmp = True
        try:
            vdir = tmp_parent / "v_extract"
            vdir.mkdir(parents=True, exist_ok=True)
            targets = [
                "bootmgr.efi",
                "efi/Boot/*",
                "efi/microsoft/boot/efisys.bin",
                "efi/microsoft/boot/efisys_noprompt.bin",
                "sources/boot.wim",
            ]
            if expected_install_wim_sha256:
                targets.append("sources/install.wim")
            run_tool(
                [
                    str(seven_zip),
                    "x",
                    "-y",
                    format_path_for(seven_zip, iso_path),
                    f"-o{format_path_for(seven_zip, vdir)}",
                    *targets,
                ]
            )

            bootmgr = find_case_insensitive(vdir, ["bootmgr.efi"])
            if bootmgr is not None:
                bm_info = inspect_pe_efi(bootmgr.read_bytes())
                if bm_info.subsystem != IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION:
                    raise ValueError(
                        f"bootmgr.efi subsystem is {bm_info.subsystem}, expected untouched {IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION}"
                    )
                report["bootmgr_efi_untouched_sha256"] = bm_info.sha256

            usb_u7 = find_case_insensitive(vdir, ["efi", "boot", "bootx64.efi"])
            usb_orig = find_case_insensitive(vdir, ["efi", "boot", "bootx64.original.efi"])
            if usb_u7 is None or usb_orig is None:
                raise ValueError("Missing efi/Boot/bootx64.efi or bootx64.original.efi in ISO")
            usb_u7_info = inspect_pe_efi(usb_u7.read_bytes())
            usb_orig_info = inspect_pe_efi(usb_orig.read_bytes())
            if not usb_u7_info.is_uefi_x64_app or not usb_orig_info.is_uefiseven_chainload_compatible:
                raise ValueError("ISO efi/Boot/* binaries failed PE/GUID validation")
            report["usb_efi_boot"] = {
                "bootx64_efi_sha256": usb_u7_info.sha256,
                "bootx64_original_efi_sha256": usb_orig_info.sha256,
            }

            if expected_install_wim_sha256:
                inst = find_case_insensitive(vdir, ["sources", "install.wim"])
                if inst is None:
                    raise ValueError("sources/install.wim missing from output ISO")
                actual_inst = sha256_file(inst)
                if actual_inst.lower() != expected_install_wim_sha256.lower():
                    raise ValueError(
                        f"install.wim SHA-256 MISMATCH! expected={expected_install_wim_sha256} actual={actual_inst}"
                    )
                report["install_wim_verified_sha256"] = actual_inst

            if wimlib is not None:
                bw = find_case_insensitive(vdir, ["sources", "boot.wim"])
                if bw is None:
                    raise ValueError("sources/boot.wim missing from output ISO")
                run_tool(
                    [str(wimlib), "verify", format_path_for(wimlib, bw)],
                    cwd=wimlib.parent,
                )
                d2 = run_tool(
                    [
                        str(wimlib),
                        "dir",
                        format_path_for(wimlib, bw),
                        "2",
                        "--path=\\Windows\\System32",
                    ],
                    cwd=wimlib.parent,
                ).stdout.decode("utf-8", "replace")
                stage2_present = (
                    "winpeshl.ini" in d2.lower() and "uefisevensetup.vbs" in d2.lower()
                )
                report["boot_wim"] = {
                    "verified": True,
                    "size": bw.stat().st_size,
                    "sha256": sha256_file(bw),
                    "stage2_auto_esp_present": stage2_present,
                }
        finally:
            if cleanup_tmp:
                shutil.rmtree(tmp_parent, ignore_errors=True)
                if tmp_parent.parent.name == "WorkUefiIntegratorTmp":
                    try:
                        tmp_parent.parent.rmdir()
                    except OSError:
                        pass

    return report


def integrate_iso(args: argparse.Namespace) -> Dict[str, object]:
    input_iso = Path(args.input).resolve()
    output_iso = Path(args.output).resolve()
    if not input_iso.is_file():
        raise FileNotFoundError(f"Input ISO not found: {input_iso}")
    if input_iso == output_iso:
        raise ValueError("--output must not overwrite --input ISO")
    if output_iso.exists() and not args.overwrite:
        raise FileExistsError(f"Output ISO already exists (use --overwrite): {output_iso}")

    seven_zip = find_tool(args.seven_zip, ["7z", "7z.exe"])
    oscdimg = find_tool(args.oscdimg, ["oscdimg.exe", "oscdimg"], default_adk_oscdimg_paths())
    wimlib: Optional[Path] = None
    if args.mode == "full" or args.wimlib:
        wimlib = find_tool(args.wimlib, ["wimlib-imagex.exe", "wimlib-imagex"])

    u7_efi, u7_ini = load_uefiseven_payload(
        Path(args.uefiseven_zip).resolve() if args.uefiseven_zip else None,
        Path(args.uefiseven_efi).resolve() if args.uefiseven_efi else None,
        args.ini_preset,
        Path(args.ini_file).resolve() if args.ini_file else None,
    )

    # Choose work directory (must be on Windows drive when calling Windows .exe tools from WSL2)
    if args.work_dir:
        work_root = Path(args.work_dir).resolve()
        work_root.mkdir(parents=True, exist_ok=True)
        cleanup_work = False
    else:
        if is_wsl() and tool_is_windows_exe(seven_zip):
            base_tmp = Path("/mnt/c/WorkUefiIntegratorTmp")
            base_tmp.mkdir(parents=True, exist_ok=True)
            work_root = Path(tempfile.mkdtemp(prefix="run_", dir=str(base_tmp)))
        else:
            work_root = Path(tempfile.mkdtemp(prefix="uefiseven_iso_"))
        cleanup_work = not args.keep_work_dir

    try:
        iso_dir = work_root / "iso"
        iso_dir.mkdir(parents=True, exist_ok=True)

        print(f"[1/5] Extracting ISO -> {iso_dir}")
        run_tool(
            [
                str(seven_zip),
                "x",
                "-y",
                format_path_for(seven_zip, input_iso),
                f"-o{format_path_for(seven_zip, iso_dir)}",
            ]
        )

        # Record install.wim SHA-256 to prove zero modification
        install_wim = find_case_insensitive(iso_dir, ["sources", "install.wim"])
        if install_wim is None:
            raise FileNotFoundError("sources/install.wim not found in extracted ISO")
        install_wim_sha256 = sha256_file(install_wim)
        print(f"      install.wim SHA-256 (untouched baseline): {install_wim_sha256}")

        # Verify bootmgr.efi is NOT touched and has expected subsystem=16
        bootmgr_efi = find_case_insensitive(iso_dir, ["bootmgr.efi"])
        if bootmgr_efi is not None:
            bm_info = inspect_pe_efi(bootmgr_efi.read_bytes())
            if bm_info.subsystem != IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION:
                print(f"      WARNING: bootmgr.efi subsystem={bm_info.subsystem} (left untouched)")

        # Stage 1: Patch efisys.bin, efisys_noprompt.bin, and efi/Boot/bootx64.efi
        print("[2/5] Patching Stage 1 UEFI bootloaders (pure-Python FAT12+LFN & efi/Boot)")
        efisys_reports = []
        for fn in ["efisys.bin", "efisys_noprompt.bin"]:
            efisys = find_case_insensitive(iso_dir, ["efi", "microsoft", "boot", fn])
            if efisys is not None:
                rep = patch_fat12_efisys(efisys, u7_efi, u7_ini)
                efisys_reports.append(rep)
                print(f"      Patched {fn}: sha256={rep['sha256'][:16]}... free={rep['free_bytes']}B")
        if not any(r["file"].lower() == "efisys.bin" for r in efisys_reports):
            raise FileNotFoundError("efi/microsoft/boot/efisys.bin not found in ISO")

        usb_boot = find_case_insensitive(iso_dir, ["efi", "boot", "bootx64.efi"])
        if usb_boot is None:
            raise FileNotFoundError("efi/Boot/bootx64.efi not found in ISO")
        usb_orig_bytes = usb_boot.read_bytes()
        usb_orig_info = inspect_pe_efi(usb_orig_bytes)
        if not usb_orig_info.is_uefiseven_chainload_compatible:
            raise ValueError(
                f"efi/Boot/bootx64.efi failed UefiSeven CheckBootMgrGuid "
                f"(subsys={usb_orig_info.subsystem}, guid_aligned8={usb_orig_info.bootmgr_guid_aligned8})"
            )
        usb_orig_dst = usb_boot.parent / "bootx64.original.efi"
        usb_boot.rename(usb_orig_dst)
        usb_boot.write_bytes(u7_efi)
        if u7_ini is not None:
            (usb_boot.parent / "UefiSeven.ini").write_bytes(u7_ini)

        if not args.no_recovery_folder:
            rec_dir = iso_dir / "UefiSeven"
            rec_dir.mkdir(exist_ok=True)
            (rec_dir / "bootx64.efi").write_bytes(u7_efi)
            if u7_ini is not None:
                (rec_dir / "UefiSeven.ini").write_bytes(u7_ini)
            (rec_dir / "README_UefiSeven.txt").write_bytes(
                (ASSETS_DIR / "README_UefiSeven.txt").read_bytes()
            )

        # Stage 2: Optional automatic ESP patcher inside boot.wim Index 2
        if args.mode == "full":
            assert wimlib is not None
            print("[3/5] Injecting Stage 2 pre-reboot ESP auto-patcher into boot.wim Index 2")
            boot_wim = find_case_insensitive(iso_dir, ["sources", "boot.wim"])
            if boot_wim is None:
                raise FileNotFoundError("sources/boot.wim not found in ISO")

            s2_dir = work_root / "stage2"
            s2_u7 = s2_dir / "UefiSeven"
            s2_u7.mkdir(parents=True, exist_ok=True)

            winpeshl_bytes = normalize_crlf_ascii(
                (ASSETS_DIR / "winpeshl.ini").read_bytes(), "winpeshl.ini"
            )
            vbs_bytes = normalize_crlf_ascii(
                (ASSETS_DIR / "UefiSevenSetup.vbs").read_bytes(), "UefiSevenSetup.vbs"
            )
            (s2_dir / "winpeshl.ini").write_bytes(winpeshl_bytes)
            (s2_dir / "UefiSevenSetup.vbs").write_bytes(vbs_bytes)
            (s2_u7 / "bootx64.efi").write_bytes(u7_efi)
            if u7_ini is not None:
                (s2_u7 / "UefiSeven.ini").write_bytes(u7_ini)

            wim_cmds = "\n".join(
                [
                    f"add '{format_path_for(wimlib, s2_dir / 'winpeshl.ini')}' '\\Windows\\System32\\winpeshl.ini'",
                    f"add '{format_path_for(wimlib, s2_dir / 'UefiSevenSetup.vbs')}' '\\Windows\\System32\\UefiSevenSetup.vbs'",
                    f"add '{format_path_for(wimlib, s2_u7)}' '\\Windows\\System32\\UefiSeven'",
                ]
            ) + "\n"

            run_tool(
                [str(wimlib), "update", format_path_for(wimlib, boot_wim), "2"],
                cwd=wimlib.parent,
                stdin_text=wim_cmds,
            )
            run_tool(
                [str(wimlib), "optimize", format_path_for(wimlib, boot_wim), "--check"],
                cwd=wimlib.parent,
            )
            run_tool(
                [str(wimlib), "verify", format_path_for(wimlib, boot_wim)],
                cwd=wimlib.parent,
            )
        else:
            print("[3/5] Stage 1 only mode: leaving sources/boot.wim 100% untouched")

        # Step 4: Rebuild dual-boot UDF 1.02 ISO with oscdimg
        print(f"[4/5] Rebuilding dual-boot UDF 1.02 ISO -> {output_iso}")
        etfsboot = find_case_insensitive(iso_dir, ["boot", "etfsboot.com"])
        efisys_final = find_case_insensitive(iso_dir, ["efi", "microsoft", "boot", "efisys.bin"])
        if etfsboot is None or efisys_final is None:
            raise FileNotFoundError("Missing boot/etfsboot.com or efi/microsoft/boot/efisys.bin")
        output_iso.parent.mkdir(parents=True, exist_ok=True)
        bootdata = (
            f"-bootdata:2#p0,e,b{format_path_for(oscdimg, etfsboot)}"
            f"#pEF,e,b{format_path_for(oscdimg, efisys_final)}"
        )
        run_tool(
            [
                str(oscdimg),
                "-m",
                "-o",
                "-h",
                "-u2",
                "-udfver102",
                f"-l{args.label}",
                bootdata,
                format_path_for(oscdimg, iso_dir),
                format_path_for(oscdimg, output_iso),
            ]
        )

        # Step 5: Independent verification on the final ISO
        print("[5/5] Running independent post-build verification on final ISO")
        vrep = verify_iso(
            output_iso,
            expected_install_wim_sha256=install_wim_sha256,
            seven_zip=seven_zip,
            wimlib=wimlib,
            work_dir=work_root / "verify",
        )
        manifest = {
            "tool": "uefiseven-iso-integrator",
            "version": __version__,
            "mode": args.mode,
            "ini_preset": args.ini_preset if not args.ini_file else "custom",
            "volume_label": args.label,
            "input_iso": str(input_iso),
            "uefiseven_efi_sha256": hashlib.sha256(u7_efi).hexdigest(),
            "uefiseven_ini_sha256": hashlib.sha256(u7_ini).hexdigest() if u7_ini else None,
            "stage1_efisys": efisys_reports,
            "verification": vrep,
        }
        if args.manifest:
            mpath = Path(args.manifest).resolve()
            mpath.parent.mkdir(parents=True, exist_ok=True)
            mpath.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
            print(f"      Manifest written -> {mpath}")
        print(f"DONE: {output_iso} ({vrep['iso_size']} bytes, SHA-256: {vrep['iso_sha256']})")
        return manifest
    finally:
        if cleanup_work:
            shutil.rmtree(work_root, ignore_errors=True)
            if work_root.parent.name == "WorkUefiIntegratorTmp":
                try:
                    work_root.parent.rmdir()
                except OSError:
                    pass


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        prog="uefiseven-iso-integrator",
        description=(
            "Deterministically integrate UefiSeven into a Windows 7 x64 ISO "
            "(Stage 1 ISO/USB UEFI boot + optional Stage 2 automatic pre-reboot ESP patcher) "
            "without touching install.wim or Legacy BIOS compatibility."
        ),
    )
    p.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    p.add_argument("--input", "-i", help="Path to source Windows 7 x64 ISO (never modified)")
    p.add_argument("--output", "-o", help="Path for integrated output ISO")
    p.add_argument("--overwrite", action="store_true", help="Overwrite --output if it exists")
    p.add_argument(
        "--mode",
        choices=["full", "stage1-only"],
        default="full",
        help="'full' (Stage 1 + boot.wim Index 2 auto ESP patcher) or 'stage1-only' (boot.wim untouched)",
    )
    p.add_argument("--uefiseven-zip", help="Path to official UefiSeven_1.30.zip (or compatible archive)")
    p.add_argument("--uefiseven-efi", help="Path to standalone bootx64.efi (official or fork)")
    p.add_argument(
        "--ini-preset",
        choices=["unattended", "upstream", "none"],
        default="unattended",
        help="UefiSeven.ini preset: 'unattended' (skiperrors=1), 'upstream' (skiperrors=0), or 'none'",
    )
    p.add_argument("--ini-file", help="Path to custom UefiSeven.ini (overrides --ini-preset)")
    p.add_argument("--label", default="Win_7_Ultimate_x64", help="UDF volume label (default: Win_7_Ultimate_x64)")
    p.add_argument("--no-recovery-folder", action="store_true", help="Do not add \\UefiSeven\\ helper folder to ISO root")
    p.add_argument("--manifest", help="Write JSON build & verification manifest to this path")
    p.add_argument("--verify-only", metavar="ISO", help="Audit an existing integrated ISO without building")
    p.add_argument("--expect-install-wim-sha256", help="Expected sources/install.wim SHA-256 during --verify-only")
    p.add_argument("--7z", dest="seven_zip", help="Explicit path to 7z / 7z.exe")
    p.add_argument("--wimlib", help="Explicit path to wimlib-imagex / wimlib-imagex.exe")
    p.add_argument("--oscdimg", help="Explicit path to oscdimg.exe")
    p.add_argument("--work-dir", help="Explicit working directory")
    p.add_argument("--keep-work-dir", action="store_true", help="Keep temporary working directory after build")
    return p


def main(argv: Optional[List[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.verify_only:
        iso_p = Path(args.verify_only).resolve()
        seven_zip = None
        wimlib = None
        try:
            seven_zip = find_tool(args.seven_zip, ["7z", "7z.exe"])
        except FileNotFoundError:
            pass
        try:
            wimlib = find_tool(args.wimlib, ["wimlib-imagex.exe", "wimlib-imagex"])
        except FileNotFoundError:
            pass
        rep = verify_iso(
            iso_p,
            expected_install_wim_sha256=args.expect_install_wim_sha256,
            seven_zip=seven_zip,
            wimlib=wimlib,
        )
        print(json.dumps(rep, indent=2))
        return 0

    if not args.input or not args.output:
        parser.error("--input and --output are required (or use --verify-only ISO)")
    if not args.uefiseven_zip and not args.uefiseven_efi:
        parser.error("Provide --uefiseven-zip or --uefiseven-efi")

    integrate_iso(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
