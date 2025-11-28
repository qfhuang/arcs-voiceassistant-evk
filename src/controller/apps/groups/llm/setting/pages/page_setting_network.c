#include "lisaui.h"
#include "lisa_ui_assets.h"
#include "lisaui_log.h"
#include "lisaui_manager.h"
#include "lisaui_page.h"
#include "platform.h"
#include "../group_setting.h"
#include "user_groups.h"
#include "wifi_manager/wifi_manager.h"
#include "wifi_scan_manager.h"  /* WiFi扫描管理器 */
#include "recognizer.h"  /* 控制唤醒录音 */
#include "lisa_kv.h"
#include <errno.h>  /* For EBUSY error code */
#define TAG "setting.page.network"

// 函数前向声明
static void create_password_input_screen(void);
static void close_password_input_screen(void);
static void wifi_item_event_cb(lv_event_t *e);
static void keyboard_event_cb(lv_event_t *e);
static void keyboard_key_event_cb(lv_event_t *e);
static void on_wifi_scan_complete(void);
static void wifi_scan_result_retry_timer_cb(lv_timer_t *timer);
static void update_current_wifi_status(void);
static void wifi_status_timer_cb(lv_timer_t *timer);
static void delayed_scan_timer_cb(lv_timer_t *timer);
static void autoconn_start_timer_cb(lv_timer_t *timer);

// 全局变量
static lv_obj_t *g_wifi_switch = NULL;
static lv_obj_t *g_wifi_list = NULL;
static lv_obj_t *g_scan_btn = NULL;
static lv_obj_t *g_current_wifi_label = NULL;
static lv_obj_t *g_password_screen = NULL;  // 用作wifi标签
static lv_obj_t *g_password_input = NULL;
static lv_obj_t *g_keyboard = NULL;
static char g_selected_wifi_name[64] = {0};
static char g_current_wifi_name[64] = {0};

// WiFi状态实时同步
static lv_timer_t *g_wifi_status_timer = NULL;

// 延迟扫描定时器
static lv_timer_t *g_delayed_scan_timer = NULL;

// 自动连接启动定时器
static lv_timer_t *g_autoconn_start_timer = NULL;

// WiFi扫描结果
#define MAX_WIFI_SCAN_RESULTS 20
static wifi_mgr_scan_info_t g_wifi_scan_results[MAX_WIFI_SCAN_RESULTS];
static int g_wifi_scan_count = 0;

// WiFi连接状态标志
static bool g_wifi_connecting = false;

// WiFi扫描状态
static bool g_is_scanning = false;
static lv_timer_t *g_scan_result_update_timer = NULL;
static lv_timer_t *g_scan_result_retry_timer = NULL;

// 页面活动标志（用于controller事件处理）
static bool g_page_active = false;

/**
 * @brief 显示WiFi扫描中状态
 */
