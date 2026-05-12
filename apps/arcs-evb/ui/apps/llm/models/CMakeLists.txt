target_sources(
    ${LISA_UI_LIB_NAME}
    PRIVATE
    model_voice.c
    model_offline_intent_words.c
    model_common.c
    model_qrcode.c
    model_camera.c
    model_alarm.c
)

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
