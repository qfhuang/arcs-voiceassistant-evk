#include "lisaui.h"
#include "lisa_ui_assets.h"
#include "lisaui_log.h"
#include "lisaui_manager.h"
#include "lisaui_page.h"
#include "platform.h"
#include "../group_launcher.h"
#include "user_groups.h"
#include "page_alarm.h"
#include <string.h>

#define TAG "launcher.page.alarm.ring"

typedef struct {
    lv_obj_t *scr;
    lv_obj_t *title_label;
    lv_obj_t *time_label;
    lv_obj_t *date_label;
    lv_obj_t *stop_btn;
    lv_obj_t *ring_icon;
    lv_timer_t *blink_timer;
    bool is_blinking;
    char alarm_time[16];  // 存储闹钟时间
    char alarm_date[32];  // 存储闹钟日期
} page_alarm_ring_view_t;

// 全局变量存储当前页面视图
static page_alarm_ring_view_t *g_alarm_ring_view = NULL;

// 闪烁定时器回调函数
static void blink_timer_cb(lv_timer_t *timer)
{
    if (!g_alarm_ring_view || !g_alarm_ring_view->ring_icon) return;
    
    g_alarm_ring_view->is_blinking = !g_alarm_ring_view->is_blinking;
    
    if (g_alarm_ring_view->is_blinking) {
        lv_obj_set_style_opa(g_alarm_ring_view->ring_icon, LV_OPA_30, LV_PART_MAIN);
    } else {
        lv_obj_set_style_opa(g_alarm_ring_view->ring_icon, LV_OPA_COVER, LV_PART_MAIN);
    }
}

// 停止按钮事件处理
static void stop_btn_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        LISAUI_LOGI(TAG, "Stop button clicked, stopping alarm");
        
        // 停止闪烁定时器
        if (g_alarm_ring_view && g_alarm_ring_view->blink_timer) {
            lv_timer_del(g_alarm_ring_view->blink_timer);
            g_alarm_ring_view->blink_timer = NULL;
        }
        
        // 这里可以添加停止闹钟的逻辑
        // 例如：调用闹钟管理模块的停止函数
        
        // 返回主页面
        lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER,
                                 GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                                 LISAUI_GROUP_LAUNCHER_PAGE_INDEX_PRIMARY,
                                 LISAUI_PAGE_SAVE_TO_HISTORY);
    }
}

// 页面点击事件处理（除了停止按钮外的区域）
static void page_click_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        LISAUI_LOGI(TAG, "Page clicked, but alarm continues ringing");
        // 闹钟响起时，点击其他区域不做任何操作，只有点击停止按钮才能停止
    }
}

