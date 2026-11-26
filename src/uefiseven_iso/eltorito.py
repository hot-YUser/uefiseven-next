"""El Torito dual-boot (BIOS Platform 0x00 + UEFI Platform 0xEF) ISO inspector."""
from __future__ import annotations

import hashlib
import struct
from dataclasses import dataclass
from pathlib import Path
from typing import Optional


@dataclass
class ElToritoReport:
    catalog_lba: int
    bios_lba: Optional[int]
    bios_sectors_512: int
    bios_sha256: Optional[str]
    uefi_lba: Optional[int]
    uefi_header_sectors: int
    uefi_image: Optional[bytes]

    @property
    def uefi_sha256(self) -> Optional[str]:
        return hashlib.sha256(self.uefi_image).hexdigest() if self.uefi_image else None


def inspect_iso_eltorito(iso_path: Path, uefi_image_size: int = 1474560) -> ElToritoReport:
    with iso_path.open("rb") as f:
        cat_lba: Optional[int] = None
        for sec in range(16, 40):
            f.seek(sec * 2048)
            vd = f.read(2048)
            if len(vd) < 2048:
                break
            if vd[0] == 0 and vd[1:6] == b"CD001" and b"EL TORITO SPECIFICATION" in vd[7:39]:
                cat_lba = struct.unpack_from("<I", vd, 71)[0]
                break
            if vd[0] == 255:
                break

        if cat_lba is None:
            raise ValueError(f"No El Torito Boot Record Volume Descriptor found in {iso_path}")

        f.seek(cat_lba * 2048)
        cat = f.read(2048)

        # Entry 0: Validation Entry
        e0 = cat[0:32]
        csum = sum(struct.unpack("<16H", e0)) & 0xFFFF
        if e0[0] != 0x01 or e0[30] != 0x55 or e0[31] != 0xAA or csum != 0:
            raise ValueError("Invalid El Torito Validation Entry checksum/signature")

        bios_lba: Optional[int] = None
        bios_sectors = 0
        bios_sha256: Optional[str] = None
        uefi_lba: Optional[int] = None
        uefi_header_sectors = 0
        uefi_image: Optional[bytes] = None

        # Entry 1: Initial / Default Boot Entry (Platform from Entry 0)
        default_plat = e0[1]
        e1 = cat[32:64]
        if e1[0] == 0x88:
            cnt, lba = struct.unpack_from("<HI", e1, 6)
            if default_plat == 0x00:
                bios_lba, bios_sectors = lba, cnt
                f.seek(lba * 2048)
                bios_sha256 = hashlib.sha256(f.read(cnt * 512)).hexdigest()
            elif default_plat == 0xEF:
                uefi_lba, uefi_header_sectors = lba, cnt

        # Subsequent Section Headers & Entries
        off = 64
        while off + 32 <= len(cat):
            hdr = cat[off : off + 32]
            if hdr[0] not in (0x90, 0x91):
                break
            plat = hdr[1]
            num_entries = struct.unpack_from("<H", hdr, 2)[0]
            off += 32
            for _ in range(num_entries):
                if off + 32 > len(cat):
                    break
                ent = cat[off : off + 32]
                off += 32
                if ent[0] == 0x88:
                    cnt, lba = struct.unpack_from("<HI", ent, 6)
                    if plat == 0x00 and bios_lba is None:
                        bios_lba, bios_sectors = lba, cnt
                        f.seek(lba * 2048)
                        bios_sha256 = hashlib.sha256(f.read(cnt * 512)).hexdigest()
                    elif plat == 0xEF and uefi_lba is None:
                        uefi_lba, uefi_header_sectors = lba, cnt
            if hdr[0] == 0x91:
                break

        if uefi_lba is not None:
            f.seek(uefi_lba * 2048)
            uefi_image = f.read(uefi_image_size)

    return ElToritoReport(
        catalog_lba=cat_lba,
        bios_lba=bios_lba,
        bios_sectors_512=bios_sectors,
        bios_sha256=bios_sha256,
        uefi_lba=uefi_lba,
        uefi_header_sectors=uefi_header_sectors,
        uefi_image=uefi_image,
    )
