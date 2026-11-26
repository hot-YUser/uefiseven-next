"""Unit tests for PE32+ EFI Subsystem/GUID inspection and El Torito parsing."""
import struct
import tempfile
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from uefiseven_iso.eltorito import inspect_iso_eltorito
from uefiseven_iso.pe_verify import (
    IMAGE_FILE_MACHINE_AMD64,
    IMAGE_SUBSYSTEM_EFI_APPLICATION,
    IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION,
    PE32PLUS_MAGIC,
    WINDOWS_BOOTMGR_GUID,
    inspect_pe_efi,
)


def make_synthetic_pe(subsystem: int, include_guid: bool = True, aligned8: bool = True) -> bytes:
    buf = bytearray(512)
    buf[0:2] = b"MZ"
    pe_off = 0x80
    struct.pack_into("<I", buf, 0x3C, pe_off)
    buf[pe_off : pe_off + 4] = b"PE\x00\x00"
    struct.pack_into("<H", buf, pe_off + 4, IMAGE_FILE_MACHINE_AMD64)
    struct.pack_into("<H", buf, pe_off + 24, PE32PLUS_MAGIC)
    struct.pack_into("<H", buf, pe_off + 24 + 68, subsystem)
    if include_guid:
        off = 0x180 if aligned8 else 0x183
        buf[off : off + 16] = WINDOWS_BOOTMGR_GUID
    return bytes(buf)


class TestPeAndElTorito(unittest.TestCase):
    def test_pe_chainload_compatibility(self):
        good = inspect_pe_efi(make_synthetic_pe(IMAGE_SUBSYSTEM_EFI_APPLICATION, True, True))
        self.assertTrue(good.is_uefi_x64_app)
        self.assertTrue(good.is_uefiseven_chainload_compatible)
        self.assertEqual(good.bootmgr_guid_offset, 0x180)

        unaligned = inspect_pe_efi(make_synthetic_pe(IMAGE_SUBSYSTEM_EFI_APPLICATION, True, False))
        self.assertTrue(unaligned.is_uefi_x64_app)
        self.assertFalse(unaligned.is_uefiseven_chainload_compatible)

        bootmgr = inspect_pe_efi(make_synthetic_pe(IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION, True, True))
        self.assertFalse(bootmgr.is_uefi_x64_app)
        self.assertFalse(bootmgr.is_uefiseven_chainload_compatible)

    def test_eltorito_dual_boot_parser(self):
        # Construct minimal synthetic ISO with BRVD at LBA 17, Boot Catalog at LBA 20,
        # BIOS image at LBA 22 (4096 bytes), UEFI image at LBA 25 (512 bytes for test)
        iso = bytearray(30 * 2048)
        # Sector 17: Boot Record Volume Descriptor
        vd = bytearray(2048)
        vd[0] = 0
        vd[1:6] = b"CD001"
        vd[6] = 1
        vd[7:39] = b"EL TORITO SPECIFICATION".ljust(32, b"\x00")
        struct.pack_into("<I", vd, 71, 20)
        iso[17 * 2048 : 18 * 2048] = vd

        # Sector 20: Boot Catalog
        cat = bytearray(2048)
        e0 = bytearray(32)
        e0[0] = 0x01  # Validation
        e0[1] = 0x00  # BIOS default
        e0[30:32] = b"\x55\xAA"
        # Compute validation checksum
        s = sum(struct.unpack("<16H", e0)) & 0xFFFF
        struct.pack_into("<H", e0, 28, (-s) & 0xFFFF)
        cat[0:32] = e0

        e1 = bytearray(32)
        e1[0] = 0x88
        struct.pack_into("<HI", e1, 6, 8, 22)  # 8 x 512B sectors at LBA 22
        cat[32:64] = e1

        e2 = bytearray(32)
        e2[0] = 0x91  # Final section header
        e2[1] = 0xEF  # UEFI
        struct.pack_into("<H", e2, 2, 1)
        cat[64:96] = e2

        e3 = bytearray(32)
        e3[0] = 0x88
        struct.pack_into("<HI", e3, 6, 1, 25)
        cat[96:128] = e3

        iso[20 * 2048 : 21 * 2048] = cat
        iso[22 * 2048 : 22 * 2048 + 4096] = b"B" * 4096
        iso[25 * 2048 : 25 * 2048 + 512] = b"U" * 512

        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "test.iso"
            p.write_bytes(iso)
            rep = inspect_iso_eltorito(p, uefi_image_size=512)
            self.assertEqual(rep.catalog_lba, 20)
            self.assertEqual(rep.bios_lba, 22)
            self.assertEqual(rep.bios_sectors_512, 8)
            self.assertEqual(rep.uefi_lba, 25)
            self.assertEqual(rep.uefi_image, b"U" * 512)


if __name__ == "__main__":
    unittest.main()
