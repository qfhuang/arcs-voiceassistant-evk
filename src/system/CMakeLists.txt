
add_subdirectory(ota)

listenai_library_sources(
    platform.c
    power_latch_guard.c
    remote_logger.c
)

listenai_library_sources_ifdef(CONFIG_LISA_SNTP
    sys_network_probe.c
)

listenai_library_sources_ifdef(CONFIG_WIFI
    sys_wifi.c
)

if(CONFIG_LISA_MODEM AND CONFIG_CHERRYUSB_HOST)
    if(CONFIG_CHERRYUSB_HOST_CDC_ECM_NETIF)
        listenai_library_sources(
            ec801e_ecm_netif.c
            ec801e_usb_at.c
            ec801e_usb_at_parse.c
        )
    else()
        listenai_library_sources(modem_usb_at_init.c)
    endif()
    listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/../middleware/usb)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)
