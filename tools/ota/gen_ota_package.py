#!/usr/bin/env python3
"""Generate boot-compatible OTA packages from project OTA package lists."""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path


FLASH_XIP_BASE_DEFAULT = 0x30000000
BOOT_PARTITION_NAME = "boot"


class ImageSpec:
    def __init__(self, partition, path=None):
        self.partition = partition
        self.path = Path(path) if path is not None else None

    @property
    def name(self):
        return self.partition

    def __eq__(self, other):
        return (
            isinstance(other, ImageSpec)
            and self.partition == other.partition
            and self.path == other.path
        )

    def __repr__(self):
        return "ImageSpec(partition={!r}, path={!r})".format(self.partition, self.path)


class PackagerError(ValueError):
    pass


def repo_root_from_script():
    return Path(__file__).resolve().parents[2]


def import_partition_schema(repo_root):
    candidates = [
        repo_root / "tools" / "partition_gen",
        repo_root / "script" / "partition_gen",
    ]
    partition_tool_dir = next(
        (path for path in candidates if (path / "schema.py").is_file()),
        candidates[0],
    )
    sys.path.insert(0, str(partition_tool_dir))
    import schema  # pylint: disable=import-error,import-outside-toplevel

    return schema


def parse_image_spec(raw):
    if "=" not in raw:
        if not raw:
            raise ValueError("invalid --image value: {}".format(raw))
        return ImageSpec(raw)

    name, path = raw.split("=", 1)
    if not name or not path:
        raise ValueError("invalid --image value: {}".format(raw))
    return ImageSpec(name, Path(path))


def parse_name_list(raw):
    names = []
    for item in raw.split(","):
        name = item.strip()
        if not name:
            continue
        names.append(name)
    if not names:
        raise PackagerError("empty --only selection")
    return names


def load_partitions(partitions_yaml, repo_root=None):
    schema = import_partition_schema(repo_root or repo_root_from_script())
    table = schema.load(partitions_yaml)
    schema.resolve_offsets(table)
    return table


def partition_by_name(table):
    return {partition.name: partition for partition in table.partitions}


def resolve_direct_image_path(spec, partition, project_dir):
    if spec.path is not None:
        return spec.path
    if partition.file is None:
        raise PackagerError(
            "{} has no partition file; use --image {}=<path>".format(
                spec.partition, spec.partition
            )
        )
    return Path(project_dir) / "res" / partition.file


def image_path_size(path):
    if not path.is_file():
        raise PackagerError("image file not found: {}".format(path))
    return path.stat().st_size


def validate_image_spec(spec, image_path, partition):
    if partition.storage not in ("flash", "emmc"):
        raise PackagerError("{} storage is not supported for OTA".format(spec.partition))
    if partition.name == BOOT_PARTITION_NAME:
        raise PackagerError("boot partition is not supported in recovery OTA packages")

    size = image_path_size(image_path)
    if size > partition.size:
        raise PackagerError(
            "{} image size 0x{:X} exceeds partition size 0x{:X}".format(
                spec.partition, size, partition.size
            )
        )


def partition_package_target(partition, flash_xip_base):
    if partition.storage == "flash":
        return {
            "type": "nor",
            "addr": "0x{:08X}".format(flash_xip_base + partition.offset),
        }
    if partition.storage == "emmc":
        return {
            "type": "sdraw",
            "addr": "0x{:X}".format(partition.offset),
        }
    raise PackagerError("{} storage is not supported for OTA".format(partition.name))


def build_ota_input_config(
    partitions_yaml,
    image_specs,
    project_dir,
    flash_xip_base=FLASH_XIP_BASE_DEFAULT,
    repo_root=None,
):
    table = load_partitions(partitions_yaml, repo_root=repo_root)
    partitions = partition_by_name(table)
    images = []
    seen = set()

    for spec in image_specs:
        if spec.partition in seen:
            raise PackagerError("duplicate partition: {}".format(spec.partition))
        seen.add(spec.partition)

        partition = partitions.get(spec.partition)
        if partition is None:
            raise PackagerError("unknown partition: {}".format(spec.partition))
        if partition.offset is None:
            raise PackagerError("partition has no offset: {}".format(spec.partition))

        image_path = resolve_direct_image_path(spec, partition, project_dir)
        validate_image_spec(spec, image_path, partition)
        images.append({
            "bin_path": str(image_path),
            "target": partition_package_target(partition, flash_xip_base),
        })

    if not images:
        raise PackagerError("no images selected")

    return {
        "version": "1.0",
        "apps": [{
            "app_name": table.app,
            "images": images,
        }],
    }


