# 远端核 (AP) 固件编译
# 使用方式: ./build.sh -S ./apps/arcs-evb -DBUILD_REMOTE=y
# 仅打包已暂存镜像: ./build.sh -S ./apps/arcs-evb -DPACK_IMAGES=y
# 构建远端核并打包镜像: ./build.sh -S ./apps/arcs-evb -DBUILD_REMOTE=y -DPACK_IMAGES=y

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
set(SINGLE_MIC_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/single-mic)
set(SINGLE_MIC_ROMFS_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/single-mic-romfs)
set(LEGACY_SINGLE_MIC_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/arcs-evb)
set(LEGACY_SINGLE_MIC_TOP_RES_DIR ${PROJECT_TOP_DIR}/res/arcs-evb)
set(DOUBLE_MIC_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/dual-mic)
set(DOUBLE_MIC_LITE_RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/res/dual-mic-lite)
set(LEGACY_DOUBLE_MIC_TOP_RES_DIR ${PROJECT_TOP_DIR}/res/arcs-evb_double_mic)
set(ROMFS_BINARY_FILE ${CMAKE_BINARY_DIR}/romfs.bin)
set(PACK_AP_IMAGE ${REMOTE_AP_BINARY_DIR}/arcs.bin)
set(PACK_CP_IMAGE ${CMAKE_BINARY_DIR}/${PROJECT_NAME}.bin)

# ARCS_EVB_VARIANT 由 apps/arcs-evb/CMakeLists.txt 在 include 之前设置
set(REMOTE_AP_VARIANT ${ARCS_EVB_VARIANT})
set(REMOTE_AP_DUAL_MIC OFF)
set(REMOTE_AP_NEEDS_ROMFS OFF)
set(REMOTE_AP_EXTRA_CONFIG_ARGS)

if(ARCS_EVB_VARIANT STREQUAL "dual-mic" OR ARCS_EVB_VARIANT STREQUAL "dual-mic-lite")
    set(REMOTE_AP_DUAL_MIC ON)
    set(REMOTE_AP_OVERLAY_CONF overlay_wakeup_dual.conf)
    # 标准双麦: AP 独占 8MB PSRAM
    set(REMOTE_AP_MEM_PSRAM_SIZE 0x00800000)
    set(REMOTE_AP_PSRAM_HEAP_SIZE 0x7C6800)
    set(REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER 0x760000)
    if(ARCS_EVB_VARIANT STREQUAL "dual-mic-lite")
        # 双麦 lite: AP/CP 共享 8MB PSRAM，AP 3MB + CP 5MB。
        set(REMOTE_AP_MEM_PSRAM_SIZE 0x00300000)
        set(REMOTE_AP_PSRAM_HEAP_SIZE 0x2C0000)
        set(REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER 0x260000)
        list(APPEND REMOTE_AP_EXTRA_CONFIG_ARGS
            -DCONFIG_ACOMP_WAKEUP_DUAL_MIC_LITE=y
            -DCONFIG_ACOMP_WAKEUP_DUAL_MIC_STANDARD=n
        )
        select_existing_resource_dir(
            REMOTE_AP_RES_DIR
            ${DOUBLE_MIC_LITE_RES_DIR}
            ${DOUBLE_MIC_RES_DIR}
            ${LEGACY_DOUBLE_MIC_TOP_RES_DIR}
        )
    else()
        select_existing_resource_dir(
            REMOTE_AP_RES_DIR
            ${DOUBLE_MIC_RES_DIR}
            ${LEGACY_DOUBLE_MIC_TOP_RES_DIR}
        )
    endif()
else()
    # 单麦: AP 仅 3MB PSRAM (single-mic 与 single-mic-romfs 同配)
    set(REMOTE_AP_OVERLAY_CONF )
    set(REMOTE_AP_MEM_PSRAM_SIZE 0x00300000)
    set(REMOTE_AP_PSRAM_HEAP_SIZE 0x280000)
    set(REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER 0x200000)
    if(ARCS_EVB_VARIANT STREQUAL "single-mic-romfs")
        set(REMOTE_AP_NEEDS_ROMFS ON)
        select_existing_resource_dir(
            REMOTE_AP_RES_DIR
            ${SINGLE_MIC_ROMFS_RES_DIR}
            ${LEGACY_SINGLE_MIC_RES_DIR}
            ${LEGACY_SINGLE_MIC_TOP_RES_DIR}
        )
    else()
        select_existing_resource_dir(
            REMOTE_AP_RES_DIR
            ${SINGLE_MIC_RES_DIR}
            ${LEGACY_SINGLE_MIC_RES_DIR}
            ${LEGACY_SINGLE_MIC_TOP_RES_DIR}
        )
    endif()
endif()

set(PACK_STAGED_AP_IMAGE ${REMOTE_AP_RES_DIR}/ap.bin)
set(PACK_STAGED_CP_IMAGE ${REMOTE_AP_RES_DIR}/cp.bin)