static void show_wifi_scanning_status(void)
{
    if (!g_wifi_list) {
        return;
    }

    lv_obj_clean(g_wifi_list);

    lv_obj_t *scanning_label = lv_label_create(g_wifi_list);
    lv_label_set_text(scanning_label, "正在扫描WiFi网络，请稍等...");
    lv_obj_set_style_text_color(scanning_label, lv_color_make(0x99, 0x99, 0x99), 0);
    lv_obj_set_style_text_font(scanning_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_align(scanning_label, LV_ALIGN_CENTER, 0, 0);
}

static void wifi_scan_result_retry_timer_cb(lv_timer_t *timer)
{
    if (timer) {
        lv_timer_del(timer);
    }
    g_scan_result_retry_timer = NULL;

    LISAUI_LOGI(TAG, "Retrying to fetch WiFi scan results");
    on_wifi_scan_complete();
}

/**
 * @brief WiFi扫描结果更新定时器回调（在LVGL线程中执行）
 */
static void wifi_scan_result_update_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    
    LISAUI_LOGI(TAG, "Updating WiFi scan results UI, found %d APs", g_wifi_scan_count);
    
    // 重新启用扫描按钮
    if (g_scan_btn) {
        lv_obj_clear_state(g_scan_btn, LV_STATE_DISABLED);
    }
    
    g_is_scanning = false;
    
    if (g_wifi_scan_count > 0 && g_wifi_list) {
        // 清空WiFi列表
        lv_obj_clean(g_wifi_list);
        
        // 更新WiFi列表UI
        for (int i = 0; i < g_wifi_scan_count; i++) {
            lv_obj_t *btn = lv_list_add_btn(g_wifi_list, LV_SYMBOL_WIFI, g_wifi_scan_results[i].ssid);
            lv_obj_set_style_text_color(btn, lv_color_white(), LV_PART_MAIN);
            lv_obj_set_style_text_font(btn, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
            lv_obj_set_style_bg_color(btn, lv_color_make(0x33, 0x33, 0x33), LV_PART_MAIN);
            lv_obj_set_user_data(btn, &g_wifi_scan_results[i]);
            lv_obj_add_event_cb(btn, wifi_item_event_cb, LV_EVENT_CLICKED, NULL);
            
            // 添加信号强度标识
            char rssi_str[16];
            snprintf(rssi_str, sizeof(rssi_str), "%d dBm", g_wifi_scan_results[i].rssi);
            lv_obj_t *rssi_label = lv_label_create(btn);
            lv_label_set_text(rssi_label, rssi_str);
            lv_obj_set_style_text_color(rssi_label, lv_color_make(0x99, 0x99, 0x99), 0);
            lv_obj_set_style_text_font(rssi_label, &lv_font_notosans_cs_medium_14, 0);
            lv_obj_align(rssi_label, LV_ALIGN_RIGHT_MID, -10, 0);
        }
    } else if (g_wifi_list) {
        // 扫描失败或无结果
        lv_obj_clean(g_wifi_list);
        lv_obj_t *no_result_label = lv_label_create(g_wifi_list);
        lv_label_set_text(no_result_label, "未发现WiFi网络");
        lv_obj_set_style_text_color(no_result_label, lv_color_make(0x99, 0x99, 0x99), 0);
        lv_obj_set_style_text_font(no_result_label, &lv_font_notosans_cs_medium_14, 0);
        lv_obj_align(no_result_label, LV_ALIGN_CENTER, 0, 0);
    }
    
    // 删除定时器（只执行一次）
    if (g_scan_result_update_timer) {
        lv_timer_del(g_scan_result_update_timer);
        g_scan_result_update_timer = NULL;
    }
}

/**
 * @brief 处理WiFi扫描完成事件（从controller事件调用）
 * 这是一个全局函数，供controller调用
 */
void page_setting_network_on_wifi_scan_complete(void)
{
    // 检查页面是否活动
    if (!g_page_active) {
        LISAUI_LOGD(TAG, "Page not active, ignoring scan complete event");
        return;
    }
    
    on_wifi_scan_complete();
}

/**
 * @brief 内部处理WiFi扫描完成
 */
static void on_wifi_scan_complete(void)
{
    LISAUI_LOGI(TAG, "WiFi scan complete event received");
    
    // 从WiFi扫描管理器获取结果
    extern int wifi_scan_manager_get_results(wifi_mgr_scan_info_t *results, int max_count);
    
    LISAUI_LOGI(TAG, "Calling wifi_scan_manager_get_results with max_count=%d", MAX_WIFI_SCAN_RESULTS);
    g_wifi_scan_count = wifi_scan_manager_get_results(g_wifi_scan_results, MAX_WIFI_SCAN_RESULTS);
    LISAUI_LOGI(TAG, "Retrieved %d scan results from manager", g_wifi_scan_count);
    
    if (g_wifi_scan_count == 0) {
        extern bool wifi_scan_manager_is_scanning(void);
        if (wifi_scan_manager_is_scanning()) {
            LISAUI_LOGI(TAG, "Scan results not ready yet, scheduling retry");
            if (g_scan_result_retry_timer == NULL) {
                g_scan_result_retry_timer = lv_timer_create(wifi_scan_result_retry_timer_cb, 100, NULL);
                if (g_scan_result_retry_timer) {
                    lv_timer_set_repeat_count(g_scan_result_retry_timer, 1);
                } else {
                    LISAUI_LOGE(TAG, "Failed to create scan result retry timer");
                }
            }
            return;
        }
    }

    if (g_wifi_scan_count > 0) {
        LISAUI_LOGI(TAG, "First WiFi SSID: %s, RSSI: %d", 
                   g_wifi_scan_results[0].ssid, g_wifi_scan_results[0].rssi);
    }
    
    if (g_wifi_scan_count > 0) {
        // 排序和去重
        // 1. 按信号强度(RSSI)从大到小排序
        for (int i = 0; i < g_wifi_scan_count - 1; i++) {
            for (int j = 0; j < g_wifi_scan_count - i - 1; j++) {
                if (g_wifi_scan_results[j].rssi < g_wifi_scan_results[j + 1].rssi) {
                    wifi_mgr_scan_info_t temp = g_wifi_scan_results[j];
                    g_wifi_scan_results[j] = g_wifi_scan_results[j + 1];
                    g_wifi_scan_results[j + 1] = temp;
                }
            }
        }
        
        // 2. 去除SSID相同的热点（保留信号最强的）
        int unique_count = 0;
        for (int i = 0; i < g_wifi_scan_count; i++) {
            bool is_duplicate = false;
            for (int j = 0; j < unique_count; j++) {
                if (strcmp(g_wifi_scan_results[i].ssid, g_wifi_scan_results[j].ssid) == 0) {
                    is_duplicate = true;
                    break;
                }
            }
            if (!is_duplicate && g_wifi_scan_results[i].ssid[0] != '\0') {
                if (i != unique_count) {
                    g_wifi_scan_results[unique_count] = g_wifi_scan_results[i];
                }
                unique_count++;
            }
        }
        
        LISAUI_LOGI(TAG, "After deduplication: %d unique APs", unique_count);
        g_wifi_scan_count = unique_count;
    }
    
    // 创建定时器在LVGL线程中更新UI
    if (g_scan_result_update_timer == NULL) {
        g_scan_result_update_timer = lv_timer_create(wifi_scan_result_update_timer_cb, 10, NULL);
        lv_timer_set_repeat_count(g_scan_result_update_timer, 1);
    }
}

// WiFi扫描按钮事件处理
static void wifi_scan_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        if (g_is_scanning) {
            LISAUI_LOGW(TAG, "WiFi scan already in progress");
            return;
        }
        
        LISAUI_LOGI(TAG, "Triggering WiFi scan...");
        
        // 显示扫描中状态
        show_wifi_scanning_status();
        
        // 禁用扫描按钮
        if (g_scan_btn) {
            lv_obj_add_state(g_scan_btn, LV_STATE_DISABLED);
        }
        
        g_is_scanning = true;
        
        // 直接调用WiFi扫描管理器
        extern int wifi_scan_manager_trigger(void);
        int ret = wifi_scan_manager_trigger();
        
        if (ret != 0) {
            LISAUI_LOGE(TAG, "Failed to trigger WiFi scan: %d", ret);
            g_is_scanning = false;
            
            // 重新启用按钮
            if (g_scan_btn) {
                lv_obj_clear_state(g_scan_btn, LV_STATE_DISABLED);
            }
            
            // 显示错误提示
            if (g_wifi_list) {
                lv_obj_clean(g_wifi_list);
                lv_obj_t *error_label = lv_label_create(g_wifi_list);
                lv_label_set_text(error_label, "扫描失败，请重试");
                lv_obj_set_style_text_color(error_label, lv_color_make(0xFF, 0x00, 0x00), 0);
                lv_obj_set_style_text_font(error_label, &lv_font_notosans_cs_medium_14, 0);
                lv_obj_align(error_label, LV_ALIGN_CENTER, 0, 0);
            }
        }
    }
}

