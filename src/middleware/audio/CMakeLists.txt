listenai_library_named(audio)

listenai_library_sources(
    app_player.c
    audio_play.c
    audio_record.c
    listen_mic_gain.c
    pa_manager.c
    pcm_channel_bridge.c
    pcm_flash_channel.c
    pcm_channel_service.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
    $ENV{ARCS_BASE}/drivers/lisa_i2s
)
