#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
VOICE_ROOT=$(cd "$SCRIPT_DIR/.." && pwd)
WORKSPACE_ROOT=$(cd "$VOICE_ROOT/.." && pwd)
UI_BOOT_ROOT="$WORKSPACE_ROOT/ui_boot"

UI_BOOT_BUILD_DIR="$UI_BOOT_ROOT/build"
VOICE_SINGLE_BUILD_DIR="$VOICE_ROOT/build_single"
VOICE_DUAL_BUILD_DIR="$VOICE_ROOT/build_dual"
OUTPUT_DIR="$VOICE_ROOT/out/uiboot_evb_sdcard"
RESOURCE_ROOT="$VOICE_ROOT/res"
DUAL_CONF="$VOICE_ROOT/apps/arcs-evb/arcs_evb.conf"
ASSETS_ROOT="$OUTPUT_DIR/assets"
BOOT_OUTPUT_ROOT="$OUTPUT_DIR/boot"
MULTIAPP_CONFIG="$VOICE_ROOT/multiapp_config.json"

resolve_cp_bin() {
    local build_dir="$1"
    local merged="$build_dir/arcs-evb.bin"
    local pure="$build_dir/arcs-evb.bin.without.boot"

    if [[ -f "$pure" ]]; then
        printf '%s\n' "$pure"
        return 0
    fi
    if [[ -f "$merged" ]]; then
        printf '%s\n' "$merged"
        return 0
    fi

    echo "Missing CP binary under $build_dir" >&2
    return 1
}

echo "==> Building ui_boot"
bash "$UI_BOOT_ROOT/build.sh" -C -B "$UI_BOOT_BUILD_DIR"

echo "==> Building voiceassistant single-mic"
bash "$VOICE_ROOT/build.sh" -S "$VOICE_ROOT/apps/arcs-evb" -C -B "$VOICE_SINGLE_BUILD_DIR"

echo "==> Building voiceassistant dual-mic"
bash "$VOICE_ROOT/build.sh" -S "$VOICE_ROOT/apps/arcs-evb" -C -B "$VOICE_DUAL_BUILD_DIR" "-DCONFIG_FILES=$DUAL_CONF"

SINGLE_CP_BIN=$(resolve_cp_bin "$VOICE_SINGLE_BUILD_DIR")
DUAL_CP_BIN=$(resolve_cp_bin "$VOICE_DUAL_BUILD_DIR")

echo "==> Generating ui_boot TF-card multiapps packages"
mkdir -p "$OUTPUT_DIR"
python3 - "$OUTPUT_DIR/multiapps" <<'PY'
import shutil
import sys
from pathlib import Path

shutil.rmtree(Path(sys.argv[1]), ignore_errors=True)
PY
python3 - "$ASSETS_ROOT" <<'PY'
import shutil
import sys
from pathlib import Path

shutil.rmtree(Path(sys.argv[1]), ignore_errors=True)
PY
python3 - "$BOOT_OUTPUT_ROOT" <<'PY'
import shutil
import sys
from pathlib import Path

shutil.rmtree(Path(sys.argv[1]), ignore_errors=True)
PY

python3 "$VOICE_ROOT/tools/prepare_uiboot_multiapps_assets.py" \
  --ui-boot-bin "$UI_BOOT_BUILD_DIR/boot.bin" \
  --single-cp-bin "$SINGLE_CP_BIN" \
  --dual-cp-bin "$DUAL_CP_BIN" \
  --dual-algo-bin "$RESOURCE_ROOT/arcs-evb_double_mic/algo/aopu.arcs.v1.0.0.bin" \
  --resource-root "$RESOURCE_ROOT" \
  --assets-root "$ASSETS_ROOT" \
  --boot-out-root "$BOOT_OUTPUT_ROOT"

(
  cd "$VOICE_ROOT"
  uvx multiapp-packager -c "$MULTIAPP_CONFIG" -o "$OUTPUT_DIR/multiapps"
)

echo "==> Done"
echo "boot.bin: $UI_BOOT_BUILD_DIR/boot.bin"
echo "boot out: $BOOT_OUTPUT_ROOT"
echo "single cp: $SINGLE_CP_BIN"
echo "dual cp: $DUAL_CP_BIN"
echo "assets root: $ASSETS_ROOT"
echo "multiapp config: $MULTIAPP_CONFIG"
echo "sdcard dir: $OUTPUT_DIR"
