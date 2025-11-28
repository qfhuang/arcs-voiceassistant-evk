#ifndef PAGE_SETTING_PAGES_H
#define PAGE_SETTING_PAGES_H

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif
LV_FONT_DECLARE(lv_font_notosans_cs_medium_14);
LV_FONT_DECLARE(lv_font_chinese_18);
LV_FONT_DECLARE(lv_font_rubik_bold_64);

// 基础设置页面
lv_obj_t *page_setting_common_create(lv_obj_t *parent, void* userdata);
void page_setting_common_destroy(lv_obj_t *page);

// 网络设置页面
lv_obj_t *page_setting_network_create(lv_obj_t *parent, void* userdata);
void page_setting_network_destroy(lv_obj_t *page);

// 唤醒交互设置页面
lv_obj_t *page_setting_wakeup_create(lv_obj_t *parent, void* userdata);
void page_setting_wakeup_destroy(lv_obj_t *page);

// 时钟设置页面
lv_obj_t *page_setting_clock_create(lv_obj_t *parent, void* userdata);
void page_setting_clock_destroy(lv_obj_t *page);

#ifdef __cplusplus
}
#endif

#endif /* PAGE_SETTING_PAGES_H */
