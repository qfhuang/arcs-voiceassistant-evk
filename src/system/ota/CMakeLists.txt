if(CONFIG_APP_BOOT_API)
    listenai_include_directories(
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    if(BUILD_BOOT_API AND DEFINED ARCS_SDK_BASE)
        listenai_include_directories(
            ${ARCS_SDK_BASE}/system/uboot/include
        )
    endif()

    set(APP_BOOT_API_LIB ${CMAKE_CURRENT_SOURCE_DIR}/libuboot_api.a)
    if(NOT EXISTS ${APP_BOOT_API_LIB} AND NOT BUILD_BOOT_API)
        message(FATAL_ERROR "Missing local boot API library: ${APP_BOOT_API_LIB}")
    endif()

    listenai_link_libraries(${APP_BOOT_API_LIB})
endif()
