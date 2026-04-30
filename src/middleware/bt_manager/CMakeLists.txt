if (DEFINED CONFIG_MIDDLEWARE_BT_MANAGER)

listenai_psram_library_named(bt_manager)

listenai_library_sources(
    bt_manager.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

endif()
