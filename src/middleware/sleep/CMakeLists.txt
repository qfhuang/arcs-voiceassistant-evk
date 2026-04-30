if(CONFIG_MIDDLEWARE_SLEEP)

listenai_psram_library_named(sleep_manager)

listenai_library_sources(
    sleep_manager.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

endif()
