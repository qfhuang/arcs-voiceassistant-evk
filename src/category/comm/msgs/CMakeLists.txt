listenai_psram_library_named(events)

listenai_library_sources(
    pdk_wifi_msg.c
)

if (CONFIG_LS_CHAT)
    listenai_library_sources(
        pdk_cloud_msg.c
        pdk_wakeup_msg.c
        pdk_platform.c
        pdk_rcmd_msg.c
    )
endif()

listenai_include_directories(${CMAKE_CURRENT_SOURCE_DIR})
