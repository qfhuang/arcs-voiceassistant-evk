#!/usr/bin/env bash

set -euo pipefail

usage() {
    cat <<'EOF'
Usage: script/ci/zig_hardware_smoke_ci.sh [options]

Run hardware Zig CI checks for apps/zig-arcs-evb:
  - full Zig regression matrix with package kept
  - cskburn flash of arcs-evb-all.bin
  - serial log smoke test

Options:
  --board <name>       Board passed to zig_regression.sh (default: arcs_evb)
  --serial <device>    Serial device for cskburn and log capture (default: /dev/ttyACM0)
  --burn-baud <baud>   cskburn baud rate (default: 3000000)
  --log-baud <baud>    serial log baud rate (default: 921600)
  --duration <sec>     serial capture duration (default: zig_arcs_evb_smoke.py default)
  --out-dir <path>     Directory for logs (default: /tmp/zig-hardware-smoke-ci-<timestamp>)
  --keep-build-dir     Keep build-zig-regression-* after smoke for debugging
  -h, --help           Show this help

Environment:
  ZIG_CI_BOARD         Same as --board
  ZIG_CI_SERIAL        Same as --serial
  ZIG_CI_BURN_BAUD     Same as --burn-baud
  ZIG_CI_LOG_BAUD      Same as --log-baud
  ZIG_CI_DURATION      Same as --duration
  ZIG_CI_OUT_DIR       Same as --out-dir
  ZIG_CI_KEEP_BUILD_DIR Set to 1 to keep build-zig-regression-* after smoke
EOF
}

ROOT_DIR=$(git rev-parse --show-toplevel 2>/dev/null) || {
    echo "error: script must run inside the voiceassistant git repository" >&2
    exit 2
}

BOARD=${ZIG_CI_BOARD:-arcs_evb}
SERIAL=${ZIG_CI_SERIAL:-/dev/ttyACM0}
BURN_BAUD=${ZIG_CI_BURN_BAUD:-3000000}
LOG_BAUD=${ZIG_CI_LOG_BAUD:-921600}
DURATION=${ZIG_CI_DURATION:-}
OUT_DIR=${ZIG_CI_OUT_DIR:-"/tmp/zig-hardware-smoke-ci-$(date +%Y%m%d-%H%M%S)"}
KEEP_BUILD_DIR=${ZIG_CI_KEEP_BUILD_DIR:-0}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --board)
            BOARD=${2:?missing value for --board}
            shift 2
            ;;
        --serial)
            SERIAL=${2:?missing value for --serial}
            shift 2
            ;;
        --burn-baud)
            BURN_BAUD=${2:?missing value for --burn-baud}
            shift 2
            ;;
        --log-baud)
            LOG_BAUD=${2:?missing value for --log-baud}
            shift 2
            ;;
        --duration)
            DURATION=${2:?missing value for --duration}
            shift 2
            ;;
        --out-dir)
            OUT_DIR=${2:?missing value for --out-dir}
            shift 2
            ;;
        --keep-build-dir)
            KEEP_BUILD_DIR=1
            shift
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

cleanup_build_dir() {
    local build_dir=build-zig-regression-zig_arcs_evb_default_full_package

    if [ "$KEEP_BUILD_DIR" = "1" ]; then
        return 0
    fi

    rm -rf -- "$build_dir"
}

trap cleanup_build_dir EXIT

echo "Zig hardware smoke CI board: $BOARD"
echo "Zig hardware smoke CI out dir: $OUT_DIR"
echo "serial=$SERIAL burn_baud=$BURN_BAUD log_baud=$LOG_BAUD"
echo

echo "[1/2] Zig regression with package"
script/ci/zig_regression.sh --board "$BOARD" --keep-package --out-dir "$OUT_DIR/regression"

IMAGE=build-zig-regression-zig_arcs_evb_default_full_package/arcs-evb-all.bin
if [ ! -f "$IMAGE" ]; then
    echo "error: missing package image: $IMAGE" >&2
    exit 1
fi

echo "[2/2] Hardware smoke"
smoke_args=(
    --image "$IMAGE"
    --serial "$SERIAL"
    --burn-baud "$BURN_BAUD"
    --log-baud "$LOG_BAUD"
    --out-dir "$OUT_DIR/smoke"
)
if [ -n "$DURATION" ]; then
    smoke_args+=(--duration "$DURATION")
fi
script/ci/zig_arcs_evb_smoke.py "${smoke_args[@]}"

echo
echo "Zig hardware smoke CI PASS"
echo "regression_summary=$OUT_DIR/regression/summary.tsv"
echo "smoke_summary=$OUT_DIR/smoke/smoke_summary.tsv"
if [ "$KEEP_BUILD_DIR" = "1" ]; then
    echo "kept_build_dir=build-zig-regression-zig_arcs_evb_default_full_package"
else
    echo "cleaned_build_dir=build-zig-regression-zig_arcs_evb_default_full_package"
fi