// 旧的同步扫描代码（已废弃，保留作为参考）
#if 0
static void wifi_scan_event_cb_old(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        LISAUI_LOGI(TAG, "Starting WiFi scan...");
        
        // 清空之前的扫描结果
        g_wifi_scan_count = 0;
        memset(g_wifi_scan_results, 0, sizeof(g_wifi_scan_results));
        
        // 清空WiFi列表
        if (g_wifi_list) {
            lv_obj_clean(g_wifi_list);
            
            // 显示扫描中提示
            lv_obj_t *scanning_label = lv_label_create(g_wifi_list);
            lv_label_set_text(scanning_label, "正在扫描WiFi网络...");
            lv_obj_set_style_text_color(scanning_label, lv_color_make(0x99, 0x99, 0x99), 0);
            lv_obj_set_style_text_font(scanning_label, &lv_font_notosans_cs_medium_14, 0);
            lv_obj_align(scanning_label, LV_ALIGN_CENTER, 0, 0);
        }
        
        // 禁用扫描按钮，防止重复扫描
        if (g_scan_btn) {
            lv_obj_add_state(g_scan_btn, LV_STATE_DISABLED);
        }
        
        // 调用实际的WiFi扫描接口
        int result = wifi_mgr_scan_ap(g_wifi_scan_results, MAX_WIFI_SCAN_RESULTS, false);
        
        // 重新启用扫描按钮
        if (g_scan_btn) {
            lv_obj_clear_state(g_scan_btn, LV_STATE_DISABLED);
        }
        
        if (result > 0) {
            g_wifi_scan_count = result;
            LISAUI_LOGI(TAG, "WiFi scan completed, found %d APs", g_wifi_scan_count);
            
            // 对WiFi扫描结果进行排序和去重处理
            // 1. 按信号强度(RSSI)从大到小排序
            for (int i = 0; i < g_wifi_scan_count - 1; i++) {
                for (int j = 0; j < g_wifi_scan_count - i - 1; j++) {
                    if (g_wifi_scan_results[j].rssi < g_wifi_scan_results[j + 1].rssi) {
                        // 交换WiFi扫描结果
                        wifi_mgr_scan_info_t temp = g_wifi_scan_results[j];
                        g_wifi_scan_results[j] = g_wifi_scan_results[j + 1];
                        g_wifi_scan_results[j + 1] = temp;
                    }
                }
            }
            
            // 2. 去除SSID相同的热点（保留信号最强的）
            int unique_count = 0;
            for (int i = 0; i < g_wifi_scan_count; i++) {
                bool is_duplicate = false;
                
                // 检查前面是否有相同SSID
                for (int j = 0; j < unique_count; j++) {
                    if (strcmp(g_wifi_scan_results[i].ssid, g_wifi_scan_results[j].ssid) == 0) {
                        is_duplicate = true;
                        break;
                    }
                }
                
                if (!is_duplicate && g_wifi_scan_results[i].ssid[0] != '\0') {
                    // 不是重复的，移动到unique位置
                    if (i != unique_count) {
                        g_wifi_scan_results[unique_count] = g_wifi_scan_results[i];
                    }
                    unique_count++;
                }
            }
            
            LISAUI_LOGI(TAG, "After deduplication: %d unique APs (from %d total)", unique_count, g_wifi_scan_count);
            g_wifi_scan_count = unique_count;
            
            // 更新WiFi列表
            if (g_wifi_list) {
                lv_obj_clean(g_wifi_list);
                
                for (int i = 0; i < g_wifi_scan_count; i++) {
                    // 创建WiFi列表项
                    lv_obj_t *btn = lv_list_add_btn(g_wifi_list, LV_SYMBOL_WIFI, g_wifi_scan_results[i].ssid);
                    lv_obj_set_style_text_color(btn, lv_color_white(), LV_PART_MAIN);
                    lv_obj_set_style_text_font(btn, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
                    lv_obj_set_style_bg_color(btn, lv_color_make(0x33, 0x33, 0x33), LV_PART_MAIN);
                    
                    // 将WiFi扫描结果存储为用户数据
                    lv_obj_set_user_data(btn, &g_wifi_scan_results[i]);
                    
                    // 为每个WiFi项绑定点击事件
                    lv_obj_add_event_cb(btn, wifi_item_event_cb, LV_EVENT_CLICKED, NULL);
                    
                    LISAUI_LOGI(TAG, "Added unique WiFi: %s (RSSI: %d, Channel: %d)", 
                               g_wifi_scan_results[i].ssid, 
                               g_wifi_scan_results[i].rssi, 
                               g_wifi_scan_results[i].channel);
                }
            }
        } else {
            LISAUI_LOGE(TAG, "WiFi scan failed with error: %d", result);
            
            // 显示扫描失败提示
            if (g_wifi_list) {
                lv_obj_clean(g_wifi_list);
                lv_obj_t *error_label = lv_label_create(g_wifi_list);
                lv_label_set_text(error_label, "WiFi扫描失败，请重试");
                lv_obj_set_style_text_color(error_label, lv_color_make(0xFF, 0x66, 0x66), 0);
                lv_obj_set_style_text_font(error_label, &lv_font_notosans_cs_medium_14, 0);
                lv_obj_align(error_label, LV_ALIGN_CENTER, 0, 0);
            }
        }
    }
}
#endif

// 自动连接启动定时器回调函数
static void autoconn_start_timer_cb(lv_timer_t *timer)
{
    LISAUI_LOGI(TAG, "Starting WiFi auto-connect after delay");
    
    // 清空全局变量，因为定时器执行后会被LVGL自动删除
    g_autoconn_start_timer = NULL;
    
    wifi_mgr_autoconn_config_t cnn_cfg = {
        .interval_ms = 3000,
    };
    
    int ret = wifi_mgr_auto_connect_start(&cnn_cfg);
    if (ret == 0) {
        LISAUI_LOGI(TAG, "WiFi auto-connect started successfully");
    } else {
        LISAUI_LOGE(TAG, "Failed to start WiFi auto-connect: %d", ret);
    }
    
    (void)timer;
}

