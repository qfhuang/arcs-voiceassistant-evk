from pathlib import Path
from schema import load, resolve_file_sizes, resolve_offsets
from generators.cmake import render_cmake


FIXTURES = Path(__file__).parent / "fixtures"


def test_cmake_contains_partition_vars():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_cmake(t)
    assert "set(PARTITION_BOOT_OFFSET        0x000000)" in out
    assert "set(PARTITION_BOOT_SIZE          0x040000)" in out
    assert "set(PARTITION_BOOT_STORAGE       flash)" in out
    assert "set(PARTITION_BOOT_FILE          boot.bin)" in out
    assert "set(PARTITION_BOOT_FILESIZE      0x020000)" in out
    assert "set(PARTITION_CP_A_OFFSET        0x800000)" in out
    assert "set(PARTITION_CP_A_FILESIZE      0x2F0000)" in out


def test_cmake_contains_storage_and_lists():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_cmake(t)
    assert "set(PARTITION_FLASH_NAMES   boot cp_a cp_b)" in out
    assert "set(PARTITION_STORAGE_FLASH_SIZE       0x1000000)" in out
    assert "set(PARTITION_STORAGE_FLASH_ERASE_SIZE 0x1000)" in out
    assert "set(PARTITION_STORAGE_FLASH_BURN_PATH  /RAW/NAND)" in out


def test_cmake_uses_stage_dir_file_size_when_unspecified(tmp_path):
    yaml_text = """
version: "1.0"
app: t
storages:
  flash:
    size: 0x100000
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
    yaml_path = tmp_path / "t.yaml"
    yaml_path.write_text(yaml_text)
    stage_dir = tmp_path / "stage"
    stage_dir.mkdir()
    (stage_dir / "cp.bin").write_bytes(b"x" * 321)

    t = load(yaml_path)
    resolve_offsets(t)
    resolve_file_sizes(t, stage_dir)

    out = render_cmake(t)
    assert "set(PARTITION_CP_FILESIZE      0x000141)" in out
