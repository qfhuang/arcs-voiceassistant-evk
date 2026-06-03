#!/usr/bin/env bash

set -uo pipefail

usage() {
    cat <<'EOF'
Usage: script/ci/zig_regression.sh [options]

Run the voiceassistant Zig regression matrix:
  - project Zig binding test
  - apps/zig-arcs-evb default, alarm-disabled, Wi-Fi-disabled, and mic variant builds
  - expected existing project Zig apps
  - expected existing project/SDK Zig tests and SDK Zig samples
  - any additional discovered project/SDK Zig app, test, or sample
  - apps/zig-arcs-evb full package build

Options:
  --board <name>       Board passed to build.sh (default: arcs_evb)
  --out-dir <path>     Directory for summary/log files (default: /tmp/zig-regression-<timestamp>)
  --skip-package       Skip the full package build
  --keep-package       Keep the full package build dir for flashing/smoke tests
  -h, --help           Show this help

Environment:
  ZIG_REGRESSION_BOARD         Same as --board
  ZIG_REGRESSION_OUT_DIR       Same as --out-dir
  ZIG_REGRESSION_SKIP_PACKAGE  Set to 1 to skip package
  ZIG_REGRESSION_KEEP_PACKAGE  Set to 1 to keep package build dir
EOF
}

ROOT_DIR=$(git rev-parse --show-toplevel 2>/dev/null) || {
    echo "error: script must run inside the voiceassistant git repository" >&2
    exit 2
}

BOARD=${ZIG_REGRESSION_BOARD:-arcs_evb}
OUT_DIR=${ZIG_REGRESSION_OUT_DIR:-"/tmp/zig-regression-$(date +%Y%m%d-%H%M%S)"}
SKIP_PACKAGE=${ZIG_REGRESSION_SKIP_PACKAGE:-0}
KEEP_PACKAGE=${ZIG_REGRESSION_KEEP_PACKAGE:-0}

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
        --skip-package)
            SKIP_PACKAGE=1
            shift
            ;;
        --keep-package)
            KEEP_PACKAGE=1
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

SUMMARY="$OUT_DIR/summary.tsv"
printf "target\tstatus\tduration_s\tlog\tbuild_dir\n" > "$SUMMARY"

fail=0

EXPECTED_PROJECT_ZIG_TESTS=(
    test/zig/voiceassistant_binding_test
)
EXPECTED_PROJECT_ZIG_APPS=(
    apps/zig-audio-play-rec
    apps/zig_helloworld
)
EXPECTED_SDK_ZIG_TESTS=(
    arcs-sdk/test/zig/binding_test
    arcs-sdk/test/zig/display_test
    arcs-sdk/test/zig/functional_test
)
EXPECTED_SDK_ZIG_SAMPLES=(
    arcs-sdk/samples/libraries/zig/audio_play
    arcs-sdk/samples/libraries/zig/blinky
    arcs-sdk/samples/libraries/zig/helloworld
    arcs-sdk/samples/libraries/zig/wifi_demo
)
KNOWN_ZIG_DIRS=(
    apps/zig-arcs-evb
    "${EXPECTED_PROJECT_ZIG_TESTS[@]}"
    "${EXPECTED_PROJECT_ZIG_APPS[@]}"
    "${EXPECTED_SDK_ZIG_TESTS[@]}"
    "${EXPECTED_SDK_ZIG_SAMPLES[@]}"
)

slugify() {
    local value=$1

    value=${value//[^A-Za-z0-9]/_}
    printf "%s" "$value"
}

has_zig_source() {
    local dir=$1
    local first

    first=$(find "$dir" -name '*.zig' -print -quit)
    [ -n "$first" ]
}

is_known_zig_dir() {
    local dir=$1
    local known

    for known in "${KNOWN_ZIG_DIRS[@]}"; do
        if [ "$dir" = "$known" ]; then
            return 0
        fi
    done

    return 1
}

check_expected_zig_dir() {
    local name=$1
    local dir=$2
    local reason=

    if [ ! -d "$dir" ]; then
        reason="missing expected Zig target dir"
    elif [ ! -f "$dir/CMakeLists.txt" ]; then
        reason="expected Zig target has no CMakeLists.txt"
    elif ! has_zig_source "$dir"; then
        reason="expected Zig target has no .zig source"
    fi

    if [ -n "$reason" ]; then
        echo "error: $reason: $dir" >&2
        printf "%s\t%s\t%s\t%s\t%s\n" "$name" "FAIL" "0" "-" "$dir" | tee -a "$SUMMARY"
        fail=1
        return 1
    fi

    return 0
}

discover_zig_dirs() {
    local base=$1

    if [ ! -d "$base" ]; then
        return 0
    fi

    find "$base" -mindepth 1 -maxdepth 1 -type d -print | sort | while IFS= read -r dir; do
        if [ -f "$dir/CMakeLists.txt" ] && has_zig_source "$dir"; then
            printf "%s\n" "$dir"
        fi
    done
}

remove_build_dir() {
    local build_dir=$1

    case "$build_dir" in
        build-zig-regression-*) ;;
        *)
            echo "error: refusing to remove unexpected build dir: $build_dir" >&2
            exit 2
            ;;
    esac

    rm -rf -- "$build_dir"
}

