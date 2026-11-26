"""Unit tests for the pure-Python FAT12 + VFAT LFN image reader/writer."""
import struct
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from uefiseven_iso.fat12 import (
    ATTR_DIRECTORY,
    ATTR_VOLUME_ID,
    Fat12Image,
    FatEntry,
    lfn_checksum,
    make_short_name,
    pack_lfn_entries,
    pack_sfn_entry,
    parse_directory_entries,
)


def build_blank_1440k_efisys(initial_bootx64: bytes) -> bytes:
    """Construct a minimal spec-compliant 1.44 MB FAT12 image with EFI/BOOT/BOOTX64.EFI."""
    buf = bytearray(1474560)
    # Boot sector BPB (identical geometry to Windows efisys.bin)
    buf[0:3] = b"\xEB\x3C\x90"
    buf[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBHHBHHH", buf, 11, 512, 1, 1, 2, 224, 2880, 0xF0, 9, 18, 2)
    buf[38] = 0x29
    buf[43:54] = b"EFISECTOR  "
    buf[54:62] = b"FAT12   "
    buf[510:512] = b"\x55\xAA"

    # Media descriptor + reserved clusters 0 & 1 in both FAT copies
    for fat_off in (512, 512 + 9 * 512):
        buf[fat_off : fat_off + 3] = b"\xF0\xFF\xFF"

    img = Fat12Image(bytes(buf))
    # Allocate cluster 2 = EFI, cluster 3 = EFI/BOOT
    img.set_fat(2, 0xFFF)
    img.set_fat(3, 0xFFF)

    # Root directory: volume label + EFI
    root_entries = [
        FatEntry(name="EFISECTOR", short_name=b"EFISECTOR  ", attr=ATTR_VOLUME_ID, first_cluster=0, size=0),
        FatEntry(name="EFI", short_name=b"EFI        ", attr=ATTR_DIRECTORY, first_cluster=2, size=0),
    ]
    img._write_dir_entries(0, root_entries)

    # Cluster 2 (EFI): . .. BOOT
    efi_entries = [
        FatEntry(name=".", short_name=b".          ", attr=ATTR_DIRECTORY, first_cluster=2, size=0),
        FatEntry(name="..", short_name=b"..         ", attr=ATTR_DIRECTORY, first_cluster=0, size=0),
        FatEntry(name="BOOT", short_name=b"BOOT       ", attr=ATTR_DIRECTORY, first_cluster=3, size=0),
    ]
    img._write_dir_entries(2, efi_entries)

    # Cluster 3 (EFI/BOOT): . ..
    boot_entries = [
        FatEntry(name=".", short_name=b".          ", attr=ATTR_DIRECTORY, first_cluster=3, size=0),
        FatEntry(name="..", short_name=b"..         ", attr=ATTR_DIRECTORY, first_cluster=2, size=0),
    ]
    img._write_dir_entries(3, boot_entries)
    img.write_file("EFI/BOOT/BOOTX64.EFI", initial_bootx64)
    return img.to_bytes()


class TestFat12(unittest.TestCase):
    def test_lfn_roundtrip_and_checksum(self):
        short11, needs_lfn = make_short_name("BOOTX64.ORIGINAL.EFI", set())
        self.assertTrue(needs_lfn)
        self.assertEqual(short11, b"BOOTX6~1EFI")
        lfn = pack_lfn_entries("BOOTX64.ORIGINAL.EFI", short11)
        self.assertEqual(len(lfn), 64)  # 20 chars -> 2 LFN entries
        self.assertEqual(lfn[0], 0x42)  # 2nd chunk with LAST_LONG_ENTRY flag
        self.assertEqual(lfn[13], lfn_checksum(short11))
        self.assertEqual(lfn[32], 0x01)

        sfn = pack_sfn_entry(FatEntry("BOOTX64.ORIGINAL.EFI", short11, 0x20, 4, 440832))
        parsed = parse_directory_entries(lfn + sfn)
        self.assertEqual(len(parsed), 1)
        self.assertEqual(parsed[0].name, "BOOTX64.ORIGINAL.EFI")
        self.assertEqual(parsed[0].size, 440832)

    def test_full_efisys_workflow_and_determinism(self):
        orig_cdboot = bytes(range(256)) * 1722  # 440,832 bytes
        u7_payload = b"U7" * 48448  # 96,896 bytes
        ini_payload = b"[config]\nskiperrors=1\nforce_fakevesa=0\nverbose=0\nlogfile=0\n"

        base_img = build_blank_1440k_efisys(orig_cdboot)

        def apply_patch(raw: bytes) -> bytes:
            im = Fat12Image(raw)
            im.rename_file("EFI/BOOT", "BOOTX64.EFI", "BOOTX64.ORIGINAL.EFI")
            im.write_file("EFI/BOOT/BOOTX64.EFI", u7_payload)
            im.write_file("EFI/BOOT/UefiSeven.ini", ini_payload)
            return im.to_bytes()

        out1 = apply_patch(base_img)
        out2 = apply_patch(base_img)
        self.assertEqual(out1, out2, "FAT12 patching must be 100% deterministic")
        self.assertEqual(len(out1), 1474560)

        chk = Fat12Image(out1)
        chk.validate()
        self.assertEqual(chk.label, "EFISECTOR")
        self.assertEqual(chk.read_file("EFI/BOOT/BOOTX64.EFI"), u7_payload)
        self.assertEqual(chk.read_file("EFI/BOOT/BOOTX64.ORIGINAL.EFI"), orig_cdboot)
        self.assertEqual(chk.read_file("EFI/BOOT/UefiSeven.ini"), ini_payload)
        self.assertEqual(
            sorted(e.name for e in chk.list_dir("EFI/BOOT")),
            ["BOOTX64.EFI", "BOOTX64.ORIGINAL.EFI", "UefiSeven.ini"],
        )

    def test_subdirectory_cluster_growth(self):
        base_img = build_blank_1440k_efisys(b"A" * 512)
        im = Fat12Image(base_img)
        # Write 12 LFN files into EFI/BOOT (> 16 directory entries -> forces 2nd cluster allocation)
        for i in range(12):
            im.write_file(f"EFI/BOOT/VeryLongTestFilename_{i:02d}.txt", f"payload-{i}".encode())
        raw = im.to_bytes()
        chk = Fat12Image(raw)
        chk.validate()
        for i in range(12):
            self.assertEqual(
                chk.read_file(f"EFI/BOOT/VeryLongTestFilename_{i:02d}.txt"),
                f"payload-{i}".encode(),
            )


if __name__ == "__main__":
    unittest.main()