message(STATUS "Using arcs-evb package resource dir: ${REMOTE_AP_RES_DIR}")

if(BUILD_REMOTE)
    message(STATUS "Building remote AP for arcs-evb variant: ${REMOTE_AP_VARIANT}")

    ExternalProject_Add(
        remote_ap
        SOURCE_DIR ${REMOTE_AP_SOURCE_DIR}
        BINARY_DIR ${REMOTE_AP_BINARY_DIR}
        EXCLUDE_FROM_ALL TRUE
        BUILD_BYPRODUCTS ${REMOTE_AP_BINARY_DIR}/arcs.bin
        CMAKE_ARGS
            -DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}
            -DBOARD=${BOARD}
            -DCONFIG_FILES=${REMOTE_AP_OVERLAY_CONF}
            -DCONFIG_MEM_FLASH_BASE=${CONFIG_MEM_AP_FLASH_BASE}
            -DCONFIG_MEM_FLASH_SIZE=${CONFIG_MEM_AP_FLASH_SIZE}
            -DCONFIG_BOOT_CP_ENTRY=${CONFIG_MEM_FLASH_BASE}
            -DCONFIG_MEM_PSRAM_SIZE=${REMOTE_AP_MEM_PSRAM_SIZE}
            -DCONFIG_PSRAM_HEAP_SIZE=${REMOTE_AP_PSRAM_HEAP_SIZE}
            -DCONFIG_ALGO_RESOURCE_PSRAM_BUFFER=${REMOTE_AP_ALGO_RESOURCE_PSRAM_BUFFER}
            ${REMOTE_AP_EXTRA_CONFIG_ARGS}
            $<$<BOOL:${BOARD_SEARCH_PATH}>:-DBOARD_SEARCH_PATH=${BOARD_SEARCH_PATH}>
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
endif()

if(COPY_BINARY)
    if(BUILD_REMOTE)
        add_custom_target(
            copy_remote_ap
            ALL
            COMMAND ${CMAKE_COMMAND} -E make_directory ${REMOTE_AP_RES_DIR}
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${PACK_AP_IMAGE}
                ${PACK_STAGED_AP_IMAGE}
            COMMENT "Copying remote AP firmware to ${REMOTE_AP_RES_DIR}/ap.bin"
            DEPENDS remote_ap_image
        )
    endif()

    add_custom_target(
        copy_cp_firmware
        ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory ${REMOTE_AP_RES_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${PACK_CP_IMAGE}
            ${PACK_STAGED_CP_IMAGE}
        COMMENT "Copying CP firmware to ${REMOTE_AP_RES_DIR}/cp.bin"
        DEPENDS mkhdr
    )
endif()

if(PACK_IMAGES)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    set(BIN_PACKER_TOOL ${PROJECT_TOP_DIR}/script/bin_packer.py)
    # 使用 partition_gen 从 res/${VARIANT}/partitions.yaml 生成的 pack_config
    # (单一可信源)。base_dir 已指向 res/${VARIANT}/，与 COPY_BINARY / romfs
    # 拷贝目录一致。
    set(PACK_CONFIG ${_evb_partitions_out}/pack_config_flash.json)
    set(PACK_OUTPUT ${CMAKE_BINARY_DIR}/arcs-evb-all.bin)

    if(NOT EXISTS ${PACK_CONFIG})
        message(FATAL_ERROR "Pack config not found: ${PACK_CONFIG}")
    endif()

    if(NOT BUILD_REMOTE AND NOT EXISTS ${PACK_STAGED_AP_IMAGE})
        message(FATAL_ERROR "PACK_IMAGES requires staged AP image: ${PACK_STAGED_AP_IMAGE}")
    endif()

    if(NOT BUILD_REMOTE AND NOT COPY_BINARY AND NOT EXISTS ${PACK_STAGED_CP_IMAGE})
        message(FATAL_ERROR "PACK_IMAGES requires staged CP image: ${PACK_STAGED_CP_IMAGE}")
    endif()

    if(REMOTE_AP_NEEDS_ROMFS)
        # single-mic-romfs 变体需要额外打包 ROMFS 资源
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
    endif()

    add_custom_target(
        pack_images
        ALL
        COMMAND ${Python3_EXECUTABLE} ${BIN_PACKER_TOOL} ${PACK_CONFIG} -o ${PACK_OUTPUT} -v
        COMMENT "Packing ${REMOTE_AP_VARIANT} EVB firmware images"
    )

    if(REMOTE_AP_NEEDS_ROMFS)
        add_dependencies(pack_images copy_romfs_image)
    endif()
    if(COPY_BINARY)
        add_dependencies(pack_images copy_cp_firmware)
        if(BUILD_REMOTE)
            add_dependencies(pack_images copy_remote_ap)
        endif()
    endif()
endif()
