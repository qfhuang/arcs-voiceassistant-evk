cmake_minimum_required(VERSION 3.19)

project(boot NONE)

include(ExternalProject)

if(NOT DEFINED ARCS_SDK_BASE)
    set(ARCS_SDK_BASE "$ENV{ARCS_BASE}")
endif()

if(NOT ARCS_SDK_BASE)
    message(FATAL_ERROR "ARCS_SDK_BASE or ARCS_BASE is required")
endif()

if(NOT DEFINED BOOT_STANDALONE_CONFIG_DEFAULT)
    set(BOOT_STANDALONE_CONFIG_DEFAULT ${CMAKE_CURRENT_SOURCE_DIR}/prj.conf)
endif()

set(_boot_config_files)
if(DEFINED CONFIG_FILES)
    list(APPEND _boot_config_files ${CONFIG_FILES})
endif()

set(_boot_fingerprint_input)
foreach(_boot_config ${BOOT_STANDALONE_CONFIG_DEFAULT} ${_boot_config_files})
    if(EXISTS ${_boot_config})
        file(SHA256 ${_boot_config} _boot_config_hash)
        string(APPEND _boot_fingerprint_input ":${_boot_config_hash}")
    endif()
endforeach()

if(_boot_fingerprint_input)
    string(SHA256 _boot_config_fingerprint "${_boot_fingerprint_input}")
endif()

string(REPLACE ";" "|" _boot_config_files_arg "${_boot_config_files}")

set(_boot_external_binary_dir ${CMAKE_BINARY_DIR}/boot)
set(_boot_external_output ${_boot_external_binary_dir}/${PROJECT_NAME}.bin)
set(_boot_output ${CMAKE_BINARY_DIR}/boot.bin)

set(_boot_extra_cmake_args)
if(DEFINED CHIP)
    list(APPEND _boot_extra_cmake_args -DCHIP=${CHIP})
endif()
if(DEFINED BOARD_SEARCH_PATH)
    list(APPEND _boot_extra_cmake_args -DBOARD_SEARCH_PATH=${BOARD_SEARCH_PATH})
endif()
if(DEFINED LISTENAI_TOOLS_PATH)
    list(APPEND _boot_extra_cmake_args -DLISTENAI_TOOLS_PATH=${LISTENAI_TOOLS_PATH})
endif()
if(DEFINED _boot_config_fingerprint)
    list(APPEND _boot_extra_cmake_args
        -DBOOT_STANDALONE_CONFIG_FINGERPRINT=${_boot_config_fingerprint}
    )
endif()

ExternalProject_Add(
    boot_external
    SOURCE_DIR ${ARCS_SDK_BASE}/system/uboot
    BINARY_DIR ${_boot_external_binary_dir}
    LIST_SEPARATOR "|"
    CMAKE_ARGS
        -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DBOARD=${BOARD}
        -DARCS_SDK_BASE=${ARCS_SDK_BASE}
        -DBOOT_STANDALONE_PROJECT_NAME=${PROJECT_NAME}
        -DBOOT_STANDALONE_CONFIG_DEFAULT=${BOOT_STANDALONE_CONFIG_DEFAULT}
        -DCONFIG_FILES=${_boot_config_files_arg}
        ${_boot_extra_cmake_args}
    BUILD_COMMAND ${CMAKE_COMMAND} --build .
    INSTALL_COMMAND ""
)

add_custom_target(
    boot_only_artifact
    ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_boot_external_output} ${_boot_output}
    DEPENDS boot_external
    COMMENT "Generating ${_boot_output}"
)
