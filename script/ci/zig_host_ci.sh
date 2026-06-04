#!/usr/bin/env bash

set -euo pipefail

usage() {
    cat <<'EOF'
Usage: script/ci/zig_host_ci.sh [options]

Run host-only Zig CI checks for voiceassistant:
  - script syntax and Python syntax checks
  - JSON validation for apps/zig-arcs-evb migration manifest
  - checked-in zig-arcs-evb font asset policy checks
  - diff whitespace checks for main repo and Zig-related submodules
  - full Zig regression matrix, including package build and compile-graph/manifest check

Options:
  --board <name>       Board passed to zig_regression.sh (default: arcs_evb)
  --out-dir <path>     Directory for logs (default: /tmp/zig-host-ci-<timestamp>)
  -h, --help           Show this help

Environment:
  ZIG_CI_BOARD         Same as --board
  ZIG_CI_OUT_DIR       Same as --out-dir
EOF
}

ROOT_DIR=$(git rev-parse --show-toplevel 2>/dev/null) || {
    echo "error: script must run inside the voiceassistant git repository" >&2
    exit 2
}

BOARD=${ZIG_CI_BOARD:-arcs_evb}
OUT_DIR=${ZIG_CI_OUT_DIR:-"/tmp/zig-host-ci-$(date +%Y%m%d-%H%M%S)"}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --board)
            BOARD=${2:?missing value for --board}
            shift 2
            ;;
        --out-dir)
            OUT_DIR=${2:?missing value for --out-dir}
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "error: unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

cd "$ROOT_DIR"
mkdir -p "$OUT_DIR"

echo "Zig host CI board: $BOARD"
echo "Zig host CI out dir: $OUT_DIR"
echo

echo "[1/6] Shell syntax"
bash -n script/ci/zig_regression.sh script/ci/zig_host_ci.sh script/ci/zig_hardware_smoke_ci.sh

echo "[2/6] Python syntax"
python3 -m py_compile \
    script/ci/check_zig_arcs_evb_compile_graph.py \
    script/ci/check_zig_arcs_evb_font_assets.py \
    script/ci/zig_arcs_evb_smoke.py

echo "[3/6] Manifest JSON"
python3 -m json.tool apps/zig-arcs-evb/zig_migration_manifest.json > "$OUT_DIR/zig_migration_manifest.pretty.json"

echo "[4/6] Font assets"
python3 script/ci/check_zig_arcs_evb_font_assets.py

echo "[5/6] Diff whitespace"
git diff --check
git -C arcs-sdk diff --check
git -C modules/ebus diff --check

echo "[6/6] Zig regression"
script/ci/zig_regression.sh --board "$BOARD" --out-dir "$OUT_DIR/regression"

echo
echo "Zig host CI PASS"
echo "summary=$OUT_DIR/regression/summary.tsv"
