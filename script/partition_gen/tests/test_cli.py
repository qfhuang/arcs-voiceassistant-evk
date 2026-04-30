import subprocess
import sys
from pathlib import Path


TOOL_DIR = Path(__file__).parent.parent
FIXTURES = Path(__file__).parent / "fixtures"


def run_cli(args, cwd=None):
    return subprocess.run(
        [sys.executable, str(TOOL_DIR / "partition_gen.py"), *args],
        check=False,
        capture_output=True,
        text=True,
        cwd=cwd,
    )


def test_cli_generates_all_artifacts(tmp_path):
    r = run_cli(
        ["--input", str(FIXTURES / "scanpen_full.yaml"), "--outdir", str(tmp_path)],
    )
    assert r.returncode == 0, r.stderr
    assert (tmp_path / "partitions_gen.h").exists()
    assert (tmp_path / "partitions_gen.c").exists()
    assert (tmp_path / "partitions_gen.cmake").exists()
    # Per-storage pack_config, only storages with packable partitions.
    assert (tmp_path / "pack_config_flash.json").exists()
    assert (tmp_path / "flash.sh").exists()
    assert (tmp_path / "partitions_report.txt").exists()


def test_cli_validation_error_nonzero_exit(tmp_path):
    r = run_cli(
        ["--input", str(FIXTURES / "overlap.yaml"), "--outdir", str(tmp_path)],
    )
    assert r.returncode != 0
    assert "overlap" in r.stderr or "overlap" in r.stdout


def test_cli_uses_stage_dir_file_size_when_filesize_omitted(tmp_path):
    stage_dir = tmp_path / "stage"
    stage_dir.mkdir()
    (stage_dir / "cp.bin").write_bytes(b"x" * 456)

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

    r = run_cli(
        [
            "--input", str(yaml_path),
            "--outdir", str(tmp_path / "out"),
            "--stage-dir", str(stage_dir),
        ],
    )

    assert r.returncode == 0, r.stderr
    cmake_out = (tmp_path / "out" / "partitions_gen.cmake").read_text()
    assert "set(PARTITION_CP_FILESIZE      0x0001C8)" in cmake_out


def test_cli_fails_when_file_missing_for_filesize_resolution(tmp_path):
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
    stage_dir = tmp_path / "missing-stage"
    stage_dir.mkdir()

    r = run_cli(
        [
            "--input", str(yaml_path),
            "--outdir", str(tmp_path / "out"),
            "--stage-dir", str(stage_dir),
        ],
    )

    assert r.returncode != 0
    assert "file not found for filesize resolution" in r.stderr
