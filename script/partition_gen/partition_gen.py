#!/usr/bin/env python3
"""CLI entry: YAML partition table → C/CMake/pack/flash/report artifacts."""
import argparse
import sys
from pathlib import Path

# When invoked as a script, ensure package imports work.
sys.path.insert(0, str(Path(__file__).parent))

from schema import FileSizeResolutionError, load, resolve_file_sizes, resolve_offsets
from validate import validate, ValidationError
from generators.c_header import render_c_header
from generators.c_source import render_c_source
from generators.cmake import render_cmake
from generators.pack_config import render_pack_config, packable_storages
from generators.flash_script import render_flash_script
from generators.report import render_report
from generators.linker import render_linker_script


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="PDK partition table generator")
    parser.add_argument("--input", required=True, help="path to partitions.yaml")
    parser.add_argument("--outdir", required=True, help="output directory")
    parser.add_argument(
        "--flash-base", type=lambda v: int(v, 0), default=0x30000000,
        help="Flash XIP base address for linker script (default 0x30000000)",
    )
    parser.add_argument(
        "--build-dir", default="build",
        help="firmware build output dir (default: build)",
    )
    parser.add_argument(
        "--stage-dir", default=None,
        help="staging dir where partition binaries live; used as the source "
             "for flash.sh (adb push) and as base_dir in pack_config_*.json. "
             "Defaults to --build-dir.",
    )
    args = parser.parse_args(argv)
    stage_dir = args.stage_dir or args.build_dir

    t = load(args.input)
    resolve_offsets(t)

    try:
        resolve_file_sizes(t, stage_dir)
        validate(t)
    except (ValidationError, FileSizeResolutionError) as e:
        print(f"validation failed: {e}", file=sys.stderr)
        return 2

    outdir = Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)

    packed = packable_storages(t)
    (outdir / "partitions_gen.h").write_text(render_c_header(t), encoding="utf-8")
    (outdir / "partitions_gen.c").write_text(render_c_source(t), encoding="utf-8")
    (outdir / "partitions_gen.cmake").write_text(
        render_cmake(t, packed_storages=packed), encoding="utf-8"
    )
    (outdir / "partitions_report.txt").write_text(render_report(t), encoding="utf-8")
    (outdir / "partitions_gen.ld").write_text(
        render_linker_script(t, flash_base=args.flash_base), encoding="utf-8"
    )
    # Per-storage pack_config_<storage>.json for storages that have packable
    # partitions. bin_packer.py consumes these to produce <app>-<storage>-all.bin.
    for sname in packed:
        (outdir / f"pack_config_{sname}.json").write_text(
            render_pack_config(t, storage=sname, build_dir=stage_dir), encoding="utf-8"
        )
    (outdir / "flash.sh").write_text(
        render_flash_script(t, build_dir=stage_dir), encoding="utf-8"
    )
    print(f"generated {len(t.partitions)} partitions for {t.app} -> {outdir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
