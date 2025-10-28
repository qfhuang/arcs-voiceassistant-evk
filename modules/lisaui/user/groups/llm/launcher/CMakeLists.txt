# 添加所有源文件到主库

set(${TARGET_NAME}_GROUP_LAUNCHER_SOURCES
    group_launcher.c
)

set(${TARGET_NAME}_GROUP_LAUNCHER_PAGE_SOURCES
    pages/page_primary.c
    pages/page_info.c
    pages/page_alarm_success.c
    pages/page_alarm_ring.c
    pages/setting/page_setting.c
    pages/setting/page_setting_common.c
    pages/setting/page_setting_network.c
    pages/setting/page_setting_wakeup.c
    pages/setting/page_setting_clock.c
)

target_sources(${TARGET_NAME} PRIVATE
    ${${TARGET_NAME}_GROUP_LAUNCHER_SOURCES}
    ${${TARGET_NAME}_GROUP_LAUNCHER_PAGE_SOURCES}
)