// WiFi开关事件处理
static void wifi_switch_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *sw = lv_event_get_target(e);
    
    if (code == LV_EVENT_VALUE_CHANGED) {
        bool wifi_enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
        LISAUI_LOGI(TAG, "WiFi switch: %s", wifi_enabled ? "ON" : "OFF");
        
        if (wifi_enabled) {
            // 启用WiFi
            int result = wifi_mgr_sta_enable();
            if (result == 0) {
                LISAUI_LOGI(TAG, "WiFi enabled successfully");
                
                if (g_autoconn_start_timer) {
                    lv_timer_del(g_autoconn_start_timer);
                    g_autoconn_start_timer = NULL;
                    LISAUI_LOGI(TAG, "Cancelled previous auto-connect timer");
                }
                
                // 创建延迟启动定时器（2000ms后执行一次）
                // 增加延迟时间避免WiFi固件初始化未完成时启动扫描导致断言失败
                g_autoconn_start_timer = lv_timer_create(autoconn_start_timer_cb, 2000, NULL);
                lv_timer_set_repeat_count(g_autoconn_start_timer, 1);
                LISAUI_LOGI(TAG, "Scheduled auto-connect to start in 2000ms");
                
                // 启用扫描按钮
                if (g_scan_btn) {
                    lv_obj_clear_state(g_scan_btn, LV_STATE_DISABLED);
                }
                
                // 清空WiFi列表，显示提示
                if (g_wifi_list) {
                    lv_obj_clean(g_wifi_list);
                    lv_obj_t *hint_label = lv_label_create(g_wifi_list);
                    lv_label_set_text(hint_label, "点击扫描按钮搜索WiFi网络");
                    lv_obj_set_style_text_color(hint_label, lv_color_make(0x99, 0x99, 0x99), 0);
                    lv_obj_set_style_text_font(hint_label, &lv_font_notosans_cs_medium_14, 0);
                    lv_obj_align(hint_label, LV_ALIGN_CENTER, 0, 0);
                }
            } else {
                LISAUI_LOGE(TAG, "Failed to enable WiFi: %d", result);
                lv_obj_clear_state(sw, LV_STATE_CHECKED);
            }

        } else {
            // 禁用WiFi
            // 先取消可能正在等待的自动连接启动定时器
            if (g_autoconn_start_timer) {
                lv_timer_del(g_autoconn_start_timer);
                g_autoconn_start_timer = NULL;
                LISAUI_LOGI(TAG, "Cancelled auto-connect timer before disabling WiFi");
            }
            
            // 停止自动连接
            int result = wifi_mgr_auto_connect_stop();

            result = wifi_mgr_sta_disconnect(false);
            result = wifi_mgr_sta_disable();
            if (result == 0) {
                LISAUI_LOGI(TAG, "WiFi disabled successfully");
                
                // 禁用扫描按钮
                if (g_scan_btn) {
                    lv_obj_add_state(g_scan_btn, LV_STATE_DISABLED);
                }
                
                // 清空WiFi列表
                if (g_wifi_list) {
                    lv_obj_clean(g_wifi_list);
                    lv_obj_t *hint_label = lv_label_create(g_wifi_list);
                    lv_label_set_text(hint_label, "请打开WiFi开关");
                    lv_obj_set_style_text_color(hint_label, lv_color_make(0x99, 0x99, 0x99), 0);
                    lv_obj_set_style_text_font(hint_label, &lv_font_notosans_cs_medium_14, 0);
                    lv_obj_align(hint_label, LV_ALIGN_CENTER, 0, 0);
                }
            } else {
                LISAUI_LOGE(TAG, "Failed to disable WiFi: %d", result);
                lv_obj_add_state(sw, LV_STATE_CHECKED);
            }
        }
    }
}

// 更新当前WiFi连接状态
static void update_current_wifi_status(void)
{
    // 清空之前的WiFi名称
    memset(g_current_wifi_name, 0, sizeof(g_current_wifi_name));
    
    // 检查WiFi是否启用
    if (!wifi_mgr_sta_is_enable()) {
        strncpy(g_current_wifi_name, "WiFi已关闭", sizeof(g_current_wifi_name) - 1);
        LISAUI_LOGI(TAG, "WiFi is disabled");
    } else {
        // 先检查是否正在通过wifi_scan_manager连接
        // 如果正在连接过程中，始终显示"连接中..."，避免显示WiFi名称
        extern bool wifi_scan_manager_is_connecting(void);
        if (wifi_scan_manager_is_connecting()) {
            strncpy(g_current_wifi_name, "连接中...", sizeof(g_current_wifi_name) - 1);
            LISAUI_LOGI(TAG, "WiFi connecting via scan manager...");
        } else {
            // 获取WiFi连接状态
            wifi_mgr_connection_status_t status = wifi_mgr_sta_get_status();
            
            if (status == WIFI_MGR_STA_CONNECTED) {
                // WiFi已连接，获取连接的WiFi信息
                wifi_mgr_sta_config_t sta_info = {0};
                int result = wifi_mgr_sta_get_connected_info(&sta_info);
                
                if (result == 0 && strlen(sta_info.ssid) > 0) {
                    strncpy(g_current_wifi_name, sta_info.ssid, sizeof(g_current_wifi_name) - 1);
                    LISAUI_LOGI(TAG, "Currently connected to WiFi: %s", g_current_wifi_name);
                } else {
                    strncpy(g_current_wifi_name, "已连接(未知网络)", sizeof(g_current_wifi_name) - 1);
                    LISAUI_LOGI(TAG, "WiFi connected but failed to get SSID info");
                }
            } else if (status == WIFI_MGR_STA_CONNECTING) {
                strncpy(g_current_wifi_name, "连接中...", sizeof(g_current_wifi_name) - 1);
                LISAUI_LOGI(TAG, "WiFi connecting...");
            } else {
                strncpy(g_current_wifi_name, "未连接", sizeof(g_current_wifi_name) - 1);
                LISAUI_LOGI(TAG, "WiFi not connected");
            }
        }
    }
    
    // 更新界面显示 - 只显示WiFi名称或状态
    if (g_current_wifi_label) {
        lv_label_set_text(g_current_wifi_label, g_current_wifi_name);
    }
}

