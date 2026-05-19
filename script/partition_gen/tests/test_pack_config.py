import json
from pathlib import Path
from schema import load, resolve_offsets
from generators.pack_config import render_pack_config, packable_storages


FIXTURES = Path(__file__).parent / "fixtures"


def test_pack_config_only_has_packable_partitions():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_pack_config(t, storage="flash")
    data = json.loads(out)
    names = [p["desc"] for p in data["partitions"]]
    assert "boot" in names
    assert "cp_a" in names
    # cp_b has no 'file' in minimal fixture → excluded
    assert "cp_b" not in names


def test_pack_config_output_name_is_per_storage():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_pack_config(t, storage="flash")
    data = json.loads(out)
    assert data["output"] == "scanpen_test-flash-all.bin"
    assert data["fill"] == "0xFF"


def test_pack_config_includes_partition_size_for_usage():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_pack_config(t, storage="flash")
    data = json.loads(out)
    sizes = {p["desc"]: p["size"] for p in data["partitions"]}
    assert sizes["boot"] == "0x40000"
    assert sizes["cp_a"] == "0x400000"


def test_pack_config_base_dir_is_absolute_build_dir():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_pack_config(t, storage="flash", build_dir="/tmp/build")
    data = json.loads(out)
    assert data["base_dir"] == "/tmp/build"


def test_file_with_separator_is_included_by_default():
    # Paths like "algo/algo.bin" are real prebuilt resources that live under
    # stage-dir; bin_packer can find them, so they get packed by default.
    t = load(FIXTURES / "scanpen_full.yaml")
    resolve_offsets(t)
    out = render_pack_config(t, storage="flash")
    data = json.loads(out)
    files = [p["file"] for p in data["partitions"]]
    # scanpen_full has no "algo/..." on flash storage, but does have ap.bin,
    # cp.bin, boot.bin; just check at least one slashed path can appear when
    # packed by testing the emmc storage which has "algo/algo_emmc.bin".
    emmc = json.loads(render_pack_config(t, storage="emmc"))
    emmc_files = [p["file"] for p in emmc["partitions"]]
    assert "algo/algo_emmc.bin" in emmc_files


def test_explicit_pack_false_overrides_heuristic(tmp_path):
    path = tmp_path / "pack_false.yaml"
    path.write_text(
        """
version: "1.0"
app: x
description: t
storages:
  flash:
    size: 0x10000
    erase_size: 0x1000
    burn_path: /RAW/NAND
partitions:
  - name: boot
    type: bootloader
    subtype: boot
    storage: flash
    offset: 0
    size: 0x1000
    attrs: [ro]
    file: boot.bin
    pack: false
""",
        encoding="utf-8",
    )
    t = load(path)
    resolve_offsets(t)
    data = json.loads(render_pack_config(t, storage="flash"))
    assert data["partitions"] == []


def test_packable_storages_lists_storages_in_yaml_order():
    t = load(FIXTURES / "scanpen_full.yaml")
    resolve_offsets(t)
    storages = packable_storages(t)
    # scanpen_full has files on flash; emmc partitions use "algo/..." paths
    # which the heuristic excludes, so emmc may or may not appear.
    assert storages[0] == "flash"
