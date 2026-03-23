#!/usr/bin/env bash

set -euo pipefail

ROOT_DIR=$(cd "$(dirname "$0")/.." && pwd)
PREP_ASSETS="$ROOT_DIR/tools/prepare_uiboot_multiapps_assets.py"

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT

UI_BOOT_BIN="$TMP_DIR/ui_boot.bin"
SINGLE_CP_BIN="$TMP_DIR/single_cp.bin"
DUAL_CP_BIN="$TMP_DIR/dual_cp.bin"
OUT_DIR="$TMP_DIR/out"
RES_ROOT="$TMP_DIR/res"
CONFIG_PATH="$TMP_DIR/multiapp_config.json"
BOOT_OUT_DIR="$OUT_DIR/boot"

mkdir -p "$TMP_DIR/single" "$TMP_DIR/dual"
mkdir -p "$RES_ROOT/arcs-evb/algo" "$RES_ROOT/arcs-evb_double_mic/algo"

printf 'boot' > "$UI_BOOT_BIN"
printf 'single-cp' > "$SINGLE_CP_BIN"
printf 'dual-cp' > "$DUAL_CP_BIN"

printf 'single-ap' > "$RES_ROOT/arcs-evb/ap.bin"
printf 'single-tone' > "$RES_ROOT/arcs-evb/tone.bin"
printf 'single-algo' > "$RES_ROOT/arcs-evb/algo/algo.bin"
printf '{"mode":"single"}' > "$RES_ROOT/arcs-evb/algo/wrap.json"

printf 'dual-ap' > "$RES_ROOT/arcs-evb_double_mic/ap.bin"
printf 'dual-tone' > "$RES_ROOT/arcs-evb_double_mic/tone.bin"
printf 'dual-algo-original-name' > "$RES_ROOT/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin"
printf '{"mode":"dual"}' > "$RES_ROOT/arcs-evb_double_mic/algo/wrap.json"

cat > "$CONFIG_PATH" <<'EOF'
{
  "version": "1.0",
  "apps": [
    {
      "app_name": "ARCS EVB Single Mic",
      "description": "single",
      "images": [
        { "bin_path": "res/arcs-evb/ap.bin", "flash_addr": "0x100000" },
        { "bin_path": "res/arcs-evb/tone.bin", "flash_addr": "0x200000" },
        { "bin_path": "res/arcs-evb/algo/algo.bin", "flash_addr": "0x300000" },
        { "bin_path": "res/arcs-evb/algo/wrap.json", "flash_addr": "0x5d0000" },
        { "bin_path": "out/assets/arcs-evb-single/cp.bin", "flash_addr": "0x800000" }
      ]
    },
    {
      "app_name": "ARCS EVB Dual Mic",
      "description": "dual",
      "images": [
        { "bin_path": "res/arcs-evb_double_mic/ap.bin", "flash_addr": "0x100000" },
        { "bin_path": "res/arcs-evb_double_mic/tone.bin", "flash_addr": "0x200000" },
        { "bin_path": "out/assets/arcs-evb-dual/algo.bin", "flash_addr": "0x300000" },
        { "bin_path": "res/arcs-evb_double_mic/algo/wrap.json", "flash_addr": "0x5d0000" },
        { "bin_path": "out/assets/arcs-evb-dual/cp.bin", "flash_addr": "0x800000" }
      ]
    }
  ]
}
EOF

python3 "$PREP_ASSETS" \
  --ui-boot-bin "$UI_BOOT_BIN" \
  --single-cp-bin "$SINGLE_CP_BIN" \
  --dual-cp-bin "$DUAL_CP_BIN" \
  --dual-algo-bin "$RES_ROOT/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin" \
  --resource-root "$RES_ROOT" \
  --assets-root "$OUT_DIR/assets" \
  --boot-out-root "$BOOT_OUT_DIR"

(cd "$TMP_DIR" && uvx multiapp-packager -c "$(basename "$CONFIG_PATH")" -o out/multiapps)

test ! -f "$RES_ROOT/arcs-evb/boot.bin"
test ! -f "$RES_ROOT/arcs-evb_double_mic/boot.bin"
test -f "$BOOT_OUT_DIR/arcs-evb/boot.bin"
test -f "$BOOT_OUT_DIR/arcs-evb_double_mic/boot.bin"
cmp "$UI_BOOT_BIN" "$BOOT_OUT_DIR/arcs-evb/boot.bin"
cmp "$UI_BOOT_BIN" "$BOOT_OUT_DIR/arcs-evb_double_mic/boot.bin"

test -f "$OUT_DIR/assets/arcs-evb-single/cp.bin"
test -f "$OUT_DIR/assets/arcs-evb-dual/cp.bin"
test -f "$OUT_DIR/assets/arcs-evb-dual/algo.bin"

test -f "$OUT_DIR/multiapps/ARCS EVB Single Mic/config.json"
test -f "$OUT_DIR/multiapps/ARCS EVB Single Mic/image/ap.bin"
test -f "$OUT_DIR/multiapps/ARCS EVB Single Mic/image/cp.bin"

test -f "$OUT_DIR/multiapps/ARCS EVB Dual Mic/config.json"
test -f "$OUT_DIR/multiapps/ARCS EVB Dual Mic/image/ap.bin"
test -f "$OUT_DIR/multiapps/ARCS EVB Dual Mic/image/algo.bin"
test -f "$OUT_DIR/multiapps/ARCS EVB Dual Mic/image/cp.bin"

python3 - "$OUT_DIR" <<'PY'
import json
import sys
from pathlib import Path

out_dir = Path(sys.argv[1])
expected = [
    ("ap.bin", "0x100000"),
    ("tone.bin", "0x200000"),
    ("algo.bin", "0x300000"),
    ("wrap.json", "0x5d0000"),
    ("cp.bin", "0x800000"),
]

for app_name in ["ARCS EVB Single Mic", "ARCS EVB Dual Mic"]:
    config_path = out_dir / "multiapps" / app_name / "config.json"
    data = json.loads(config_path.read_text())
    assert data["app_name"] == app_name, data["app_name"]
    images = data["image"]
    assert len(images) == len(expected), len(images)
    for item, (filename, addr) in zip(images, expected):
        assert item["file"] == filename, item
        assert item["copy_to"]["addr"] == addr, item
        assert len(item["md5"]) == 32, item["md5"]
        assert (out_dir / "multiapps" / app_name / "image" / filename).is_file(), filename
PY

echo "test_uiboot_multiapps_pack.sh: PASS"
