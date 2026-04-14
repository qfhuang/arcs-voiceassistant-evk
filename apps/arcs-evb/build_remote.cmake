# 远端核 (AP) 固件编译
# 使用方式: ./build.sh -S ./apps/arcs-evb -DBUILD_REMOTE=y
# 打包镜像: ./build.sh -S ./apps/arcs-evb -DBUILD_REMOTE=y -DCONFIG_APLICATION_PACK_IMAGES=y

include(ExternalProject)

function(select_existing_resource_dir result_var)
    foreach(candidate ${ARGN})
        if(EXISTS ${candidate})
            set(${result_var} ${candidate} PARENT_SCOPE)
            return()
        endif()
    endforeach()

    list(GET ARGN 0 default_candidate)
    set(${result_var} ${default_candidate} PARENT_SCOPE)
endfunction()

set(REMOTE_AP_SOURCE_DIR ${PROJECT_TOP_DIR}/apps/remote-ap)
set(REMOTE_AP_BINARY_DIR ${CMAKE_BINARY_DIR}/remote-ap)
set(SINGLE_MIC_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/signle-mic)
set(LEGACY_SINGLE_MIC_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/arcs-evb)
set(LEGACY_SINGLE_MIC_TOP_RES_DIR ${PROJECT_TOP_DIR}/res/arcs-evb)
set(DOUBLE_MIC_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/dual-mic)
set(LEGACY_DOUBLE_MIC_TOP_RES_DIR ${PROJECT_TOP_DIR}/res/arcs-evb_double_mic)
set(ROMFS_BINARY_FILE ${CMAKE_BINARY_DIR}/romfs.bin)

set(REMOTE_AP_DUAL_MIC OFF)
if(DEFINED CONFIG_BOARD_DUAL_MIC)
    string(TOUPPER "${CONFIG_BOARD_DUAL_MIC}" REMOTE_AP_BOARD_DUAL_MIC_VALUE)
    if(REMOTE_AP_BOARD_DUAL_MIC_VALUE STREQUAL "Y"
        OR REMOTE_AP_BOARD_DUAL_MIC_VALUE STREQUAL "ON"
        OR REMOTE_AP_BOARD_DUAL_MIC_VALUE STREQUAL "TRUE"
        OR REMOTE_AP_BOARD_DUAL_MIC_VALUE STREQUAL "1")
        set(REMOTE_AP_DUAL_MIC ON)
    endif()
endif()

if(REMOTE_AP_DUAL_MIC)
    set(REMOTE_AP_VARIANT dual-mic)
    set(REMOTE_AP_BOARD_DUAL_MIC y)
    set(REMOTE_AP_BOARD_SINGLE_MIC n)
    # 双麦: AP 独占 8MB PSRAM   
    set(REMOTE_AP_MEM_PSRAM_SIZE 0x00800000)                     
    set(REMOTE_AP_PSRAM_HEAP_SIZE 0x7C6800)                      
    set(REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER 0x760000)
    select_existing_resource_dir(
        REMOTE_AP_RES_DIR
        ${DOUBLE_MIC_RES_DIR}
        ${LEGACY_DOUBLE_MIC_TOP_RES_DIR}
    )
else()
    set(REMOTE_AP_VARIANT single-mic)
    set(REMOTE_AP_BOARD_DUAL_MIC n)
    set(REMOTE_AP_BOARD_SINGLE_MIC y)
    # 单麦: AP 仅 3MB PSRAM (memap.h: MEM_AP_PSRAM_SIZE = 3MB)   
    set(REMOTE_AP_MEM_PSRAM_SIZE 0x00300000)                     
    set(REMOTE_AP_PSRAM_HEAP_SIZE 0x280000)                      
    set(REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER 0x200000) 
    select_existing_resource_dir(
        REMOTE_AP_RES_DIR
        ${SINGLE_MIC_RES_DIR}
        ${LEGACY_SINGLE_MIC_RES_DIR}
        ${LEGACY_SINGLE_MIC_TOP_RES_DIR}
    )
endif()

message(STATUS "Building remote AP for arcs-evb variant: ${REMOTE_AP_VARIANT}")
message(STATUS "Using arcs-evb package resource dir: ${REMOTE_AP_RES_DIR}")

