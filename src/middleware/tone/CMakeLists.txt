if (DEFINED CONFIG_MIDDLEWARE_TONE)
listenai_library_named(tone)

listenai_library_sources(
    app_tone.c
    tone_image.c
)

if (DEFINED CONFIG_TONE_RUNTIME_UPDATE)
listenai_library_sources(
    tone_update_http.c
    tone_update_api.c
    tone_update_service.c
    tone_update_logic.c
    tone_update.c
)
endif()

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)
endif()
