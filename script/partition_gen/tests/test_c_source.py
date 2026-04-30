from pathlib import Path
from schema import load, resolve_offsets
from generators.c_source import render_c_source


FIXTURES = Path(__file__).parent / "fixtures"


def test_c_source_contains_partition_table_definitions():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_c_source(t)

    assert '#include "partitions_gen.h"' in out
    assert "const partition_desc_t g_partitions[] =" in out
    assert '"boot"' in out
    assert '"cp_a"' in out
    assert '"cp_b"' in out
    assert "PARTITION_TYPE_FIRMWARE" in out
    assert "PARTITION_SUBTYPE_CP" in out
    assert "const size_t g_partitions_count = sizeof(g_partitions) / sizeof(g_partitions[0]);" in out
