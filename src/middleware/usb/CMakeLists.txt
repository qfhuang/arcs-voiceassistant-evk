# USB Device sources (only when USB Device mode is enabled)
if(CONFIG_CHERRYUSB_DEVICE)

listenai_psram_library_named(app-usb)

listenai_library_sources(
    app_usb.c
    app_usb_descriptors.c
    app_usb_cdc.c
    cdc_protocol.c
)

listenai_library_sources_ifdef(CONFIG_ACMF_TUNNER_AUDIO_PLAY
    eq_cdc_protocol.c
)

# MSC class (SD card storage)
listenai_library_sources_ifdef(CONFIG_DISK_DRIVER_SDMMC
    app_usb_msc.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

endif()
