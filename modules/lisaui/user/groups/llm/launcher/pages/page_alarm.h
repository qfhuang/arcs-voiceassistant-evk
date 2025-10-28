#ifndef __PAGE_ALARM_H__
#define __PAGE_ALARM_H__

#include "lisaui.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 创建闹钟成功设置页面
 * @param parent 父对象
 * @param userdata 用户数据
 * @return 页面对象
 */
lv_obj_t *page_alarm_success_create(lv_obj_t *parent, void* userdata);

/**
 * @brief 销毁闹钟成功设置页面
 * @param page 页面对象
 */
void page_alarm_success_destroy(lv_obj_t *page);

/**
 * @brief 创建闹钟响起页面
 * @param parent 父对象
 * @param userdata 用户数据
 * @return 页面对象
 */
lv_obj_t *page_alarm_ring_create(lv_obj_t *parent, void* userdata);

/**
 * @brief 销毁闹钟响起页面
 * @param page 页面对象
 */
void page_alarm_ring_destroy(lv_obj_t *page);

/**
 * @brief 显示闹钟成功设置页面
 * @param alarm_time 闹钟时间字符串，格式如"7:00"
 * @param alarm_date 闹钟日期字符串，格式如"4月3日 周四"
 */
void show_alarm_success_page(const char *alarm_time, const char *alarm_date);

/**
 * @brief 显示闹钟响起页面
 * @param alarm_time 闹钟时间字符串，格式如"7:00"
 * @param alarm_date 闹钟日期字符串，格式如"4月3日 周四"
 */
void show_alarm_ring_page(const char *alarm_time, const char *alarm_date);

/**
 * @brief 更新闹钟成功页面的时间显示
 * @param alarm_time 闹钟时间字符串
 * @param alarm_date 闹钟日期字符串
 */
void update_alarm_success_time(const char *alarm_time, const char *alarm_date);

/**
 * @brief 更新闹钟响起页面的时间显示
 * @param alarm_time 闹钟时间字符串
 * @param alarm_date 闹钟日期字符串
 */
void update_alarm_ring_time(const char *alarm_time, const char *alarm_date);

#ifdef __cplusplus
}
#endif

#endif /* __PAGE_ALARM_H__ */
