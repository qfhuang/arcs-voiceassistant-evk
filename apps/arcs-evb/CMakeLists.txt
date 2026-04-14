cmake_minimum_required(VERSION 3.13)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)


if(CONFIG_BOARD_DUAL_MIC)
    set(CONFIG_FILES dual_mic.conf CACHE STRING "ARCS-EVB managed Kconfig overlay" FORCE)
    message(STATUS "Using arcs-evb config overlay: ${CONFIG_FILES}")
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

# Add project root directory to include path for app-config-tls-generic.h and memap.h
listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})
# Get project root directory (two levels up from apps/aopu-yuba)
get_filename_component(PROJECT_TOP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
message (STATUS "PROJECT_TOP_DIR: ${PROJECT_TOP_DIR}")
add_subdirectory(${PROJECT_TOP_DIR}/modules ${CMAKE_BINARY_DIR}/modules)
add_subdirectory(${PROJECT_TOP_DIR}/src ${CMAKE_BINARY_DIR}/src)

# ========== 编译工程目录下的tone模块（需要在modules和src之后） ==========
listenai_include_directories(
    ${TONE_GENERATED_DIR}
)

message(STATUS "Building tone module from project directory: ${CMAKE_CURRENT_SOURCE_DIR}/tone")
# ========== tone模块编译配置结束 ==========

if (DEFINED CONFIG_APPLICATION_UI)
    add_subdirectory(${PROJECT_TOP_DIR}/apps-ui ${CMAKE_BINARY_DIR}/apps-ui)
endif()

add_subdirectory(services)
add_subdirectory(mcp-tools)
add_subdirectory(misc)
add_subdirectory(romfs)

listenai_add_executable(${PROJECT_NAME})

if(TARGET generate_tone_header)
    # Ensure the generated tone.h exists before compiling app sources that include it.
    add_dependencies(${PROJECT_NAME} generate_tone_header)
endif()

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

if(BUILD_REMOTE)
    include(build_remote.cmake)
endif()
