# 添加所有源文件到主库

set(${TARGET_NAME}_GROUP_SETTING_SOURCES
    group_setting.c
)

set(${TARGET_NAME}_GROUP_SETTING_PAGE_SOURCES
    pages/page_setting.c
    pages/page_setting_common.c
    pages/page_setting_network.c
    pages/page_setting_wakeup.c
    pages/page_setting_clock.c
)

listenai_library_sources(
    ${${TARGET_NAME}_GROUP_SETTING_SOURCES}
    ${${TARGET_NAME}_GROUP_SETTING_PAGE_SOURCES}
)