// WiFi状态定时器回调函数
static void wifi_status_timer_cb(lv_timer_t *timer)
{
    (void)timer; // 避免未使用参数警告
    
    // 只有在页面显示时才更新状态
    if (g_current_wifi_label && lv_obj_is_valid(g_current_wifi_label)) {
        update_current_wifi_status();
        
        // 同步更新WiFi开关状态，确保与实际WiFi状态一致
        if (g_wifi_switch && lv_obj_is_valid(g_wifi_switch)) {
            bool wifi_enabled = wifi_mgr_sta_is_enable();
            bool switch_checked = lv_obj_has_state(g_wifi_switch, LV_STATE_CHECKED);
            
            if (wifi_enabled != switch_checked) {
                if (wifi_enabled) {
                    lv_obj_add_state(g_wifi_switch, LV_STATE_CHECKED);
                } else {
                    lv_obj_clear_state(g_wifi_switch, LV_STATE_CHECKED);
                }
                LISAUI_LOGI(TAG, "WiFi switch state synced: %s", wifi_enabled ? "ON" : "OFF");
            }
        }
    }
}

// 延迟扫描定时器回调函数
static void delayed_scan_timer_cb(lv_timer_t *timer)
{
    (void)timer; // 避免未使用参数警告
    
    LISAUI_LOGI(TAG, "Starting delayed WiFi scan...");
    
    // 清空之前的扫描结果
    g_wifi_scan_count = 0;
    memset(g_wifi_scan_results, 0, sizeof(g_wifi_scan_results));
    
    // 更新列表显示扫描中状态
    if (g_wifi_list) {
        lv_obj_clean(g_wifi_list);
        lv_obj_t *scanning_label = lv_label_create(g_wifi_list);
        lv_label_set_text(scanning_label, "正在扫描WiFi网络...");
        lv_obj_set_style_text_color(scanning_label, lv_color_make(0x99, 0x99, 0x99), 0);
        lv_obj_set_style_text_font(scanning_label, &lv_font_notosans_cs_medium_14, 0);
        lv_obj_align(scanning_label, LV_ALIGN_CENTER, 0, 0);
    }
    
    // 执行WiFi扫描
    int result = wifi_mgr_scan_ap(g_wifi_scan_results, MAX_WIFI_SCAN_RESULTS, false);
    
    if (result > 0) {
        g_wifi_scan_count = result;
        LISAUI_LOGI(TAG, "Delayed WiFi scan completed, found %d APs", g_wifi_scan_count);
        
        // 对WiFi扫描结果进行排序和去重处理
        // 1. 按信号强度(RSSI)从大到小排序
        for (int i = 0; i < g_wifi_scan_count - 1; i++) {
            for (int j = 0; j < g_wifi_scan_count - i - 1; j++) {
                if (g_wifi_scan_results[j].rssi < g_wifi_scan_results[j + 1].rssi) {
                    // 交换WiFi扫描结果
                    wifi_mgr_scan_info_t temp = g_wifi_scan_results[j];
                    g_wifi_scan_results[j] = g_wifi_scan_results[j + 1];
                    g_wifi_scan_results[j + 1] = temp;
                }
            }
        }
        
        // 2. 去除SSID相同的热点（保留信号最强的）
        int unique_count = 0;
        for (int i = 0; i < g_wifi_scan_count; i++) {
            bool is_duplicate = false;
            
            // 检查前面是否有相同SSID
            for (int j = 0; j < unique_count; j++) {
                if (strcmp(g_wifi_scan_results[i].ssid, g_wifi_scan_results[j].ssid) == 0) {
                    is_duplicate = true;
                    break;
                }
            }
            
            if (!is_duplicate && g_wifi_scan_results[i].ssid[0] != '\0') {
                // 不是重复的，移动到unique位置
                if (i != unique_count) {
                    g_wifi_scan_results[unique_count] = g_wifi_scan_results[i];
                }
                unique_count++;
            }
        }
        
        LISAUI_LOGI(TAG, "Delayed scan after deduplication: %d unique APs (from %d total)", unique_count, g_wifi_scan_count);
        g_wifi_scan_count = unique_count;
        
        // 更新WiFi列表显示扫描结果
        if (g_wifi_list) {
            lv_obj_clean(g_wifi_list);
            
            for (int i = 0; i < g_wifi_scan_count; i++) {
                // 创建WiFi列表项
                lv_obj_t *btn = lv_list_add_btn(g_wifi_list, LV_SYMBOL_WIFI, g_wifi_scan_results[i].ssid);
                lv_obj_set_style_text_color(btn, lv_color_white(), LV_PART_MAIN);
                lv_obj_set_style_text_font(btn, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
                lv_obj_set_style_bg_color(btn, lv_color_make(0x33, 0x33, 0x33), LV_PART_MAIN);
                
                // 将WiFi扫描结果存储为用户数据
                lv_obj_set_user_data(btn, &g_wifi_scan_results[i]);
                
                // 为每个WiFi项绑定点击事件
                lv_obj_add_event_cb(btn, wifi_item_event_cb, LV_EVENT_CLICKED, NULL);
                
                LISAUI_LOGI(TAG, "Added unique WiFi: %s (RSSI: %d, Channel: %d)", 
                           g_wifi_scan_results[i].ssid, 
                           g_wifi_scan_results[i].rssi, 
                           g_wifi_scan_results[i].channel);
            }
        }
    } else {
        LISAUI_LOGE(TAG, "Delayed WiFi scan failed with error: %d", result);
        
        // 显示扫描失败提示
        if (g_wifi_list) {
            lv_obj_clean(g_wifi_list);
            lv_obj_t *error_label = lv_label_create(g_wifi_list);
            lv_label_set_text(error_label, "WiFi扫描失败，点击扫描按钮重试");
            lv_obj_set_style_text_color(error_label, lv_color_make(0xFF, 0x66, 0x66), 0);
            lv_obj_set_style_text_font(error_label, &lv_font_notosans_cs_medium_14, 0);
            lv_obj_align(error_label, LV_ALIGN_CENTER, 0, 0);
        }
    }
    
    // 删除定时器，只执行一次
    if (g_delayed_scan_timer) {
        lv_timer_del(g_delayed_scan_timer);
        g_delayed_scan_timer = NULL;
    }
}

/**
 * @brief 以下函数已废弃，功能已被wifi_scan_manager接管
 * WiFi连接、清理旧配置、保存新配置等功能现在统一由wifi_scan_manager_connect处理
 */
#if 0
static void wifi_connection_success_callback(wifi_mgr_connection_info_t *connection_info, void *arg)
{
    // 已废弃 - 功能已被wifi_scan_manager接管
}

static int wifi_connect_with_cleanup(const char *ssid, const char *password)
{
    // 已废弃 - 使用wifi_scan_manager_connect替代
    return -1;
}
#endif

// WiFi列表项点击事件
static void wifi_item_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        lv_obj_t *btn = lv_event_get_target(e);
        wifi_mgr_scan_info_t *wifi_info = (wifi_mgr_scan_info_t*)lv_obj_get_user_data(btn);
        
        if (wifi_info && strlen(wifi_info->ssid) > 0) {
            strncpy(g_selected_wifi_name, wifi_info->ssid, sizeof(g_selected_wifi_name) - 1);
            g_selected_wifi_name[sizeof(g_selected_wifi_name) - 1] = '\0';
            
            LISAUI_LOGI(TAG, "WiFi selected: %s (RSSI: %d, Channel: %d)", 
                       g_selected_wifi_name, wifi_info->rssi, wifi_info->channel);
            
            // 创建密码输入界面
            create_password_input_screen();
        }
    }
}

