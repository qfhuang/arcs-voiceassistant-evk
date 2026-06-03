#!/usr/bin/env python3
"""Validate apps/zig-arcs-evb migration manifest and firmware compile graph."""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any


ROOT = Path(__file__).resolve().parents[2]
APP_ROOT = ROOT / "apps" / "zig-arcs-evb"
MANIFEST_PATH = APP_ROOT / "zig_migration_manifest.json"
ABI_ZIG_SYMBOL_RE = re.compile(
    r"\bextern\s+[^;]*\b(?P<name>[A-Za-z_][A-Za-z0-9_]*_zig_[A-Za-z0-9_]*)\s*\(",
    re.MULTILINE,
)
ABI_EXTERN_FUNC_RE = re.compile(
    r"\bextern\s+[^;]*\b(?P<name>[A-Za-z_][A-Za-z0-9_]*)\s*\(",
    re.MULTILINE,
)
ABI_INCLUDE_RE = re.compile(r"^\s*#\s*include\s+(?P<target><[^>]+>|\"[^\"]+\")", re.MULTILINE)
C_COMMENT_OR_STRING_RE = re.compile(
    r"//.*?$|/\*.*?\*/|\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'",
    re.DOTALL | re.MULTILINE,
)
ABI_ALLOWED_SYSTEM_INCLUDES = frozenset({"stdbool.h", "stddef.h", "stdint.h", "string.h"})
ABI_ALLOWED_QUOTED_INCLUDES = frozenset({"lvgl.h"})
ABI_FORBIDDEN_SYMBOL_PATTERNS = (
    (
        re.compile(r"\b(?:ebus_|mcp_|lschat_|lisa_kv_|lisa_bluetooth_|lisa_wifi_|httpclient_|app_player_)[A-Za-z0-9_]*\b"),
        "shared service/module API",
    ),
    (
        re.compile(r"\b(?:app_alarm_|app_ble_|app_brightness_|app_button_|app_camera_|app_led_|app_volume_)[A-Za-z0-9_]*\b"),
        "app service API",
    ),
    (
        re.compile(r"\b(?:model_[A-Za-z0-9_]*|[A-Za-z0-9_]*_presenter_[A-Za-z0-9_]*)\b"),
        "UI model/presenter API",
    ),
    (
        re.compile(r"\b(?:SYS_INIT|K_THREAD_DEFINE|k_work|k_timer|k_mutex|k_sem|k_msgq|k_sleep|k_msleep|k_malloc|k_free)\b"),
        "kernel/lifecycle API",
    ),
)


@dataclass(frozen=True)
class Entry:
    path: Path
    reason: str


@dataclass(frozen=True)
class AbiShim:
    c: Path
    zig: Path
    reason: str


@dataclass(frozen=True)
class LegacyMigration:
    c: Path
    zig: tuple[Path, ...]
    reason: str
    config: str | None


@dataclass(frozen=True)
class Manifest:
    entry_zig_files: set[Path]
    abi_shims: dict[Path, AbiShim]
    legacy_migrations: dict[Path, LegacyMigration]
    firmware_exact: dict[Path, Entry]
    firmware_prefix: list[Entry]
    generated_prefix: list[Entry]
    non_firmware_exact: dict[Path, Entry]
    non_firmware_prefix: list[Entry]


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", help="CMake build directory to inspect")
    return parser.parse_args()


def rel_to(path: Path, base: Path) -> Path | None:
    try:
        return path.resolve().relative_to(base.resolve())
    except ValueError:
        return None


def norm_rel(value: str) -> Path:
    return Path(value).as_posix() and Path(value)


def load_json(path: Path) -> dict[str, Any]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise SystemExit(f"invalid manifest JSON: {path}: {exc}") from exc
    if not isinstance(data, dict):
        raise SystemExit(f"invalid manifest root, expected object: {path}")
    return data


