listenai_library_named(app-ble)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

listenai_library_sources(
    listen_ble.c
    app_net_cfg.c
)

add_subdirectory(lib)
add_subdirectory(if)
add_subdirectory(task)