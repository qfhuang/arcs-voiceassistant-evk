#!/usr/bin/env python3
"""Create a trimmed flash image from an MBR+FAT disk image.

Goal:
- Keep partition table declaring the full partition size (fixed).
- Produce a smaller file that contains only the sectors that must be written so
  the filesystem mounts correctly and all existing files are readable.

This works well for FAT12/FAT16/FAT32 where unwritten *data region* sectors can be
left as-is on the target (they are treated as free clusters in the FAT).

IMPORTANT:
- The trimmed output is NOT suitable for loop-mounting on the host because the
  declared partition extends beyond file EOF.
- Use the original full image for host-side verification.

Usage:
  ./trim_fat_image_for_flash.py --in full.bin --out full.trim.bin

Exit codes:
  0 success
  2 invalid input
  3 unsupported FS
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
from dataclasses import dataclass
from typing import BinaryIO, Optional, Tuple


SECTOR_SIZE = 512
MBR_SIG = b"\x55\xAA"


@dataclass(frozen=True)
class MbrPartition:
    lba_start: int
    sectors: int
    ptype: int


def read_exact(f: BinaryIO, size: int) -> bytes:
    data = f.read(size)
    if len(data) != size:
        raise EOFError(f"Unexpected EOF: need {size}, got {len(data)}")
    return data


def parse_mbr_partition1(f: BinaryIO) -> MbrPartition:
    f.seek(0)
    mbr = read_exact(f, SECTOR_SIZE)
    if mbr[510:512] != MBR_SIG:
        raise ValueError("Not an MBR image (missing 0x55AA at sector0)")

    entry = mbr[446 : 446 + 16]
    ptype = entry[4]
    lba_start, sectors = struct.unpack_from("<II", entry, 8)
    if ptype == 0 or lba_start == 0 or sectors == 0:
        raise ValueError("Partition1 is empty")
    return MbrPartition(lba_start=lba_start, sectors=sectors, ptype=ptype)


def try_parse_raw_fat_boot(f: BinaryIO) -> Tuple[bytes, FatBpb, str]:
    """If sector0 looks like a FAT boot sector, return (boot, bpb, variant)."""
    f.seek(0)
    boot = read_exact(f, SECTOR_SIZE)
    bpb = parse_bpb(boot)
    variant = detect_fat_variant(boot, bpb)
    if variant not in ("FAT12", "FAT16", "FAT32"):
        raise ValueError(f"Unsupported FAT variant: {variant}")
    return boot, bpb, variant


@dataclass(frozen=True)
class FatBpb:
    bytes_per_sector: int
    sectors_per_cluster: int
    reserved_sectors: int
    num_fats: int
    root_entry_count: int
    total_sectors_16: int
    media: int
    fat_size_16: int
    sectors_per_track: int
    num_heads: int
    hidden_sectors: int
    total_sectors_32: int


def parse_bpb(sec: bytes) -> FatBpb:
    if len(sec) < SECTOR_SIZE:
        raise ValueError("Boot sector too short")

    bytes_per_sector = sec[11] | (sec[12] << 8)
    spc = sec[13]
    reserved = sec[14] | (sec[15] << 8)
    nfats = sec[16]
    root_entries = sec[17] | (sec[18] << 8)
    tot16 = sec[19] | (sec[20] << 8)
    media = sec[21]
    fatsz16 = sec[22] | (sec[23] << 8)
    spt = sec[24] | (sec[25] << 8)
    heads = sec[26] | (sec[27] << 8)
    hidden = struct.unpack_from("<I", sec, 28)[0]
    tot32 = struct.unpack_from("<I", sec, 32)[0]

    return FatBpb(
        bytes_per_sector=bytes_per_sector,
        sectors_per_cluster=spc,
        reserved_sectors=reserved,
        num_fats=nfats,
        root_entry_count=root_entries,
        total_sectors_16=tot16,
        media=media,
        fat_size_16=fatsz16,
        sectors_per_track=spt,
        num_heads=heads,
        hidden_sectors=hidden,
        total_sectors_32=tot32,
    )


def is_power_of_two(v: int) -> bool:
    return v > 0 and (v & (v - 1)) == 0


def detect_fat_variant(sec: bytes, bpb: FatBpb) -> str:
    # Validate key BPB fields
    if bpb.bytes_per_sector not in (512, 1024, 2048, 4096):
        raise ValueError("Invalid BPB bytes/sector")
    if not is_power_of_two(bpb.sectors_per_cluster) or bpb.sectors_per_cluster > 128:
        raise ValueError("Invalid BPB sectors/cluster")
    if bpb.reserved_sectors == 0 or bpb.num_fats not in (1, 2):
        raise ValueError("Invalid BPB reserved/fats")

    # FAT32 fields
    fatsz32 = struct.unpack_from("<I", sec, 36)[0]
    root_cluster = struct.unpack_from("<I", sec, 44)[0]

    # Compute derived values to determine FAT type
    total_sectors = bpb.total_sectors_16 or bpb.total_sectors_32
    if total_sectors == 0:
        raise ValueError("Invalid BPB total sectors")

    fat_sectors = bpb.fat_size_16 or fatsz32
    if fat_sectors == 0:
        raise ValueError("Invalid BPB FAT size")

    root_dir_sectors = ((bpb.root_entry_count * 32) + (bpb.bytes_per_sector - 1)) // bpb.bytes_per_sector
    data_sectors = total_sectors - (bpb.reserved_sectors + bpb.num_fats * fat_sectors + root_dir_sectors)
    if data_sectors <= 0:
        raise ValueError("Invalid BPB data sectors")

    cluster_count = data_sectors // bpb.sectors_per_cluster

    if cluster_count < 4085:
        return "FAT12"
    if cluster_count < 65525:
        return "FAT16"

    # FAT32 should have root_cluster >= 2
    if root_cluster < 2:
        # Still treat as FAT32, but warn.
        return "FAT32"
    return "FAT32"


def fat_layout(part_lba_start: int, sec: bytes, bpb: FatBpb, variant: str) -> Tuple[int, int, int, int]:
    """Return (fat_lba_start, fat_lba_end_excl, data_lba_start, total_sectors_in_fs)."""
    total_sectors = bpb.total_sectors_16 or bpb.total_sectors_32
    fatsz32 = struct.unpack_from("<I", sec, 36)[0]
    fat_sectors = bpb.fat_size_16 or fatsz32

    root_dir_sectors = ((bpb.root_entry_count * 32) + (bpb.bytes_per_sector - 1)) // bpb.bytes_per_sector

    fat_lba_start = part_lba_start + bpb.reserved_sectors
    fat_lba_end_excl = fat_lba_start + bpb.num_fats * fat_sectors

    data_lba_start = fat_lba_end_excl + root_dir_sectors

    return fat_lba_start, fat_lba_end_excl, data_lba_start, total_sectors


def read_fat_table(f: BinaryIO, fat_lba_start: int, fat_sectors: int) -> bytes:
    f.seek(fat_lba_start * SECTOR_SIZE)
    return read_exact(f, fat_sectors * SECTOR_SIZE)


def highest_used_cluster(fat: bytes, variant: str) -> int:
    """Return highest cluster index that appears allocated (non-zero), or 0 if none."""
    if variant == "FAT12":
        # FAT12 entries are 12-bit packed. Clusters start at 2.
        max_cluster = ((len(fat) * 2) // 3) - 1
        hi = 0
        for cl in range(max_cluster, 1, -1):
            pos = (cl * 3) // 2
            if pos + 1 >= len(fat):
                continue
            if cl & 1:
                val = ((fat[pos] >> 4) | (fat[pos + 1] << 4)) & 0x0FFF
            else:
                val = (fat[pos] | ((fat[pos + 1] & 0x0F) << 8)) & 0x0FFF
            # free=0x000
            if val != 0x000:
                hi = cl
                break
        return hi

    if variant == "FAT16":
        # FAT16 entries are 2 bytes. Clusters start at 2.
        max_cluster = (len(fat) // 2) - 1
        hi = 0
        for cl in range(max_cluster, 1, -1):
            val = fat[cl * 2] | (fat[cl * 2 + 1] << 8)
            # free=0x0000, bad=0xFFF7, eoc>=0xFFF8
            if val != 0x0000:
                hi = cl
                break
        return hi

    if variant == "FAT32":
        # FAT32 entries are 4 bytes, top 4 bits reserved.
        max_cluster = (len(fat) // 4) - 1
        hi = 0
        for cl in range(max_cluster, 1, -1):
            val = struct.unpack_from("<I", fat, cl * 4)[0] & 0x0FFFFFFF
            if val != 0x0000000:
                hi = cl
                break
        return hi

    raise ValueError(f"Unsupported FAT variant for trimming: {variant}")


def main(argv: Optional[list[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="从 MBR+FAT 镜像生成烧录用裁剪文件")
    ap.add_argument("--in", dest="in_path", required=True, help="完整镜像输入（含 MBR）")
    ap.add_argument("--out", dest="out_path", required=True, help="裁剪后的输出文件")
    ap.add_argument(
        "--partition",
        type=int,
        default=1,
        help="只支持分区 1（默认 1）",
    )
    ap.add_argument(
        "--keep-tail-mib",
        type=int,
        default=0,
        help="额外保留尾部空间（MiB），用于给后续写入预留（默认 0）",
    )

    args = ap.parse_args(argv)

    if args.partition != 1:
        print("[ERROR] 当前仅支持 partition=1", file=sys.stderr)
        return 2

    if args.keep_tail_mib < 0:
        print("[ERROR] keep-tail-mib must be >= 0", file=sys.stderr)
        return 2

    in_path = args.in_path
    out_path = args.out_path

    if not os.path.exists(in_path):
        print(f"[ERROR] input not found: {in_path}", file=sys.stderr)
        return 2

    in_size = os.path.getsize(in_path)
    if in_size < SECTOR_SIZE:
        print("[ERROR] input too small", file=sys.stderr)
        return 2

    with open(in_path, "rb") as f:
        # Prefer MBR partition1; if absent, fall back to raw FAT image.
        part_lba_start = 0
        part_sectors_declared = 0
        part_type = 0

        try:
            part1 = parse_mbr_partition1(f)
            part_lba_start = part1.lba_start
            part_sectors_declared = part1.sectors
            part_type = part1.ptype
        except ValueError:
            part1 = None

        if part1 is not None:
            f.seek(part_lba_start * SECTOR_SIZE)
            boot = read_exact(f, SECTOR_SIZE)
            bpb = parse_bpb(boot)
            try:
                variant = detect_fat_variant(boot, bpb)
            except ValueError as e:
                print(f"[ERROR] Not a valid FAT BPB at partition1 start: {e}", file=sys.stderr)
                return 3
        else:
            try:
                boot, bpb, variant = try_parse_raw_fat_boot(f)
            except ValueError as e:
                print(f"[ERROR] Input is neither MBR+FAT nor raw FAT image: {e}", file=sys.stderr)
                return 3

        fatsz32 = struct.unpack_from("<I", boot, 36)[0]
        fat_sectors = bpb.fat_size_16 or fatsz32

        fat_lba_start, fat_lba_end_excl, data_lba_start, total_sectors_fs = fat_layout(
            part_lba_start, boot, bpb, variant
        )

        fat = read_fat_table(f, fat_lba_start, fat_sectors)
        hi_cluster = highest_used_cluster(fat, variant)

        # Required end LBA (exclusive) from disk LBA0.
        required_end_lba = fat_lba_end_excl

        if hi_cluster >= 2:
            # Data cluster LBA end
            cluster_index = hi_cluster - 2
            data_end_lba = data_lba_start + (cluster_index + 1) * bpb.sectors_per_cluster
            if data_end_lba > required_end_lba:
                required_end_lba = data_end_lba

        # Add optional tail
        required_end_lba += (args.keep_tail_mib * 1024 * 1024) // SECTOR_SIZE

        # Always keep at least MBR sector0
        if required_end_lba < 1:
            required_end_lba = 1

        required_bytes = required_end_lba * SECTOR_SIZE
        if required_bytes > in_size:
            # Full file might already be smaller; clamp.
            required_bytes = in_size

        print(f"Input : {in_path} ({in_size} bytes)")
        print(f"FS    : {variant}, bytes/sector={bpb.bytes_per_sector}, spc={bpb.sectors_per_cluster}")
        if part1 is not None:
            print(f"Part1 : startLBA={part_lba_start}, sectors={part_sectors_declared}, type=0x{part_type:02x}")
        else:
            print("Part1 : (raw FAT image, no MBR)")
        print(f"FAT   : lba=[{fat_lba_start}, {fat_lba_end_excl}) sectors={fat_sectors} (single FAT)")
        print(f"Data  : lba_start={data_lba_start}")
        print(f"Used  : highest_cluster={hi_cluster}")
        print(f"Flash : keep_bytes={required_bytes} (~{required_bytes / 1024 / 1024:.3f} MiB)")

        # Copy first required_bytes
        os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
        with open(out_path, "wb") as out:
            f.seek(0)
            remaining = required_bytes
            buf = 1024 * 1024
            while remaining > 0:
                chunk = f.read(min(buf, remaining))
                if not chunk:
                    break
                out.write(chunk)
                remaining -= len(chunk)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