def write_json_config(config, output):
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(config, indent=2) + "\n", encoding="utf-8")


def load_package_list(package_list_path):
    path = Path(package_list_path)
    if not path.is_file():
        raise PackagerError("OTA package list not found: {}".format(path))
    config = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(config.get("images"), list):
        raise PackagerError("OTA package list requires images array")
    if "default" in config and not isinstance(config["default"], list):
        raise PackagerError("OTA package list default must be an array")
    return config


def _resolve_config_path(base_dir, raw_path):
    path = Path(raw_path)
    if path.is_absolute():
        return path
    return Path(base_dir) / path


def _resolve_override_path(repo_root, raw_path):
    path = Path(raw_path)
    if path.is_absolute():
        return path
    return Path(repo_root) / path


def _package_list_partitions_path(package_list_path):
    if not Path(package_list_path).is_file():
        return Path(package_list_path).parent / "partitions.yaml"

    config = load_package_list(package_list_path)
    raw_path = config.get("partitions", "partitions.yaml")
    if not isinstance(raw_path, str) or not raw_path:
        raise PackagerError("OTA package list partitions must be a non-empty string")
    return _resolve_config_path(Path(package_list_path).parent, raw_path)


def image_specs_from_package_list(
    package_list_path,
    project_dir,
    selected_names,
    path_overrides,
    repo_root=None,
):
    config = load_package_list(package_list_path)
    package_list_dir = Path(package_list_path).parent
    entries = {}

    for entry in config["images"]:
        if not isinstance(entry, dict):
            raise PackagerError("OTA image entry must be an object")
        name = entry.get("name")
        partition = entry.get("partition", name)
        path = entry.get("path")
        if not name or not partition or not path:
            raise PackagerError("OTA image entry requires name, partition and path")
        if name in entries:
            raise PackagerError("duplicate OTA image: {}".format(name))
        entries[name] = {
            "partition": partition,
            "path": path,
        }

    names = selected_names if selected_names is not None else config.get("default", list(entries.keys()))
    if not names:
        raise PackagerError("OTA package list images is empty")

    specs = []
    for name in names:
        if name not in entries:
            raise PackagerError("unknown OTA image: {}".format(name))
        entry = entries[name]
        if name in path_overrides:
            path = _resolve_override_path(repo_root or repo_root_from_script(), path_overrides[name])
        else:
            path = _resolve_config_path(package_list_dir, entry["path"])
        specs.append(ImageSpec(entry["partition"], path))
    return specs


def _package_list_image_allowed(partition):
    if partition.storage not in ("flash", "emmc"):
        return False
    if partition.name == BOOT_PARTITION_NAME:
        return False
    if partition.file is None:
        return False
    if partition.pack is False:
        return False
    return partition.type in ("firmware", "resource")


def _package_list_default_enabled(partition):
    return _package_list_image_allowed(partition)


def _relative_json_path(path, base_dir):
    return Path(os.path.relpath(str(path), str(base_dir))).as_posix()


def init_package_list_from_partitions(partitions_yaml, package_list_path, repo_root=None):
    table = load_partitions(partitions_yaml, repo_root=repo_root)
    partitions_dir = Path(partitions_yaml).parent
    package_list_dir = Path(package_list_path).parent
    images = []
    defaults = []

    for partition in table.partitions:
        if not _package_list_image_allowed(partition):
            continue

        if _package_list_default_enabled(partition):
            defaults.append(partition.name)

        image_path = partitions_dir / partition.file
        images.append({
            "name": partition.name,
            "partition": partition.name,
            "path": _relative_json_path(image_path, package_list_dir),
        })

    if not images:
        raise PackagerError("no OTA-capable flash images found in {}".format(partitions_yaml))

    return {
        "version": 1,
        "partitions": _relative_json_path(partitions_yaml, package_list_dir),
        "default": defaults,
        "images": images,
    }


def write_package_list(config, package_list_path, force=False):
    path = Path(package_list_path)
    if path.exists() and not force:
        raise PackagerError("OTA package list already exists: {} (use --force to overwrite)".format(path))
    write_json_config(config, path)