// 键盘事件处理 - 完全按照参考文件的方式
static void keyboard_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *ta = lv_event_get_target(e);
    
    if (code == LV_EVENT_READY) {
        // 获取密码
        const char *password = lv_textarea_get_text(ta);
        char password_copy[128] = {0};
        if (password) {
            strncpy(password_copy, password, sizeof(password_copy) - 1);
            password_copy[sizeof(password_copy) - 1] = '\0';
        }
        LISAUI_LOGI(TAG, "wifi_password is (%s)", password_copy);
        
        // 先隐藏键盘和输入框，确保UI立即响应
        lv_obj_add_flag(g_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(g_password_input, LV_OBJ_FLAG_HIDDEN);
        lv_obj_del(g_password_screen);
        
        // 清空全局变量，允许下次重新创建
        g_keyboard = NULL;
        g_password_input = NULL;
        g_password_screen = NULL;
        
        // 短暂延迟，让键盘隐藏动画完成
        lv_refr_now(NULL);  // 强制刷新显示
        vTaskDelay(pdMS_TO_TICKS(50));  // 延迟50ms
        
        // 处理WiFi连接
        if (strlen(g_selected_wifi_name) > 0) {
            LISAUI_LOGI(TAG, "Connecting to WiFi: %s with password: %s", g_selected_wifi_name, password_copy);
            
            // 立即清空当前WiFi显示，避免在连接过程中显示WiFi名称
            // 只有连接成功后才会显示WiFi名称
            memset(g_current_wifi_name, 0, sizeof(g_current_wifi_name));
            strncpy(g_current_wifi_name, "连接中...", sizeof(g_current_wifi_name) - 1);
            if (g_current_wifi_label) {
                lv_label_set_text(g_current_wifi_label, g_current_wifi_name);
            }
            LISAUI_LOGI(TAG, "Cleared WiFi display, showing 'connecting...' status");
            
            lisa_kv_del("wifi-info-count");
            lisa_kv_del("wifi-list");
            
            // 使用wifi_scan_manager统一管理WiFi连接
            int ret = wifi_scan_manager_connect(g_selected_wifi_name, password_copy, NULL);
            if (ret == 0) {
                LISAUI_LOGI(TAG, "WiFi connection process started successfully");
            } else {
                LISAUI_LOGE(TAG, "Failed to start WiFi connection process, error: %d", ret);
                // 连接启动失败，更新显示为未连接
                strncpy(g_current_wifi_name, "未连接", sizeof(g_current_wifi_name) - 1);
                if (g_current_wifi_label) {
                    lv_label_set_text(g_current_wifi_label, g_current_wifi_name);
                }
            }
        }
    }
    else if (code == LV_EVENT_CANCEL) {
        LISAUI_LOGI(TAG, "Password input cancelled");
        
        // 隐藏键盘和输入框，并清空全局变量
        lv_obj_add_flag(g_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(g_password_input, LV_OBJ_FLAG_HIDDEN);
        lv_obj_del(g_password_screen);
        
        // 清空全局变量，允许下次重新创建
        g_keyboard = NULL;
        g_password_input = NULL;
        g_password_screen = NULL;
    }
}

// 键盘按键事件处理 - 拦截回车键
static void keyboard_key_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    uint32_t key = lv_event_get_key(e);
    
    if (code == LV_EVENT_KEY) {
        // 拦截回车键，不让其触发确认操作
        if (key == LV_KEY_ENTER) {
            LISAUI_LOGI(TAG, "Enter key intercepted, ignoring confirmation");
            // 阻止事件继续传播
            lv_event_stop_bubbling(e);
            return;
        }
    }
}