run_build() {
    local name=$1
    local src=$2
    local keep=$3
    shift 3

    local build_dir="build-zig-regression-${name}"
    local log="$OUT_DIR/${name}.log"
    local start duration status rc

    start=$(date +%s)
    remove_build_dir "$build_dir"

    if ./build.sh -C -S "$src" -B "$build_dir" "-DBOARD=${BOARD}" "$@" >"$log" 2>&1; then
        status=PASS
        rc=0
        if [ "$keep" != "keep" ]; then
            remove_build_dir "$build_dir"
        fi
    else
        status=FAIL
        rc=1
        fail=1
    fi

    duration=$(( $(date +%s) - start ))
    printf "%s\t%s\t%s\t%s\t%s\n" "$name" "$status" "$duration" "$log" "$build_dir" | tee -a "$SUMMARY"
    return "$rc"
}

run_compile_graph_check() {
    local name=$1
    local build_dir=$2
    local log="$OUT_DIR/${name}.log"
    local start duration status rc

    start=$(date +%s)

    if python3 script/ci/check_zig_arcs_evb_compile_graph.py "$build_dir" > "$log" 2>&1; then
        status=PASS
        rc=0
    else
        status=FAIL
        rc=1
        fail=1
    fi

    duration=$(( $(date +%s) - start ))
    printf "%s\t%s\t%s\t%s\t%s\n" "$name" "$status" "$duration" "$log" "$build_dir" | tee -a "$SUMMARY"
    return "$rc"
}

run_discovered_zig_builds() {
    local base=$1
    local target_prefix=$2
    local src

    while IFS= read -r src; do
        if is_known_zig_dir "$src"; then
            continue
        fi

        run_build "${target_prefix}$(slugify "$(basename "$src")")" "$src" clean || true
    done < <(discover_zig_dirs "$base")
}

run_expected_zig_builds() {
    local target_prefix=$1
    shift

    local src name
    for src in "$@"; do
        name="${target_prefix}$(slugify "$(basename "$src")")"
        check_expected_zig_dir "$name" "$src" || continue
        run_build "$name" "$src" clean || true
    done
}

echo "Zig regression board: $BOARD"
echo "Zig regression out dir: $OUT_DIR"
echo

# Project binding/app checks.
run_expected_zig_builds "" "${EXPECTED_PROJECT_ZIG_TESTS[@]}"
run_discovered_zig_builds test/zig ""
run_build zig_arcs_evb_default apps/zig-arcs-evb clean || true
run_build zig_arcs_evb_alarm_disabled apps/zig-arcs-evb clean -DCONFIG_MIDDLEWARE_ALARM=n || true
run_build zig_arcs_evb_dual_mic apps/zig-arcs-evb clean -DCONFIG_BOARD_DUAL_MIC=y || true
run_build zig_arcs_evb_dual_mic_lite apps/zig-arcs-evb clean -DCONFIG_BOARD_DUAL_MIC_LITE=y || true
wifi_disabled_build_dir=build-zig-regression-zig_arcs_evb_wifi_disabled
run_build zig_arcs_evb_wifi_disabled apps/zig-arcs-evb keep -DCONFIG_WIFI_MANAGER=n
wifi_disabled_rc=$?
if [ "$wifi_disabled_rc" -eq 0 ]; then
    run_compile_graph_check zig_arcs_evb_wifi_disabled_compile_graph "$wifi_disabled_build_dir" || true
    remove_build_dir "$wifi_disabled_build_dir"
fi

# Existing project Zig apps.
run_expected_zig_builds app_ "${EXPECTED_PROJECT_ZIG_APPS[@]}"
run_discovered_zig_builds apps app_

# SDK Zig tests.
run_expected_zig_builds sdk_zig_ "${EXPECTED_SDK_ZIG_TESTS[@]}"
run_discovered_zig_builds arcs-sdk/test/zig sdk_zig_

# SDK Zig samples.
run_expected_zig_builds sample_zig_ "${EXPECTED_SDK_ZIG_SAMPLES[@]}"
run_discovered_zig_builds arcs-sdk/samples/libraries/zig sample_zig_

if [ "$SKIP_PACKAGE" = "1" ]; then
    printf "%s\t%s\t%s\t%s\t%s\n" "zig_arcs_evb_default_full_package" "SKIP" "0" "-" "-" | tee -a "$SUMMARY"
else
    package_build_dir=build-zig-regression-zig_arcs_evb_default_full_package
    run_build zig_arcs_evb_default_full_package apps/zig-arcs-evb keep \
        -DBUILD_REMOTE=y -DPACK_IMAGES=y -DCOPY_BINARY=y
    package_rc=$?
    if [ "$package_rc" -eq 0 ]; then
        run_compile_graph_check zig_arcs_evb_firmware_compile_graph "$package_build_dir" || true
        if [ "$KEEP_PACKAGE" != "1" ]; then
            remove_build_dir "$package_build_dir"
        fi
    fi
fi

echo
echo "Zig regression summary: $SUMMARY"
cat "$SUMMARY"

if [ "$KEEP_PACKAGE" = "1" ] && [ "$SKIP_PACKAGE" != "1" ] && [ -f build-zig-regression-zig_arcs_evb_default_full_package/arcs-evb-all.bin ]; then
    echo
    echo "Kept package: build-zig-regression-zig_arcs_evb_default_full_package/arcs-evb-all.bin"
fi

exit "$fail"
