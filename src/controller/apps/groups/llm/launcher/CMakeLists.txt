# 添加所有源文件到主库

set(${TARGET_NAME}_GROUP_LAUNCHER_SOURCES
    group_launcher.c
)

set(${TARGET_NAME}_GROUP_LAUNCHER_PAGE_SOURCES
    pages/page_primary.c
    pages/page_info.c
    pages/page_alarm_success.c
    pages/page_alarm_ring.c
    pages/alarm_time_utils.c
)

listenai_library_sources(
    ${${TARGET_NAME}_GROUP_LAUNCHER_SOURCES}
    ${${TARGET_NAME}_GROUP_LAUNCHER_PAGE_SOURCES}
)

listenai_include_directories(
    ${CMAKE_CURRENT_SOURCE_DIR}/pages
)
