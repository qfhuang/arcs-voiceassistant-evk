#include "lisaui.h"
#include "lisa_ui_assets.h"
#include "lisaui_log.h"
#include "lisaui_manager.h"
#include "lisaui_page.h"
#include "platform.h"
#include "../../group_launcher.h"
#include "user_groups.h"
#include "page_setting_pages.h"
#include "alarm.h"
#include <time.h>
#include <sys/time.h>

#define TAG "launcher.page.setting.clock"

// 全局变量存储待删除的时间戳
static uint64_t g_pending_delete_timestamp = 0;

// 全局变量存储页面组件引用
static lv_obj_t *g_scroll_container = NULL;
static lv_obj_t *g_empty_label = NULL;
static lv_obj_t *g_main_page = NULL;

// 函数声明
static void refresh_alarm_list(void);
static lv_obj_t *create_alarm_item(lv_obj_t *parent, struct ls_alarm *alarm, int y_offset);

// 确认删除对话框的按钮事件处理
static void delete_confirm_btn_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        lv_obj_t *btn = lv_event_get_target(e);
        lv_obj_t *dialog = (lv_obj_t *)lv_event_get_user_data(e);
        
        // 获取按钮文本来判断是取消还是删除
        lv_obj_t *label = lv_obj_get_child(btn, 0);
        const char *btn_text = lv_label_get_text(label);
        
        if (strcmp(btn_text, "删除") == 0) {
            // 执行删除操作
            if (g_pending_delete_timestamp > 0) {
                // 删除前检查闹钟列表
                struct ls_alarm *before_list = ls_alarm_get();
                int before_count = 0;
                struct ls_alarm *current = before_list;
                while (current) {
                    before_count++;
                    current = current->next;
                }
                
                LISAUI_LOGI(TAG, "Before delete: %d alarms, deleting timestamp: %llu", before_count, g_pending_delete_timestamp);
                
                int result = ls_alarm_delete_by_timestamp(g_pending_delete_timestamp);
                
                // 删除后检查闹钟列表
                struct ls_alarm *after_list = ls_alarm_get();
                int after_count = 0;
                current = after_list;
                while (current) {
                    after_count++;
                    current = current->next;
                }
                
                LISAUI_LOGI(TAG, "After delete: result=%d, %d alarms remaining", result, after_count);
                
                if (result == 0) {
                    LISAUI_LOGI(TAG, "Alarm deletion successful, count changed from %d to %d", before_count, after_count);
                    
                    // 关闭对话框
                    lv_obj_del_async(dialog);
                    
                    // 直接刷新当前页面的闹钟列表
                    refresh_alarm_list();
                } else {
                    LISAUI_LOGE(TAG, "Failed to delete alarm, result: %d", result);
                    lv_obj_del_async(dialog);
                }
            } else {
                LISAUI_LOGE(TAG, "Invalid timestamp for deletion");
                lv_obj_del_async(dialog);
            }
        } else {
            // 取消删除
            LISAUI_LOGI(TAG, "Delete cancelled by user");
            lv_obj_del_async(dialog);
        }
        
        g_pending_delete_timestamp = 0;
    }
}

