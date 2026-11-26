"""Pure-Python deterministic FAT12 + VFAT Long File Name (LFN) image editor.

Eliminates any dependency on Linux loop-mount (`mount -o loop`) or external
mtools binaries, enabling 100% reproducible, cross-platform modification of
Windows UEFI El Torito boot images (`efisys.bin` / `efisys_noprompt.bin`).
"""
from __future__ import annotations

import datetime
import struct
from dataclasses import dataclass
from typing import Dict, List, Optional, Tuple

ATTR_READ_ONLY = 0x01
ATTR_HIDDEN = 0x02
ATTR_SYSTEM = 0x04
ATTR_VOLUME_ID = 0x08
ATTR_DIRECTORY = 0x10
ATTR_ARCHIVE = 0x20
ATTR_LFN = 0x0F

# Default deterministic DOS timestamp: 2021-10-04 00:00:00 (UefiSeven v1.30 release date)
DEFAULT_DOS_DATE = ((2021 - 1980) << 9) | (10 << 5) | 4
DEFAULT_DOS_TIME = 0


@dataclass
class FatEntry:
    name: str
    short_name: bytes  # 11-byte 8.3 name
    attr: int
    first_cluster: int
    size: int
    crt_time_tenth: int = 0
    crt_time: int = DEFAULT_DOS_TIME
    crt_date: int = DEFAULT_DOS_DATE
    lst_acc_date: int = DEFAULT_DOS_DATE
    wrt_time: int = DEFAULT_DOS_TIME
    wrt_date: int = DEFAULT_DOS_DATE


def lfn_checksum(short11: bytes) -> int:
    assert len(short11) == 11
    chk = 0
    for b in short11:
        chk = (((chk & 1) << 7) + (chk >> 1) + b) & 0xFF
    return chk