def package_ota(repo_root, config_path, output_txz):
    package_script = Path(__file__).resolve().parent / "package_ota.py"
    if not package_script.is_file():
        raise PackagerError("package_ota.py not found: {}".format(package_script))

    output_txz = Path(output_txz)
    output_txz.parent.mkdir(parents=True, exist_ok=True)
    subprocess.check_call([
        sys.executable,
        str(package_script),
        "--config",
        str(config_path),
        "--base-dir",
        str(repo_root),
        "--txz",
        str(output_txz),
    ])


def selected_image_specs(args, package_list_path, project_dir, repo_root):
    image_args = [parse_image_spec(raw) for raw in args.image]
    path_overrides = {spec.name: spec.path for spec in image_args if spec.path is not None}
    image_names = [spec.name for spec in image_args if spec.path is None]

    selected_names = parse_name_list(args.only) if args.only is not None else None
    if selected_names is None and image_names:
        selected_names = []
        for name in image_names:
            if name not in selected_names:
                selected_names.append(name)

    if not package_list_path.is_file():
        raise PackagerError("OTA package list not found: {}".format(package_list_path))

    return image_specs_from_package_list(
        package_list_path=package_list_path,
        project_dir=project_dir,
        selected_names=selected_names,
        path_overrides=path_overrides,
        repo_root=repo_root,
    )


def resolve_package_inputs(repo_root, package_list_arg, partitions_arg):
    package_list_path = Path(package_list_arg)
    if not package_list_path.is_absolute():
        package_list_path = Path(repo_root) / package_list_path

    if partitions_arg is None:
        partitions_yaml = _package_list_partitions_path(package_list_path)
    else:
        partitions_yaml = Path(partitions_arg)
        if not partitions_yaml.is_absolute():
            partitions_yaml = Path(repo_root) / partitions_yaml

    return package_list_path, partitions_yaml


def parse_args(argv):
    parser = argparse.ArgumentParser(
        description="Generate OTA update.txz from a project OTA package list."
    )
    parser.add_argument(
        "--image",
        action="append",
        default=[],
        help=(
            "override an OTA image file with name=path. "
            "A name without path selects that image as a subset."
        ),
    )
    parser.add_argument(
        "--only",
        help="comma-separated OTA image names that select a subset instead of full package list",
    )
    parser.add_argument(
        "--output",
        default="build/update.txz",
        help="output OTA txz path (default: build/update.txz)",
    )
    parser.add_argument(
        "--partitions",
        help="partition YAML path override (default: partitions field in --package-list)",
    )
    parser.add_argument(
        "--package-list",
        required=True,
        help="OTA package list path, for example ota_package.json",
    )
    parser.add_argument(
        "--init-package-list",
        action="store_true",
        help=(
            "initialize the OTA package list from partitions.yaml and exit. "
            "Boot is excluded; firmware and resource images are enabled by default."
        ),
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="overwrite an existing package list when used with --init-package-list",
    )
    parser.add_argument(
        "--flash-xip-base",
        type=lambda value: int(value, 0),
        default=FLASH_XIP_BASE_DEFAULT,
        help="flash XIP base address (default: 0x30000000)",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="print generated package input config without creating update.txz",
    )
    parser.add_argument(
        "--keep-config",
        help="write the generated package_ota.py input config to this path",
    )
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    repo_root = repo_root_from_script()
    package_list_path, partitions_yaml = resolve_package_inputs(
        repo_root=repo_root,
        package_list_arg=args.package_list,
        partitions_arg=args.partitions,
    )
    project_dir = package_list_path.parent

    if args.init_package_list:
        package_list = init_package_list_from_partitions(
            partitions_yaml=partitions_yaml,
            package_list_path=package_list_path,
            repo_root=repo_root,
        )
        write_package_list(package_list, package_list_path, force=args.force)
        print("Initialized OTA package list: {}".format(package_list_path))
        return 0

    config = build_ota_input_config(
        partitions_yaml=partitions_yaml,
        image_specs=selected_image_specs(args, package_list_path, project_dir, repo_root),
        project_dir=project_dir,
        flash_xip_base=args.flash_xip_base,
        repo_root=repo_root,
    )

    if args.keep_config is not None:
        write_json_config(config, args.keep_config)

    if args.dry_run:
        print(json.dumps(config, indent=2))
        return 0

    with tempfile.TemporaryDirectory() as temp_dir:
        config_path = Path(temp_dir) / "ota-input.json"
        write_json_config(config, config_path)
        package_ota(repo_root, config_path, args.output)

    print("Generated OTA package: {}".format(args.output))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, PackagerError, ValueError, subprocess.CalledProcessError) as exc:
        print("error: {}".format(exc), file=sys.stderr)
        sys.exit(1)
