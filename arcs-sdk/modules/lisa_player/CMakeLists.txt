# set(PLAYER_SRC ON)
option(LISA_PLAYER_DECODE_LOG_AUDIO_CACHE
    "Enable lisa_player decode audio cache logging"
    OFF)
option(LISA_PLAYER_RDS_NO_CACHE
    "Disable lisa_player readstream cache"
    OFF)
set(LISA_PLAYER_READSTREAM_BUF_SIZE "4096" CACHE STRING
    "lisa_player readstream cache buffer size")

if (DEFINED CONFIG_SDK_MODULE_LISA_PLAYER)
    if (NOT DEFINED PLAYER_SRC)
        listenai_link_libraries(m)
        listenai_link_libraries(${CMAKE_CURRENT_SOURCE_DIR}/liblisa_player.a)
        listenai_link_libraries(${CMAKE_CURRENT_SOURCE_DIR}/libplatform_track.a)
    else()
        # 如果定义了 PLAYER_SRC，则编译源码，并在构建完成后更新当前目录的预编译库
        add_subdirectory(lisa_player)
        if (CONFIG_SDK_MODULE_LISA_PLAYER_DECODE_LOG_AUDIO_CACHE OR LISA_PLAYER_DECODE_LOG_AUDIO_CACHE)
            target_compile_definitions(lisa_player PRIVATE LISA_PLAYER_DECODE_LOG_AUDIO_CACHE)
        endif()
        if (CONFIG_SDK_MODULE_LISA_PLAYER_RDS_NO_CACHE OR LISA_PLAYER_RDS_NO_CACHE)
            set(_lisa_player_rds_no_cache 1)
        else()
            set(_lisa_player_rds_no_cache 0)
        endif()
        if (DEFINED CONFIG_SDK_MODULE_LISA_PLAYER_READSTREAM_BUF_SIZE)
            set(_lisa_player_readstream_buf_size ${CONFIG_SDK_MODULE_LISA_PLAYER_READSTREAM_BUF_SIZE})
        else()
            set(_lisa_player_readstream_buf_size ${LISA_PLAYER_READSTREAM_BUF_SIZE})
        endif()
        target_compile_definitions(lisa_player PRIVATE
            RDS_NO_CACHE=${_lisa_player_rds_no_cache}
            READSTREAM_BUF_SIZE=${_lisa_player_readstream_buf_size}
        )
        add_custom_target(lisa_player_copy_libraries ALL
            COMMAND ${CMAKE_COMMAND} -E copy
                "$<TARGET_FILE:lisa_player>"
                "${CMAKE_CURRENT_SOURCE_DIR}/liblisa_player.a"
            COMMAND ${CMAKE_COMMAND} -E copy
                "$<TARGET_FILE:platform_track>"
                "${CMAKE_CURRENT_SOURCE_DIR}/libplatform_track.a"
            COMMENT "Copy lisa_player libraries back to ${CMAKE_CURRENT_SOURCE_DIR}"
            VERBATIM
        )
        add_dependencies(lisa_player_copy_libraries lisa_player platform_track)
    endif()
    listenai_include_directories(./)
endif()
