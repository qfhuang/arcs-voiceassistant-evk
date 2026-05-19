#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
bin_packer.py - 多分区 bin 文件打包工具

将多个 bin 文件按照配置文件中定义的地址偏移，合并生成一个完整的 bin 文件。
空白区域填充 0xFF（与 Flash 擦除后的默认值一致）。

配置文件格式 (JSON):
{
    "base_dir": ".",                       // 可选, 文件路径基准目录 (相对于配置文件所在目录)
    "output": "firmware-all.bin",          // 可选, 输出文件名 (默认生成在配置文件同目录)
    "fill": "0xFF",                        // 可选, 填充字节, 默认 0xFF
    "partitions": [
        { "file": "boot.bin",       "address": "0x000000", "size": "0x040000", "desc": "BOOT固件" },
        { "file": "ap.bin",         "address": "0x040000", "size": "0x0C0000", "desc": "AP固件" },
        { "file": "tone.bin",       "address": "0x100000", "size": "0x100000", "desc": "提示音" },
        { "file": "algo/algo.bin",  "address": "0x200000", "size": "0x2D0000", "desc": "算法模型" },
        { "file": "algo/wrap.json", "address": "0x4d0000", "size": "0x330000", "desc": "算法配置" },
        { "file": "cp.bin",         "address": "0x800000", "size": "0x500000", "desc": "CP固件" }
    ]
}

用法:
    python3 script/bin_packer.py <config.json> [-o output.bin] [-v] [--dry-run]
    python3 script/bin_packer.py --gen-config <res_dir> [-o <config.json>]
