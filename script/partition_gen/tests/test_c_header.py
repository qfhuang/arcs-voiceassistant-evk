from pathlib import Path
from schema import load, resolve_offsets
from generators.c_header import render_c_header


FIXTURES = Path(__file__).parent / "fixtures"


def test_c_header_contains_macros_and_externs():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_c_header(t)
    # macros — ULL suffix so offsets/sizes >= 2^32 don't overflow uint64_t.
    assert "#define PARTITION_BOOT_OFFSET     0x0ULL" in out
    assert "#define PARTITION_BOOT_SIZE       0x40000ULL" in out
    assert "#define PARTITION_BOOT_FILESIZE   0x20000ULL" in out
    assert "#define PARTITION_CP_A_OFFSET     0x800000ULL" in out
    assert "#define PARTITION_CP_A_SIZE       0x400000ULL" in out
    assert "#define PARTITION_CP_A_FILESIZE   0x2F0000ULL" in out
    assert "#define PARTITION_CP_A_ENCRYPTED  0" in out
    # generated table declarations only
    assert "extern const partition_desc_t g_partitions[];" in out
    assert "extern const size_t g_partitions_count;" in out
    assert "const partition_desc_t g_partitions[] =" not in out
    # header guard + include
    assert "#ifndef PARTITIONS_GEN_H" in out
    assert "#define PARTITIONS_GEN_H" in out
    assert "#endif" in out
