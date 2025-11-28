#include "lisaui.h"
#include "lisa_ui_assets.h"
#include "lisaui_log.h"
#include "lisaui_manager.h"
#include "lisaui_page.h"
#include "platform.h"
#include "../group_setting.h"
#include "user_groups.h"
#include "player/listen_volume.h"
#include "display/app_display.h"
#include "recognizer.h"  /* 控制唤醒录音 */

#define TAG "setting.page.common"

typedef struct{
    lv_obj_t *scr;
    lv_obj_t *back_btn;
    lv_obj_t *title_label;
    lv_obj_t *content_area;
    lv_obj_t *volume_slider;
    lv_obj_t *brightness_slider;
    lv_obj_t *volume_label;
    lv_obj_t *brightness_label;
}page_common_view_t;

// 全局变量存储标签引用，用于滑块事件回调
static lv_obj_t *g_volume_label = NULL;
static lv_obj_t *g_brightness_label = NULL;

// 初始化音量和亮度显示
static void init_volume_brightness_display(lv_obj_t *volume_slider, lv_obj_t *brightness_slider)
{
    // 读取当前音量
    int current_volume = listen_get_volume();
    if (current_volume < 0) current_volume = 50; // 默认值
    if (current_volume > 100) current_volume = 100;
    
    // 读取当前亮度
    int current_brightness = (int)app_display_get_brightness();
    if (current_brightness < 0) current_brightness = 50; // 默认值
    if (current_brightness > 100) current_brightness = 100;
    
    LISAUI_LOGI(TAG, "Current volume: %d%%, brightness: %d%%", current_volume, current_brightness);
    
    // 更新滑块位置
    lv_slider_set_value(volume_slider, current_volume, LV_ANIM_OFF);
    lv_slider_set_value(brightness_slider, current_brightness, LV_ANIM_OFF);
    
    // 更新标签显示
    if (g_volume_label && lv_obj_is_valid(g_volume_label)) {
        static char volume_text[32];
        snprintf(volume_text, sizeof(volume_text), "音量: %d%%", current_volume);
        lv_label_set_text(g_volume_label, volume_text);
    }
    
    if (g_brightness_label && lv_obj_is_valid(g_brightness_label)) {
        static char brightness_text[32];
        snprintf(brightness_text, sizeof(brightness_text), "亮度: %d%%", current_brightness);
        lv_label_set_text(g_brightness_label, brightness_text);
    }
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

static void volume_slider_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *slider = lv_event_get_target(e);
    
    if (code == LV_EVENT_VALUE_CHANGED) {
        int32_t value = lv_slider_get_value(slider);
        LISAUI_LOGI(TAG, "Volume changed to: %d%%", (int)value);
        
        // 更新音量标签显示当前值（使用全局变量）
        if (g_volume_label && lv_obj_is_valid(g_volume_label)) {
            static char volume_text[32];
            snprintf(volume_text, sizeof(volume_text), "音量: %d%%", (int)value);
            lv_label_set_text(g_volume_label, volume_text);
        }
        
        // 调用实际的音量设置接口
        listen_set_volume((int)value);
        LISAUI_LOGI(TAG, "Volume set to: %d%%", (int)value);
    }
}

static void brightness_slider_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *slider = lv_event_get_target(e);
    
    if (code == LV_EVENT_VALUE_CHANGED) {
        int32_t value = lv_slider_get_value(slider);
        LISAUI_LOGI(TAG, "Brightness changed to: %d%%", (int)value);
        
        // 更新亮度标签显示当前值（使用全局变量）
        if (g_brightness_label && lv_obj_is_valid(g_brightness_label)) {
            static char brightness_text[32];
            snprintf(brightness_text, sizeof(brightness_text), "亮度: %d%%", (int)value);
            lv_label_set_text(g_brightness_label, brightness_text);
        }
        
        // 调用实际的亮度设置接口
        int ret = app_display_set_brightness((uint8_t)value);
        if (ret == 0) {
            LISAUI_LOGI(TAG, "Brightness set to: %d%%", (int)value);
        } else {
            LISAUI_LOGE(TAG, "Failed to set brightness: %d", ret);
        }
    }
}

