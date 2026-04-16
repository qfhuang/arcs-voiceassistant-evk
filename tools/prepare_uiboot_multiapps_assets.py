#!/usr/bin/env python3

import argparse
import shutil
from pathlib import Path


def copy_file(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Prepare stable filenames for EVB ui_boot multiapp packaging."
    )
    parser.add_argument("--ui-boot-bin", required=True)
    parser.add_argument("--single-cp-bin", required=True)
    parser.add_argument("--dual-cp-bin", required=True)
    parser.add_argument("--dual-algo-bin", required=True)
    parser.add_argument("--resource-root", required=True)
    parser.add_argument("--assets-root", required=True)
    parser.add_argument("--boot-out-root", required=True)
    args = parser.parse_args()

    assets_root = Path(args.assets_root).resolve()
    boot_out_root = Path(args.boot_out_root).resolve()
    ui_boot_bin = Path(args.ui_boot_bin).resolve()

    copy_file(ui_boot_bin, boot_out_root / "arcs-evb" / "boot.bin")
    copy_file(ui_boot_bin, boot_out_root / "arcs-evb_double_mic" / "boot.bin")

    copy_file(Path(args.single_cp_bin).resolve(), assets_root / "arcs-evb-single" / "cp.bin")
    copy_file(Path(args.dual_cp_bin).resolve(), assets_root / "arcs-evb-dual" / "cp.bin")
    copy_file(Path(args.dual_algo_bin).resolve(), assets_root / "arcs-evb-dual" / "algo.bin")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
