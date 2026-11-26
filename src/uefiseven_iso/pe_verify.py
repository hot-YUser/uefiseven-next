"""PE32+ EFI binary inspector matching UefiSeven 1.30 CheckBootMgrGuid requirements."""
from __future__ import annotations

import hashlib
import struct
from dataclasses import dataclass
from typing import Optional

IMAGE_FILE_MACHINE_AMD64 = 0x8664
PE32PLUS_MAGIC = 0x020B
IMAGE_SUBSYSTEM_EFI_APPLICATION = 10
IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION = 16

# {9DEA862C-5CDD-4E70-ACC1-F32B344D4795} in little-endian mixed-endian GUID layout
WINDOWS_BOOTMGR_GUID = bytes.fromhex("2c86ea9ddd5c704eacc1f32b344d4795")


@dataclass
class PeEfiInfo:
    size: int
    sha256: str
    machine: int
    opt_magic: int
    subsystem: int
    bootmgr_guid_offset: Optional[int]
    bootmgr_guid_aligned8: bool

    @property
    def is_uefi_x64_app(self) -> bool:
        return (
            self.machine == IMAGE_FILE_MACHINE_AMD64
            and self.opt_magic == PE32PLUS_MAGIC
            and self.subsystem == IMAGE_SUBSYSTEM_EFI_APPLICATION
        )

    @property
    def is_uefiseven_chainload_compatible(self) -> bool:
        """Matches UefiSeven Filesystem.c CheckBootMgrGuid + EfiLoaderCode checks."""
        return self.is_uefi_x64_app and self.bootmgr_guid_aligned8


def inspect_pe_efi(data: bytes) -> PeEfiInfo:
    if len(data) < 0x100 or data[0:2] != b"MZ":
        raise ValueError("Not a valid MZ/PE binary")
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_off + 24 + 72 > len(data) or data[pe_off : pe_off + 4] != b"PE\x00\x00":
        raise ValueError("Invalid PE header signature")

    machine = struct.unpack_from("<H", data, pe_off + 4)[0]
    opt_magic = struct.unpack_from("<H", data, pe_off + 24)[0]
    subsystem = struct.unpack_from("<H", data, pe_off + 24 + 68)[0]

    guid_off: Optional[int] = None
    aligned = False
    pos = 0
    while True:
        hit = data.find(WINDOWS_BOOTMGR_GUID, pos)
        if hit == -1:
            break
        if guid_off is None:
            guid_off = hit
        if hit % 8 == 0:
            guid_off = hit
            aligned = True
            break
        pos = hit + 1

    return PeEfiInfo(
        size=len(data),
        sha256=hashlib.sha256(data).hexdigest(),
        machine=machine,
        opt_magic=opt_magic,
        subsystem=subsystem,
        bootmgr_guid_offset=guid_off,
        bootmgr_guid_aligned8=aligned,
    )