def encode_dos_datetime(dt: Optional[datetime.datetime]) -> Tuple[int, int]:
    if dt is None:
        return DEFAULT_DOS_DATE, DEFAULT_DOS_TIME
    year = max(1980, min(2107, dt.year))
    dos_date = ((year - 1980) << 9) | (dt.month << 5) | dt.day
    dos_time = (dt.hour << 11) | (dt.minute << 5) | (dt.second // 2)
    return dos_date, dos_time


def _is_valid_sfn_char(c: str) -> bool:
    return (
        ("A" <= c <= "Z")
        or ("0" <= c <= "9")
        or c in "$%'-_@~`!(){}^#&"
    )


def _needs_lfn(name: str) -> Tuple[bool, Optional[bytes]]:
    """Return (needs_lfn, exact_short11_if_no_lfn)."""
    if name in (".", ".."):
        return False, name.encode("ascii").ljust(11, b" ")
    if name.count(".") > 1 or name.startswith(".") or name.endswith("."):
        return True, None
    if "." in name:
        stem, ext = name.split(".", 1)
    else:
        stem, ext = name, ""
    if not stem or len(stem) > 8 or len(ext) > 3:
        return True, None
    # If any lowercase or non-SFN char is present, generate LFN to preserve exact case
    if all(_is_valid_sfn_char(c) for c in stem) and all(_is_valid_sfn_char(c) for c in ext):
        return False, (stem.ljust(8) + ext.ljust(3)).encode("ascii")
    return True, None


def make_short_name(name: str, existing: set[bytes]) -> Tuple[bytes, bool]:
    """Generate a unique 11-byte 8.3 short name and indicate whether LFN entries are required."""
    needs_lfn, exact = _needs_lfn(name)
    if not needs_lfn and exact is not None and exact not in existing:
        return exact, False

    upper = name.upper()
    if "." in upper:
        raw_stem, raw_ext = upper.rsplit(".", 1)
    else:
        raw_stem, raw_ext = upper, ""

    clean_stem = "".join(c for c in raw_stem if _is_valid_sfn_char(c) and c != ".")
    clean_ext = "".join(c for c in raw_ext if _is_valid_sfn_char(c) and c != ".")[:3]
    if not clean_stem:
        clean_stem = "FILE"

    for num in range(1, 10000):
        suffix = f"~{num}"
        base = clean_stem[: max(1, 8 - len(suffix))] + suffix
        cand = (base.ljust(8) + clean_ext.ljust(3)).encode("ascii")
        if cand not in existing:
            return cand, True
    raise RuntimeError(f"Unable to allocate unique 8.3 short name for {name!r}")


def pack_lfn_entries(name: str, short11: bytes) -> bytes:
    """Pack Microsoft VFAT LFN directory entries (in reverse on-disk order)."""
    chk = lfn_checksum(short11)
    u16 = [ord(c) for c in name]
    # Split into 13-char chunks
    chunks: List[List[int]] = []
    for i in range(0, len(u16), 13):
        part = u16[i : i + 13]
        if len(part) < 13:
            part = part + [0x0000] + [0xFFFF] * (12 - len(part))
        chunks.append(part)
    if not chunks:
        raise ValueError("Empty LFN name")

    out = bytearray()
    total = len(chunks)
    for idx in range(total, 0, -1):
        part = chunks[idx - 1]
        seq = idx | (0x40 if idx == total else 0x00)
        entry = bytearray(32)
        entry[0] = seq
        struct.pack_into("<5H", entry, 1, *part[0:5])
        entry[11] = ATTR_LFN
        entry[12] = 0x00
        entry[13] = chk
        struct.pack_into("<6H", entry, 14, *part[5:11])
        struct.pack_into("<H", entry, 26, 0x0000)
        struct.pack_into("<2H", entry, 28, *part[11:13])
        out.extend(entry)
    return bytes(out)


def pack_sfn_entry(ent: FatEntry) -> bytes:
    assert len(ent.short_name) == 11
    raw = bytearray(32)
    raw[0:11] = ent.short_name
    raw[11] = ent.attr & 0xFF
    raw[12] = 0x00  # NTRes
    raw[13] = ent.crt_time_tenth & 0xFF
    struct.pack_into(
        "<HHHHHHHI",
        raw,
        14,
        ent.crt_time & 0xFFFF,
        ent.crt_date & 0xFFFF,
        ent.lst_acc_date & 0xFFFF,
        0,  # FstClusHI (always 0 for FAT12)
        ent.wrt_time & 0xFFFF,
        ent.wrt_date & 0xFFFF,
        ent.first_cluster & 0xFFFF,
        ent.size & 0xFFFFFFFF,
    )
    return bytes(raw)


def _decode_sfn(short11: bytes) -> str:
    stem = short11[0:8].decode("ascii", "replace").rstrip(" ")
    ext = short11[8:11].decode("ascii", "replace").rstrip(" ")
    return f"{stem}.{ext}" if ext else stem


def parse_directory_entries(buf: bytes) -> List[FatEntry]:
    """Parse FAT directory entries, reconstructing VFAT LFN names and verifying checksums."""
    entries: List[FatEntry] = []
    lfn_parts: Dict[int, str] = {}
    lfn_chk: Optional[int] = None
    lfn_expected_count: Optional[int] = None

    for off in range(0, len(buf), 32):
        rec = buf[off : off + 32]
        if len(rec) < 32:
            break
        first = rec[0]
        if first == 0x00:
            break
        if first == 0xE5:
            lfn_parts.clear()
            lfn_chk = None
            lfn_expected_count = None
            continue

        attr = rec[11]
        if attr == ATTR_LFN:
            seq = first & 0x3F
            is_last = bool(first & 0x40)
            chk = rec[13]
            if is_last:
                lfn_parts.clear()
                lfn_chk = chk
                lfn_expected_count = seq
            elif chk != lfn_chk:
                lfn_parts.clear()
                lfn_chk = None
                lfn_expected_count = None
                continue
            chars = (
                list(struct.unpack_from("<5H", rec, 1))
                + list(struct.unpack_from("<6H", rec, 14))
                + list(struct.unpack_from("<2H", rec, 28))
            )
            text = []
            for ch in chars:
                if ch in (0x0000, 0xFFFF):
                    break
                text.append(chr(ch))
            lfn_parts[seq] = "".join(text)
            continue

        short11 = bytes(rec[0:11])
        name = _decode_sfn(short11)
        if (
            lfn_expected_count is not None
            and lfn_chk == lfn_checksum(short11)
            and len(lfn_parts) == lfn_expected_count
            and all(i in lfn_parts for i in range(1, lfn_expected_count + 1))
        ):
            name = "".join(lfn_parts[i] for i in range(1, lfn_expected_count + 1))

        lfn_parts.clear()
        lfn_chk = None
        lfn_expected_count = None

        (
            crt_time,
            crt_date,
            lst_acc_date,
            _hi,
            wrt_time,
            wrt_date,
            first_cluster,
            size,
        ) = struct.unpack_from("<HHHHHHHI", rec, 14)

        entries.append(
            FatEntry(
                name=name,
                short_name=short11,
                attr=attr,
                first_cluster=first_cluster,
                size=size,
                crt_time_tenth=rec[13],
                crt_time=crt_time,
                crt_date=crt_date,
                lst_acc_date=lst_acc_date,
                wrt_time=wrt_time,
                wrt_date=wrt_date,
            )
        )
    return entries


class Fat12Image:
    """In-memory FAT12 disk image reader/writer with full VFAT LFN support."""

    def __init__(self, data: bytes) -> None:
        self.buf = bytearray(data)
        if len(self.buf) < 512:
            raise ValueError("Image too small to be a FAT12 volume")

        (
            self.bps,
            self.spc,
            self.reserved_sectors,
            self.num_fats,
            self.root_entries,
            tot16,
            self.media,
            self.spf,
            self.spt,
            self.heads,
        ) = struct.unpack_from("<HBHBHHBHHH", self.buf, 11)
        tot32 = struct.unpack_from("<I", self.buf, 32)[0]
        self.total_sectors = tot16 if tot16 != 0 else tot32
        self.label = bytes(self.buf[43:54]).decode("ascii", "replace").rstrip(" ")
        self.fstype = bytes(self.buf[54:62]).decode("ascii", "replace").strip()

        if self.bps != 512 or self.spc < 1 or self.num_fats < 1 or self.spf < 1:
            raise ValueError(
                f"Unsupported FAT12 BPB: bps={self.bps} spc={self.spc} nfats={self.num_fats} spf={self.spf}"
            )
        if self.total_sectors * self.bps != len(self.buf):
            raise ValueError(
                f"Image size mismatch: expected {self.total_sectors * self.bps}, got {len(self.buf)}"
            )

        self.cluster_size = self.bps * self.spc
        self.fat_start = self.reserved_sectors * self.bps
        self.fat_size = self.spf * self.bps
        self.root_start = self.fat_start + self.num_fats * self.fat_size
        self.root_size = self.root_entries * 32
        self.data_start = self.root_start + self.root_size
        self.data_sectors = self.total_sectors - (self.data_start // self.bps)
        self.total_clusters = self.data_sectors // self.spc
        self.max_cluster = self.total_clusters + 1  # valid cluster indices: 2..max_cluster

        if self.total_clusters >= 4085:
            raise ValueError(f"Not a FAT12 volume (total_clusters={self.total_clusters})")

        # Verify all FAT copies are initially consistent
        fat0 = self.buf[self.fat_start : self.fat_start + self.fat_size]
        for i in range(1, self.num_fats):
            fati = self.buf[self.fat_start + i * self.fat_size : self.fat_start + (i + 1) * self.fat_size]
            if fati != fat0:
                raise ValueError(f"FAT copy {i} differs from FAT 0")

    def _cluster_offset(self, cluster: int) -> int:
        if cluster < 2 or cluster > self.max_cluster:
            raise ValueError(f"Cluster out of range: {cluster} (max={self.max_cluster})")
        return self.data_start + (cluster - 2) * self.cluster_size

    def get_fat(self, cluster: int) -> int:
        off = self.fat_start + (cluster * 3) // 2
        val = struct.unpack_from("<H", self.buf, off)[0]
        if cluster & 1:
            return (val >> 4) & 0xFFF
        return val & 0xFFF

    def set_fat(self, cluster: int, value: int) -> None:
        value &= 0xFFF
        rel = (cluster * 3) // 2
        for copy in range(self.num_fats):
            off = self.fat_start + copy * self.fat_size + rel
            cur = struct.unpack_from("<H", self.buf, off)[0]
            if cluster & 1:
                cur = (cur & 0x000F) | (value << 4)
            else:
                cur = (cur & 0xF000) | value
            struct.pack_into("<H", self.buf, off, cur)

    def get_chain(self, first_cluster: int) -> List[int]:
        if first_cluster == 0:
            return []
        chain: List[int] = []
        seen = set()
        cur = first_cluster
        while 2 <= cur <= self.max_cluster:
            if cur in seen:
                raise ValueError(f"FAT12 cluster loop detected at cluster {cur}")
            seen.add(cur)
            chain.append(cur)
            nxt = self.get_fat(cur)
            if nxt >= 0xFF8:
                break
            cur = nxt
        return chain

    def read_chain(self, first_cluster: int, size: Optional[int] = None) -> bytes:
        out = bytearray()
        for cl in self.get_chain(first_cluster):
            off = self._cluster_offset(cl)
            out.extend(self.buf[off : off + self.cluster_size])
        if size is not None:
            return bytes(out[:size])
        return bytes(out)

    def free_chain(self, first_cluster: int) -> None:
        for cl in self.get_chain(first_cluster):
            self.set_fat(cl, 0x000)

    def alloc_chain(self, data: bytes) -> int:
        if len(data) == 0:
            return 0
        needed = (len(data) + self.cluster_size - 1) // self.cluster_size
        free: List[int] = []
        for cl in range(2, self.max_cluster + 1):
            if self.get_fat(cl) == 0:
                free.append(cl)
                if len(free) == needed:
                    break
        if len(free) < needed:
            raise OSError(
                f"Insufficient free space in FAT12 image: need {needed} clusters, found {len(free)}"
            )
        for i, cl in enumerate(free):
            nxt = free[i + 1] if i + 1 < len(free) else 0xFFF
            self.set_fat(cl, nxt)
            off = self._cluster_offset(cl)
            chunk = data[i * self.cluster_size : (i + 1) * self.cluster_size]
            self.buf[off : off + self.cluster_size] = chunk.ljust(self.cluster_size, b"\x00")
        return free[0]

    def _read_dir_bytes(self, dir_cluster: int) -> bytes:
        if dir_cluster == 0:
            return bytes(self.buf[self.root_start : self.root_start + self.root_size])
        return self.read_chain(dir_cluster)

    def _write_dir_entries(self, dir_cluster: int, entries: List[FatEntry]) -> None:
        raw = bytearray()
        used_sfn: set[bytes] = set()
        for ent in entries:
            if ent.attr & ATTR_VOLUME_ID or ent.name in (".", ".."):
                used_sfn.add(ent.short_name)
                raw.extend(pack_sfn_entry(ent))
                continue
            short11, needs_lfn = make_short_name(ent.name, used_sfn)
            used_sfn.add(short11)
            ent.short_name = short11
            if needs_lfn:
                raw.extend(pack_lfn_entries(ent.name, short11))
            raw.extend(pack_sfn_entry(ent))

        if dir_cluster == 0:
            if len(raw) > self.root_size:
                raise OSError("FAT12 root directory overflow")
            self.buf[self.root_start : self.root_start + self.root_size] = raw.ljust(
                self.root_size, b"\x00"
            )
            return

        # Subdirectory: reuse existing clusters and grow chain cleanly if required
        chain = self.get_chain(dir_cluster)
        needed = max(1, (len(raw) + self.cluster_size - 1) // self.cluster_size)
        if needed > len(chain):
            extra_needed = needed - len(chain)
            extra: List[int] = []
            for cl in range(2, self.max_cluster + 1):
                if self.get_fat(cl) == 0:
                    extra.append(cl)
                    if len(extra) == extra_needed:
                        break
            if len(extra) < extra_needed:
                raise OSError("Insufficient free space to grow FAT12 subdirectory")
            prev = chain[-1]
            for cl in extra:
                self.set_fat(prev, cl)
                prev = cl
            self.set_fat(prev, 0xFFF)
            chain.extend(extra)
        elif needed < len(chain):
            self.set_fat(chain[needed - 1], 0xFFF)
            for cl in chain[needed:]:
                self.set_fat(cl, 0x000)
            chain = chain[:needed]

        padded = raw.ljust(len(chain) * self.cluster_size, b"\x00")
        for i, cl in enumerate(chain):
            off = self._cluster_offset(cl)
            self.buf[off : off + self.cluster_size] = padded[
                i * self.cluster_size : (i + 1) * self.cluster_size
            ]

    def _resolve_dir(self, parts: List[str]) -> int:
        cur = 0
        for part in parts:
            if not part:
                continue
            entries = parse_directory_entries(self._read_dir_bytes(cur))
            match = next(
                (e for e in entries if (e.attr & ATTR_DIRECTORY) and e.name.lower() == part.lower()),
                None,
            )
            if match is None:
                raise FileNotFoundError(f"Directory not found in FAT12 image: {'/'.join(parts)}")
            cur = match.first_cluster
        return cur

    def list_dir(self, path: str = "") -> List[FatEntry]:
        parts = [p for p in path.replace("\\", "/").split("/") if p]
        cl = self._resolve_dir(parts)
        return [
            e
            for e in parse_directory_entries(self._read_dir_bytes(cl))
            if not (e.attr & ATTR_VOLUME_ID) and e.name not in (".", "..")
        ]

    def read_file(self, path: str) -> bytes:
        parts = [p for p in path.replace("\\", "/").split("/") if p]
        if not parts:
            raise ValueError("Empty file path")
        dir_cl = self._resolve_dir(parts[:-1])
        target = parts[-1].lower()
        entries = parse_directory_entries(self._read_dir_bytes(dir_cl))
        match = next(
            (e for e in entries if not (e.attr & (ATTR_DIRECTORY | ATTR_VOLUME_ID)) and e.name.lower() == target),
            None,
        )
        if match is None:
            raise FileNotFoundError(f"File not found in FAT12 image: {path}")
        return self.read_chain(match.first_cluster, match.size)

    def rename_file(self, dir_path: str, old_name: str, new_name: str) -> None:
        parts = [p for p in dir_path.replace("\\", "/").split("/") if p]
        dir_cl = self._resolve_dir(parts)
        entries = parse_directory_entries(self._read_dir_bytes(dir_cl))
        found = False
        for ent in entries:
            if not (ent.attr & (ATTR_DIRECTORY | ATTR_VOLUME_ID)) and ent.name.lower() == old_name.lower():
                ent.name = new_name
                found = True
                break
        if not found:
            raise FileNotFoundError(f"Cannot rename missing file: {dir_path}/{old_name}")
        self._write_dir_entries(dir_cl, entries)

    def write_file(
        self,
        path: str,
        data: bytes,
        mtime: Optional[datetime.datetime] = None,
    ) -> None:
        parts = [p for p in path.replace("\\", "/").split("/") if p]
        if not parts:
            raise ValueError("Empty file path")
        dir_cl = self._resolve_dir(parts[:-1])
        filename = parts[-1]
        entries = parse_directory_entries(self._read_dir_bytes(dir_cl))

        # Remove existing file of same name (case-insensitive) if overwriting
        kept: List[FatEntry] = []
        for ent in entries:
            if not (ent.attr & (ATTR_DIRECTORY | ATTR_VOLUME_ID)) and ent.name.lower() == filename.lower():
                self.free_chain(ent.first_cluster)
            else:
                kept.append(ent)

        first_cluster = self.alloc_chain(data)
        dos_date, dos_time = encode_dos_datetime(mtime)
        kept.append(
            FatEntry(
                name=filename,
                short_name=b"           ",
                attr=ATTR_ARCHIVE,
                first_cluster=first_cluster,
                size=len(data),
                crt_time=dos_time,
                crt_date=dos_date,
                lst_acc_date=dos_date,
                wrt_time=dos_time,
                wrt_date=dos_date,
            )
        )
        self._write_dir_entries(dir_cl, kept)

    def free_bytes(self) -> int:
        free_cl = sum(1 for cl in range(2, self.max_cluster + 1) if self.get_fat(cl) == 0)
        return free_cl * self.cluster_size

    def validate(self) -> None:
        """Verify FAT table consistency, absence of cluster overlaps/loops, and readable tree."""
        fat0 = self.buf[self.fat_start : self.fat_start + self.fat_size]
        for i in range(1, self.num_fats):
            fati = self.buf[self.fat_start + i * self.fat_size : self.fat_start + (i + 1) * self.fat_size]
            if fati != fat0:
                raise ValueError(f"FAT copy {i} out of sync with FAT 0")

        owner: Dict[int, str] = {}

        def walk(dir_cl: int, prefix: str) -> None:
            for ent in parse_directory_entries(self._read_dir_bytes(dir_cl)):
                if ent.attr & ATTR_VOLUME_ID or ent.name in (".", ".."):
                    continue
                full = f"{prefix}/{ent.name}" if prefix else ent.name
                chain = self.get_chain(ent.first_cluster)
                for cl in chain:
                    if cl in owner:
                        raise ValueError(f"Cross-linked cluster {cl}: {owner[cl]} vs {full}")
                    owner[cl] = full
                if ent.attr & ATTR_DIRECTORY:
                    walk(ent.first_cluster, full)
                else:
                    expected = (ent.size + self.cluster_size - 1) // self.cluster_size if ent.size > 0 else 0
                    if len(chain) != expected:
                        raise ValueError(
                            f"Cluster count mismatch for {full}: size={ent.size}, clusters={len(chain)} (expected {expected})"
                        )

        walk(0, "")

    def to_bytes(self) -> bytes:
        self.validate()
        return bytes(self.buf)
