set(_BOOT_ARCS_BASE "${ARCS_SDK_BASE}")
if(NOT _BOOT_ARCS_BASE)
    set(_BOOT_ARCS_BASE "$ENV{ARCS_BASE}")
endif()

if(NOT _BOOT_ARCS_BASE)
    message(FATAL_ERROR "ARCS_SDK_BASE or ARCS_BASE must be set")
endif()

get_filename_component(_BOOT_STANDALONE_HELPER_DIR "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
get_filename_component(_BOOT_STANDALONE_DEFAULT_ROOT "${_BOOT_STANDALONE_HELPER_DIR}/.." ABSOLUTE)

if(NOT DEFINED BOOT_STANDALONE_UBOOT_ROOT)
    set(BOOT_STANDALONE_UBOOT_ROOT "${_BOOT_STANDALONE_DEFAULT_ROOT}")
endif()

if(NOT DEFINED BOOT_STANDALONE_PROJECT_NAME)
    set(BOOT_STANDALONE_PROJECT_NAME boot)
endif()

if(NOT DEFINED BOOT_STANDALONE_CONFIG_DEFAULT)
    set(BOOT_STANDALONE_CONFIG_DEFAULT "${BOOT_STANDALONE_UBOOT_ROOT}/prj.conf")
endif()

if(NOT DEFINED CONFIG_DEFAULT)
    set(CONFIG_DEFAULT "${BOOT_STANDALONE_CONFIG_DEFAULT}")
endif()

if(DEFINED BOOT_STANDALONE_CONFIG_FINGERPRINT)
    # The outer boot-only wrapper bumps this value when config content changes.
    set(_BOOT_STANDALONE_CONFIG_FINGERPRINT "${BOOT_STANDALONE_CONFIG_FINGERPRINT}")
endif()

function(_boot_standalone_resolve_config_path out_var config_path)
    if(IS_ABSOLUTE "${config_path}")
        set(${out_var} "${config_path}" PARENT_SCOPE)
    else()
        set(${out_var} "${CMAKE_CURRENT_SOURCE_DIR}/${config_path}" PARENT_SCOPE)
    endif()
endfunction()

function(_boot_standalone_bool_from_configs out_var symbol)
    set(_boot_value OFF)

    foreach(_boot_config IN LISTS ARGN)
        if(NOT EXISTS "${_boot_config}")
            continue()
        endif()

        file(
            STRINGS "${_boot_config}" _boot_matches
            REGEX "^(CONFIG_${symbol}=y|# CONFIG_${symbol} is not set)$"
        )

        foreach(_boot_line IN LISTS _boot_matches)
            if(_boot_line STREQUAL "CONFIG_${symbol}=y")
                set(_boot_value ON)
            else()
                set(_boot_value OFF)
            endif()
        endforeach()
    endforeach()

    set(${out_var} "${_boot_value}" PARENT_SCOPE)
endfunction()

function(_boot_standalone_config_has_assignment_in_configs out_var symbol)
    set(_boot_found OFF)

    foreach(_boot_config IN LISTS ARGN)
        if(NOT EXISTS "${_boot_config}")
            continue()
        endif()

        file(
            STRINGS "${_boot_config}" _boot_matches
            REGEX "^(CONFIG_${symbol}=|# CONFIG_${symbol} is not set)$"
        )

        if(_boot_matches)
            set(_boot_found ON)
            break()
        endif()
    endforeach()

    set(${out_var} "${_boot_found}" PARENT_SCOPE)
endfunction()

function(_boot_standalone_config_has_assignment out_var symbol config_path)
    set(_boot_found OFF)

    if(EXISTS "${config_path}")
        file(STRINGS "${config_path}" _boot_matches REGEX "^CONFIG_${symbol}=")
        if(_boot_matches)
            set(_boot_found ON)
        endif()
    endif()

    set(${out_var} "${_boot_found}" PARENT_SCOPE)
endfunction()

_boot_standalone_resolve_config_path(_boot_config_default_path "${CONFIG_DEFAULT}")
set(_BOOT_STANDALONE_CONFIG_SCAN_FILES "${_boot_config_default_path}")
if(DEFINED CONFIG_FILES)
    foreach(_boot_config_file IN LISTS CONFIG_FILES)
        _boot_standalone_resolve_config_path(_boot_config_file_path "${_boot_config_file}")
        list(APPEND _BOOT_STANDALONE_CONFIG_SCAN_FILES "${_boot_config_file_path}")
    endforeach()
endif()

_boot_standalone_bool_from_configs(
    _BOOT_STANDALONE_ENABLE_BOOT_ADB
    BOOT_ADB
    ${_BOOT_STANDALONE_CONFIG_SCAN_FILES}
)
_boot_standalone_bool_from_configs(
    _BOOT_STANDALONE_ENABLE_BOOT_ADB_SYNC
    BOOT_ADB_SYNC
    ${_BOOT_STANDALONE_CONFIG_SCAN_FILES}
)
_boot_standalone_bool_from_configs(
    _BOOT_STANDALONE_ENABLE_BOOT_ADB_BACKEND_CHERRYUSB
    BOOT_ADB_BACKEND_CHERRYUSB
    ${_BOOT_STANDALONE_CONFIG_SCAN_FILES}
)

set(_BOOT_STANDALONE_REQUIRED_CONFIGS "")
if(_BOOT_STANDALONE_ENABLE_BOOT_ADB OR _BOOT_STANDALONE_ENABLE_BOOT_ADB_SYNC)
    if(_BOOT_STANDALONE_ENABLE_BOOT_ADB_BACKEND_CHERRYUSB)
        message(FATAL_ERROR
            "CONFIG_BOOT_ADB_BACKEND_CHERRYUSB is reserved for future support; "
            "only TinyUSB is currently supported"
        )
    endif()

    list(APPEND _BOOT_STANDALONE_REQUIRED_CONFIGS
        "CONFIG_TINY_USB=y"
        "CONFIG_TINY_USB_USE_CUSTOM_CONFIG_FILE=y"
        "CONFIG_TINY_USB_CONFIG_FILE=\"boot_tusb_config.h\""
        "CONFIG_TUSB_APP_CLASS=y"
        "CONFIG_ADB=y"
    )
endif()

if(_BOOT_STANDALONE_ENABLE_BOOT_ADB_SYNC)
    list(APPEND _BOOT_STANDALONE_REQUIRED_CONFIGS
        "CONFIG_HEAP_SIZE=0x30000"
        "CONFIG_PSRAM_HEAP_SIZE=0x300000"
        "CONFIG_ADB_MAX_PAYLOAD_SIZE=32768"
        "CONFIG_FREERTOS_FAST_FUNC_SECTION=\".text\""
    )
endif()

foreach(_boot_default_disabled_symbol CONSOLE LOG)
    _boot_standalone_config_has_assignment_in_configs(
        _boot_has_explicit_setting
        ${_boot_default_disabled_symbol}
        ${_BOOT_STANDALONE_CONFIG_SCAN_FILES}
    )

    if(NOT _boot_has_explicit_setting)
        list(APPEND _BOOT_STANDALONE_REQUIRED_CONFIGS
            "# CONFIG_${_boot_default_disabled_symbol} is not set"
        )
    endif()
endforeach()

if(_BOOT_STANDALONE_REQUIRED_CONFIGS)
    set(_BOOT_STANDALONE_REQUIRED_CONFIG_FILE
        "${CMAKE_BINARY_DIR}/misc/generated/boot_standalone_required.conf"
    )
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/misc/generated")
    file(WRITE "${_BOOT_STANDALONE_REQUIRED_CONFIG_FILE}" "")

    foreach(_boot_required_config IN LISTS _BOOT_STANDALONE_REQUIRED_CONFIGS)
        file(APPEND "${_BOOT_STANDALONE_REQUIRED_CONFIG_FILE}" "${_boot_required_config}\n")
    endforeach()

    list(APPEND CONFIG_FILES "${_BOOT_STANDALONE_REQUIRED_CONFIG_FILE}")
endif()

set(LISTENAI_MODULES_DIR_LIST
    ${_BOOT_ARCS_BASE}/soc/arcs/hal
    ${_BOOT_ARCS_BASE}/modules/freertos
    ${_BOOT_ARCS_BASE}/modules/heap
    ${_BOOT_ARCS_BASE}/modules/tinyusb
    ${_BOOT_ARCS_BASE}/modules/easylogger
    ${_BOOT_ARCS_BASE}/modules/letter-shell
    ${_BOOT_ARCS_BASE}/modules/fs
    ${_BOOT_ARCS_BASE}/boards
    ${_BOOT_ARCS_BASE}/drivers
    ${_BOOT_ARCS_BASE}/components
    ${BOOT_STANDALONE_UBOOT_ROOT}/src
)

find_package(listenai-cmake REQUIRED HINTS ${BOOT_STANDALONE_UBOOT_ROOT} ${_BOOT_ARCS_BASE})

project(${BOOT_STANDALONE_PROJECT_NAME} C CXX ASM)

if(NOT DEFINED BOARD)
    set(BOARD arcs_evb CACHE STRING "Target board")
endif()

message(STATUS "boot target board: ${BOARD}")

listenai_include_directories(
    ${_BOOT_ARCS_BASE}/boards/${BOARD}
)

set(BOOT_STANDALONE_BUILD ON)

set(CONFIG_SOC_ARCS ON)
set(CONFIG_ARCS_AP_CORE ON)
set(CONFIG_HARTID 0)
set(CONFIG_FILE_SYSTEM ON)
set(CONFIG_DISK_DRIVER ON)
set(CONFIG_SDK_MODULE_LETTER_SHELL ON)
set(CONFIG_SDK_MODULE_EASYLOGGER ON)

listenai_add_executable(${PROJECT_NAME})
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--gc-sections)

