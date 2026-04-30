from pathlib import Path
from schema import load, resolve_offsets
from generators.flash_script import render_flash_script


FIXTURES = Path(__file__).parent / "fixtures"


def test_flash_script_routes_by_storage():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_flash_script(t, build_dir="build")
    assert "adb shell recovery" in out
    assert "adb push build/boot.bin /RAW/NAND/0x0" in out
    assert "adb push build/cp.bin /RAW/NAND/0x800000" in out
    assert "adb shell reboot hard" in out


def test_flash_script_skips_partitions_without_file():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_flash_script(t, build_dir="build")
    assert "cp_b" not in out  # no file in minimal fixture