// 创建密码输入界面
static void create_password_input_screen(void)
{
    if (g_password_input) return; // 防止重复创建
    
    // 完全按照参考文件的方式，创建在顶层
    g_password_input = lv_textarea_create(lv_layer_top());
    lv_obj_align(g_password_input, LV_ALIGN_CENTER, 0, 0);
    lv_textarea_set_one_line(g_password_input, true);
    lv_obj_set_width(g_password_input, lv_pct(100));
    lv_obj_set_height(g_password_input, lv_pct(100));
    lv_obj_set_pos(g_password_input, 0, 0);
    
    // 显示光标
    lv_textarea_set_cursor_pos(g_password_input, 0);
    lv_obj_clear_flag(g_password_input, LV_OBJ_FLAG_SCROLLABLE);
    lv_textarea_set_cursor_click_pos(g_password_input, true);
    
    // 为密码输入框添加事件处理 - 直接使用LV_EVENT_ALL就像参考文件
    lv_obj_add_event_cb(g_password_input, keyboard_event_cb, LV_EVENT_ALL, NULL);
    
    // 在placeholder中显示连接信息
    char placeholder_text[128] = {0};
    snprintf(placeholder_text, sizeof(placeholder_text) - 1, " connect to:%s", g_selected_wifi_name);
    
    // 创建标签显示WiFi信息
    g_password_screen = lv_label_create(lv_layer_top());
    lv_label_set_text(g_password_screen, placeholder_text);
    lv_obj_align_to(g_password_screen, g_password_input, LV_ALIGN_OUT_TOP_LEFT, 0, 40);
    
    // 创建键盘
    g_keyboard = lv_keyboard_create(lv_layer_top());
    lv_obj_set_width(g_keyboard, lv_pct(100));
    lv_obj_set_height(g_keyboard, lv_pct(75));
    lv_keyboard_set_mode(g_keyboard, LV_KEYBOARD_MODE_TEXT_UPPER);
    lv_keyboard_set_textarea(g_keyboard, g_password_input);
    
    // 禁用键盘的回车键确认功能
    lv_obj_add_event_cb(g_keyboard, keyboard_key_event_cb, LV_EVENT_KEY, NULL);
    
    LISAUI_LOGI(TAG, "Password input screen created for WiFi: %s", g_selected_wifi_name);
}

// 关闭密码输入界面
static void close_password_input_screen(void)
{
    // 完全按照参考文件的方式处理
    if (g_keyboard && lv_obj_is_valid(g_keyboard)) {
        lv_obj_add_flag(g_keyboard, LV_OBJ_FLAG_HIDDEN);
    }
    
    if (g_password_input && lv_obj_is_valid(g_password_input)) {
        lv_obj_add_flag(g_password_input, LV_OBJ_FLAG_HIDDEN);
    }
    
    // 只删除标签，就像参考文件一样
    if (g_password_screen && lv_obj_is_valid(g_password_screen)) {
        lv_obj_del(g_password_screen);
    }
    
    // 清空全局指针
    g_keyboard = NULL;
    g_password_input = NULL;
    g_password_screen = NULL;
    
    memset(g_selected_wifi_name, 0, sizeof(g_selected_wifi_name));
    LISAUI_LOGI(TAG, "Password input screen closed");
}

static void back_btn_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        // 返回设置主页面
        lisaui_manager_group_enter(LISAUI_GROUP_INDEX_SETTING,
                                 GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                                 LISAUI_GROUP_SETTING_PAGE_INDEX_PRIMARY,
                                 LISAUI_PAGE_SAVE_TO_HISTORY);
    }
}

