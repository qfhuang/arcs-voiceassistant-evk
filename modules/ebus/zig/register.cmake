# Register the modules/ebus Zig package without forcing the C module to build.

set_property(GLOBAL APPEND PROPERTY ARCS_ZIG_PENDING_MODULES ebus)
set_property(GLOBAL PROPERTY ARCS_ZIG_PENDING_MODULE_ebus_ROOT ${CMAKE_CURRENT_LIST_DIR}/root.zig)
set_property(GLOBAL PROPERTY ARCS_ZIG_PENDING_MODULE_ebus_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/bindings.zig)
set_property(GLOBAL PROPERTY ARCS_ZIG_PENDING_MODULE_ebus_C_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/../include
    ${CMAKE_CURRENT_LIST_DIR}/../port
)

if(COMMAND listenai_zig_register_module)
    listenai_zig_register_module(
        NAME ebus
        ROOT ${CMAKE_CURRENT_LIST_DIR}/root.zig
        DEPENDS
            ${CMAKE_CURRENT_LIST_DIR}/bindings.zig
        C_INCLUDE_DIRS
            ${CMAKE_CURRENT_LIST_DIR}/../include
            ${CMAKE_CURRENT_LIST_DIR}/../port
    )
endif()