ExternalProject_Add(
    remote_ap
    SOURCE_DIR ${REMOTE_AP_SOURCE_DIR}
    BINARY_DIR ${REMOTE_AP_BINARY_DIR}
    EXCLUDE_FROM_ALL TRUE
    BUILD_BYPRODUCTS ${REMOTE_AP_BINARY_DIR}/arcs.bin
    CMAKE_ARGS
        -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
        -DBOARD=arcs_evb
        -DCONFIG_FILES=
        -DCONFIG_BOARD_DUAL_MIC=${REMOTE_AP_BOARD_DUAL_MIC}
        -DCONFIG_BOARD_SINGLE_MIC=${REMOTE_AP_BOARD_SINGLE_MIC}
        -DCONFIG_MEM_PSRAM_SIZE=${REMOTE_AP_MEM_PSRAM_SIZE}      
        -DCONFIG_PSRAM_HEAP_SIZE=${REMOTE_AP_PSRAM_HEAP_SIZE}    
        -DCONFIG_ALGO_RESOURCE_PSRAM_BUFFER=${REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER}  
        -DBOARD_SEARCH_PATH=${PROJECT_TOP_DIR}/boards
    BUILD_COMMAND ${CMAKE_COMMAND} --build . --target arcs
    INSTALL_COMMAND ""
)

add_custom_target(
    remote_ap_image
    ALL
    COMMAND ${CMAKE_COMMAND} -E echo "Generating ListenAI boot header for remote AP"
    COMMAND ${LISTENAI_TOOLS_MKHDR} arcs.bin
    WORKING_DIRECTORY ${REMOTE_AP_BINARY_DIR}
    COMMENT "Generating remote AP firmware image"
    DEPENDS remote_ap
)

if(CONFIG_APLICATION_PACK_IMAGES)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    set(BIN_PACKER_TOOL ${PROJECT_TOP_DIR}/tools/bin_packer.py)
    set(PACK_CONFIG ${REMOTE_AP_RES_DIR}/pack_config.json)

    if(NOT EXISTS ${PACK_CONFIG})
        message(FATAL_ERROR "Pack config not found: ${PACK_CONFIG}")
    endif()

    add_custom_target(
        copy_remote_ap
        ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory ${REMOTE_AP_RES_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${REMOTE_AP_BINARY_DIR}/arcs.bin
            ${REMOTE_AP_RES_DIR}/ap.bin
        COMMENT "Copying remote AP firmware to ${REMOTE_AP_RES_DIR}/ap.bin"
        DEPENDS remote_ap_image
    )

    add_custom_target(
        copy_cp_firmware
        ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory ${REMOTE_AP_RES_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_BINARY_DIR}/${PROJECT_NAME}.bin
            ${REMOTE_AP_RES_DIR}/cp.bin
        COMMENT "Copying CP firmware to ${REMOTE_AP_RES_DIR}/cp.bin"
        DEPENDS mkhdr
    )

    set(PACK_IMAGES_DEPENDS copy_remote_ap copy_cp_firmware)

    if(NOT REMOTE_AP_DUAL_MIC)
        # 单麦需要额外打包 ROMFS 资源
        add_custom_target(
            copy_romfs_image
            ALL
            COMMAND ${CMAKE_COMMAND} -E make_directory ${REMOTE_AP_RES_DIR}
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${ROMFS_BINARY_FILE}
                ${REMOTE_AP_RES_DIR}/romfs.bin
            COMMENT "Copying ROMFS image to ${REMOTE_AP_RES_DIR}/romfs.bin"
            DEPENDS generate_romfs_image
        )
        list(APPEND PACK_IMAGES_DEPENDS copy_romfs_image)
    endif()

    add_custom_target(
        pack_images
        ALL
        COMMAND ${Python3_EXECUTABLE} ${BIN_PACKER_TOOL} ${PACK_CONFIG} -v
        COMMENT "Packing ${REMOTE_AP_VARIANT} EVB firmware images"
        DEPENDS ${PACK_IMAGES_DEPENDS}
    )
endif()
