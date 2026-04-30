
listenai_include_directories(./)
listenai_library_sources(
    app_datas.c
)

if (CONFIG_APP_PLAYER)
    listenai_library_sources(
        pdk_player_comm.c
    )
endif()

add_subdirectory(msgs)