if(DEFINED CONFIG_BOOT_ADB)
    # Recovery ADB needs TinyUSB state in SRAM, so use a neutral archive name.
    if(TARGET psram_tinyusb)
        set_target_properties(psram_tinyusb PROPERTIES OUTPUT_NAME boot_tinyusb)
    endif()
endif()

if(DEFINED CONFIG_LISA_SDMMC_DEVICE)
    # Standalone boot builds do not enable global whole-archive, so keep SDMMC.
    target_link_libraries(${PROJECT_NAME} PRIVATE
        -Wl,--whole-archive
        lisa_sdmmc_device
        -Wl,--no-whole-archive
    )
endif()

listenai_add_linker_section(
    FILE ${BOOT_STANDALONE_UBOOT_ROOT}/linker/boot-components.ld
    SLOT COMPONENTS
    SORT_KEY "05-boot"
)

set(BOOT_STANDALONE_FLASH_BASE 0x30000000)
set(BOOT_STANDALONE_FLASH_SIZE 0x3F000)
set(BOOT_STANDALONE_CONFIG_BASE 0x3003d000)

listenai_compile_definitions(
    CONFIG_BOARD_NAME="${BOARD}"
    CONFIG_ARCS_AP_CORE=1
    CONFIG_HARTID=0
    CONFIG_MEM_SRAM_BASE=0x20050000
    CONFIG_MEM_SRAM_SIZE=0x60000
    CONFIG_MEM_FLASH_BASE=${BOOT_STANDALONE_FLASH_BASE}
    CONFIG_MEM_FLASH_SIZE=${BOOT_STANDALONE_FLASH_SIZE}
    CONFIG_MEM_ILM_BASE=0x00080000
    CONFIG_MEM_ILM_SIZE=0x4000
    CONFIG_MEM_DLM_BASE=0x00100000
    CONFIG_MEM_DLM_SIZE=0x2000
    CONFIG_MEM_INTERRUPT_STACK_SIZE=0x2000
    CONFIG_MEM_HEAP_SIZE=512
)

