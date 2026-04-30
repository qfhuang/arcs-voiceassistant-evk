import pytest
from pathlib import Path
from schema import load, resolve_file_sizes, resolve_offsets
from validate import validate, ValidationError


FIXTURES = Path(__file__).parent / "fixtures"


def _load(name):
    t = load(FIXTURES / name)
    resolve_offsets(t)
    return t


def _load_path(p):
    t = load(p)
    resolve_offsets(t)
    return t


def test_valid_minimal_passes():
    t = _load("scanpen_minimal.yaml")
    validate(t)  # must not raise


def test_duplicate_name_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages:
  flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}
partitions:
  - {name: p, type: bootloader, subtype: boot, storage: flash, offset: 0, size: 0x1000}
  - {name: p, type: data, subtype: settings, storage: flash, offset: 0x1000, size: 0x1000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="duplicate name"):
        validate(_load_path(p))


def test_overlap_fails():
    with pytest.raises(ValidationError, match="overlap"):
        validate(_load("overlap.yaml"))


def test_misaligned_offset_fails():
    with pytest.raises(ValidationError, match="align"):
        validate(_load("misaligned.yaml"))


def test_out_of_bounds_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages:
  flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}
partitions:
  - {name: p, type: data, subtype: settings, storage: flash, offset: 0xF000, size: 0x2000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="bounds"):
        validate(_load_path(p))


def test_unknown_storage_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages:
  flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}
partitions:
  - {name: p, type: data, subtype: settings, storage: nvm, offset: 0, size: 0x1000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="unknown storage"):
        validate(_load_path(p))


def test_bad_subtype_fails():
    with pytest.raises(ValidationError, match="subtype"):
        validate(_load("bad_type.yaml"))


def test_unknown_type_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: p, type: bogus, subtype: boot, storage: flash, offset: 0, size: 0x1000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="type"):
        validate(_load_path(p))


def test_format_on_bootloader_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: b, type: bootloader, subtype: boot, storage: flash, offset: 0, size: 0x1000, format: fat32}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="format"):
        validate(_load_path(p))


def test_bootloader_not_at_zero_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: b, type: bootloader, subtype: boot, storage: flash, offset: 0x1000, size: 0x1000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="offset 0"):
        validate(_load_path(p))


def test_unpaired_slot_fails():
    with pytest.raises(ValidationError, match="slot_a without"):
        validate(_load("unpaired_ab.yaml"))


def test_ab_size_mismatch_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x2000000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: cp_a, type: firmware, subtype: cp, storage: flash, offset: 0x000000, size: 0x400000, attrs: [ota, slot_a]}
  - {name: cp_b, type: firmware, subtype: cp, storage: flash, offset: 0x400000, size: 0x200000, attrs: [ota, slot_b]}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="size mismatch"):
        validate(_load_path(p))


def test_slot_a_without_ota_attr_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x2000000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: cp_a, type: firmware, subtype: cp, storage: flash, offset: 0x000000, size: 0x400000, attrs: [slot_a]}
  - {name: cp_b, type: firmware, subtype: cp, storage: flash, offset: 0x400000, size: 0x400000, attrs: [slot_b]}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="requires 'ota'"):
        validate(_load_path(p))


def test_encrypted_metadata_fails():
    with pytest.raises(ValidationError, match="encrypted"):
        validate(_load("encrypted_metadata.yaml"))


def test_factory_with_ota_attr_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: cal, type: factory, subtype: calib, storage: flash, offset: 0, size: 0x1000, attrs: [ota]}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="forbidden"):
        validate(_load_path(p))


def test_unpaired_ota_data_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: ota_data_0, type: metadata, subtype: ota_data, storage: flash, offset: 0, size: 0x1000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="pair"):
        validate(_load_path(p))


def test_paired_ota_data_size_mismatch_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: ota_data_0, type: metadata, subtype: ota_data, storage: flash, offset: 0,      size: 0x1000}
  - {name: ota_data_1, type: metadata, subtype: ota_data, storage: flash, offset: 0x1000, size: 0x2000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="pair size"):
        validate(_load_path(p))


def test_filesize_without_file_fails(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: p, type: data, subtype: settings, storage: flash, offset: 0, size: 0x1000, filesize: 0x100}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="filesize requires a file"):
        validate(_load_path(p))


def test_filesize_must_be_positive(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: p, type: data, subtype: settings, storage: flash, offset: 0, size: 0x1000, file: p.bin, filesize: 0}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="filesize must be > 0"):
        validate(_load_path(p))


def test_filesize_cannot_exceed_partition_size(tmp_path):
    text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: p, type: data, subtype: settings, storage: flash, offset: 0, size: 0x1000, file: p.bin, filesize: 0x2000}
"""
    p = tmp_path / "t.yaml"
    p.write_text(text)
    with pytest.raises(ValidationError, match="exceeds partition size"):
        validate(_load_path(p))


def test_resolved_filesize_cannot_exceed_partition_size(tmp_path):
    yaml_text = """
version: "1.0"
app: t
storages: {flash: {size: 0x10000, erase_size: 0x1000, burn_path: /x}}
partitions:
  - {name: p, type: data, subtype: settings, storage: flash, offset: 0, size: 0x1000, file: p.bin}
"""
    yaml_path = tmp_path / "t.yaml"
    yaml_path.write_text(yaml_text)
    stage_dir = tmp_path / "stage"
    stage_dir.mkdir()
    (stage_dir / "p.bin").write_bytes(b"x" * 0x1001)

    t = _load_path(yaml_path)
    resolve_file_sizes(t, stage_dir)

    with pytest.raises(ValidationError, match="exceeds partition size"):
        validate(t)
