# Boot firmware build/stage helper.
# Usage: ./build.sh -S ./apps/arcs-evb -DBUILD_BOOT=y

set(BOOT_RES_DIR ${_evb_stage_dir})
set(BOOT_FLASH_XIP_BASE ${_evb_flash_xip_base})

include(${PROJECT_TOP_DIR}/apps/boot/build_boot_common.cmake)
