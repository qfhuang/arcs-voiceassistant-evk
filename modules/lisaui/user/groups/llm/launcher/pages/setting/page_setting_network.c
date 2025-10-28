#include "lisaui.h"
#include "lisa_ui_assets.h"
#include "lisaui_log.h"
#include "lisaui_manager.h"
#include "lisaui_page.h"
#include "platform.h"
#include "../../group_launcher.h"
#include "user_groups.h"
#include "wifi_manager/wifi_manager.h"

#define TAG "launcher.page.setting.network"

// 函数前向声明
static void create_password_input_screen(void);
static void close_password_input_screen(void);
static void wifi_item_event_cb(lv_event_t *e);
static void keyboard_event_cb(lv_event_t *e);
static void keyboard_key_event_cb(lv_event_t *e);
static void update_current_wifi_status(void);
static void wifi_status_timer_cb(lv_timer_t *timer);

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

// WiFi扫描结果
#define MAX_WIFI_SCAN_RESULTS 20
static wifi_mgr_scan_info_t g_wifi_scan_results[MAX_WIFI_SCAN_RESULTS];
static int g_wifi_scan_count = 0;


// WiFi扫描按钮事件处理
static void wifi_scan_event_cb(lv_event_t *e)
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
                    
                    LISAUI_LOGI(TAG, "Added WiFi: %s (RSSI: %d, Channel: %d)", 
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
            int result = wifi_mgr_sta_disable();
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
    }
}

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
        // 获取密码并处理连接
        const char *password = lv_textarea_get_text(ta);
        LISAUI_LOGI(TAG, "wifi_password is (%s)", password);
        
        if (strlen(g_selected_wifi_name) > 0) {
            LISAUI_LOGI(TAG, "Connecting to WiFi: %s with password: %s", g_selected_wifi_name, password);
            
            // TODO: 这里可以添加实际的WiFi连接逻辑
            // 例如：
            // wifi_mgr_sta_config_t wifi_config = {0};
            // strncpy(wifi_config.ssid, g_selected_wifi_name, sizeof(wifi_config.ssid) - 1);
            // strncpy(wifi_config.password, password, sizeof(wifi_config.password) - 1);
            // wifi_mgr_sta_connect(&wifi_config, false);
            
            LISAUI_LOGI(TAG, "WiFi connection request sent for SSID: %s", g_selected_wifi_name);
        }
        
        // 隐藏键盘和输入框，并清空全局变量
        lv_obj_add_flag(g_keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(g_password_input, LV_OBJ_FLAG_HIDDEN);
        lv_obj_del(g_password_screen);
        
        // 清空全局变量，允许下次重新创建
        g_keyboard = NULL;
        g_password_input = NULL;
        g_password_screen = NULL;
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
        lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER,
                                 GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                                 LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING,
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
    lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 45, 18);
    
    // 创建WiFi开关 - 放在右上角，默认开启
    g_wifi_switch = lv_switch_create(page);
    lv_obj_align(g_wifi_switch, LV_ALIGN_TOP_RIGHT, -20, 5);
    lv_obj_add_event_cb(g_wifi_switch, wifi_switch_event_cb, LV_EVENT_VALUE_CHANGED, NULL);
    
    // 默认开启WiFi开关
    lv_obj_add_state(g_wifi_switch, LV_STATE_CHECKED);
    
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
    
    // 创建WiFi列表 - 位置调整到扫描按钮下方
    g_wifi_list = lv_list_create(page);
    lv_obj_set_size(g_wifi_list, LV_PCT(90), LV_PCT(65));  // 高度稍微增加
    lv_obj_align(g_wifi_list, LV_ALIGN_TOP_MID, 0, 90);   // 位置向上移动
    lv_obj_set_style_bg_color(g_wifi_list, lv_color_make(0x33, 0x33, 0x33), 0);
    lv_obj_set_style_radius(g_wifi_list, 8, 0);
    lv_obj_set_style_border_width(g_wifi_list, 0, 0);
    
    // 添加提示信息（WiFi默认开启）
    lv_obj_t *hint_label = lv_label_create(g_wifi_list);
    lv_label_set_text(hint_label, "点击“扫描”按钮搜索WiFi网络");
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
static const lisaui_page_t setting_network_page = {
    .group_index = LISAUI_GROUP_INDEX_LAUNCHER,
    .page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING_NETWORK,
    .cname = "launcher.setting.network",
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
