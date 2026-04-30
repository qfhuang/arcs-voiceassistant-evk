from pathlib import Path
from schema import load, resolve_offsets
from generators.report import render_report


FIXTURES = Path(__file__).parent / "fixtures"


def test_report_contains_layout_and_gaps():
    t = load(FIXTURES / "scanpen_minimal.yaml")
    resolve_offsets(t)
    out = render_report(t)
    assert "scanpen_test" in out
    assert "flash" in out
    assert "boot" in out
    assert "cp_a" in out
    assert "0x000000" in out
    assert "0x800000" in out
    # gap between boot end (0x40000) and cp_a start (0x800000)
    assert "<gap>" in out
