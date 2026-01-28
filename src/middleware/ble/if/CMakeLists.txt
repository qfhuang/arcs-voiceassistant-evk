listenai_library_sources(
    bt_if/bt_app_if.c
    bt_if/bt_ble_if.c
    bt_if/bt_ip_if.c
    bt_if/bt_stack_if.c
)

listenai_include_directories(
    ./
    bt_if
)