set(_BOOT_STANDALONE_FALLBACK_DEFINITIONS "")
set(_BOOT_STANDALONE_GENERATED_CONFIG "${CMAKE_BINARY_DIR}/.config")

_boot_standalone_config_has_assignment(
    _BOOT_STANDALONE_HAS_LSFS_MAX_NUMBER
    LSFS_MAX_NUMBER
    "${_BOOT_STANDALONE_GENERATED_CONFIG}"
)
if(NOT _BOOT_STANDALONE_HAS_LSFS_MAX_NUMBER)
    list(APPEND _BOOT_STANDALONE_FALLBACK_DEFINITIONS CONFIG_LSFS_MAX_NUMBER=8)
endif()

_boot_standalone_config_has_assignment(
    _BOOT_STANDALONE_HAS_EASYLOGGER_LINE_BUF_SIZE
    EASYLOGGER_LINE_BUF_SIZE
    "${_BOOT_STANDALONE_GENERATED_CONFIG}"
)
if(NOT _BOOT_STANDALONE_HAS_EASYLOGGER_LINE_BUF_SIZE)
    list(APPEND _BOOT_STANDALONE_FALLBACK_DEFINITIONS CONFIG_EASYLOGGER_LINE_BUF_SIZE=256)
endif()

if(_BOOT_STANDALONE_FALLBACK_DEFINITIONS)
    listenai_compile_definitions(${_BOOT_STANDALONE_FALLBACK_DEFINITIONS})
endif()

listenai_set_linker_script(${_BOOT_ARCS_BASE}/soc/common/system.ld)

set(BOOT_STANDALONE_TARGET "${PROJECT_NAME}")
set(BOOT_STANDALONE_BIN_PATH "${CMAKE_BINARY_DIR}/${PROJECT_NAME}.bin")
