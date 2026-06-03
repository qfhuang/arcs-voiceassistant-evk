#!/usr/bin/env python3
"""Validate zig-arcs-evb checked-in font assets stay size-safe."""

from __future__ import annotations

import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
APP_ROOT = ROOT / "apps" / "zig-arcs-evb"
FONT_PATH = APP_ROOT / "ui" / "assets" / "fonts" / "lv_font_chinese_18.c"
SYMBOLS_PATH = APP_ROOT / "ui" / "assets" / "fonts" / "lv_font_chinese_18_symbols.txt"
MAX_FONT_BYTES = 512 * 1024
MAX_SYMBOLS = 1024

STRING_RE = re.compile(r'"(?:\\.|[^"\\])*"')
ZIG_MULTILINE_RE = re.compile(r"(?m)^\s*\\\\(.*)$")
NON_ASCII_RE = re.compile(r"[^\x00-\x7f\n\r\t]")
DEFAULT_OFF_RE = re.compile(
    r"#ifndef\s+LV_FONT_CHINESE_18\s*"
    r"#define\s+LV_FONT_CHINESE_18\s+0\s*"
    r"#endif",
    re.MULTILINE,
)


def fail(message: str) -> None:
    print(f"error: {message}", file=sys.stderr)
    raise SystemExit(1)


def read_text(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8")
    except OSError as exc:
        fail(f"failed to read {path.relative_to(ROOT)}: {exc}")


def iter_runtime_text_files() -> list[Path]:
    paths: list[Path] = []
    for base in (
        APP_ROOT / "src",
        APP_ROOT / "ui" / "apps",
        APP_ROOT / "ui" / "portable",
        APP_ROOT / "ui" / "lv-i18n",
    ):
        if not base.exists():
            continue
        for pattern in ("*.zig", "*.c", "*.h", "*.yml", "*.yaml", "*.ini"):
            paths.extend(base.rglob(pattern))

    paths.append(APP_ROOT / "romfs" / "image" / "zh-CN" / "config.ini")
    return sorted(
        {
            path
            for path in paths
            if path.exists() and "ui/assets/fonts" not in path.as_posix()
        }
    )


def extract_runtime_symbols() -> set[str]:
    symbols: set[str] = set()
    for path in iter_runtime_text_files():
        try:
            source = path.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue

        if path.suffix in (".yml", ".yaml", ".ini"):
            chunks = [source]
        else:
            chunks = [match.group(0) for match in STRING_RE.finditer(source)]
            chunks.extend(match.group(1) for match in ZIG_MULTILINE_RE.finditer(source))

        for chunk in chunks:
            symbols.update(NON_ASCII_RE.findall(chunk))
    return symbols


def main() -> None:
    font_source = read_text(FONT_PATH)
    symbols_source = read_text(SYMBOLS_PATH)
    checked_in_symbols = {char for char in symbols_source if NON_ASCII_RE.fullmatch(char)}
    runtime_symbols = extract_runtime_symbols()

    if FONT_PATH.stat().st_size > MAX_FONT_BYTES:
        fail(
            f"{FONT_PATH.relative_to(ROOT)} is {FONT_PATH.stat().st_size} bytes; "
            f"expected <= {MAX_FONT_BYTES}"
        )
    if "19968-40959" in font_source:
        fail("lv_font_chinese_18.c still contains the full CJK range 19968-40959")
    if "--no-compress" in font_source:
        fail("lv_font_chinese_18.c was generated with --no-compress")
    if not DEFAULT_OFF_RE.search(font_source):
        fail("LV_FONT_CHINESE_18 must default to 0 in lv_font_chinese_18.c")
    if not checked_in_symbols:
        fail("lv_font_chinese_18_symbols.txt is empty")
    if len(checked_in_symbols) > MAX_SYMBOLS:
        fail(f"symbol file has {len(checked_in_symbols)} glyphs; expected <= {MAX_SYMBOLS}")

    missing = runtime_symbols - checked_in_symbols
    if missing:
        fail(
            "lv_font_chinese_18_symbols.txt is missing runtime glyphs: "
            + "".join(sorted(missing))
        )

    missing_from_font = [
        char for char in sorted(checked_in_symbols) if f"U+{ord(char):04X}" not in font_source
    ]
    if missing_from_font:
        fail(
            "lv_font_chinese_18.c is missing generated glyphs for: "
            + "".join(missing_from_font)
        )

    print(
        "zig-arcs-evb font assets OK: "
        f"{len(checked_in_symbols)} symbols, {FONT_PATH.stat().st_size} bytes"
    )


if __name__ == "__main__":
    main()
