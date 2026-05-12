cmake_minimum_required(VERSION 3.13)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)


# Rebuild managed overlays on every configure so toggling -D options clears stale cache entries.
set(_arcs_evb_config_files)
if(DEFINED CONFIG_FILES)
    list(APPEND _arcs_evb_config_files ${CONFIG_FILES})
endif()

list(REMOVE_ITEM _arcs_evb_config_files dual_mic.conf net_4g.conf)

if(CONFIG_BOARD_DUAL_MIC)
    list(APPEND _arcs_evb_config_files dual_mic.conf)
endif()

if(CONFIG_APP_NET_TYPE_4G)
    list(APPEND _arcs_evb_config_files net_4g.conf)
endif()

if(_arcs_evb_config_files)
    list(REMOVE_DUPLICATES _arcs_evb_config_files)
    set(CONFIG_FILES "${_arcs_evb_config_files}" CACHE STRING "ARCS-EVB managed Kconfig overlays" FORCE)
    message(STATUS "Using arcs-evb config overlays: ${CONFIG_FILES}")
else()
    unset(CONFIG_FILES CACHE)
    unset(CONFIG_FILES)
    message(STATUS "Using arcs-evb default single-mic configuration")
endif()


# 设置默认板型 (如果未在命令行指定)
if(NOT DEFINED BOARD)
    set(BOARD "arcs_evb")
    message(STATUS "Using default BOARD: ${BOARD}")
endif()

if(CONFIG_BOARD_DUAL_MIC)
    set(ARCS_EVB_VARIANT dual-mic)
else()
    set(ARCS_EVB_VARIANT single-mic)
endif()

# Partition-derived Kconfig values must exist before listenai-cmake triggers
# the app's Kconfig merge/parse.
get_filename_component(PROJECT_TOP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
message(STATUS "PROJECT_TOP_DIR: ${PROJECT_TOP_DIR}")
include(${CMAKE_CURRENT_SOURCE_DIR}/partitions.cmake)

find_package(listenai-cmake REQUIRED HINTS $ENV{ARCS_BASE})

project(arcs-evb)

include(version.cmake)

add_definitions(-DLISTEN_CLOUD -DCONFIG_EXT_RAM)

# 配置tone工具脚本目录（支持多版型）
set(TONE_TOOL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tone_tool")

# ========== tone.h生成配置（独立于CONFIG_MIDDLEWARE_TONE） ==========
# 生成的tone.h输出目录
set(TONE_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/tone")
set(TONE_GENERATED_HEADER "${TONE_GENERATED_DIR}/tone.h")

# 检查tone_tool目录是否存在
if(EXISTS "${TONE_TOOL_DIR}/run.sh")
    message(STATUS "Found tone_tool at: ${TONE_TOOL_DIR}")
    
    # 创建输出目录
    file(MAKE_DIRECTORY ${TONE_GENERATED_DIR})
    
    # 添加自定义目标：在编译前执行tone_tool脚本生成tone.h
    add_custom_target(generate_tone_header ALL
        COMMAND ${CMAKE_COMMAND} -E echo "Generating tone.h using tone_tool from ${TONE_TOOL_DIR}"
        COMMAND cd ${TONE_TOOL_DIR} && ./run.sh
        COMMAND ${CMAKE_COMMAND} -E copy ${TONE_TOOL_DIR}/ring/tone.h ${TONE_GENERATED_HEADER}
        COMMAND ${CMAKE_COMMAND} -E copy ${TONE_TOOL_DIR}/ring/tone.bin ${CMAKE_CURRENT_SOURCE_DIR}/romfs/image/zh-CN/tone.bin
        BYPRODUCTS ${TONE_GENERATED_HEADER}
        WORKING_DIRECTORY ${TONE_TOOL_DIR}
        COMMENT "Generating tone.h using tone_tool"
        VERBATIM
    )
    
    message(STATUS "tone.h will be generated at: ${TONE_GENERATED_HEADER}")
else()
    message(WARNING "tone_tool not found at: ${TONE_TOOL_DIR}")
endif()
# ========== tone.h生成配置结束 ==========

# Add project root directory to include path for app-config-tls-generic.h
listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})
add_subdirectory(${PROJECT_TOP_DIR}/modules ${CMAKE_BINARY_DIR}/modules)
add_subdirectory(${PROJECT_TOP_DIR}/src ${CMAKE_BINARY_DIR}/src)

listenai_include_directories(${_evb_partitions_out})
message(STATUS "arcs-evb partition variant: ${ARCS_EVB_VARIANT}")

# ========== 编译工程目录下的tone模块（需要在modules和src之后） ==========
listenai_include_directories(
    ${TONE_GENERATED_DIR}
)

message(STATUS "Building tone module from project directory: ${CMAKE_CURRENT_SOURCE_DIR}/tone")
# ========== tone模块编译配置结束 ==========

add_subdirectory(services)
add_subdirectory(mcp-tools)
add_subdirectory(misc)
add_subdirectory(romfs)
add_subdirectory(ui)
listenai_add_executable(${PROJECT_NAME})

if(TARGET generate_tone_header)
    # Ensure the generated tone.h exists before compiling app sources that include it.
    add_dependencies(${PROJECT_NAME} generate_tone_header)
endif()

if(TARGET generate_romfs_image AND TARGET generate_tone_header)
    # ROMFS must package the tone.bin generated from tone_tool/ring in this build.
    add_dependencies(generate_romfs_image generate_tone_header)
endif()

if(TARGET generate_romfs_image)
    # Packing depends on the app target, so keep romfs.bin fresh for app pack targets too.
    add_dependencies(${PROJECT_NAME} generate_romfs_image)
endif()

# ---- bin_packer: opt-in targets per packable storage ----
# Invoke explicitly: ninja -C build ${PROJECT_NAME}-pack-flash
_evb_add_partition_pack_targets(${PROJECT_NAME} ${PROJECT_NAME})

# add_subdirectory(msgs)
# add_subdirectory(recognize)

target_sources(
    ${PROJECT_NAME} PRIVATE
    main.c
    pdk_player.c
    offline_cmd.c
)
listenai_code_relocate(LIBRARY chryusb LOCATION PSRAM)
# 链接工程目录下的tone库（当 app_tone 未作为独立库编译时，由 middleware/tone 提供）
# listenai_link_libraries(app_tone)

target_link_options(${PROJECT_NAME} PRIVATE
    -Wl,--wrap,gettimeofday
    -Wl,--wrap,settimeofday
    -Wl,--wrap,time
    -Wl,--wrap,gmtime_r
)

# 远端核 (AP) 固件编译
option(BUILD_REMOTE "Build remote AP firmware" OFF)

if(BUILD_REMOTE OR PACK_IMAGES)
    include(build_remote.cmake)
endif()
