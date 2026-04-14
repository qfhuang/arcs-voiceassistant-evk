
listenai_library_sources(
    platform.c
    remote_logger.c
)

listenai_library_sources_ifdef(CONFIG_LISA_SNTP
    sys_network_probe.c
)

listenai_library_sources_ifdef(CONFIG_WIFI
    sys_wifi.c
)

if(CONFIG_LISA_MODEM AND CONFIG_CHERRYUSB_HOST)
    listenai_library_sources(modem_usb_at_init.c)
    listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../middleware/usb)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)