"""

import argparse
import json
import os
import sys
import io

# Force UTF-8 encoding for stdout to handle Chinese characters
if sys.version_info[0] >= 3:
    sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding='utf-8', errors='replace')
    sys.stderr = io.TextIOWrapper(sys.stderr.buffer, encoding='utf-8', errors='replace')


def parse_int(value):
    """解析整数，支持 0x 十六进制格式"""
    if isinstance(value, int):
        return value
    value = str(value).strip()
    if value.lower().startswith("0x"):
        return int(value, 16)
    return int(value)


def format_size(size):
    """格式化文件大小"""
    if size >= 1024 * 1024:
        return f"{size / 1024 / 1024:.2f} MB"
    elif size >= 1024:
        return f"{size / 1024:.1f} KB"
    return f"{size} B"


def format_usage(file_size, partition_size):
    """格式化分区使用率"""
    if not partition_size:
        return "N/A"
    return f"{file_size * 100 / partition_size:.2f}%"


def load_config(config_path):
    """加载并校验配置文件"""
    with open(config_path, "r", encoding="utf-8") as f:
        config = json.load(f)

    if "partitions" not in config or not config["partitions"]:
        raise ValueError("配置文件中缺少 'partitions' 字段或为空")

    # 配置文件所在目录作为路径解析基准
    config["_config_dir"] = os.path.dirname(os.path.abspath(config_path))

    for part in config["partitions"]:
        if "file" not in part or "address" not in part:
            raise ValueError(f"分区配置缺少 'file' 或 'address': {part}")
        part["address_int"] = parse_int(part["address"])
        if part.get("size") is not None:
            part["size_int"] = parse_int(part["size"])

    config["partitions"].sort(key=lambda p: p["address_int"])
    return config


def resolve_file_path(config, filename):
    """解析文件的实际路径: base_dir 相对于配置文件所在目录"""
    config_dir = config["_config_dir"]
    base_dir = config.get("base_dir", ".")
    return os.path.normpath(os.path.join(config_dir, base_dir, filename))


def resolve_output_path(config, cli_output=None):
    """解析输出文件路径: 默认放在配置文件同目录"""
    if cli_output:
        return os.path.abspath(cli_output)
    config_dir = config["_config_dir"]
    output_name = config.get("output", "firmware-all.bin")
    return os.path.normpath(os.path.join(config_dir, output_name))


def validate_partitions(config):
    """校验分区: 文件存在性、地址重叠"""
    partitions = config["partitions"]
    errors = []

    for i, part in enumerate(partitions):
        file_path = resolve_file_path(config, part["file"])
        next_part = partitions[i + 1] if i + 1 < len(partitions) else None

        if not os.path.isfile(file_path):
            errors.append(f"文件不存在: {file_path}")
            continue

        file_size = os.path.getsize(file_path)
        part["_resolved_path"] = file_path
        part["_file_size"] = file_size
        part_end = part["address_int"] + file_size
        partition_size = part.get("size_int")

        # 旧版 pack_config 没有 size 字段时，用下一分区地址推导容量。
        if partition_size is None and next_part is not None:
            partition_size = next_part["address_int"] - part["address_int"]
        part["_partition_size"] = partition_size

        if partition_size is not None:
            if partition_size <= 0:
                errors.append(f"分区容量无效: '{part['file']}' size=0x{partition_size:X}")
            elif file_size > partition_size:
                errors.append(
                    f"分区超出容量: '{part['file']}' "
                    f"文件大小 {format_size(file_size)} > 分区容量 {format_size(partition_size)}"
                )

        if next_part is not None:
            if part.get("size_int") is not None:
                partition_end = part["address_int"] + part["size_int"]
                if partition_end > next_part["address_int"]:
                    errors.append(
                        f"分区容量重叠: '{part['file']}' "
                        f"(0x{part['address_int']:X}..0x{partition_end:X}) "
                        f"与 '{next_part['file']}' (0x{next_part['address_int']:X})"
                    )
            if part_end > next_part["address_int"]:
                errors.append(
                    f"分区重叠: '{part['file']}' "
                    f"(0x{part['address_int']:X}..0x{part_end:X}) "
                    f"与 '{next_part['file']}' (0x{next_part['address_int']:X})"
                )

    return errors


def pack_bin(config, output_path, verbose=False, dry_run=False):
    """执行打包"""
    fill_byte = parse_int(config.get("fill", "0xFF")) & 0xFF
    partitions = config["partitions"]

    errors = validate_partitions(config)
    if errors:
        for err in errors:
            print(f"  错误: {err}", file=sys.stderr)
        return False

    last = partitions[-1]
    total_size = last["address_int"] + last["_file_size"]
    base_addr = partitions[0]["address_int"]
    output_size = total_size - base_addr

    print(f"{'='*86}")
    print(f"  Packing partitions")
    print(f"{'='*86}")
    print(f"  {'Partition':<25} {'Address':<12} {'Size':<12} {'Usage':<9} {'Description'}")
    print(f"  {'-'*25} {'-'*12} {'-'*12} {'-'*9} {'-'*20}")
    for part in partitions:
        size_str = format_size(part["_file_size"])
        usage_str = format_usage(part["_file_size"], part.get("_partition_size"))
        desc = part.get("desc", "")
        print(f"  {part['file']:<25} 0x{part['address_int']:06X}    {size_str:<12} {usage_str:<9} {desc}")
    print(f"  {'-'*25} {'-'*12} {'-'*12} {'-'*9} {'-'*20}")
    print(f"  Base address: 0x{base_addr:06X}")
    print(f"  Output size: {format_size(output_size)}")
    print(f"  Fill byte: 0x{fill_byte:02X}")
    print(f"  Output file: {output_path}")
    print(f"{'='*86}")

    if dry_run:
        print("\n  [DRY-RUN] 未生成文件")
        return True

    out_dir = os.path.dirname(output_path)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)

    buf = bytearray([fill_byte] * output_size)
    for part in partitions:
        offset = part["address_int"] - base_addr
        with open(part["_resolved_path"], "rb") as f:
            data = f.read()
        buf[offset:offset + len(data)] = data
        if verbose:
            print(f"  写入: {part['file']} -> 0x{offset:06X} ({len(data)} bytes)")

    with open(output_path, "wb") as f:
        f.write(buf)

    print(f"\n  打包完成: {output_path} ({format_size(output_size)})")
    return True


def gen_config_from_resinfo(res_dir, output_config):
    """从 res-info.md 自动生成配置文件 (只解析第一个分区表)"""
    resinfo_path = os.path.join(res_dir, "res-info.md")
    if not os.path.isfile(resinfo_path):
        print(f"错误: 未找到 {resinfo_path}", file=sys.stderr)
        return False

    with open(resinfo_path, "r", encoding="utf-8") as f:
        lines = f.readlines()

    partitions = []
    in_table = False
    for line in lines:
        line = line.strip()
        if line.startswith("|"):
            if "---" in line or "名称" in line:
                if in_table and partitions:
                    break
                in_table = True
                continue
            if not in_table:
                continue

            cols = [c.strip() for c in line.split("|")]
            cols = [c for c in cols if c]
            if len(cols) < 2:
                continue

            name, addr = cols[0], cols[1]
            if not addr.startswith("0x"):
                continue

            desc = cols[2] if len(cols) > 2 else ""

            file_path = os.path.join(res_dir, name)
            if not os.path.isfile(file_path):
                print(f"  跳过 (文件不存在): {name}")
                continue

            partitions.append({
                "file": name,
                "address": addr,
                "desc": desc.split(",")[0].strip() if desc else ""
            })
        else:
            if in_table and partitions:
                break

    if not partitions:
        print("错误: 未从 res-info.md 解析到有效分区", file=sys.stderr)
        return False

    dir_name = os.path.basename(os.path.abspath(res_dir))
    config = {
        "base_dir": ".",
        "output": dir_name + "-all.bin",
        "fill": "0xFF",
        "partitions": partitions
    }

    # 默认输出配置文件到资源目录
    if not output_config:
        output_config = os.path.join(res_dir, "pack_config.json")

    out_dir = os.path.dirname(output_config)
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)

    with open(output_config, "w", encoding="utf-8") as f:
        json.dump(config, f, indent=4, ensure_ascii=False)

    print(f"配置文件已生成: {output_config}")
    print(f"包含 {len(partitions)} 个分区:")
    for p in partitions:
        print(f"  {p['file']:<25} @ {p['address']}")
    return True


def main():
    parser = argparse.ArgumentParser(
        description="多分区 bin 文件打包工具 - 将多个 bin 合并为一个",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""
示例:
  # 从 res-info.md 自动生成配置文件
  python3 script/bin_packer.py --gen-config res/sunra-e-bike

  # 按配置打包 (输出到配置文件同目录)
  python3 script/bin_packer.py res/sunra-e-bike/pack_config.json

  # 指定输出路径
  python3 script/bin_packer.py pack_config.json -o /tmp/firmware.bin

  # 预览 (不生成文件)
  python3 script/bin_packer.py pack_config.json --dry-run
        """
    )

    parser.add_argument("config", nargs="?", help="配置文件路径 (JSON)")
    parser.add_argument("-o", "--output", help="输出文件路径 (覆盖配置中的 output)")
    parser.add_argument("-v", "--verbose", action="store_true", help="显示详细信息")
    parser.add_argument("--dry-run", action="store_true", help="仅预览, 不生成文件")
    parser.add_argument("--gen-config", metavar="RES_DIR",
                        help="从资源目录的 res-info.md 生成配置文件")

    args = parser.parse_args()

    if args.gen_config:
        ok = gen_config_from_resinfo(args.gen_config, args.output)
        sys.exit(0 if ok else 1)

    if not args.config:
        parser.print_help()
        sys.exit(1)

    config = load_config(args.config)
    output_path = resolve_output_path(config, args.output)
    ok = pack_bin(config, output_path, verbose=args.verbose, dry_run=args.dry_run)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