def read_entries(data: dict[str, Any], section: str, field: str) -> list[Entry]:
    raw = data.get(section, {}).get(field, [])
    if not isinstance(raw, list):
        raise SystemExit(f"manifest {section}.{field} must be a list")

    entries: list[Entry] = []
    for item in raw:
        if not isinstance(item, dict):
            raise SystemExit(f"manifest {section}.{field} item must be an object")
        path = item.get("path")
        reason = item.get("reason", "")
        if not isinstance(path, str) or not path:
            raise SystemExit(f"manifest {section}.{field} item is missing path")
        if not isinstance(reason, str) or not reason:
            raise SystemExit(f"manifest {section}.{field} item is missing reason: {path}")
        entries.append(Entry(norm_rel(path), reason))
    return entries


def entries_by_path(entries: list[Entry], name: str) -> dict[Path, Entry]:
    result: dict[Path, Entry] = {}
    for entry in entries:
        if entry.path in result:
            raise SystemExit(f"duplicate manifest path in {name}: {entry.path.as_posix()}")
        result[entry.path] = entry
    return result


def load_manifest() -> Manifest:
    data = load_json(MANIFEST_PATH)
    if data.get("schema_version") != 1:
        raise SystemExit("unsupported zig migration manifest schema_version")
    if data.get("app") != "apps/zig-arcs-evb":
        raise SystemExit("zig migration manifest app must be apps/zig-arcs-evb")

    raw_entry_zig = data.get("entry_zig_files", [])
    if not isinstance(raw_entry_zig, list):
        raise SystemExit("manifest entry_zig_files must be a list")
    entry_zig_files = {norm_rel(path) for path in raw_entry_zig if isinstance(path, str) and path}
    if len(entry_zig_files) != len(raw_entry_zig):
        raise SystemExit("manifest entry_zig_files contains invalid or duplicate entries")

    raw_abi = data.get("abi_shims", [])
    if not isinstance(raw_abi, list):
        raise SystemExit("manifest abi_shims must be a list")
    abi_shims: dict[Path, AbiShim] = {}
    for item in raw_abi:
        if not isinstance(item, dict):
            raise SystemExit("manifest abi_shims item must be an object")
        c_path = item.get("c")
        zig_path = item.get("zig")
        reason = item.get("reason", "")
        if not isinstance(c_path, str) or not c_path:
            raise SystemExit("manifest abi_shims item is missing c")
        if not isinstance(zig_path, str) or not zig_path:
            raise SystemExit(f"manifest abi_shims item is missing zig: {c_path}")
        if not isinstance(reason, str) or not reason:
            raise SystemExit(f"manifest abi_shims item is missing reason: {c_path}")
        shim = AbiShim(norm_rel(c_path), norm_rel(zig_path), reason)
        if shim.c in abi_shims:
            raise SystemExit(f"duplicate ABI shim manifest path: {shim.c.as_posix()}")
        abi_shims[shim.c] = shim

    raw_migrations = data.get("legacy_c_migrations", [])
    if not isinstance(raw_migrations, list):
        raise SystemExit("manifest legacy_c_migrations must be a list")
    legacy_migrations: dict[Path, LegacyMigration] = {}
    for item in raw_migrations:
        if not isinstance(item, dict):
            raise SystemExit("manifest legacy_c_migrations item must be an object")
        c_path = item.get("c")
        zig_paths = item.get("zig")
        reason = item.get("reason", "")
        config = item.get("config")
        if not isinstance(c_path, str) or not c_path:
            raise SystemExit("manifest legacy_c_migrations item is missing c")
        if not isinstance(zig_paths, list) or not zig_paths:
            raise SystemExit(f"manifest legacy_c_migrations item is missing zig list: {c_path}")
        if not all(isinstance(path, str) and path for path in zig_paths):
            raise SystemExit(f"manifest legacy_c_migrations zig list contains invalid path: {c_path}")
        if not isinstance(reason, str) or not reason:
            raise SystemExit(f"manifest legacy_c_migrations item is missing reason: {c_path}")
        if config is not None and (not isinstance(config, str) or not config.startswith("CONFIG_")):
            raise SystemExit(f"manifest legacy_c_migrations config must be CONFIG_*: {c_path}")

        migration = LegacyMigration(
            c=norm_rel(c_path),
            zig=tuple(norm_rel(path) for path in zig_paths),
            reason=reason,
            config=config,
        )
        if migration.c in legacy_migrations:
            raise SystemExit(f"duplicate legacy C migration manifest path: {migration.c.as_posix()}")
        legacy_migrations[migration.c] = migration

    return Manifest(
        entry_zig_files=entry_zig_files,
        abi_shims=abi_shims,
        legacy_migrations=legacy_migrations,
        firmware_exact=entries_by_path(read_entries(data, "firmware_c", "exact"), "firmware_c.exact"),
        firmware_prefix=read_entries(data, "firmware_c", "prefix"),
        generated_prefix=read_entries(data, "firmware_c", "generated_prefix"),
        non_firmware_exact=entries_by_path(read_entries(data, "non_firmware_c", "exact"), "non_firmware_c.exact"),
        non_firmware_prefix=read_entries(data, "non_firmware_c", "prefix"),
    )


