listenai_include_directories(
    ./
    ../common
)

listenai_library_sources(
    wakeup_service.c
    wakeup_audio_in.c
    wakeup_pdk_adapter.c
    wakeup_debug.c
)
