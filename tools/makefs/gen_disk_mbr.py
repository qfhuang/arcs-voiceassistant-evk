#!/usr/bin/env python3
"""Generate a minimal MBR (DOS) sector with one partition entry.

This is intended for flashing workflows where you want to burn the first 512 bytes
independently, while the partition payload is flashed at its own offset.

MBR format:
- 446 bytes: boot code (zeros)
- 64 bytes: 4 partition entries
- 2 bytes : 0x55AA signature

Partition entry fields:
status(1), chs_first(3), type(1), chs_last(3), lba_start(4 LE), sectors(4 LE)

We set CHS to 0xFE/0xFF/0xFF (common LBA placeholder).
"""

from __future__ import annotations

import argparse
import os
import struct


def _parse_u32(s: str) -> int:
    # Accept decimal or 0x-prefixed hex
    v = int(s, 0)
    if not (0 <= v <= 0xFFFFFFFF):
        raise argparse.ArgumentTypeError(f"out of range u32: {s}")
    return v


def _parse_u8(s: str) -> int:
    v = int(s, 0)
    if not (0 <= v <= 0xFF):
        raise argparse.ArgumentTypeError(f"out of range u8: {s}")
    return v


def build_mbr_one_partition(
    part_start_lba: int,
    part_sectors: int,
    part_type: int,
    bootable: bool,
    disk_signature: int,
) -> bytes:
    mbr = bytearray(512)

    # Optional disk signature at 0x1B8 (4 bytes) + 2 bytes usually zero
    struct.pack_into("<I", mbr, 0x1B8, disk_signature)

    entry_off = 0x1BE
    status = 0x80 if bootable else 0x00

    chs_placeholder = bytes([0xFE, 0xFF, 0xFF])
    entry = bytearray(16)
    entry[0] = status
    entry[1:4] = chs_placeholder
    entry[4] = part_type
    entry[5:8] = chs_placeholder
    struct.pack_into("<I", entry, 8, part_start_lba)
    struct.pack_into("<I", entry, 12, part_sectors)

    mbr[entry_off : entry_off + 16] = entry

    # Signature
    mbr[510] = 0x55
    mbr[511] = 0xAA
    return bytes(mbr)


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate a minimal 512B MBR with one partition entry")
    ap.add_argument("--out", required=True, help="Output MBR file path (512 bytes)")
    ap.add_argument("--part-start-lba", required=True, type=_parse_u32, help="Partition start LBA (sectors)")
    ap.add_argument("--part-sectors", required=True, type=_parse_u32, help="Partition size in sectors")
    ap.add_argument("--type", default="0x0c", type=_parse_u8, help="Partition type (default: 0x0c FAT32 LBA)")
    ap.add_argument("--bootable", action="store_true", help="Set bootable flag (0x80) in partition entry")
    ap.add_argument(
        "--disk-signature",
        default="0",
        type=_parse_u32,
        help="Optional disk signature at 0x1B8 (default: 0)",
    )

    args = ap.parse_args()

    mbr = build_mbr_one_partition(
        part_start_lba=args.part_start_lba,
        part_sectors=args.part_sectors,
        part_type=args.type,
        bootable=args.bootable,
        disk_signature=args.disk_signature,
    )

    os.makedirs(os.path.dirname(os.path.abspath(args.out)) or ".", exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(mbr)

    if os.path.getsize(args.out) != 512:
        raise RuntimeError("MBR output is not 512 bytes")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