lv_obj_t *page_setting_common_create(lv_obj_t *parent, void* userdata)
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
    lv_label_set_text(title_label, "基础设置");
    lv_obj_set_style_text_color(title_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(title_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 45, 15);
    
    // 创建音量标签
    lv_obj_t *volume_label = lv_label_create(page);
    lv_label_set_text(volume_label, "音量: --%"); // 初始化时会更新为实际值
    lv_obj_set_style_text_color(volume_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(volume_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(volume_label, LV_ALIGN_TOP_LEFT, 20, 100);
    
    // 设置全局变量引用
    g_volume_label = volume_label;
    
    // 创建音量滑块
    lv_obj_t *volume_slider = lv_slider_create(page);
    lv_obj_set_size(volume_slider, 180, 20);
    lv_obj_align(volume_slider, LV_ALIGN_TOP_LEFT, 120, 105);
    lv_slider_set_range(volume_slider, 0, 100);
    // 初始化时会设置为实际值
    lv_obj_add_event_cb(volume_slider, volume_slider_event_cb, LV_EVENT_VALUE_CHANGED, NULL);
    // 设置滑块样式
    lv_obj_set_style_bg_color(volume_slider, lv_color_make(0x40, 0x40, 0x40), LV_PART_MAIN);
    lv_obj_set_style_bg_color(volume_slider, lv_color_make(0x00, 0x80, 0xFF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(volume_slider, lv_color_white(), LV_PART_KNOB);
    
    // 创建亮度标签
    lv_obj_t *brightness_label = lv_label_create(page);
    lv_label_set_text(brightness_label, "亮度: --%"); // 初始化时会更新为实际值
    lv_obj_set_style_text_color(brightness_label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(brightness_label, &lv_font_chinese_18, LV_PART_MAIN);
    lv_obj_align(brightness_label, LV_ALIGN_TOP_LEFT, 20, 160);
    
    // 设置全局变量引用
    g_brightness_label = brightness_label;
    
    // 创建亮度滑块
    lv_obj_t *brightness_slider = lv_slider_create(page);
    lv_obj_set_size(brightness_slider, 180, 20);
    lv_obj_align(brightness_slider, LV_ALIGN_TOP_LEFT, 120, 165);
    lv_slider_set_range(brightness_slider, 0, 100);
    // 初始化时会设置为实际值
    lv_obj_add_event_cb(brightness_slider, brightness_slider_event_cb, LV_EVENT_VALUE_CHANGED, NULL);
    // 设置滑块样式
    lv_obj_set_style_bg_color(brightness_slider, lv_color_make(0x40, 0x40, 0x40), LV_PART_MAIN);
    lv_obj_set_style_bg_color(brightness_slider, lv_color_make(0xFF, 0xA5, 0x00), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(brightness_slider, lv_color_white(), LV_PART_KNOB);
    
    // 初始化音量和亮度显示，读取当前值并更新UI
    init_volume_brightness_display(volume_slider, brightness_slider);
    
    return page;
}

void page_setting_common_destroy(lv_obj_t *page)
{
    // 清理全局变量引用
    g_volume_label = NULL;
    g_brightness_label = NULL;
    
    if (page) {
        lv_obj_del(page);
    }
}

// 页面管理函数
static struct lisaui_page *create(struct lisaui_page *page)
{
    if (!page) return NULL;
    
    page->view = page_setting_common_create(NULL, page->page_data);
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
        page_setting_common_destroy(page->view);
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
static const lisaui_page_t setting_common_page = {
    .group_index = LISAUI_GROUP_INDEX_SETTING,
    .page_index = LISAUI_GROUP_SETTING_PAGE_INDEX_COMMON,
    .cname = "setting.common",
    .view = NULL,
    .page_data = NULL,
    .attribute = {.type = LISAUI_PAGE_TYPE_DATA_PAGE},
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

LISAUI_PAGE_EXPORT(setting_common_page);
