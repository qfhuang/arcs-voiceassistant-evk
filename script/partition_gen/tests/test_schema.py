from schema import Partition, Storage, PartitionTable


def test_storage_dataclass_fields():
    s = Storage(
        name="flash",
        size=0x1000000,
        erase_size=0x1000,
        burn_path="/RAW/NAND",
    )
    assert s.name == "flash"
    assert s.size == 0x1000000
    assert s.erase_size == 0x1000
    assert s.write_align == 4  # default
    assert s.driver == "flash"  # defaults to name


def test_partition_dataclass_fields():
    p = Partition(
        name="boot",
        type="bootloader",
        subtype="boot",
        storage="flash",
        offset=0,
        size=0x40000,
        attrs=["ro"],
        file="boot.bin",
        filesize=0x20000,
    )
    assert p.name == "boot"
    assert p.attrs == ["ro"]
    assert p.format == "raw"  # default
    assert p.filesize == 0x20000
    assert p.encrypted is False
    assert p.checksum == "none"


def test_partition_table_dataclass():
    t = PartitionTable(
        version="1.0",
        app="myapp",
        description="d",
        storages={"flash": Storage(name="flash", size=1, erase_size=1, burn_path="/")},
        partitions=[],
    )
    assert t.app == "myapp"
    assert list(t.storages.keys()) == ["flash"]


from pathlib import Path
from schema import load, resolve_file_sizes


FIXTURES = Path(__file__).parent / "fixtures"


def test_load_parses_hex_ints():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    assert t.app == "scanpen_test"
    assert t.storages["flash"].size == 0x1000000
    assert t.storages["flash"].erase_size == 0x1000
    boot = next(p for p in t.partitions if p.name == "boot")
    assert boot.offset == 0
    assert boot.size == 0x40000
    assert boot.filesize == 0x20000
    cp_a = next(p for p in t.partitions if p.name == "cp_a")
    assert cp_a.offset == 0x800000
    assert cp_a.filesize == 0x2F0000
    assert cp_a.attrs == ["ota", "slot_a"]


def test_load_decimal_ints(tmp_path):
    yaml_text = """
version: "1.0"
app: t
storages:
  flash:
    size: 16777216
    erase_size: 4096
    burn_path: /x
partitions:
  - name: boot
    type: bootloader
    subtype: boot
    storage: flash
    offset: 0
    size: 262144
    file: boot.bin
    filesize: 1024
"""
    p = tmp_path / "t.yaml"
    p.write_text(yaml_text)
    t = load(p)
    assert t.storages["flash"].size == 16777216
    assert t.partitions[0].offset == 0
    assert t.partitions[0].size == 262144
    assert t.partitions[0].filesize == 1024


from schema import resolve_offsets


def test_resolve_offsets_auto_fills(tmp_path):
    yaml_text = """
version: "1.0"
app: t
storages:
  flash:
    size: 0x1000000
    erase_size: 0x1000
    burn_path: /x
partitions:
  - name: a
    type: bootloader
    subtype: boot
    storage: flash
    offset: 0
    size: 0x1000
  - name: b
    type: data
    subtype: settings
    storage: flash
    size: 0x2000
  - name: c
    type: data
    subtype: userdata
    storage: flash
    size: 0x1000
"""
    p = tmp_path / "t.yaml"
    p.write_text(yaml_text)
    t = load(p)
    resolve_offsets(t)
    parts = {p.name: p for p in t.partitions}
    assert parts["a"].offset == 0
    assert parts["b"].offset == 0x1000   # auto: right after a
    assert parts["c"].offset == 0x3000   # auto: right after b


def test_resolve_file_sizes_uses_stage_dir(tmp_path):
    yaml_text = """
version: "1.0"
app: t
storages:
  flash:
    size: 0x1000000
    erase_size: 0x1000
    burn_path: /x
partitions:
  - name: cp
    type: firmware
    subtype: cp
    storage: flash
    offset: 0
    size: 0x1000
    file: cp.bin
"""
    p = tmp_path / "t.yaml"
    p.write_text(yaml_text)
    stage_dir = tmp_path / "stage"
    stage_dir.mkdir()
    (stage_dir / "cp.bin").write_bytes(b"x" * 123)

    t = load(p)
    resolve_offsets(t)
    resolve_file_sizes(t, stage_dir)

    assert t.partitions[0].filesize == 123
