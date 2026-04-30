#!/usr/bin/env python3
"""生成固定偏移布局的 eMMC 镜像（Python 版本）。

默认布局：
    0x00000000 : 512B    MBR（分区信息）
    0x00000200 : 自定义原始数据区域（p1 之前的 gap）
    0x40000000 : 分区 #1（FAT32），大小 4GiB

两种模式：
    --split : 生成 mbr.bin + custom.bin + fat_p1.bin，分别按偏移烧录
    --disk  : 生成单个完整磁盘镜像（稀疏文件），并在指定偏移处格式化 FAT
    --raw   : 仅生成 FAT 镜像（不包含 MBR/分区表）

可选：
    --flash-trim : 在 split/raw 模式下生成裁剪后的 *.trim.bin，用于更快烧录

本脚本通过以下工具避免 sudo：
    - mkfs.vfat：格式化 FAT（12/16/32）
    - mtools（mcopy）：向 FAT 镜像中拷贝文件/目录
    - mkfs.vfat --offset=<start_lba>：用于 --disk 模式偏移格式化

依赖：
    - python3
    - dosfstools（mkfs.vfat）
    - mtools（mcopy）
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path


SECTOR_SIZE = 512


def log(msg: str) -> None:
    print(f"[layout] {msg}")


def die(msg: str) -> None:
    print(f"[layout][错误] {msg}", file=sys.stderr)
    raise SystemExit(1)


def parse_int(s: str) -> int:
    return int(s, 0)


def require_tool(name: str) -> str:
    path = shutil.which(name)
    if not path:
        die(f"未找到工具：{name}")
    return path


def run(cmd: list[str]) -> None:
    subprocess.run(cmd, check=True)


def write_file_at(dst_path: Path, offset: int, src_path: Path) -> None:
    with src_path.open("rb") as src, dst_path.open("r+b") as dst:
        dst.seek(offset)
        shutil.copyfileobj(src, dst, length=1024 * 1024)


def mcopy_into(image_spec: str, copy_list: list[str]) -> None:
    if not copy_list:
        return

    missing: list[str] = [p for p in copy_list if not Path(p).exists()]
    if missing:
        die(
            "拷贝源不存在："
            + ", ".join(missing)
            + "。注意：-c/--copy 路径相对于当前工作目录（$PWD）。"
        )

    for p in copy_list:
        src = Path(p)
        if src.is_dir():
            # 目录：拷贝目录下的所有内容（不包含目录本身）
            children = sorted(src.iterdir())
            if not children:
                log(f"  - {p} (空目录，跳过)")
                continue
            for child in children:
                log(f"  - {child}")
                run(["mcopy", "-i", image_spec, "-s", str(child), "::/"])
        else:
            # 文件：直接拷贝
            log(f"  - {p}")
            run(["mcopy", "-i", image_spec, "-s", p, "::/"])


def mkfs_fat_on_file(image_path: Path, label: str, fat_type: str) -> None:
    cmd = ["mkfs.vfat", "-n", label]
    if fat_type in ("16", "32"):
        cmd.extend(["-F", fat_type])
    cmd.append(str(image_path))
    run(cmd)


def mkfs_fat_inside_disk(disk_path: Path, label: str, start_lba: int, fat_type: str) -> None:
    # 在磁盘镜像中从 start_lba 扇区开始格式化 FAT 文件系统。
    # dosfstools 使用 --offset=SECTOR（部分版本不接受 '-o'）。
    cmd = ["mkfs.vfat", "-n", label]
    if fat_type in ("16", "32"):
        cmd.extend(["-F", fat_type])
    cmd.extend([f"--offset={start_lba}", str(disk_path)])
    run(cmd)


def build_fat_image(
    fat_out: Path,
    fat_size_bytes: int,
    label: str,
    fat_type: str,
    copy_list: list[str],
) -> str:
    """创建 FAT 镜像文件、格式化并拷贝内容；返回实际使用的 fat_type。"""
    fat_out.parent.mkdir(parents=True, exist_ok=True)
    log(f"创建 FAT 镜像：{fat_out}（{fat_size_bytes // (1024 * 1024)}MiB，fat-type={fat_type}）")
    with fat_out.open("wb") as f:
        f.truncate(fat_size_bytes)

    actual = fat_type
    try:
        mkfs_fat_on_file(fat_out, label, actual)
    except subprocess.CalledProcessError:
        if actual == "16":
            log("警告：当前容量无法强制 FAT16，自动回退为 FAT 自动模式（通常为 FAT12）")
            actual = "auto"
            mkfs_fat_on_file(fat_out, label, actual)
        else:
            raise

    if copy_list:
        log(f"向 FAT 镜像拷贝 {len(copy_list)} 个条目（通过 mcopy）...")
        mcopy_into(str(fat_out), copy_list)

    return actual


def run_flash_trim(script_dir: Path, fat_out: Path, flash_out: str, keep_tail_mb: int) -> None:
    flash_out = flash_out or (str(fat_out) + ".trim.bin")
    log(f"生成裁剪烧录镜像：{flash_out}")
    run(
        [
            sys.executable,
            str(script_dir / "trim_fat_image_for_flash.py"),
            "--in", str(fat_out),
            "--out", flash_out,
            "--keep-tail-mib", str(keep_tail_mb),
        ]
    )
    log("注意：裁剪烧录镜像不适合在主机侧 loop-mount")


def main() -> int:
    script_dir = Path(__file__).resolve().parent
    out_dir_default = script_dir / "image"

    ap = argparse.ArgumentParser(description="生成固定偏移布局的 eMMC 镜像（Python）")

    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--split", action="store_true", help="生成 mbr + custom + fat 分区镜像（默认）")
    mode.add_argument("--disk", action="store_true", help="生成单个完整磁盘镜像")
    mode.add_argument("--raw", action="store_true", help="仅生成 FAT 镜像（不包含 MBR/分区表）")

    ap.add_argument("--custom-offset", default="0x200", help="自定义数据偏移（字节），默认：0x200")
    ap.add_argument("--fat-offset", default="0x40000000", help="FAT32 分区偏移（字节），默认：0x40000000")
    ap.add_argument("--fat-size-mib", type=int, default=4096, help="FAT 分区大小（MiB），默认：4096")
    ap.add_argument("--fat-size-kib", type=int, default=None, help="FAT 分区大小（KiB），优先级最高")
    ap.add_argument("--fat-size-gib", type=int, default=None, help="FAT 分区大小（GiB）")
    ap.add_argument(
        "--fat-type",
        choices=["auto", "16", "32"],
        default="32",
        help="FAT 类型：auto(自动)/16/32，默认：32",
    )

    ap.add_argument("--custom-in", help="写入自定义偏移的原始文件（可选）")
    ap.add_argument("-c", "--copy", action="append", default=[], help="拷贝到 FAT32 的文件/目录（可重复指定）")

    ap.add_argument("--flash-trim", action="store_true", help="为 FAT 分区生成裁剪烧录镜像（仅 split/raw 模式）")
    ap.add_argument(
        "--flash-out",
        default="",
        help="裁剪烧录镜像输出路径（默认：<fat-out>.trim.bin）",
    )
    ap.add_argument(
        "--flash-keep-tail-mb",
        type=int,
        default=0,
        help="裁剪镜像额外保留尾部空间（MiB），默认：0",
    )

    ap.add_argument("--mbr-out", default=str(out_dir_default / "emmc_mbr.bin"), help="MBR 输出路径（512B）")
    ap.add_argument("--custom-out", default=str(out_dir_default / "emmc_custom_data.bin"), help="自定义数据输出路径")
    ap.add_argument("--fat-out", default=str(out_dir_default / "emmc_p1_fat32.bin"), help="FAT 分区镜像输出路径")
    ap.add_argument("--disk-out", default=str(out_dir_default / "emmc_full.img"), help="完整磁盘镜像输出路径")

    ap.add_argument("--label", default="DISK_FAT32", help="FAT 卷标")

    args = ap.parse_args()

    # 默认模式为 split
    raw_mode = args.raw
    split_mode = args.split or (not args.disk and not args.raw)

    require_tool("mkfs.vfat")
    require_tool("mcopy")
    if args.flash_trim:
        trim_script = script_dir / "trim_fat_image_for_flash.py"
        if not trim_script.exists():
            die(f"未找到裁剪脚本：{trim_script}")
        if args.flash_keep_tail_mb < 0:
            die("--flash-keep-tail-mb 必须 >= 0")

    custom_offset = 0
    fat_offset = 0
    if not raw_mode:
        custom_offset = parse_int(args.custom_offset)
        fat_offset = parse_int(args.fat_offset)

        if custom_offset % SECTOR_SIZE != 0:
            die("custom-offset 必须 512 字节对齐")
        if fat_offset % SECTOR_SIZE != 0:
            die("fat-offset 必须 512 字节对齐")
        if custom_offset < SECTOR_SIZE:
            die("custom-offset 必须 >= 512")
        if fat_offset <= custom_offset:
            die("fat-offset 必须 > custom-offset")

    fat_size_bytes = 0
    if args.fat_size_kib is not None:
        fat_size_bytes = args.fat_size_kib * 1024
    elif args.fat_size_gib is not None:
        fat_size_bytes = args.fat_size_gib * 1024 * 1024 * 1024
    elif args.fat_size_mib is not None:
        fat_size_bytes = args.fat_size_mib * 1024 * 1024
    else:
        die("必须指定 --fat-size-kib、--fat-size-mib、--fat-size-gib 其中之一")

    if fat_size_bytes <= 0:
        die("FAT 分区大小必须大于 0")

    if fat_size_bytes % SECTOR_SIZE != 0:
        die("fat-size 必须 512 字节对齐")

    fat_start_lba = 0
    fat_sectors = fat_size_bytes // SECTOR_SIZE
    custom_max_bytes = 0
    custom_in: Path | None = Path(args.custom_in).resolve() if args.custom_in else None
    mbr_bytes: bytes | None = None
    mbr_out = Path(args.mbr_out)

    if raw_mode:
        if custom_in is not None:
            die("--raw 模式不支持 --custom-in")

        if args.fat_type == "16" and fat_size_bytes < 2 * 1024 * 1024:
            log("提示：镜像较小，mkfs.vfat 可能仍回退为 FAT12。已由 trim 脚本兼容。")

        log("模式：raw（仅 FAT 镜像，不包含 MBR/分区表）")
        fat_out = Path(args.fat_out)
        actual_fat_type = build_fat_image(fat_out, fat_size_bytes, args.label, args.fat_type, args.copy)

        if args.flash_trim:
            run_flash_trim(script_dir, fat_out, args.flash_out, args.flash_keep_tail_mb)

        log(f"完成。FAT 镜像：{fat_out}（实际 fat-type={actual_fat_type}）")
        return 0

    fat_start_lba = fat_offset // SECTOR_SIZE
    custom_max_bytes = fat_offset - custom_offset

    log("镜像布局：")
    log(f"  MBR         : 0x0 (512B) -> {args.mbr_out}")
    log(f"  Custom data : offset=0x{custom_offset:x}, max={custom_max_bytes} 字节")
    log(
        f"  FAT32 P1    : offset=0x{fat_offset:x}, startLBA={fat_start_lba}, sectors={fat_sectors} ({fat_size_bytes // (1024 * 1024)}MiB)"
    )

    if custom_in is not None:
        if not custom_in.is_file():
            die(f"custom-in 文件不存在：{custom_in}")
        custom_in_size = custom_in.stat().st_size
        if custom_in_size > custom_max_bytes:
            die(
                f"custom-in 过大（{custom_in_size} 字节）> gap（{custom_max_bytes} 字节）。"
                "请调整 fat-offset 或缩小 custom 数据。"
            )

    # 生成 MBR 扇区
    try:
        from gen_disk_mbr import build_mbr_one_partition  # type: ignore
    except Exception as e:
        die(f"导入 gen_disk_mbr.py 失败：{e}")

    mbr_bytes = build_mbr_one_partition(
        part_start_lba=fat_start_lba,
        part_sectors=fat_sectors,
        part_type=0x0C,
        bootable=False,
        disk_signature=0,
    )

    mbr_out.parent.mkdir(parents=True, exist_ok=True)
    mbr_out.write_bytes(mbr_bytes)
    if mbr_out.stat().st_size != 512:
        die("MBR 输出大小不是 512 字节")

    if split_mode:
        log("模式：split（mbr + custom + fat 分区镜像）")

        if custom_in is not None:
            custom_out = Path(args.custom_out)
            custom_out.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(custom_in, custom_out)
            log(f"  custom-in 大小：{custom_out.stat().st_size} 字节（烧录偏移 {args.custom_offset}）")
        else:
            log("未提供 --custom-in，跳过 custom 镜像生成。")

        fat_out = Path(args.fat_out)
        actual_fat_type = build_fat_image(fat_out, fat_size_bytes, args.label, args.fat_type, args.copy)

        if args.flash_trim:
            run_flash_trim(script_dir, fat_out, args.flash_out, args.flash_keep_tail_mb)

        log(f"完成（实际 fat-type={actual_fat_type}）。建议烧录顺序：")
        log(f"  - 在偏移 0x0 烧录 {mbr_out}")
        if custom_in is not None:
            log(f"  - 在偏移 {args.custom_offset} 烧录 {Path(args.custom_out)}")
        log(f"  - 在偏移 {args.fat_offset} 烧录 {fat_out}")

    else:
        log("模式：disk（单个完整磁盘镜像）")

        if args.flash_trim:
            die("--flash-trim 仅支持 --split 或 --raw 模式（用于裁剪 FAT 分区镜像）")

        disk_out = Path(args.disk_out)
        disk_out.parent.mkdir(parents=True, exist_ok=True)

        disk_size_bytes = fat_offset + fat_size_bytes
        log(f"创建磁盘镜像：{disk_out}（大小={disk_size_bytes} 字节）")
        with disk_out.open("wb") as f:
            f.truncate(disk_size_bytes)

        log("写入 MBR 到磁盘镜像")
        with disk_out.open("r+b") as f:
            f.seek(0)
            f.write(mbr_bytes)

        if custom_in is not None:
            log(f"写入 custom 数据到磁盘镜像偏移 {args.custom_offset}")
            write_file_at(disk_out, custom_offset, custom_in)

        log(f"将分区 #1 格式化为 FAT{args.fat_type if args.fat_type != 'auto' else '（自动）'}（在偏移处原位格式化）")
        try:
            mkfs_fat_inside_disk(disk_out, args.label, fat_start_lba, args.fat_type)
        except subprocess.CalledProcessError as e:
            die(
                "--disk 模式下 mkfs.vfat 失败（偏移格式化）。"
                "可尝试使用 --split 模式，或升级 dosfstools。\n"
                f"失败命令：{e}"
            )

        if args.copy:
            log(f"向 FAT 分区拷贝 {len(args.copy)} 个条目（通过 mcopy）...")
            image_spec = f"{disk_out}@@{fat_offset}"
            mcopy_into(image_spec, args.copy)

        log(f"完成。完整磁盘镜像：{disk_out}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
