listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

if(CONFIG_APP_BOOT_API)
    set(APP_BOOT_API_LIB ${CMAKE_CURRENT_SOURCE_DIR}/libuboot_api.a)
    if(NOT EXISTS ${APP_BOOT_API_LIB})
        message(FATAL_ERROR "Missing local boot API library: ${APP_BOOT_API_LIB}")
    endif()

    listenai_link_libraries(${APP_BOOT_API_LIB})
endif()
