target_sources(
    ${LISA_UI_LIB_NAME}
    PRIVATE
    model_voice.c
    model_common.c
    model_qrcode.c
    model_alarm.c
)

if(CONFIG_LISA_CAMERA_DEVICE)
    target_sources(
        ${LISA_UI_LIB_NAME}
        PRIVATE
        model_camera.c
    )
endif()

if (CONFIG_WIFI_MANAGER)
    target_sources(
        ${LISA_UI_LIB_NAME}
        PRIVATE
        model_wifi.c
    )
endif()

target_include_directories(
    ${LISA_UI_LIB_NAME}
    PRIVATE
    ./
)
