# Boot public API library build/stage helper.
# Usage: ./build.sh -S ./apps/arcs-evb -DBUILD_BOOT_API=y

set(BOOT_FLASH_XIP_BASE ${_evb_flash_xip_base})

include(${PROJECT_TOP_DIR}/apps/boot-api/build_boot_api_common.cmake)
