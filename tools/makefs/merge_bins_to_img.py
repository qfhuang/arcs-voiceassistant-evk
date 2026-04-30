#!/usr/bin/env python3
"""将多个二进制文件按指定偏移合并为一个 img 文件。"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any


def die(msg: str) -> None:
    print(f"[merge][错误] {msg}", file=sys.stderr)
    raise SystemExit(1)


def parse_int(text: str) -> int:
    try:
        return int(text, 0)
    except ValueError as exc:
        raise argparse.ArgumentTypeError(f"无效数值: {text}") from exc


def parse_fill_byte(text: str) -> int:
    value = parse_int(text)
    if value < 0 or value > 0xFF:
        raise argparse.ArgumentTypeError("--fill-byte 取值范围必须是 0~255")
    return value


def parse_int_any(value: Any, field_name: str) -> int:
    if isinstance(value, int):
        return value
    if isinstance(value, str):
        try:
            return int(value, 0)
        except ValueError as exc:
            raise ValueError(f"{field_name} 不是有效整数: {value}") from exc
    raise ValueError(f"{field_name} 类型错误，需为整数或字符串")


def parse_size_bytes(args: argparse.Namespace) -> int | None:
    if args.size_bytes is not None:
        return args.size_bytes
    if args.size_kib is not None:
        return args.size_kib * 1024
    if args.size_mib is not None:
        return args.size_mib * 1024 * 1024
    if args.size_gib is not None:
        return args.size_gib * 1024 * 1024 * 1024
    return None


def parse_size_bytes_from_config(config: dict[str, Any]) -> int | None:
    if "size_bytes" in config:
        return parse_int_any(config["size_bytes"], "size_bytes")
    if "size_kib" in config:
        return parse_int_any(config["size_kib"], "size_kib") * 1024
    if "size_mib" in config:
        return parse_int_any(config["size_mib"], "size_mib") * 1024 * 1024
    if "size_gib" in config:
        return parse_int_any(config["size_gib"], "size_gib") * 1024 * 1024 * 1024
    return None


def resolve_path(raw_path: str, base_dir: Path) -> Path:
    p = Path(raw_path).expanduser()
    if not p.is_absolute():
        p = (base_dir / p).resolve()
    return p


def load_config_file(config_path: Path) -> dict[str, Any]:
    if not config_path.exists() or not config_path.is_file():
        die(f"配置文件不存在: {config_path}")

    suffix = config_path.suffix.lower()
    if suffix == ".json":
        try:
            with config_path.open("r", encoding="utf-8") as f:
                data = json.load(f)
        except json.JSONDecodeError as exc:
            die(f"JSON 配置解析失败: {exc}")
    elif suffix in (".yml", ".yaml"):
        try:
            import yaml  # type: ignore
        except Exception:
            die("解析 YAML 需要安装 PyYAML，请先执行: pip install pyyaml")
        try:
            with config_path.open("r", encoding="utf-8") as f:
                data = yaml.safe_load(f)
        except Exception as exc:
            die(f"YAML 配置解析失败: {exc}")
    else:
        die("--config 仅支持 .json/.yaml/.yml")

    if not isinstance(data, dict):
        die("配置文件根节点必须是对象（key-value）")
    return data


@dataclass(frozen=True)
class Segment:
    path: Path
    offset: int
    size: int

    @property
    def end(self) -> int:
        return self.offset + self.size


def parse_part_spec(spec: str) -> tuple[str, str]:
    if "@" in spec:
        file_part, offset_part = spec.rsplit("@", 1)
        return file_part, offset_part

    colon_matches = list(re.finditer(":", spec))
    if not colon_matches:
        raise argparse.ArgumentTypeError(
            f"无效 --part 参数: {spec}，应为 <文件>@<偏移>，例如 a.bin@0x200000"
        )

    idx = colon_matches[-1].start()
    file_part = spec[:idx]
    offset_part = spec[idx + 1 :]
    return file_part, offset_part


def parse_part(spec: str, base_dir: Path) -> Segment:
    file_part, offset_part = parse_part_spec(spec)
    file_path = resolve_path(file_part, base_dir)
    if not file_path.exists() or not file_path.is_file():
        raise argparse.ArgumentTypeError(f"输入文件不存在: {file_part}")

    offset = parse_int(offset_part)
    if offset < 0:
        raise argparse.ArgumentTypeError(f"偏移必须 >= 0: {offset_part}")

    size = file_path.stat().st_size
    return Segment(path=file_path, offset=offset, size=size)


def parse_part_obj(obj: dict[str, Any], base_dir: Path) -> Segment:
    file_value = obj.get("file", obj.get("path", obj.get("bin")))
    if file_value is None:
        raise argparse.ArgumentTypeError("part 对象缺少 file/path/bin 字段")
    if not isinstance(file_value, str) or not file_value.strip():
        raise argparse.ArgumentTypeError("part.file 必须是非空字符串")

    if "offset" not in obj:
        raise argparse.ArgumentTypeError("part 对象缺少 offset 字段")
    offset = parse_int_any(obj["offset"], "part.offset")
    if offset < 0:
        raise argparse.ArgumentTypeError("part.offset 必须 >= 0")

    file_path = resolve_path(file_value, base_dir)
    if not file_path.exists() or not file_path.is_file():
        raise argparse.ArgumentTypeError(f"输入文件不存在: {file_path}")

    return Segment(path=file_path, offset=offset, size=file_path.stat().st_size)


def parse_parts_from_config(config: dict[str, Any], base_dir: Path) -> list[Segment]:
    raw_parts = config.get("parts", [])
    if raw_parts is None:
        return []
    if not isinstance(raw_parts, list):
        die("配置字段 parts 必须是数组")

    segments: list[Segment] = []
    for item in raw_parts:
        if isinstance(item, str):
            segments.append(parse_part(item, base_dir))
        elif isinstance(item, dict):
            segments.append(parse_part_obj(item, base_dir))
        else:
            die("parts 每一项必须是字符串（file@offset）或对象")
    return segments


def ensure_no_overlap(segments: list[Segment]) -> None:
    ordered = sorted(segments, key=lambda s: s.offset)
    for i in range(len(ordered) - 1):
        cur = ordered[i]
        nxt = ordered[i + 1]
        if cur.end > nxt.offset:
            die(
                "检测到镜像区域重叠: "
                f"{cur.path} [0x{cur.offset:x}, 0x{cur.end:x}) 与 "
                f"{nxt.path} [0x{nxt.offset:x}, 0x{nxt.end:x})"
            )


def write_segment(out_file, seg: Segment) -> None:
    out_file.seek(seg.offset)
    with seg.path.open("rb") as src:
        while True:
            chunk = src.read(1024 * 1024)
            if not chunk:
                break
            out_file.write(chunk)


def main() -> int:
    parser = argparse.ArgumentParser(description="将多个 bin 按偏移合并为一个 img")
    parser.add_argument("--config", default=None, help="配置文件路径（支持 .json/.yaml/.yml）")
    parser.add_argument(
        "--part",
        action="append",
        default=None,
        help="输入段，格式: <文件>@<偏移>（可重复）",
    )
    parser.add_argument("-o", "--out", default=None, help="输出 img 文件路径")
    parser.add_argument("--size-bytes", type=parse_int, default=None, help="输出镜像总大小（字节）")
    parser.add_argument("--size-kib", type=parse_int, default=None, help="输出镜像总大小（KiB）")
    parser.add_argument("--size-mib", type=parse_int, default=None, help="输出镜像总大小（MiB）")
    parser.add_argument("--size-gib", type=parse_int, default=None, help="输出镜像总大小（GiB）")
    parser.add_argument("--fill-byte", type=parse_fill_byte, default=None, help="空洞填充值，默认 0x00")
    parser.add_argument(
        "--allow-overlap",
        action=argparse.BooleanOptionalAction,
        default=None,
        help="是否允许重叠写入（后写覆盖前写）",
    )

    args = parser.parse_args()

    config: dict[str, Any] = {}
    config_dir = Path.cwd()
    if args.config:
        config_path = resolve_path(args.config, Path.cwd())
        config = load_config_file(config_path)
        config_dir = config_path.parent

    segments: list[Segment] = []
    segments.extend(parse_parts_from_config(config, config_dir))
    for spec in args.part or []:
        segments.append(parse_part(spec, Path.cwd()))

    if not segments:
        die("至少需要一个输入段：通过 --part 或 --config(parts) 提供")

    allow_overlap_cfg = bool(config.get("allow_overlap", False)) if "allow_overlap" in config else False
    allow_overlap = args.allow_overlap if args.allow_overlap is not None else allow_overlap_cfg

    fill_byte_cfg = parse_int_any(config.get("fill_byte", 0), "fill_byte") if "fill_byte" in config else 0
    if fill_byte_cfg < 0 or fill_byte_cfg > 0xFF:
        die("配置项 fill_byte 取值范围必须是 0~255")
    fill_byte = args.fill_byte if args.fill_byte is not None else fill_byte_cfg

    if not allow_overlap:
        ensure_no_overlap(segments)

    required_size = max(seg.end for seg in segments)
    target_size = parse_size_bytes(args)
    if target_size is None:
        target_size = parse_size_bytes_from_config(config)
    if target_size is None:
        target_size = required_size

    if target_size < 0:
        die("输出总大小不能为负数")

    if target_size < required_size:
        die(
            f"指定输出大小不足: target=0x{target_size:x}, required=0x{required_size:x}"
        )

    out_raw = args.out if args.out is not None else config.get("out")
    if not out_raw:
        die("必须指定输出路径：通过 --out 或 --config(out) 提供")
    out_path = resolve_path(str(out_raw), Path.cwd() if args.out is not None else config_dir)
    out_path.parent.mkdir(parents=True, exist_ok=True)

    print("[merge] 开始合并:")
    for seg in sorted(segments, key=lambda s: s.offset):
        print(
            f"[merge]  - {seg.path} -> offset=0x{seg.offset:x}, size={seg.size} bytes"
        )
    print(f"[merge] 输出: {out_path}")
    print(f"[merge] 总大小: {target_size} bytes")

    with out_path.open("wb") as out_file:
        if target_size > 0:
            out_file.seek(target_size - 1)
            out_file.write(bytes([fill_byte]))

        for seg in sorted(segments, key=lambda s: s.offset):
            write_segment(out_file, seg)

    actual_size = os.path.getsize(out_path)
    print(f"[merge] 完成: {out_path} ({actual_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
