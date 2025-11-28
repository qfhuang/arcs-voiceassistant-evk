#ifndef __ALARM_TIME_UTILS_H__
#define __ALARM_TIME_UTILS_H__

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 格式化闹钟时间显示（统一接口）
 * @param timestamp 闹钟时间戳
 * @param time_str 输出时间字符串缓冲区，至少16字节
 * @param date_str 输出日期字符串缓冲区，至少32字节
 * @note 这个函数与闹钟设置页面使用相同的时间处理逻辑
 */
void format_alarm_time_string(uint64_t timestamp, char *time_str, char *date_str);

/**
 * @brief 获取最新设置的闹钟时间（用于闹钟成功页面）
 * @param time_str 输出时间字符串缓冲区，至少16字节
 * @param time_size 时间字符串缓冲区大小
 * @param date_str 输出日期字符串缓冲区，至少32字节
 * @param date_size 日期字符串缓冲区大小
 */
void get_latest_alarm_time_formatted(char *time_str, size_t time_size, char *date_str, size_t date_size);

/**
 * @brief 获取当前响起的闹钟时间（用于闹钟提醒页面）
 * @param time_str 输出时间字符串缓冲区，至少16字节
 * @param time_size 时间字符串缓冲区大小
 * @param date_str 输出日期字符串缓冲区，至少32字节
 * @param date_size 日期字符串缓冲区大小
 */
void get_current_alarm_time_formatted(char *time_str, size_t time_size, char *date_str, size_t date_size);

#ifdef __cplusplus
}
#endif

#endif /* __ALARM_TIME_UTILS_H__ */
