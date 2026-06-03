cmake_minimum_required(VERSION 3.19)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(listenai-cmake REQUIRED HINTS $ENV{ARCS_BASE})

project(voiceassistant_binding_test)

get_filename_component(PROJECT_TOP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../.. ABSOLUTE)
include(${PROJECT_TOP_DIR}/src/zig/cmake/voiceassistant_zig.cmake)

# Pull in ebus so the Zig binding test also links the C runtime.
add_subdirectory(${PROJECT_TOP_DIR}/modules/ebus ${CMAKE_BINARY_DIR}/voiceassistant_modules/ebus)

set_property(GLOBAL APPEND PROPERTY ARCS_ZIG_PENDING_MODULES va_contract_leaf)
set_property(GLOBAL PROPERTY ARCS_ZIG_PENDING_MODULE_va_contract_leaf_ROOT
    ${CMAKE_CURRENT_SOURCE_DIR}/src/registered_module_leaf.zig
)
set_property(GLOBAL APPEND PROPERTY ARCS_ZIG_PENDING_MODULES va_contract_root)
set_property(GLOBAL PROPERTY ARCS_ZIG_PENDING_MODULE_va_contract_root_ROOT
    ${CMAKE_CURRENT_SOURCE_DIR}/src/registered_module_root.zig
)
set_property(GLOBAL PROPERTY ARCS_ZIG_PENDING_MODULE_va_contract_root_MODULE_DEPS va_contract_leaf)

set(LISTENAI_ZIG_APP ${CMAKE_CURRENT_SOURCE_DIR}/src/zig_app.zig)

listenai_add_executable(${PROJECT_NAME})
voiceassistant_maybe_enable_zig_target(${PROJECT_NAME}
    USE_REGISTERED_MODULES ebus va_contract_root
    C_INCLUDE_DIRS
        ${PROJECT_TOP_DIR}/modules/ebus/include
        ${PROJECT_TOP_DIR}/src/middleware/tone
        ${PROJECT_TOP_DIR}/src/server/lschat_server/mcp
        ${PROJECT_TOP_DIR}/arcs-sdk/modules/cjson
)

target_sources(${PROJECT_NAME} PRIVATE src/main.c)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${PROJECT_TOP_DIR}/src/framework
    ${PROJECT_TOP_DIR}/src/category/comm
    ${PROJECT_TOP_DIR}/src/server/lschat_server/mcp
    ${PROJECT_TOP_DIR}/src/middleware/kv
    ${PROJECT_TOP_DIR}/src/middleware/tone
    ${PROJECT_TOP_DIR}/modules/ebus/include
    ${PROJECT_TOP_DIR}/arcs-sdk/modules/cjson
)
