listenai_psram_library_named(scan_server)

listenai_library_sources(
    scan_server.c
    scan_calib.c
    scan_cv.c
    scan_light.c
    scan_xtts.c
    scan_translation.c
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}
)

add_subdirectory(language_detect)
