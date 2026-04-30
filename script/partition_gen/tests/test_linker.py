from pathlib import Path
from schema import load, resolve_offsets
from generators.linker import render_linker_script


FIXTURES = Path(__file__).parent / "fixtures"


def test_linker_emits_memory_regions_for_firmware(tmp_path):
    # extend the minimal fixture with xip attr
    src = (FIXTURES / "scanpen_minimal.yaml").read_text()
    yaml_text = src.replace(
        "attrs: [ota, slot_a]",
        "attrs: [ota, slot_a]\n    xip: true",
    )
    p = tmp_path / "t.yaml"
    p.write_text(yaml_text)
    t = load(p)
    resolve_offsets(t)
    out = render_linker_script(t, flash_base=0x30000000)
    assert "MEMORY" in out
    assert "FLASH_CP_A" in out
    assert "ORIGIN = 0x30800000" in out
    assert "LENGTH = 0x400000" in out


def test_linker_empty_when_no_xip():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_linker_script(t, flash_base=0x30000000)
    assert "MEMORY" in out  # block still emitted but empty
    assert "FLASH_" not in out
