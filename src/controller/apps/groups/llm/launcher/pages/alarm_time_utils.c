#include "alarm_time_utils.h"
#include "alarm.h"
#include "lisaui_log.h"
#include <time.h>
#include <sys/time.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>

#define TAG "alarm_time_utils"

// 格式化闹钟时间显示（从闹钟设置页面抽取的统一逻辑）
void format_alarm_time_string(uint64_t timestamp, char *time_str, char *date_str)
{
    // 参数验证
    if (!time_str || !date_str) {
        LISAUI_LOGE(TAG, "Invalid parameters for format_alarm_time_string");
        return;
    }
    
    // 时间戳合理性检查
    if (timestamp == 0 || timestamp > (uint64_t)INT64_MAX) {
        LISAUI_LOGE(TAG, "Invalid timestamp: %llu", timestamp);
        strcpy(time_str, "--:--");
        strcpy(date_str, "无效时间");
        return;
    }
    
    // 获取当前系统时间
    struct timeval tv;
    time_t current_time = time(NULL);
    if (gettimeofday(&tv, NULL) == 0) {
        current_time = tv.tv_sec;
    }
    
    // 检测时间戳基准并修正
    time_t alarm_time;
    if (timestamp < 1000000000ULL) {
        // 时间戳太小，可能是相对时间戳，直接使用
        alarm_time = (time_t)timestamp;
    } else {
        // 计算时间戳偏移量
        int64_t offset = (int64_t)timestamp - (int64_t)current_time;
        alarm_time = current_time + offset;
        
        // 如果计算结果不合理（年份小于2020），使用直接转换
        struct tm test_tm;
        struct tm *test_result = localtime_r(&alarm_time, &test_tm);
        if (!test_result || test_result->tm_year + 1900 < 2020) {
            alarm_time = (time_t)timestamp;
        }
    }
    
    LISAUI_LOGI(TAG, "Formatting time - timestamp: %llu, alarm_time: %ld, current_time: %ld", 
                timestamp, alarm_time, current_time);
    LISAUI_LOGI(TAG, "Time conversion - offset: %lld", (int64_t)timestamp - (int64_t)current_time);
    
    // 使用localtime_r，与闹钟系统保持一致
    struct tm alarm_tm_struct, current_tm_struct;
    struct tm *alarm_tm = localtime_r(&alarm_time, &alarm_tm_struct);
    struct tm *current_tm = localtime_r(&current_time, &current_tm_struct);
    
    // 检查localtime是否成功
    if (!alarm_tm || !current_tm) {
        LISAUI_LOGE(TAG, "localtime failed - alarm_tm: %p, current_tm: %p", alarm_tm, current_tm);
        strcpy(time_str, "--:--");
        strcpy(date_str, "无效时间");
        return;
    }
    
    // 格式化时间 (HH:MM)
    snprintf(time_str, 16, "%02d:%02d", alarm_tm->tm_hour, alarm_tm->tm_min);
    
    LISAUI_LOGI(TAG, "Alarm time: %04d-%02d-%02d %02d:%02d:%02d (yday=%d, wday=%d)", 
                alarm_tm->tm_year + 1900, alarm_tm->tm_mon + 1, alarm_tm->tm_mday,
                alarm_tm->tm_hour, alarm_tm->tm_min, alarm_tm->tm_sec, alarm_tm->tm_yday, alarm_tm->tm_wday);
    
    LISAUI_LOGI(TAG, "Current time: %04d-%02d-%02d %02d:%02d:%02d (yday=%d, wday=%d)", 
                current_tm->tm_year + 1900, current_tm->tm_mon + 1, current_tm->tm_mday,
                current_tm->tm_hour, current_tm->tm_min, current_tm->tm_sec, current_tm->tm_yday, current_tm->tm_wday);
    
    // 基于本地(UTC+8)按天对齐，输出格式：MM月DD日 周X（今天/明天）
    {
        int64_t alarm_local_days = ((int64_t)timestamp + (int64_t)8 * 3600) / 86400;
        int64_t current_local_days = ((int64_t)current_time + (int64_t)8 * 3600) / 86400;
        int64_t day_diff = alarm_local_days - current_local_days;

        const char *weekdays[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
        
        // 基于Unix epoch直接计算星期几，避免localtime转换偏差
        // 本地时区为UTC+8，因此需要加上8小时再进行按天取整
        int64_t local_ts = (int64_t)timestamp + (int64_t)8 * 3600;
        int64_t days_since_epoch = local_ts / 86400; // 自1970-01-01(周四)起的天数
        int actual_wday = (int)((4 + (days_since_epoch % 7) + 7) % 7); // 0=周日 ... 6=周六

        const char *suffix = "";
        if (day_diff == 0) {
            suffix = "（今天）";
        } else if (day_diff == 1) {
            suffix = "（明天）";
        }

        LISAUI_LOGI(TAG, "Weekday calc (epoch) - ts:%llu, local_ts:%lld, days:%lld, wday:%d, day_diff:%lld", 
                    timestamp, local_ts, days_since_epoch, actual_wday, (long long)day_diff);

        snprintf(date_str, 32, "%d月%d日 %s%s", 
                alarm_tm->tm_mon + 1, alarm_tm->tm_mday, weekdays[actual_wday], suffix);
    }
    
    LISAUI_LOGI(TAG, "Formatted result - time: %s, date: %s", time_str, date_str);
}

// 获取最新设置的闹钟时间（用于闹钟成功页面）
// 返回最近添加的闹钟（即最接近当前时间的未来闹钟，也就是下一个将要响起的闹钟）
void get_latest_alarm_time_formatted(char *time_str, size_t time_size, char *date_str, size_t date_size)
{
    // 安全检查输入参数
    if (!time_str || !date_str || time_size == 0 || date_size == 0) {
        LISAUI_LOGE(TAG, "Invalid parameters for get_latest_alarm_time_formatted");
        return;
    }
    
    // 先设置默认值，防止未初始化
    strncpy(time_str, "7:00", time_size - 1);
    time_str[time_size - 1] = '\0';
    strncpy(date_str, "4月3日 周四", date_size - 1);
    date_str[date_size - 1] = '\0';
    
    // 获取当前时间
    struct timeval current_tv;
    gettimeofday(&current_tv, NULL);
    time_t current_time = current_tv.tv_sec;
    
    // 获取闹钟列表，添加空指针检查
    struct ls_alarm *alarm_list = ls_alarm_get();
    if (!alarm_list) {
        // 使用当前系统时间替代默认值
        char t[16], d[32];
        format_alarm_time_string((uint64_t)current_time, t, d);
        strncpy(time_str, t, time_size - 1); time_str[time_size - 1] = '\0';
        strncpy(date_str, d, date_size - 1); date_str[date_size - 1] = '\0';
        LISAUI_LOGI(TAG, "No alarm list available, fallback to current system time");
        return;
    }
    
    // 找到sequence_id最大的节点（最新插入的闹钟）
    // 使用sequence_id而不是链表位置或时间戳来判断最新闹钟
    struct ls_alarm *latest_alarm = NULL;
    uint32_t max_sequence_id = 0;
    int loop_count = 0;
    const int MAX_LOOP_COUNT = 100; // 防止无限循环
    
    // 安全遍历闹钟列表，找到sequence_id最大的节点
    struct ls_alarm *current = alarm_list;
    while (current && loop_count < MAX_LOOP_COUNT) {
        // 找到sequence_id最大的闹钟
        if (current->sequence_id > max_sequence_id) {
            max_sequence_id = current->sequence_id;
            latest_alarm = current;
        }
        
        // 检测循环链表
        if (current->next == alarm_list) {
            LISAUI_LOGW(TAG, "Detected circular list, breaking");
            break;
        }
        
        current = current->next;
        loop_count++;
    }
    
    if (loop_count >= MAX_LOOP_COUNT) {
        LISAUI_LOGW(TAG, "Loop count exceeded maximum, possible infinite loop");
    }
    
    if (latest_alarm) {
        // 使用统一的格式化函数
        char formatted_time[16];
        char formatted_date[32];
        format_alarm_time_string(latest_alarm->timestamp, formatted_time, formatted_date);
        
        // 复制到输出缓冲区
        strncpy(time_str, formatted_time, time_size - 1);
        time_str[time_size - 1] = '\0';
        strncpy(date_str, formatted_date, date_size - 1);
        date_str[date_size - 1] = '\0';
        
        LISAUI_LOGI(TAG, "Found latest alarm (sequence_id: %u) - timestamp: %llu, time: %s, date: %s", 
                   latest_alarm->sequence_id, latest_alarm->timestamp, time_str, date_str);
    } else {
        // 使用当前系统时间替代默认值
        char t[16], d[32];
        format_alarm_time_string((uint64_t)current_time, t, d);
        strncpy(time_str, t, time_size - 1); time_str[time_size - 1] = '\0';
        strncpy(date_str, d, date_size - 1); date_str[date_size - 1] = '\0';
        LISAUI_LOGI(TAG, "No valid future alarm found, fallback to current system time");
    }
}

// 获取当前响起的闹钟时间（用于闹钟提醒页面）
void get_current_alarm_time_formatted(char *time_str, size_t time_size, char *date_str, size_t date_size)
{
    // 安全检查输入参数
    if (!time_str || !date_str || time_size == 0 || date_size == 0) {
        LISAUI_LOGE(TAG, "Invalid parameters for get_current_alarm_time_formatted");
        return;
    }
    
    // 先设置默认值，防止未初始化
    strncpy(time_str, "7:00", time_size - 1);
    time_str[time_size - 1] = '\0';
    strncpy(date_str, "4月3日 周四", date_size - 1);
    date_str[date_size - 1] = '\0';
    
    // 获取当前时间
    struct timeval current_tv;
    gettimeofday(&current_tv, NULL);
    time_t current_time = current_tv.tv_sec;
    
    // 获取闹钟列表，添加空指针检查
    struct ls_alarm *alarm_list = ls_alarm_get();
    if (!alarm_list) {
        // 使用当前系统时间替代默认时间
        char t[16], d[32];
        format_alarm_time_string((uint64_t)current_time, t, d);
        strncpy(time_str, t, time_size - 1);
        time_str[time_size - 1] = '\0';
        strncpy(date_str, d, date_size - 1);
        date_str[date_size - 1] = '\0';
        LISAUI_LOGI(TAG, "No alarm list available, fallback to current system time");
        return;
    }
    
    // 找到当前时间最接近的闹钟（刚刚响起的闹钟）
    
    struct ls_alarm *closest_alarm = NULL;
    struct ls_alarm *closest_future_alarm = NULL;
    int64_t min_diff = INT64_MAX;
    int64_t min_future_diff = INT64_MAX;
    int loop_count = 0;
    const int MAX_LOOP_COUNT = 100; // 防止无限循环
    
    // 安全遍历闹钟列表
    struct ls_alarm *current = alarm_list;
    while (current && loop_count < MAX_LOOP_COUNT) {
        // 计算时间差（闹钟时间与当前时间的差值）
        int64_t diff = (int64_t)current->timestamp - (int64_t)current_time;
        
        // 最近的已过期闹钟（diff <= 0 且绝对值最小）
        if (diff <= 0 && (-diff) < min_diff) {
            min_diff = -diff;
            closest_alarm = current;
        }
        // 最近的将到来闹钟（diff > 0 且最小）
        if (diff > 0 && diff < min_future_diff) {
            min_future_diff = diff;
            closest_future_alarm = current;
        }
        
        current = current->next;
        loop_count++;
        
        // 检测循环链表
        if (current == alarm_list) {
            LISAUI_LOGW(TAG, "Detected circular list, breaking");
            break;
        }
    }
    
    if (loop_count >= MAX_LOOP_COUNT) {
        LISAUI_LOGW(TAG, "Loop count exceeded maximum, possible infinite loop");
    }
    
    if (closest_alarm) {
        // 使用统一的格式化函数
        char formatted_time[16];
        char formatted_date[32];
        format_alarm_time_string(closest_alarm->timestamp, formatted_time, formatted_date);
        
        // 复制到输出缓冲区
        strncpy(time_str, formatted_time, time_size - 1);
        time_str[time_size - 1] = '\0';
        strncpy(date_str, formatted_date, date_size - 1);
        date_str[date_size - 1] = '\0';
        
        LISAUI_LOGI(TAG, "Found current alarm - timestamp: %llu, time: %s, date: %s", 
                   closest_alarm->timestamp, time_str, date_str);
    } else if (closest_future_alarm) {
        // 使用最近的将到来闹钟
        char formatted_time[16];
        char formatted_date[32];
        format_alarm_time_string(closest_future_alarm->timestamp, formatted_time, formatted_date);
        strncpy(time_str, formatted_time, time_size - 1);
        time_str[time_size - 1] = '\0';
        strncpy(date_str, formatted_date, date_size - 1);
        date_str[date_size - 1] = '\0';
        LISAUI_LOGI(TAG, "Found upcoming alarm - timestamp: %llu, time: %s, date: %s", 
                   closest_future_alarm->timestamp, time_str, date_str);
    } else {
        // 使用当前系统时间替代默认时间
        char t[16], d[32];
        format_alarm_time_string((uint64_t)current_time, t, d);
        strncpy(time_str, t, time_size - 1);
        time_str[time_size - 1] = '\0';
        strncpy(date_str, d, date_size - 1);
        date_str[date_size - 1] = '\0';
        LISAUI_LOGI(TAG, "No valid alarm found, fallback to current system time");
    }
}
