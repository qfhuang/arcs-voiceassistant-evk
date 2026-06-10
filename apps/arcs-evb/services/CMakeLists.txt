listenai_psram_library_named(app-services)
listenai_library_sources(
    service_led.c
    service_brightness.c
    service_volume.c
    service_button.c
)

if(CONFIG_MIDDLEWARE_ALARM)
    listenai_library_sources(service_alarm.c)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

if(CONFIG_LISA_CAMERA_DEVICE)
    listenai_library_sources(service_camera.c)
endif()