def is_under(path: Path, prefix: Path) -> bool:
    return path == prefix or prefix in path.parents


def line_number(text: str, offset: int) -> int:
    return text.count("\n", 0, offset) + 1


def strip_c_comments_and_strings(text: str) -> str:
    def replace(match: re.Match[str]) -> str:
        return "\n" * match.group(0).count("\n") + " "

    return C_COMMENT_OR_STRING_RE.sub(replace, text)


def load_compile_sources(build_dir: Path) -> list[Path]:
    compile_commands = build_dir / "compile_commands.json"
    if not compile_commands.exists():
        raise SystemExit(f"missing compile_commands.json in {build_dir}")

    try:
        commands = json.loads(compile_commands.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise SystemExit(f"invalid compile_commands.json: {exc}") from exc

    sources: set[Path] = set()
    for entry in commands:
        raw_file = entry.get("file")
        if not raw_file:
            continue

        source = Path(raw_file)
        if not source.is_absolute():
            source = (Path(entry.get("directory", build_dir)) / source).resolve()

        if source.suffix == ".c":
            sources.add(source)

    return sorted(sources)


def load_enabled_configs(build_dir: Path) -> set[str] | None:
    candidates = [
        build_dir / "autoconf.h",
        build_dir / "generated" / "include" / "autoconf.h",
    ]
    candidates.extend(sorted(build_dir.rglob("autoconf.h"))[:8])

    seen: set[Path] = set()
    for candidate in candidates:
        candidate = candidate.resolve()
        if candidate in seen or not candidate.is_file():
            continue
        seen.add(candidate)

        enabled: set[str] = set()
        for line in candidate.read_text(encoding="utf-8", errors="ignore").splitlines():
            match = re.match(r"#define\s+(CONFIG_[A-Za-z0-9_]+)\s+(.+)", line)
            if match is None:
                continue
            value = match.group(2).strip()
            if value not in {"0", "n", "N"}:
                enabled.add(match.group(1))
        return enabled

    return None


def load_declared_zig_deps() -> set[Path]:
    cmake = APP_ROOT / "CMakeLists.txt"
    text = cmake.read_text(encoding="utf-8")
    return {
        (APP_ROOT / match.group("rel")).resolve().relative_to(APP_ROOT.resolve())
        for match in re.finditer(r"\$\{CMAKE_CURRENT_SOURCE_DIR\}/(?P<rel>src/[^\s)]+\.zig)", text)
    }


def classify_repo_c(app_rel: Path, manifest: Manifest) -> tuple[str, str] | None:
    matches: list[tuple[str, str]] = []

    if app_rel in manifest.abi_shims:
        shim = manifest.abi_shims[app_rel]
        matches.append(("abi_shim", f"{shim.reason}: {shim.zig.as_posix()}"))
    if app_rel in manifest.firmware_exact:
        matches.append(("firmware_c", manifest.firmware_exact[app_rel].reason))
    for entry in manifest.firmware_prefix:
        if is_under(app_rel, entry.path):
            matches.append(("firmware_c", entry.reason))
    if app_rel in manifest.non_firmware_exact:
        matches.append(("non_firmware_c", manifest.non_firmware_exact[app_rel].reason))
    for entry in manifest.non_firmware_prefix:
        if is_under(app_rel, entry.path):
            matches.append(("non_firmware_c", entry.reason))

    if not matches:
        return None
    if len(matches) > 1:
        reasons = ", ".join(f"{kind}:{reason}" for kind, reason in matches)
        return "manifest_conflict", reasons
    return matches[0]


def classify_generated_build_c(build_rel: Path, manifest: Manifest) -> tuple[str, str] | None:
    for entry in manifest.generated_prefix:
        if is_under(build_rel, entry.path):
            return "generated_c", entry.reason
    return None


def check_manifest_paths(manifest: Manifest) -> list[str]:
    errors: list[str] = []

    def require_file(path: Path, label: str) -> None:
        if not (APP_ROOT / path).is_file():
            errors.append(f"manifest {label} file does not exist: {path.as_posix()}")

    def require_dir(path: Path, label: str) -> None:
        if not (APP_ROOT / path).is_dir():
            errors.append(f"manifest {label} directory does not exist: {path.as_posix()}")

    for path in manifest.entry_zig_files:
        require_file(path, "entry_zig_files")
    for shim in manifest.abi_shims.values():
        require_file(shim.c, "abi_shims.c")
        require_file(shim.zig, "abi_shims.zig")
    for migration in manifest.legacy_migrations.values():
        require_file(migration.c, "legacy_c_migrations.c")
        for path in migration.zig:
            require_file(path, "legacy_c_migrations.zig")
    for path in manifest.firmware_exact:
        require_file(path, "firmware_c.exact")
    for entry in manifest.firmware_prefix:
        require_dir(entry.path, "firmware_c.prefix")
    for path in manifest.non_firmware_exact:
        require_file(path, "non_firmware_c.exact")
    for entry in manifest.non_firmware_prefix:
        require_dir(entry.path, "non_firmware_c.prefix")

    explicit_c_paths = [
        *manifest.abi_shims.keys(),
        *manifest.firmware_exact.keys(),
        *manifest.non_firmware_exact.keys(),
    ]
    seen: dict[Path, str] = {}
    for path in explicit_c_paths:
        previous = seen.setdefault(path, path.as_posix())
        if previous != path.as_posix():
            errors.append(f"duplicate explicit C manifest path: {path.as_posix()}")

    return errors


def check_legacy_migrations(manifest: Manifest, zig_deps: set[Path], enabled_configs: set[str] | None) -> list[str]:
    errors: list[str] = []

    for migration in manifest.legacy_migrations.values():
        result = classify_repo_c(migration.c, manifest)
        if result is None:
            errors.append(f"legacy C migration source is not classified in manifest: {migration.c.as_posix()}")
            continue
        kind, reason = result
        if kind != "non_firmware_c":
            errors.append(f"legacy C migration source must be non-firmware C: {migration.c.as_posix()}: {kind}")
        if "legacy" not in reason.lower():
            errors.append(f"legacy C migration source does not belong to a legacy non-firmware class: {migration.c.as_posix()}: {reason}")

        require_dep = migration.config is None or enabled_configs is None or migration.config in enabled_configs
        for zig_path in migration.zig:
            if zig_path.suffix != ".zig" or not is_under(zig_path, Path("src")):
                errors.append(f"legacy C migration Zig target must be under src/**/*.zig: {migration.c.as_posix()} -> {zig_path.as_posix()}")
            if require_dep and zig_path not in zig_deps and zig_path not in manifest.entry_zig_files:
                errors.append(f"legacy C migration Zig target is not listed in app CMake deps: {migration.c.as_posix()} -> {zig_path.as_posix()}")

    mapped_sources = set(manifest.legacy_migrations)
    for source in sorted(APP_ROOT.rglob("*.c")):
        app_rel = source.relative_to(APP_ROOT)
        result = classify_repo_c(app_rel, manifest)
        if result is None:
            continue
        kind, reason = result
        if kind == "non_firmware_c" and "legacy" in reason.lower() and app_rel not in mapped_sources:
            errors.append(f"legacy non-firmware C source is missing a Zig migration mapping: {app_rel.as_posix()}: {reason}")

    return errors


def check_abi_shim_inventory(manifest: Manifest) -> list[str]:
    errors: list[str] = []
    actual_shims = {path.relative_to(APP_ROOT) for path in APP_ROOT.rglob("*_abi.c")}
    declared_shims = set(manifest.abi_shims)

    for path in sorted(actual_shims - declared_shims):
        errors.append(f"ABI shim C source is not listed in manifest abi_shims: {path.as_posix()}")

    for shim in manifest.abi_shims.values():
        if not shim.c.name.endswith("_abi.c"):
            errors.append(f"ABI shim manifest C path must end with _abi.c: {shim.c.as_posix()}")
        if shim.zig.suffix != ".zig" or not is_under(shim.zig, Path("src")):
            errors.append(f"ABI shim Zig implementation must be under src/**/*.zig: {shim.zig.as_posix()}")

    return errors


def check_abi_shim_zig_symbols(manifest: Manifest) -> list[str]:
    errors: list[str] = []

    for shim in manifest.abi_shims.values():
        c_path = APP_ROOT / shim.c
        zig_path = APP_ROOT / shim.zig
        if not c_path.is_file() or not zig_path.is_file():
            continue

        c_text = c_path.read_text(encoding="utf-8")
        zig_text = zig_path.read_text(encoding="utf-8")
        symbols = sorted({match.group("name") for match in ABI_ZIG_SYMBOL_RE.finditer(c_text)})

        if not symbols:
            errors.append(f"ABI shim does not declare any extern *_zig_* entrypoint: {shim.c.as_posix()}")
            continue

        for symbol in symbols:
            if symbol not in zig_text:
                errors.append(
                    "ABI shim extern Zig symbol is not referenced by declared Zig implementation: "
                    f"{shim.c.as_posix()} -> {shim.zig.as_posix()}: {symbol}"
                )

    return errors


def check_abi_shim_content_boundary(manifest: Manifest) -> list[str]:
    errors: list[str] = []

    for shim in manifest.abi_shims.values():
        c_path = APP_ROOT / shim.c
        if not c_path.is_file():
            continue

        text = c_path.read_text(encoding="utf-8")
        stripped = strip_c_comments_and_strings(text)
        expected_local_header = f"{shim.c.name.removesuffix('_abi.c')}.h"

        for match in ABI_INCLUDE_RE.finditer(text):
            target = match.group("target")
            include_name = target[1:-1]
            quoted = target.startswith('"')

            if quoted:
                allowed = include_name == expected_local_header or include_name in ABI_ALLOWED_QUOTED_INCLUDES
            else:
                allowed = include_name in ABI_ALLOWED_SYSTEM_INCLUDES

            if not allowed:
                errors.append(
                    "ABI shim includes non-local or business header: "
                    f"{shim.c.as_posix()}:{line_number(text, match.start())}: {include_name}"
                )

        for match in ABI_EXTERN_FUNC_RE.finditer(stripped):
            symbol = match.group("name")
            if "_zig_" not in symbol:
                errors.append(
                    "ABI shim extern function must be a Zig bridge entrypoint: "
                    f"{shim.c.as_posix()}:{line_number(stripped, match.start())}: {symbol}"
                )

        for pattern, label in ABI_FORBIDDEN_SYMBOL_PATTERNS:
            for match in pattern.finditer(stripped):
                errors.append(
                    "ABI shim contains forbidden business/lifecycle symbol "
                    f"({label}): {shim.c.as_posix()}:{line_number(stripped, match.start())}: {match.group(0)}"
                )

    return errors


def check_repo_c_coverage(manifest: Manifest) -> list[str]:
    errors: list[str] = []
    for source in sorted(APP_ROOT.rglob("*.c")):
        app_rel = source.relative_to(APP_ROOT)
        result = classify_repo_c(app_rel, manifest)
        if result is None:
            errors.append(f"app C source is not classified in manifest: {app_rel.as_posix()}")
        elif result[0] == "manifest_conflict":
            errors.append(f"app C source has conflicting manifest classes: {app_rel.as_posix()}: {result[1]}")
    return errors


def disabled_conditional_zig_sources(manifest: Manifest, enabled_configs: set[str] | None) -> set[Path]:
    if enabled_configs is None:
        return set()

    return {
        zig_path
        for migration in manifest.legacy_migrations.values()
        if migration.config is not None and migration.config not in enabled_configs
        for zig_path in migration.zig
    }


def check_zig_dep_coverage(manifest: Manifest, zig_deps: set[Path], enabled_configs: set[str] | None) -> list[str]:
    zig_sources = {path.relative_to(APP_ROOT) for path in (APP_ROOT / "src").rglob("*.zig")}
    conditional_disabled = disabled_conditional_zig_sources(manifest, enabled_configs)
    missing = sorted(zig_sources - zig_deps - manifest.entry_zig_files - conditional_disabled)
    stale = sorted(zig_deps - zig_sources)
    errors: list[str] = []

    for path in missing:
        errors.append(f"app Zig source is not listed in CMake Zig deps: {path.as_posix()}")
    for path in stale:
        errors.append(f"CMake Zig dep does not exist: {path.as_posix()}")

    return errors


def check_abi_shims(manifest: Manifest, zig_deps: set[Path], compiled_app_c: set[Path]) -> list[str]:
    errors: list[str] = []
    for shim in manifest.abi_shims.values():
        if shim.zig not in zig_deps:
            errors.append(f"ABI shim Zig implementation is not listed in app CMake deps: {shim.zig.as_posix()}")
        if shim.c not in compiled_app_c:
            errors.append(f"ABI shim is not present in firmware compile graph: {shim.c.as_posix()}")
    return errors


def check_firmware_exact(manifest: Manifest, compiled_app_c: set[Path]) -> list[str]:
    errors: list[str] = []
    for path in manifest.firmware_exact:
        if path not in compiled_app_c:
            errors.append(f"firmware C manifest path is not present in compile graph: {path.as_posix()}")
    return errors


def main() -> int:
    args = parse_args()
    build_dir = Path(args.build_dir).resolve()
    manifest = load_manifest()
    sources = load_compile_sources(build_dir)
    zig_deps = load_declared_zig_deps()
    enabled_configs = load_enabled_configs(build_dir)

    errors: list[str] = []
    errors.extend(check_manifest_paths(manifest))
    errors.extend(check_legacy_migrations(manifest, zig_deps, enabled_configs))
    errors.extend(check_abi_shim_inventory(manifest))
    errors.extend(check_abi_shim_zig_symbols(manifest))
    errors.extend(check_abi_shim_content_boundary(manifest))
    errors.extend(check_repo_c_coverage(manifest))
    errors.extend(check_zig_dep_coverage(manifest, zig_deps, enabled_configs))

    compiled_app_c: set[Path] = set()
    allowed_app: list[tuple[Path, str]] = []
    allowed_generated: list[tuple[Path, str]] = []

    for source in sources:
        app_rel = rel_to(source, APP_ROOT)
        if app_rel is not None:
            app_rel = Path(app_rel.as_posix())
            compiled_app_c.add(app_rel)
            result = classify_repo_c(app_rel, manifest)
            if result is None:
                errors.append(f"unexpected apps/zig-arcs-evb C source in firmware graph: {app_rel.as_posix()}")
                continue
            kind, reason = result
            if kind in {"abi_shim", "firmware_c"}:
                allowed_app.append((app_rel, reason))
            else:
                errors.append(f"non-firmware C source entered firmware graph: {app_rel.as_posix()}: {reason}")
            continue

        build_rel = rel_to(source, build_dir)
        if build_rel is not None:
            build_rel = Path(build_rel.as_posix())
            result = classify_generated_build_c(build_rel, manifest)
            if result is not None:
                allowed_generated.append((build_rel, result[1]))

    errors.extend(check_abi_shims(manifest, zig_deps, compiled_app_c))
    errors.extend(check_firmware_exact(manifest, compiled_app_c))

    if errors:
        print("zig-arcs-evb migration manifest / compile graph check failed:")
        for error in errors:
            print(f"FAIL\t{error}")
        return 1

    print("zig-arcs-evb migration manifest ok")
    print("legacy C migration mapping ok")
    print("ABI shim manifest inventory ok")
    print("ABI shim content boundary ok")
    print("firmware compile graph app C allowlist ok")
    print("app Zig source dependency coverage ok")
    print(f"declared app Zig deps: {len(zig_deps)}")
    print(f"legacy C migration mappings: {len(manifest.legacy_migrations)}")
    print(f"ABI shims: {len(manifest.abi_shims)}")
    print(f"allowed app C sources in firmware graph: {len(allowed_app)}")
    print(f"allowed generated C sources in firmware graph: {len(allowed_generated)}")
    for rel, reason in allowed_app:
        print(f"ALLOW\tapps/zig-arcs-evb/{rel.as_posix()}\t{reason}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