// 创建删除确认对话框
static void create_delete_confirm_dialog(uint64_t timestamp)
{
    // 创建模态背景
    lv_obj_t *bg = lv_obj_create(lv_scr_act());
    lv_obj_set_size(bg, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(bg, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_opa(bg, LV_OPA_50, 0);
    lv_obj_set_style_border_width(bg, 0, 0);
    lv_obj_center(bg);
    
    // 创建对话框容器
    lv_obj_t *dialog = lv_obj_create(bg);
    lv_obj_set_size(dialog, 280, 160);
    lv_obj_set_style_bg_color(dialog, lv_color_make(0x2A, 0x2A, 0x2A), 0);
    lv_obj_set_style_border_width(dialog, 0, 0);
    lv_obj_set_style_radius(dialog, 12, 0);
    lv_obj_center(dialog);
    
    // 创建标题标签
    lv_obj_t *title_label = lv_label_create(dialog);
    lv_label_set_text(title_label, "是否删除该闹钟");
    lv_obj_set_style_text_color(title_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(title_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_align(title_label, LV_ALIGN_TOP_MID, 0, 30);
    
    // 创建按钮容器
    lv_obj_t *btn_container = lv_obj_create(dialog);
    lv_obj_set_size(btn_container, LV_PCT(90), 50);
    lv_obj_set_style_bg_opa(btn_container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(btn_container, 0, 0);
    lv_obj_set_style_pad_all(btn_container, 0, 0);
    lv_obj_align(btn_container, LV_ALIGN_BOTTOM_MID, 0, -20);
    
    // 设置按钮容器为flex布局
    lv_obj_set_flex_flow(btn_container, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_container, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    
    // 创建取消按钮
    lv_obj_t *cancel_btn = lv_btn_create(btn_container);
    lv_obj_set_size(cancel_btn, 100, 40);
    lv_obj_set_style_bg_color(cancel_btn, lv_color_make(0x55, 0x55, 0x55), 0);
    lv_obj_set_style_border_width(cancel_btn, 0, 0);
    lv_obj_set_style_radius(cancel_btn, 8, 0);
    
    lv_obj_t *cancel_label = lv_label_create(cancel_btn);
    lv_label_set_text(cancel_label, "取消");
    lv_obj_set_style_text_color(cancel_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(cancel_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_center(cancel_label);
    
    // 创建删除按钮
    lv_obj_t *delete_btn = lv_btn_create(btn_container);
    lv_obj_set_size(delete_btn, 100, 40);
    lv_obj_set_style_bg_color(delete_btn, lv_color_make(0xFF, 0x44, 0x44), 0);
    lv_obj_set_style_border_width(delete_btn, 0, 0);
    lv_obj_set_style_radius(delete_btn, 8, 0);
    
    lv_obj_t *delete_label = lv_label_create(delete_btn);
    lv_label_set_text(delete_label, "删除");
    lv_obj_set_style_text_color(delete_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(delete_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_center(delete_label);
    
    // 添加事件处理
    lv_obj_add_event_cb(cancel_btn, delete_confirm_btn_event_cb, LV_EVENT_CLICKED, bg);
    lv_obj_add_event_cb(delete_btn, delete_confirm_btn_event_cb, LV_EVENT_CLICKED, bg);
    
    // 存储待删除的时间戳
    g_pending_delete_timestamp = timestamp;
    
    LISAUI_LOGI(TAG, "Created delete confirmation dialog for timestamp: %llu", timestamp);
}

// 删除按钮事件处理
static void delete_alarm_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        uint64_t *timestamp = (uint64_t *)lv_event_get_user_data(e);
        if (timestamp) {
            LISAUI_LOGI(TAG, "Delete button clicked for timestamp: %llu", *timestamp);
            
            // 显示删除确认对话框
            create_delete_confirm_dialog(*timestamp);
        }
    }
}

// 返回按钮事件处理
static void back_btn_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        // 返回设置主页面
        lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER,
                                 GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                                 LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING,
                                 LISAUI_PAGE_SAVE_TO_HISTORY);
    }
}

// 格式化闹钟时间显示
static void format_alarm_time_string(uint64_t timestamp, char *time_str, char *date_str)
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
    
    // 使用与闹钟系统相同的时间处理方式
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0) {
        LISAUI_LOGE(TAG, "gettimeofday failed");
        strcpy(time_str, "--:--");
        strcpy(date_str, "时间错误");
        return;
    }
    
    time_t current_time = tv.tv_sec;
    time_t alarm_time = (time_t)timestamp;
    
    LISAUI_LOGI(TAG, "Formatting time - timestamp: %llu, alarm_time: %ld, current_time: %ld", 
                timestamp, alarm_time, current_time);
    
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
                alarm_tm->tm_year + 1970, alarm_tm->tm_mon + 1, alarm_tm->tm_mday,
                alarm_tm->tm_hour, alarm_tm->tm_min, alarm_tm->tm_sec, alarm_tm->tm_yday, alarm_tm->tm_wday);
    
    LISAUI_LOGI(TAG, "Current time: %04d-%02d-%02d %02d:%02d:%02d (yday=%d, wday=%d)", 
                current_tm->tm_year + 1970, current_tm->tm_mon + 1, current_tm->tm_mday,
                current_tm->tm_hour, current_tm->tm_min, current_tm->tm_sec, current_tm->tm_yday, current_tm->tm_wday);
    
    // 格式化日期
    if (alarm_tm->tm_yday == current_tm->tm_yday && alarm_tm->tm_year == current_tm->tm_year) {
        strcpy(date_str, "今天");
    } else if (alarm_tm->tm_yday == current_tm->tm_yday + 1 && alarm_tm->tm_year == current_tm->tm_year) {
        strcpy(date_str, "明天");
    } else if (alarm_tm->tm_year == current_tm->tm_year && alarm_tm->tm_yday == current_tm->tm_yday - 1) {
        strcpy(date_str, "昨天");
    } else {
        const char *weekdays[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
        
        // 使用蔡勒公式计算实际的星期几，不依赖可能损坏的tm_wday
        int year = alarm_tm->tm_year + 1900;
        int month = alarm_tm->tm_mon + 1;
        int day = alarm_tm->tm_mday;
        
        // 蔡勒公式：1月和2月看作上一年的13月和14月
        if (month < 3) {
            month += 12;
            year--;
        }
        
        // 蔡勒公式计算星期几 (0=周六, 1=周日, 2=周一, ..., 6=周五)
        int zeller_wday = (day + (13 * (month + 1)) / 5 + year + year / 4 - year / 100 + year / 400) % 7;
        
        // 转换为标准格式 (0=周日, 1=周一, ..., 6=周六)
        int actual_wday = (zeller_wday + 6) % 7;
        
        LISAUI_LOGI(TAG, "Calculated wday=%d for %04d-%02d-%02d (original tm_wday=%d)", 
                    actual_wday, year, alarm_tm->tm_mon + 1, day, alarm_tm->tm_wday);
        
        snprintf(date_str, 32, "%d月%d日 %s", 
                alarm_tm->tm_mon + 1, alarm_tm->tm_mday, weekdays[actual_wday]);
    }
    
    LISAUI_LOGI(TAG, "Formatted result - time: %s, date: %s", time_str, date_str);
}

// 创建单个闹钟项
static lv_obj_t *create_alarm_item(lv_obj_t *parent, struct ls_alarm *alarm, int y_offset)
{
    static uint64_t alarm_timestamps[LS_ALARM_MAX_COUNT]; // 存储时间戳用于删除回调
    static int alarm_index = 0;
    
    // 参数验证
    if (!parent || !alarm) {
        LISAUI_LOGE(TAG, "Invalid parameters for create_alarm_item");
        return NULL;
    }
    
    // 创建闹钟项容器
    lv_obj_t *alarm_container = lv_obj_create(parent);
    lv_obj_set_size(alarm_container, LV_PCT(95), 80);
    lv_obj_align(alarm_container, LV_ALIGN_TOP_MID, 0, y_offset);
    lv_obj_set_style_bg_color(alarm_container, lv_color_make(0x4A, 0x4A, 0x4A), 0);
    lv_obj_set_style_border_width(alarm_container, 0, 0);
    lv_obj_set_style_radius(alarm_container, 8, 0);
    lv_obj_set_style_pad_all(alarm_container, 10, 0);
    
    // 格式化时间字符串
    char time_str[16];
    char date_str[32];
    format_alarm_time_string(alarm->timestamp, time_str, date_str);
    
    // 创建时间标签 (大字体)
    lv_obj_t *time_label = lv_label_create(alarm_container);
    lv_label_set_text(time_label, time_str);
    lv_obj_set_style_text_color(time_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(time_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_align(time_label, LV_ALIGN_TOP_LEFT, 5, 8);
    
    // 创建日期标签 (小字体)
    lv_obj_t *date_label = lv_label_create(alarm_container);
    lv_label_set_text(date_label, date_str);
    lv_obj_set_style_text_color(date_label, lv_color_make(0xAA, 0xAA, 0xAA), 0);
    lv_obj_set_style_text_font(date_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_align(date_label, LV_ALIGN_BOTTOM_LEFT, 5, -8);
    
    // 创建删除按钮
    lv_obj_t *delete_btn = lv_btn_create(alarm_container);
    lv_obj_set_size(delete_btn, 50, 30);
    lv_obj_align(delete_btn, LV_ALIGN_RIGHT_MID, -5, 0);
    lv_obj_set_style_bg_color(delete_btn, lv_color_make(0xFF, 0x44, 0x44), 0);
    lv_obj_set_style_border_width(delete_btn, 0, 0);
    lv_obj_set_style_radius(delete_btn, 4, 0);
    
    // 删除按钮文字
    lv_obj_t *delete_label = lv_label_create(delete_btn);
    lv_label_set_text(delete_label, "删除");
    lv_obj_set_style_text_color(delete_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(delete_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_center(delete_label);
    
    // 保存时间戳用于删除回调，确保不越界
    int current_index = alarm_index % LS_ALARM_MAX_COUNT;
    alarm_timestamps[current_index] = alarm->timestamp;
    lv_obj_add_event_cb(delete_btn, delete_alarm_event_cb, LV_EVENT_CLICKED, 
                        &alarm_timestamps[current_index]);
    alarm_index = (alarm_index + 1) % LS_ALARM_MAX_COUNT;
    
    LISAUI_LOGI(TAG, "Created alarm item at index %d: %s %s", current_index, time_str, date_str);
    
    return alarm_container;
}

// 刷新闹钟列表
static void refresh_alarm_list(void)
{
    LISAUI_LOGI(TAG, "Refreshing alarm list...");
    
    if (!g_main_page) {
        LISAUI_LOGE(TAG, "Main page not available for refresh");
        return;
    }
    
    // 删除现有的滚动容器和空状态标签
    if (g_scroll_container) {
        lv_obj_del(g_scroll_container);
        g_scroll_container = NULL;
    }
    if (g_empty_label) {
        lv_obj_del(g_empty_label);
        g_empty_label = NULL;
    }
    
    // 安全获取闹钟列表 - 添加保护措施
    struct ls_alarm *alarm_head = ls_alarm_get();
    
    // 验证链表头指针的有效性
    if (alarm_head && ((uintptr_t)alarm_head < 0x1000 || (uintptr_t)alarm_head > 0x7FFFFFFF)) {
        LISAUI_LOGE(TAG, "Invalid alarm head pointer: %p", alarm_head);
        alarm_head = NULL;
    }
    
    if (alarm_head == NULL) {
        // 没有闹钟时显示提示
        g_empty_label = lv_label_create(g_main_page);
        lv_label_set_text(g_empty_label, "暂无闹钟\n可通过语音设置闹钟");
        lv_obj_set_style_text_color(g_empty_label, lv_color_make(0x88, 0x88, 0x88), 0);
        lv_obj_set_style_text_font(g_empty_label, &lv_font_notosans_cs_medium_14, 0);
        lv_obj_set_style_text_align(g_empty_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(g_empty_label, LV_ALIGN_CENTER, 0, 0);
        
        LISAUI_LOGI(TAG, "No alarms found after refresh");
    } else {
        // 创建滚动容器来显示闹钟列表
        g_scroll_container = lv_obj_create(g_main_page);
        lv_obj_set_size(g_scroll_container, LV_PCT(100), LV_PCT(80));
        lv_obj_align(g_scroll_container, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_bg_color(g_scroll_container, lv_color_black(), 0);
        lv_obj_set_style_border_width(g_scroll_container, 0, 0);
        lv_obj_set_style_pad_all(g_scroll_container, 10, 0);
        
        // 安全遍历闹钟链表并创建UI项
        struct ls_alarm *current = alarm_head;
        int alarm_count = 0;
        int y_offset = 10;
        int max_iterations = LS_ALARM_MAX_COUNT * 2; // 防止无限循环
        
        while (current != NULL && alarm_count < LS_ALARM_MAX_COUNT && max_iterations > 0) {
            // 验证当前节点的有效性
            if (current->timestamp == 0) {
                LISAUI_LOGW(TAG, "Found alarm with invalid timestamp, skipping");
                current = current->next;
                max_iterations--;
                continue;
            }
            
            lv_obj_t *item = create_alarm_item(g_scroll_container, current, y_offset);
            if (item) {
                y_offset += 90; // 每个闹钟项的高度(80) + 间距(10)
                alarm_count++;
            } else {
                LISAUI_LOGE(TAG, "Failed to create alarm item for timestamp %llu", current->timestamp);
            }
            
            current = current->next;
            max_iterations--;
        }
        
        if (max_iterations <= 0) {
            LISAUI_LOGE(TAG, "Possible infinite loop detected in alarm list traversal");
        }
        
        LISAUI_LOGI(TAG, "Refreshed with %d alarm items", alarm_count);
    }
}

lv_obj_t *page_setting_clock_create(lv_obj_t *parent, void* userdata)
{
    (void)userdata; // 避免未使用参数警告
    
    // 创建页面容器
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    lv_obj_set_style_border_width(page, 0, 0);
    
    // 保存页面引用到全局变量
    g_main_page = page;
    g_scroll_container = NULL;
    g_empty_label = NULL;
    
    // 创建返回图标
    lv_obj_t *back_icon = lv_img_create(page);
    lv_img_set_src(back_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_icon_back));
    lv_obj_align(back_icon, LV_ALIGN_TOP_LEFT, 10, 10);
    lv_obj_add_flag(back_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(back_icon, back_btn_event_cb, LV_EVENT_CLICKED, NULL);
    
    // 添加页面标题
    lv_obj_t *title_label = lv_label_create(page);
    lv_label_set_text(title_label, "闹钟设置");
    lv_obj_set_style_text_color(title_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(title_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 45, 18);
    
    // 安全获取闹钟列表
    struct ls_alarm *alarm_head = ls_alarm_get();
    
    // 验证链表头指针的有效性
    if (alarm_head && ((uintptr_t)alarm_head < 0x1000 || (uintptr_t)alarm_head > 0x7FFFFFFF)) {
        LISAUI_LOGE(TAG, "Invalid alarm head pointer in create: %p", alarm_head);
        alarm_head = NULL;
    }
    
    if (alarm_head == NULL) {
        // 没有闹钟时显示提示
        g_empty_label = lv_label_create(page);
        lv_label_set_text(g_empty_label, "暂无闹钟\n可通过语音设置闹钟");
        lv_obj_set_style_text_color(g_empty_label, lv_color_make(0x88, 0x88, 0x88), 0);
        lv_obj_set_style_text_font(g_empty_label, &lv_font_notosans_cs_medium_14, 0);
        lv_obj_set_style_text_align(g_empty_label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(g_empty_label, LV_ALIGN_CENTER, 0, 0);
        
        LISAUI_LOGI(TAG, "No alarms found");
    } else {
        // 创建滚动容器来显示闹钟列表
        g_scroll_container = lv_obj_create(page);
        lv_obj_set_size(g_scroll_container, LV_PCT(100), LV_PCT(80));
        lv_obj_align(g_scroll_container, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_bg_color(g_scroll_container, lv_color_black(), 0);
        lv_obj_set_style_border_width(g_scroll_container, 0, 0);
        lv_obj_set_style_pad_all(g_scroll_container, 10, 0);
        
        // 安全遍历闹钟链表并创建UI项
        struct ls_alarm *current = alarm_head;
        int alarm_count = 0;
        int y_offset = 10;
        int max_iterations = LS_ALARM_MAX_COUNT * 2; // 防止无限循环
        
        while (current != NULL && alarm_count < LS_ALARM_MAX_COUNT && max_iterations > 0) {
            // 验证当前节点的有效性
            if (current->timestamp == 0) {
                LISAUI_LOGW(TAG, "Found alarm with invalid timestamp in create, skipping");
                current = current->next;
                max_iterations--;
                continue;
            }
            
            lv_obj_t *item = create_alarm_item(g_scroll_container, current, y_offset);
            if (item) {
                y_offset += 90; // 每个闹钟项的高度(80) + 间距(10)
                alarm_count++;
            } else {
                LISAUI_LOGE(TAG, "Failed to create alarm item in create for timestamp %llu", current->timestamp);
            }
            
            current = current->next;
            max_iterations--;
        }
        
        if (max_iterations <= 0) {
            LISAUI_LOGE(TAG, "Possible infinite loop detected in create alarm list traversal");
        }
        
        LISAUI_LOGI(TAG, "Created %d alarm items", alarm_count);
    }
    
    return page;
}

void page_setting_clock_destroy(lv_obj_t *page)
{
    // 清理全局变量引用
    g_main_page = NULL;
    g_scroll_container = NULL;
    g_empty_label = NULL;
    g_pending_delete_timestamp = 0;
    
    if (page) {
        lv_obj_del(page);
    }
}

// 页面管理函数
static struct lisaui_page *create(struct lisaui_page *page)
{
    if (!page) return NULL;
    
    page->view = page_setting_clock_create(NULL, page->page_data);
    if (!page->view) return NULL;
    
    LISAUI_LOGI(TAG, "Created %s page", page->cname);
    return page;
}

static lisaui_err_t destroy(lisaui_page_t *page)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    if (page->view) {
        page_setting_clock_destroy(page->view);
        page->view = NULL;
    }
    
    LISAUI_LOGI(TAG, "Destroyed %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t show(lisaui_page_t *page)
{
    if (!page || !page->view) return LISAUI_ERR_INVALID_PARAM;
    
    lv_scr_load_anim(page->view, LV_SCR_LOAD_ANIM_MOVE_LEFT, 300, 0, false);
    LISAUI_LOGI(TAG, "Show %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t close(lisaui_page_t *page)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    LISAUI_LOGI(TAG, "Close %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t update_data(lisaui_page_t *page, void *data)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    (void)data; // 避免未使用参数警告
    
    LISAUI_LOGI(TAG, "Update %s page data", page->cname);
    return LISAUI_ERR_OK;
}

// 页面注册结构
static const lisaui_page_t setting_clock_page = {
    .group_index = LISAUI_GROUP_INDEX_LAUNCHER,
    .page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING_CLOCK,
    .cname = "launcher.setting.clock",
    .view = NULL,
    .page_data = NULL,
    .attribute = {.type = LISAUI_PAGE_TYPE_DATA_PAGE},
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

LISAUI_PAGE_EXPORT(setting_clock_page);