lv_obj_t *page_setting_network_create(lv_obj_t *parent, void* userdata)
{
    (void)userdata; // 避免未使用参数警告
    
    // 创建页面容器
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    lv_obj_set_style_border_width(page, 0, 0);
    
    // 创建返回图标 - 直接使用图标点击
    lv_obj_t *back_icon = lv_img_create(page);
    lv_img_set_src(back_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_icon_back));
    lv_obj_align(back_icon, LV_ALIGN_TOP_LEFT, 10, 10);
    lv_obj_add_flag(back_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(back_icon, back_btn_event_cb, LV_EVENT_CLICKED, NULL);
    
    // 添加页面标题
    lv_obj_t *title_label = lv_label_create(page);
    lv_label_set_text(title_label, "网络设置");
    lv_obj_set_style_text_color(title_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(title_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 45, 15);
    
    // 创建WiFi开关 - 放在右上角，根据实际WiFi状态设置
    g_wifi_switch = lv_switch_create(page);
    lv_obj_align(g_wifi_switch, LV_ALIGN_TOP_RIGHT, -20, 5);
    lv_obj_add_event_cb(g_wifi_switch, wifi_switch_event_cb, LV_EVENT_VALUE_CHANGED, NULL);
    
    // 根据实际WiFi状态设置开关状态
    if (wifi_mgr_sta_is_enable()) {
        lv_obj_add_state(g_wifi_switch, LV_STATE_CHECKED);
        LISAUI_LOGI(TAG, "WiFi switch set to ON (WiFi is enabled)");
    } else {
        lv_obj_clear_state(g_wifi_switch, LV_STATE_CHECKED);
        LISAUI_LOGI(TAG, "WiFi switch set to OFF (WiFi is disabled)");
    }
    
    // 显示当前WiFi连接状态 - 左对齐显示
    g_current_wifi_label = lv_label_create(page);
    lv_label_set_text(g_current_wifi_label, "获取中...");
    lv_obj_set_style_text_color(g_current_wifi_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(g_current_wifi_label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
    lv_obj_align(g_current_wifi_label, LV_ALIGN_TOP_LEFT, 20, 50);
    
    // 创建扫描按钮 - 放在同一行右侧，宽度变窄
    g_scan_btn = lv_btn_create(page);
    lv_obj_set_size(g_scan_btn, 80, 30);  // 固定宽度80，高度30
    lv_obj_align(g_scan_btn, LV_ALIGN_TOP_RIGHT, -20, 48);  // 与WiFi标签同一行
    lv_obj_set_style_bg_color(g_scan_btn, lv_color_make(0x00, 0x7A, 0xCC), 0);
    lv_obj_set_style_radius(g_scan_btn, 6, 0);  // 圆角稍小
    lv_obj_add_event_cb(g_scan_btn, wifi_scan_event_cb, LV_EVENT_CLICKED, NULL);
    
    lv_obj_t *scan_label = lv_label_create(g_scan_btn);
    lv_label_set_text(scan_label, "扫描");  // 简化为"扫描"
    lv_obj_set_style_text_color(scan_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(scan_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_center(scan_label);
            
    // 根据WiFi状态设置扫描按钮的启用/禁用状态
    if (!wifi_mgr_sta_is_enable()) {
        lv_obj_add_state(g_scan_btn, LV_STATE_DISABLED);
    }
    
    // 创建WiFi列表 - 这是关键的缺失部分！
    g_wifi_list = lv_list_create(page);
    lv_obj_set_size(g_wifi_list, LV_PCT(90), 200);  // 宽度90%，高度200像素
    lv_obj_align(g_wifi_list, LV_ALIGN_TOP_MID, 0, 90);  // 位于扫描按钮下方
    lv_obj_set_style_bg_color(g_wifi_list, lv_color_make(0x22, 0x22, 0x22), 0);  // 深灰色背景
    lv_obj_set_style_border_width(g_wifi_list, 1, 0);
    lv_obj_set_style_border_color(g_wifi_list, lv_color_make(0x44, 0x44, 0x44), 0);
    lv_obj_set_style_radius(g_wifi_list, 8, 0);
            
    // 根据WiFi状态添加不同的提示信息
    lv_obj_t *hint_label = lv_label_create(g_wifi_list);
    if (wifi_mgr_sta_is_enable()) {
        lv_label_set_text(hint_label, "点击扫描按钮搜索WiFi网络");
    } else {
        lv_label_set_text(hint_label, "请打开WiFi开关");
    }
    lv_obj_set_style_text_color(hint_label, lv_color_make(0x99, 0x99, 0x99), 0);
    lv_obj_set_style_text_font(hint_label, &lv_font_notosans_cs_medium_14, 0);
    lv_obj_align(hint_label, LV_ALIGN_CENTER, 0, 0);
            
    // 获取并显示当前WiFi连接状态
    update_current_wifi_status();
            
    
    // 创建定时器实时同步WiFi状态 - 每2秒更新一次
    g_wifi_status_timer = lv_timer_create(wifi_status_timer_cb, 2000, NULL);
    if (g_wifi_status_timer) {
        LISAUI_LOGI(TAG, "WiFi status timer created for real-time sync");
    } else {
        LISAUI_LOGE(TAG, "Failed to create WiFi status timer");
    }
    
    // 设置页面活动标志
    g_page_active = true;
    
    // 如果WiFi已开启，显示扫描中状态并触发扫描
    if (wifi_mgr_sta_is_enable()) {
        LISAUI_LOGI(TAG, "WiFi is enabled, showing scanning status and triggering scan...");
        
        // 显示扫描中状态
        show_wifi_scanning_status();
        
        // 禁用扫描按钮
        if (g_scan_btn) {
            lv_obj_add_state(g_scan_btn, LV_STATE_DISABLED);
        }
        
        g_is_scanning = true;
        
        // 直接调用WiFi扫描管理器
        extern int wifi_scan_manager_trigger(void);
        wifi_scan_manager_trigger();
    } else {
        LISAUI_LOGI(TAG, "WiFi is disabled, skipping scan");
    }
    
    return page;
}

void page_setting_network_destroy(lv_obj_t *page)
{
    if (page) {
        // 停止WiFi状态定时器
        if (g_wifi_status_timer) {
            lv_timer_del(g_wifi_status_timer);
            g_wifi_status_timer = NULL;
            LISAUI_LOGI(TAG, "WiFi status timer stopped and cleaned");
        }
        
        // 停止延迟扫描定时器
        if (g_delayed_scan_timer) {
            lv_timer_del(g_delayed_scan_timer);
            g_delayed_scan_timer = NULL;
            LISAUI_LOGI(TAG, "Delayed scan timer stopped and cleaned");
        }
        
        // 清理全局变量
        g_wifi_switch = NULL;
        g_wifi_list = NULL;
        g_scan_btn = NULL;
        g_current_wifi_label = NULL;
        g_wifi_scan_count = 0;
        
        // 如果密码输入界面还在，关闭它
        if (g_password_screen) {
            close_password_input_screen();
        }
        
        lv_obj_del(page);
    }
}

// 页面管理函数
static struct lisaui_page *create(struct lisaui_page *page)
{
    if (!page) return NULL;
    
    page->view = page_setting_network_create(NULL, page->page_data);
    if (!page->view) return NULL;
    
    LISAUI_LOGI(TAG, "Created %s page", page->cname);
    return page;
}

static lisaui_err_t destroy(lisaui_page_t *page)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    /* 恢复唤醒录音 */
    recognizer_record_resume();
    LISAUI_LOGI(TAG, "Wakeup recording resumed on destroy");
    
    if (page->view) {
        page_setting_network_destroy(page->view);
        page->view = NULL;
    }
    
    LISAUI_LOGI(TAG, "Destroyed %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t show(lisaui_page_t *page)
{
    if (!page || !page->view) return LISAUI_ERR_INVALID_PARAM;
    
    /* 禁用唤醒录音 */
    recognizer_record_suspend();
    LISAUI_LOGI(TAG, "Wakeup recording suspended");
    
    // 使用无动画方式避免白色闪烁
    lv_scr_load_anim(page->view, LV_SCR_LOAD_ANIM_NONE, 0, 0, false);
    LISAUI_LOGI(TAG, "Show %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t close(lisaui_page_t *page)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    /* 恢复唤醒录音 */
    recognizer_record_resume();
    LISAUI_LOGI(TAG, "Wakeup recording resumed on close");
    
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
static const lisaui_page_t setting_network_page = {
    .group_index = LISAUI_GROUP_INDEX_SETTING,
    .page_index = LISAUI_GROUP_SETTING_PAGE_INDEX_NETWORK,
    .cname = "setting.network",
    .view = NULL,
    .page_data = NULL,
    .attribute = {.type = LISAUI_PAGE_TYPE_DATA_PAGE},
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

LISAUI_PAGE_EXPORT(setting_network_page);
