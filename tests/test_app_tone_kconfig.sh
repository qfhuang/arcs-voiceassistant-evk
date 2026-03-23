#!/usr/bin/env bash

set -euo pipefail

ROOT_DIR=$(cd "$(dirname "$0")/.." && pwd)
APP_TONE_C="$ROOT_DIR/apps/arcs-evb/tone/app_tone.c"
APP_KCONFIG="$ROOT_DIR/apps/arcs-evb/tone/Kconfig"
TOP_KCONFIG="$ROOT_DIR/apps/arcs-evb/Kconfig"
PRJ_CONF="$ROOT_DIR/apps/arcs-evb/prj.conf"

grep -q 'config APP_TONE_FLASH_ADDR' "$APP_KCONFIG"
grep -q 'rsource "tone/Kconfig"' "$TOP_KCONFIG"
grep -q 'CONFIG_APP_TONE_FLASH_ADDR=0x30200000' "$PRJ_CONF"
grep -q 'CONFIG_APP_TONE_FLASH_ADDR' "$APP_TONE_C"

if grep -q '(void\\*)0x30200000' "$APP_TONE_C"; then
  echo "hard-coded tone address still exists in app_tone.c" >&2
  exit 1
fi

echo "test_app_tone_kconfig.sh: PASS"
