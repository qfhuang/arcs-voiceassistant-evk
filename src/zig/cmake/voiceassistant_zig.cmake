# voiceassistant project-level Zig package integration.
# Include after find_package(listenai-cmake) so SDK Zig helper functions exist.

if(VOICEASSISTANT_ZIG_CMAKE_INCLUDED)
    return()
endif()
set(VOICEASSISTANT_ZIG_CMAKE_INCLUDED TRUE)

get_filename_component(VOICEASSISTANT_TOP_DIR "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(VOICEASSISTANT_ZIG_ROOT "${VOICEASSISTANT_TOP_DIR}/src/zig/root.zig")
set(VOICEASSISTANT_ZIG_IMPORTS
    ${VOICEASSISTANT_ZIG_ROOT}
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/framework/pdk_msg.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/category/app_datas.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/category/pdk_player_comm.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/server/pdk_cloud.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/server/mcp.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/middleware/kv.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/middleware/button.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/middleware/alarm.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/bindings/middleware/tone.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/hal/msg_bus.zig
    ${VOICEASSISTANT_TOP_DIR}/src/zig/mcp/helper.zig
)
set(VOICEASSISTANT_ZIG_C_INCLUDE_DIRS
    ${VOICEASSISTANT_TOP_DIR}/src/framework
    ${VOICEASSISTANT_TOP_DIR}/src/category/comm
    ${VOICEASSISTANT_TOP_DIR}/src/server/lschat_server
    ${VOICEASSISTANT_TOP_DIR}/src/server/lschat_server/mcp
    ${VOICEASSISTANT_TOP_DIR}/src/middleware/kv
    ${VOICEASSISTANT_TOP_DIR}/src/middleware/button
    ${VOICEASSISTANT_TOP_DIR}/src/middleware/alarm
    ${VOICEASSISTANT_TOP_DIR}/src/middleware/tone
    ${VOICEASSISTANT_TOP_DIR}/src/utils
    ${VOICEASSISTANT_TOP_DIR}/arcs-sdk/modules/cjson
)

function(voiceassistant_zig_register_modules)
    if(NOT COMMAND listenai_zig_register_module)
        message(FATAL_ERROR "ARCS Zig helper is not available; include this file after find_package(listenai-cmake)")
    endif()

    listenai_zig_register_module(
        NAME pdk
        ROOT ${VOICEASSISTANT_ZIG_ROOT}
        DEPENDS ${VOICEASSISTANT_ZIG_IMPORTS}
        C_INCLUDE_DIRS ${VOICEASSISTANT_ZIG_C_INCLUDE_DIRS}
    )
endfunction()

function(voiceassistant_maybe_enable_zig_target TARGET)
    cmake_parse_arguments(VA_ZIG "" "" "DEPENDS;MODULES;USE_REGISTERED_MODULES;C_INCLUDE_DIRS" ${ARGN})
    if(VA_ZIG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "Unknown voiceassistant_maybe_enable_zig_target arguments: ${VA_ZIG_UNPARSED_ARGUMENTS}")
    endif()

    voiceassistant_zig_register_modules()

    listenai_maybe_enable_zig_target(${TARGET}
        DEPENDS ${VA_ZIG_DEPENDS}
        MODULES ${VA_ZIG_MODULES}
        USE_REGISTERED_MODULES pdk ${VA_ZIG_USE_REGISTERED_MODULES}
        C_INCLUDE_DIRS ${VA_ZIG_C_INCLUDE_DIRS}
    )
endfunction()
