#!/usr/bin/env python3
"""Print partition info from a .bin image.

Currently supports DOS/MBR partition tables (including optional EBR scanning).

Examples:
  ./print_partitions.py ../image/fatfs_emmc.bin
  ./print_partitions.py --scan-extended ../image/fatfs_emmc.bin
  ./print_partitions.py --sector-size 512 image.bin
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
from dataclasses import dataclass
from typing import BinaryIO, List, Optional, Tuple


MBR_SIZE = 512
PARTITION_TABLE_OFFSET = 446
PARTITION_ENTRY_SIZE = 16
PARTITION_ENTRIES = 4
MBR_SIGNATURE = b"\x55\xAA"


TYPE_NAMES = {
    0x00: "Empty",
    0x01: "FAT12",
    0x04: "FAT16 <32M",
    0x05: "Extended (CHS)",
    0x06: "FAT16",
    0x07: "HPFS/NTFS/exFAT",
    0x0B: "W95 FAT32",
    0x0C: "W95 FAT32 (LBA)",
    0x0E: "W95 FAT16 (LBA)",
    0x0F: "Extended (LBA)",
    0x82: "Linux swap",
    0x83: "Linux",
    0x8E: "Linux LVM",
    0xA5: "FreeBSD",
    0xA6: "OpenBSD",
    0xAF: "Mac OS X HFS/HFS+",
    0xEE: "GPT protective",
}

EXTENDED_TYPES = {0x05, 0x0F}


@dataclass(frozen=True)
class Partition:
    index: int
    bootable: bool
    type_code: int
    lba_start: int
    sectors: int
    chs_first: bytes
    chs_last: bytes

    @property
    def type_name(self) -> str:
        return TYPE_NAMES.get(self.type_code, "Unknown")


def _read_exact(f: BinaryIO, size: int) -> bytes:
    data = f.read(size)
    if len(data) != size:
        raise EOFError(f"Unexpected EOF (need {size} bytes, got {len(data)})")
    return data


def _decode_mbr_partitions(mbr: bytes) -> List[Partition]:
    parts: List[Partition] = []
    for i in range(PARTITION_ENTRIES):
        off = PARTITION_TABLE_OFFSET + i * PARTITION_ENTRY_SIZE
        entry = mbr[off : off + PARTITION_ENTRY_SIZE]
        status = entry[0]
        chs_first = entry[1:4]
        ptype = entry[4]
        chs_last = entry[5:8]
        lba_start, sectors = struct.unpack_from("<II", entry, 8)
        bootable = status == 0x80
        parts.append(
            Partition(
                index=i + 1,
                bootable=bootable,
                type_code=ptype,
                lba_start=lba_start,
                sectors=sectors,
                chs_first=chs_first,
                chs_last=chs_last,
            )
        )
    return parts


def _is_all_zero_partition(p: Partition) -> bool:
    return p.type_code == 0 and p.lba_start == 0 and p.sectors == 0


def _format_size(bytes_count: int) -> str:
    mib = bytes_count / (1024 * 1024)
    gib = bytes_count / (1024 * 1024 * 1024)
    if gib >= 1:
        return f"{gib:.3f} GiB"
    return f"{mib:.3f} MiB"


def _print_partition_table(parts: List[Partition], sector_size: int, prefix: str = "") -> None:
    header = (
        f"{prefix}#  Boot  Type   TypeName                StartLBA        Sectors         StartBytes        Size"
    )
    print(header)
    print(prefix + "-" * (len(header) - len(prefix)))
    for p in parts:
        if _is_all_zero_partition(p):
            continue
        start_bytes = p.lba_start * sector_size
        size_bytes = p.sectors * sector_size
        boot = "*" if p.bootable else "-"
        print(
            f"{prefix}{p.index:<2} {boot:<5} 0x{p.type_code:02x}  {p.type_name:<22} "
            f"{p.lba_start:>12}  {p.sectors:>12}  {start_bytes:>14}  {_format_size(size_bytes)}"
        )


def _read_sector(f: BinaryIO, lba: int, sector_size: int) -> bytes:
    f.seek(lba * sector_size)
    return _read_exact(f, sector_size)


def _scan_ebr_chain(
    f: BinaryIO, *, base_extended_lba: int, sector_size: int, max_entries: int = 128
) -> List[Tuple[int, Partition]]:
    """Scan logical partitions inside an extended partition.

    Returns list of (logical_index, partition) where partition.lba_start is ABSOLUTE LBA.
    """

    logicals: List[Tuple[int, Partition]] = []
    next_ebr_rel = 0

    for logical_index in range(1, max_entries + 1):
        ebr_lba = base_extended_lba + next_ebr_rel
        ebr = _read_sector(f, ebr_lba, sector_size)
        if len(ebr) < 512 or ebr[510:512] != MBR_SIGNATURE:
            break

        ebr_parts = _decode_mbr_partitions(ebr[:512])
        # EBR convention:
        #  entry0 = logical partition (relative to EBR LBA)
        #  entry1 = pointer to next EBR (relative to base extended LBA)
        p0 = ebr_parts[0]
        p1 = ebr_parts[1]

        if not _is_all_zero_partition(p0):
            abs_p0 = Partition(
                index=logical_index,
                bootable=p0.bootable,
                type_code=p0.type_code,
                lba_start=ebr_lba + p0.lba_start,
                sectors=p0.sectors,
                chs_first=p0.chs_first,
                chs_last=p0.chs_last,
            )
            logicals.append((logical_index, abs_p0))

        if _is_all_zero_partition(p1) or p1.type_code not in EXTENDED_TYPES:
            break

        next_ebr_rel = p1.lba_start

    return logicals


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="打印 .bin 镜像中的分区信息（MBR）")
    parser.add_argument("image", help="镜像路径（.bin/.img 等）")
    parser.add_argument(
        "--sector-size",
        type=int,
        default=512,
        help="扇区大小（默认 512）",
    )
    parser.add_argument(
        "--scan-extended",
        action="store_true",
        help="如存在扩展分区，递归解析 EBR 链（逻辑分区）",
    )

    args = parser.parse_args(argv)

    if args.sector_size <= 0 or (args.sector_size % 512) != 0:
        print("[ERROR] sector-size 必须是 512 的倍数", file=sys.stderr)
        return 2

    image_path = args.image
    if not os.path.exists(image_path):
        print(f"[ERROR] 文件不存在: {image_path}", file=sys.stderr)
        return 2

    file_size = os.path.getsize(image_path)
    total_sectors = file_size // args.sector_size

    with open(image_path, "rb") as f:
        mbr = _read_exact(f, MBR_SIZE)

        sig = mbr[510:512]
        if sig != MBR_SIGNATURE:
            print(
                f"[WARN] 未检测到 MBR 签名 0x55AA（实际: 0x{sig[0]:02x}{sig[1]:02x}）。\n"
                "       如果这是裸文件系统镜像（无分区表），属于正常现象。",
                file=sys.stderr,
            )

        disk_sig = struct.unpack_from("<I", mbr, 440)[0]
        print(f"Image: {image_path}")
        print(f"Size : {file_size} bytes ({_format_size(file_size)})")
        print(f"SectorSize: {args.sector_size} bytes, TotalSectors: {total_sectors}")
        print(f"MBR Signature: 0x{sig[0]:02x}{sig[1]:02x}")
        print(f"Disk Signature (offset 440): 0x{disk_sig:08x}")
        print("")

        parts = _decode_mbr_partitions(mbr)
        nonempty = [p for p in parts if not _is_all_zero_partition(p)]
        if not nonempty:
            print("No partitions found in primary MBR table.")
            return 0

        print("Primary partitions:")
        _print_partition_table(parts, args.sector_size)

        if args.scan_extended:
            ext_parts = [p for p in nonempty if p.type_code in EXTENDED_TYPES]
            for ext in ext_parts:
                print("")
                print(
                    f"Extended partition detected (type=0x{ext.type_code:02x}, baseLBA={ext.lba_start}). Scanning EBR..."
                )
                logicals = _scan_ebr_chain(
                    f, base_extended_lba=ext.lba_start, sector_size=args.sector_size
                )
                if not logicals:
                    print("  No logical partitions found.")
                    continue
                print("  Logical partitions:")
                _print_partition_table([p for _, p in logicals], args.sector_size, prefix="  ")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