lv_obj_t *page_alarm_ring_create(lv_obj_t *parent, void* userdata)
{
    (void)userdata; // 避免未使用参数警告
    
    // 分配页面视图内存
    page_alarm_ring_view_t *view = lv_mem_alloc(sizeof(page_alarm_ring_view_t));
    if (!view) return NULL;
    memset(view, 0, sizeof(page_alarm_ring_view_t));
    g_alarm_ring_view = view;
    
    // 创建页面容器
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_add_event_cb(page, page_click_event_cb, LV_EVENT_CLICKED, NULL);
    
    view->scr = page;
    
    // 创建WiFi图标（左上角）
    lv_obj_t *wifi_icon = lv_img_create(page);
    lv_img_set_src(wifi_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_wifi4));
    lv_obj_align(wifi_icon, LV_ALIGN_TOP_LEFT, 15, 15);
    
    // 创建电池图标（右上角）
    lv_obj_t *battery_icon = lv_img_create(page);
    lv_img_set_src(battery_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_power9));
    lv_obj_align(battery_icon, LV_ALIGN_TOP_RIGHT, -15, 15);
    
    // 创建闹钟提醒标题
    view->title_label = lv_label_create(page);
    lv_label_set_text(view->title_label, "闹钟设置成功");
    lv_obj_set_style_text_color(view->title_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(view->title_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(view->title_label, LV_ALIGN_TOP_MID, 0, 60);
    
    // 初始化默认时间和日期
    strncpy(view->alarm_time, "7:00", sizeof(view->alarm_time) - 1);
    strncpy(view->alarm_date, "4月3日 周四", sizeof(view->alarm_date) - 1);
    
    // 创建时间显示
    view->time_label = lv_label_create(page);
    lv_label_set_text(view->time_label, view->alarm_time);
    lv_obj_set_style_text_color(view->time_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(view->time_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(view->time_label, LV_ALIGN_CENTER, 0, -40);
    
    // 创建日期显示
    view->date_label = lv_label_create(page);
    lv_label_set_text(view->date_label, view->alarm_date);
    lv_obj_set_style_text_color(view->date_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(view->date_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align_to(view->date_label, view->time_label, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);
    
    // 创建闹钟图标（用于闪烁效果）
    view->ring_icon = lv_img_create(page);
    lv_img_set_src(view->ring_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_icon_alarm));
    lv_obj_align_to(view->ring_icon, view->date_label, LV_ALIGN_OUT_BOTTOM_MID, 0, 20);
    
    // 创建停止按钮
    view->stop_btn = lv_btn_create(page);
    lv_obj_set_size(view->stop_btn, 120, 50);
    lv_obj_set_style_bg_color(view->stop_btn, lv_color_hex(0xFF6B6B), LV_PART_MAIN);
    lv_obj_set_style_radius(view->stop_btn, 25, LV_PART_MAIN);
    lv_obj_set_style_border_width(view->stop_btn, 0, LV_PART_MAIN);
    lv_obj_align(view->stop_btn, LV_ALIGN_BOTTOM_MID, 0, -50);
    lv_obj_add_event_cb(view->stop_btn, stop_btn_event_cb, LV_EVENT_CLICKED, NULL);
    
    // 按钮文字
    lv_obj_t *btn_label = lv_label_create(view->stop_btn);
    lv_label_set_text(btn_label, "停止");
    lv_obj_set_style_text_color(btn_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(btn_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_center(btn_label);
    
    // 创建闪烁定时器
    view->blink_timer = lv_timer_create(blink_timer_cb, 500, NULL);
    view->is_blinking = false;
    
    LISAUI_LOGI(TAG, "Alarm ring page created with blinking effect");
    
    return page;
}

void page_alarm_ring_destroy(lv_obj_t *page)
{
    if (page) {
        // 清理闪烁定时器
        if (g_alarm_ring_view && g_alarm_ring_view->blink_timer) {
            lv_timer_del(g_alarm_ring_view->blink_timer);
            g_alarm_ring_view->blink_timer = NULL;
        }
        
        // 清理全局变量
        if (g_alarm_ring_view && g_alarm_ring_view->scr == page) {
            lv_mem_free(g_alarm_ring_view);
            g_alarm_ring_view = NULL;
        }
        lv_obj_del(page);
    }
}

// 页面管理函数
static struct lisaui_page *create(struct lisaui_page *page)
{
    if (!page) return NULL;
    
    page->view = page_alarm_ring_create(NULL, page->page_data);
    if (!page->view) return NULL;
    
    LISAUI_LOGI(TAG, "Created %s page", page->cname);
    return page;
}

static lisaui_err_t destroy(lisaui_page_t *page)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    if (page->view) {
        page_alarm_ring_destroy(page->view);
        page->view = NULL;
    }
    
    LISAUI_LOGI(TAG, "Destroyed %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t show(lisaui_page_t *page)
{
    if (!page || !page->view) return LISAUI_ERR_INVALID_PARAM;
    
    lv_scr_load_anim(page->view, LV_SCR_LOAD_ANIM_FADE_IN, 300, 0, false);
    LISAUI_LOGI(TAG, "Show %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t close(lisaui_page_t *page)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    // 停止闪烁定时器
    if (g_alarm_ring_view && g_alarm_ring_view->blink_timer) {
        lv_timer_del(g_alarm_ring_view->blink_timer);
        g_alarm_ring_view->blink_timer = NULL;
    }
    
    LISAUI_LOGI(TAG, "Close %s page", page->cname);
    return LISAUI_ERR_OK;
}

// 更新闹钟响起页面的时间显示
void update_alarm_ring_time(const char *alarm_time, const char *alarm_date)
{
    if (!g_alarm_ring_view) return;
    
    // 更新存储的时间和日期
    if (alarm_time) {
        strncpy(g_alarm_ring_view->alarm_time, alarm_time, sizeof(g_alarm_ring_view->alarm_time) - 1);
        g_alarm_ring_view->alarm_time[sizeof(g_alarm_ring_view->alarm_time) - 1] = '\0';
    }
    
    if (alarm_date) {
        strncpy(g_alarm_ring_view->alarm_date, alarm_date, sizeof(g_alarm_ring_view->alarm_date) - 1);
        g_alarm_ring_view->alarm_date[sizeof(g_alarm_ring_view->alarm_date) - 1] = '\0';
    }
    
    // 更新UI显示
    if (g_alarm_ring_view->time_label && lv_obj_is_valid(g_alarm_ring_view->time_label)) {
        lv_label_set_text(g_alarm_ring_view->time_label, g_alarm_ring_view->alarm_time);
    }
    
    if (g_alarm_ring_view->date_label && lv_obj_is_valid(g_alarm_ring_view->date_label)) {
        lv_label_set_text(g_alarm_ring_view->date_label, g_alarm_ring_view->alarm_date);
    }
    
    LISAUI_LOGI(TAG, "Updated alarm ring page - time: %s, date: %s", 
                g_alarm_ring_view->alarm_time, g_alarm_ring_view->alarm_date);
}

static lisaui_err_t update_data(lisaui_page_t *page, void *data)
{
    if (!page) return LISAUI_ERR_INVALID_PARAM;
    
    // 如果传入了闹钟数据，更新显示
    if (data && g_alarm_ring_view) {
        // data 可以是一个包含时间和日期的结构体
        LISAUI_LOGI(TAG, "Update alarm ring page with new data");
    }
    
    LISAUI_LOGI(TAG, "Update %s page data", page->cname);
    return LISAUI_ERR_OK;
}

// 页面注册结构
static const lisaui_page_t alarm_ring_page = {
    .group_index = LISAUI_GROUP_INDEX_LAUNCHER,
    .page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_ALARM_RING,
    .cname = "launcher.alarm.ring",
    .view = NULL,
    .page_data = NULL,
    .attribute = {.type = LISAUI_PAGE_TYPE_DATA_PAGE},
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

LISAUI_PAGE_EXPORT(alarm_ring_page);

// 便捷显示函数
void show_alarm_ring_page(const char *alarm_time, const char *alarm_date)
{
    LISAUI_LOGI(TAG, "Showing alarm ring page with time: %s, date: %s", 
                alarm_time ? alarm_time : "7:00", 
                alarm_date ? alarm_date : "4月3日 周四");
    
    // 跳转到闹钟响起页面
    lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER,
                             GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                             LISAUI_GROUP_LAUNCHER_PAGE_INDEX_ALARM_RING,
                             LISAUI_PAGE_SAVE_TO_HISTORY);
}
