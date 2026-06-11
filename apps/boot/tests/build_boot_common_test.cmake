cmake_minimum_required(VERSION 3.13)

set(BUILD_BOOT_COMMON_TEST_MODE ON)
get_filename_component(_boot_test_dir "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
get_filename_component(_boot_dir "${_boot_test_dir}/.." ABSOLUTE)
get_filename_component(PROJECT_TOP_DIR "${_boot_dir}/../.." ABSOLUTE)

include("${_boot_dir}/build_boot_common.cmake")

set(CMAKE_BINARY_DIR "${PROJECT_TOP_DIR}/build/boot-common-test")
set(CMAKE_CURRENT_SOURCE_DIR "${PROJECT_TOP_DIR}/apps/aopu-yuba")
set(BOOT_RES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/res")
set(PARTITION_BOOT_OFFSET 0x000000)
set(PARTITION_BOOT_SIZE 0x040000)
set(PARTITION_AP_OFFSET 0x040000)
set(PARTITION_AP_SIZE 0x0C0000)
set(PARTITION_CP_OFFSET 0x500000)
set(PARTITION_CP_SIZE 0x300000)
set(PARTITION_EASYFLASH_OFFSET 0xF00000)
set(PARTITION_EASYFLASH_SIZE 0x002000)
set(CONFIG_BOOT_CONTROL_STORE_SIZE 4096)

_build_boot_prepare_config(_config_file)

file(READ "${_config_file}" _config)

foreach(_expected
    "CONFIG_MEM_FLASH_BASE=0x30000000"
    "CONFIG_MEM_FLASH_SIZE=0x040000"
    "CONFIG_BOOT_FLASH_SIZE=0x040000"
    "CONFIG_APPLICATION_ADDRESS=0x30040000"
    "CONFIG_BOOT_CP_ENTRY=0x30040000"
    "CONFIG_BOOT_CONTROL_STORE_BASE_ADDR=0x3003E000"
    "CONFIG_BOOT_CONTROL_STORE_SIZE=4096"
)
    if(NOT _config MATCHES "(^|\n)${_expected}(\n|$)")
        message(FATAL_ERROR "Missing expected config: ${_expected}\nActual config:\n${_config}")
    endif()
endforeach()

message(STATUS "build_boot_common config derivation test passed")

foreach(_unexpected
    "CONFIG_BOOT_OTA_SOURCE_TF=y"
    "CONFIG_BOOT_ADB_SDMMC_RAW=y"
    "CONFIG_BOOT_ADB_SDMMC_FS=y"
)
    if(_config MATCHES "(^|\n)${_unexpected}(\n|$)")
        message(FATAL_ERROR
            "Default boot config should not contain SDMMC/TF config: ${_unexpected}\n"
            "Actual config:\n${_config}"
        )
    endif()
endforeach()

message(STATUS "build_boot_common default SDMMC/TF exclusion test passed")

set(CMAKE_BINARY_DIR "${PROJECT_TOP_DIR}/build/boot-common-test-explicit")
set(CONFIG_BOOT_CONTROL_STORE_BASE_ADDR 0x3002E000)
_build_boot_prepare_config(_explicit_config_file)
file(READ "${_explicit_config_file}" _explicit_config)

if(NOT _explicit_config MATCHES "(^|\n)CONFIG_BOOT_CONTROL_STORE_BASE_ADDR=0x3002E000(\n|$)")
    message(FATAL_ERROR
        "Explicit CONFIG_BOOT_CONTROL_STORE_BASE_ADDR was not preserved\n"
        "Actual config:\n${_explicit_config}"
    )
endif()

message(STATUS "build_boot_common explicit config override test passed")

set(CMAKE_BINARY_DIR "${PROJECT_TOP_DIR}/build/boot-common-test-extra")
unset(CONFIG_BOOT_CONTROL_STORE_BASE_ADDR)
set(BOOT_EXTRA_CONFIGS
    "CONFIG_BOOT_OTA_SOURCE_TF=y"
    "CONFIG_BOOT_ADB_SDMMC_RAW=y"
    "CONFIG_BOOT_ADB_SDMMC_FS=y"
    "CONFIG_BOOT_DUAL_FLASH=y"
    "CONFIG_DISK_SDMMC_START_SECTOR_NUMBER=1048576"
)
_build_boot_prepare_config(_extra_config_file)
file(READ "${_extra_config_file}" _extra_config)

foreach(_expected
    "CONFIG_BOOT_OTA_SOURCE_TF=y"
    "CONFIG_BOOT_ADB_SDMMC_RAW=y"
    "CONFIG_BOOT_ADB_SDMMC_FS=y"
    "CONFIG_BOOT_DUAL_FLASH=y"
    "CONFIG_DISK_SDMMC_START_SECTOR_NUMBER=1048576"
)
    if(NOT _extra_config MATCHES "(^|\n)${_expected}(\n|$)")
        message(FATAL_ERROR
            "Missing expected extra config: ${_expected}\n"
            "Actual config:\n${_extra_config}"
        )
    endif()
endforeach()

message(STATUS "build_boot_common extra config test passed")

set(CMAKE_BINARY_DIR "${PROJECT_TOP_DIR}/build/boot-common-test-binary-dir")
set(BOOT_BINARY_DIR "${CMAKE_BINARY_DIR}/boot-firmware")
unset(BOOT_EXTRA_CONFIGS)
_build_boot_prepare_config(_binary_dir_config_file)

if(NOT _binary_dir_config_file STREQUAL "${BOOT_BINARY_DIR}/config/app.config")
    message(FATAL_ERROR
        "BOOT_BINARY_DIR was not used for generated config\n"
        "Expected: ${BOOT_BINARY_DIR}/config/app.config\n"
        "Actual: ${_binary_dir_config_file}"
    )
endif()

unset(BOOT_BINARY_DIR)

message(STATUS "build_boot_common binary dir config test passed")

set(CMAKE_BINARY_DIR "${PROJECT_TOP_DIR}/build/boot-common-test-custom-dir")
set(BOOT_CONFIG_DIR "${CMAKE_BINARY_DIR}/api/config")
unset(BOOT_EXTRA_CONFIGS)
_build_boot_prepare_config(_custom_dir_config_file)

if(NOT _custom_dir_config_file STREQUAL "${BOOT_CONFIG_DIR}/app.config")
    message(FATAL_ERROR
        "BOOT_CONFIG_DIR was not used for generated config\n"
        "Expected: ${BOOT_CONFIG_DIR}/app.config\n"
        "Actual: ${_custom_dir_config_file}"
    )
endif()

unset(BOOT_CONFIG_DIR)

message(STATUS "build_boot_common custom config dir test passed")
