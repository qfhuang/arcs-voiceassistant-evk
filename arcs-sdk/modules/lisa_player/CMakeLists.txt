# set(PLAYER_SRC ON)

if (DEFINED CONFIG_SDK_MODULE_LISA_PLAYER)
    if (NOT DEFINED PLAYER_SRC)
        listenai_link_libraries(m)
        if (CONFIG_4G_MODULE)
            listenai_link_libraries(${CMAKE_CURRENT_SOURCE_DIR}/liblisa_player_4g.a)
            listenai_link_libraries(${CMAKE_CURRENT_SOURCE_DIR}/libplatform_track_4g.a)
        else()
            listenai_link_libraries(${CMAKE_CURRENT_SOURCE_DIR}/liblisa_player.a)
            listenai_link_libraries(${CMAKE_CURRENT_SOURCE_DIR}/libplatform_track.a)
        endif()
    endif()
    listenai_include_directories(./)
endif()

# 如果定义了 PLAYER_SRC，则编译源码
if (PLAYER_SRC)
    add_subdirectory(lisa_player)
endif()

