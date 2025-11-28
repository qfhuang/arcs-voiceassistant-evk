#include "lisaui.h"
#include "lisa_ui_assets.h"
#include "lisaui_log.h"
#include "lisaui_manager.h"
#include "lisaui_page.h"
#include "platform.h"
#include "../group_setting.h"
#include "user_groups.h"
#include "cloud/core/lisa_aiui.h"
#include "recognizer.h"  /* 控制唤醒录音 */
#include <string.h>

#define TAG "setting.page.wakeup"

// 唤醒模式枚举
typedef enum {
    WAKEUP_MODE_BUTTON = 0,     // 按键唤醒
    WAKEUP_MODE_VOICE_SINGLE,   // 语音唤醒（单轮对话）
    WAKEUP_MODE_VOICE_MULTI,    // 语音唤醒（多轮对话）
    WAKEUP_MODE_MAX
} wakeup_mode_t;

// 将UI模式转换为系统交互模式
static lisa_aiui_interactive_mode_e wakeup_mode_to_interactive_mode(wakeup_mode_t mode)
{
    lisa_aiui_interactive_mode_e interactive_mode;
    switch (mode) {
        case WAKEUP_MODE_BUTTON:
            interactive_mode = INTER_BUTTON;
            break;
        case WAKEUP_MODE_VOICE_SINGLE:
            interactive_mode = INTER_ONESHOT;
            break;
        case WAKEUP_MODE_VOICE_MULTI:
            interactive_mode = INTER_CONTINUE;
            break;
        default:
            interactive_mode = INTER_BUTTON;
            break;
    }
    
    LISAUI_LOGI(TAG, "Convert UI mode %d to interactive mode %d", mode, interactive_mode);
    return interactive_mode;
}

// 将系统交互模式转换为UI模式
static wakeup_mode_t interactive_mode_to_wakeup_mode(lisa_aiui_interactive_mode_e mode)
{
    wakeup_mode_t ui_mode;
    switch (mode) {
        case INTER_BUTTON:
            ui_mode = WAKEUP_MODE_BUTTON;
            break;
        case INTER_ONESHOT:
            ui_mode = WAKEUP_MODE_VOICE_SINGLE;
            break;
        case INTER_CONTINUE:
            ui_mode = WAKEUP_MODE_VOICE_MULTI;
            break;
        default:
            ui_mode = WAKEUP_MODE_BUTTON;
            break;
    }
    
    LISAUI_LOGI(TAG, "Convert interactive mode %d to UI mode %d", mode, ui_mode);
    return ui_mode;
}

// Radio group组件结构
typedef struct {
    lv_obj_t *radio_bg;
    lv_obj_t *radio;
    uint16_t radio_id;
    lv_obj_t *tip_text;
    lv_event_cb_t event_cb;
    void *user_data;
} radio_group_item_t;

typedef struct{
    lv_obj_t *scr;
    lv_obj_t *back_icon;
    lv_obj_t *title_label; 
    lv_obj_t *radio_group;
    radio_group_item_t radio_items[WAKEUP_MODE_MAX];
    wakeup_mode_t current_mode;
    uint16_t radio_group_index;
}page_wakeup_view_t;

// 全局变量存储当前页面视图
static page_wakeup_view_t *g_wakeup_view = NULL;
static lv_style_t style_radio;

// 更新radio button状态
static void update_radio_buttons(wakeup_mode_t selected_mode)
{
    if (!g_wakeup_view) {
        LISAUI_LOGE(TAG, "g_wakeup_view is NULL in update_radio_buttons");
        return;
    }
    
    // 安全检查范围
    if (selected_mode >= WAKEUP_MODE_MAX || g_wakeup_view->radio_group_index > WAKEUP_MODE_MAX) {
        LISAUI_LOGE(TAG, "Invalid mode or index: selected=%d, index=%d", selected_mode, g_wakeup_view->radio_group_index);
        return;
    }
    
    for (int i = 0; i < g_wakeup_view->radio_group_index && i < WAKEUP_MODE_MAX; i++) {
        if (g_wakeup_view->radio_items[i].radio && lv_obj_is_valid(g_wakeup_view->radio_items[i].radio)) {
            lv_obj_clear_state(g_wakeup_view->radio_items[i].radio, LV_STATE_CHECKED);
        }
    }
    
    if (selected_mode < g_wakeup_view->radio_group_index && 
        g_wakeup_view->radio_items[selected_mode].radio && 
        lv_obj_is_valid(g_wakeup_view->radio_items[selected_mode].radio)) {
        lv_obj_add_state(g_wakeup_view->radio_items[selected_mode].radio, LV_STATE_CHECKED);
    }
    
    g_wakeup_view->current_mode = selected_mode;
    LISAUI_LOGI(TAG, "Updated radio buttons, selected mode: %d", selected_mode);
}

// 选项点击事件处理
static void radio_group_bg_event_handler(lv_event_t *e)
{
    if (!e) {
        LISAUI_LOGE(TAG, "Event is NULL in radio_group_bg_event_handler");
        return;
    }
    
    lv_event_code_t code = lv_event_get_code(e);
    if (LV_EVENT_CLICKED == code) {
        void *user_data = lv_event_get_user_data(e);
        if (!user_data) {
            LISAUI_LOGE(TAG, "User data is NULL in event handler");
            return;
        }
        
        uint16_t radio_id = *(uint16_t *)user_data;
        
        // 检查数组边界
        if (radio_id >= WAKEUP_MODE_MAX) {
            LISAUI_LOGE(TAG, "Invalid radio_id: %d, max: %d", radio_id, WAKEUP_MODE_MAX);
            return;
        }
        
        wakeup_mode_t new_mode = (wakeup_mode_t)radio_id;
        
        LISAUI_LOGI(TAG, "Radio item %d clicked, changing to mode %d", radio_id, new_mode);
        
        // 更新UI显示
        update_radio_buttons(new_mode);
        
        // 设置实际的交互模式
        lisa_aiui_interactive_mode_e interactive_mode = wakeup_mode_to_interactive_mode(new_mode);
        int ret = lisa_aiui_set_interactive_mode(interactive_mode);
        
        const char *mode_names[] = {"按键唤醒", "语音唤醒（单轮对话）", "语音唤醒（多轮对话）"};
        if (radio_id < sizeof(mode_names)/sizeof(mode_names[0])) {
            if (ret == 0) {
                LISAUI_LOGI(TAG, "Successfully set wakeup mode to: %s", mode_names[radio_id]);
            } else {
                LISAUI_LOGE(TAG, "Failed to set wakeup mode to: %s, error: %d", mode_names[radio_id], ret);
            }
        }
    }
}

static void back_btn_event_cb(lv_event_t *e)
{
    if (!e) {
        LISAUI_LOGE(TAG, "Event is NULL in back_btn_event_cb");
        return;
    }
    
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        LISAUI_LOGI(TAG, "Back button clicked, returning to setting page");
        
        // 返回设置主页面
        lisaui_err_t result = lisaui_manager_group_enter(LISAUI_GROUP_INDEX_SETTING,
                                 GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                                 LISAUI_GROUP_SETTING_PAGE_INDEX_PRIMARY,
                                 LISAUI_PAGE_SAVE_TO_HISTORY);
        
        if (result != LISAUI_ERR_OK) {
            LISAUI_LOGE(TAG, "Failed to navigate back to setting page, error: %d", result);
        }
    }
}

// 创建radio group
static lv_obj_t *create_radio_group(lv_obj_t *parent)
{
    if (!parent) {
        LISAUI_LOGE(TAG, "Parent is NULL in create_radio_group");
        return NULL;
    }
    
    lv_style_init(&style_radio);
    lv_style_set_radius(&style_radio, LV_RADIUS_CIRCLE);
    
    lv_obj_t *radio_group = lv_obj_create(parent);
    if (!radio_group) {
        LISAUI_LOGE(TAG, "Failed to create radio_group object");
        return NULL;
    }
    
    lv_obj_set_size(radio_group, LV_PCT(100), LV_PCT(80));
    lv_obj_align(radio_group, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(radio_group, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_border_width(radio_group, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(radio_group, lv_color_hex(0x000000), LV_PART_MAIN | LV_STATE_DEFAULT);
    
    LISAUI_LOGI(TAG, "Radio group created successfully");
    return radio_group;
}

// 添加radio group选项
static lv_obj_t *add_radio_group_item(lv_obj_t *group, const char *txt, const char *tips_text, uint16_t radio_id)
{
    // 安全检查
    if (!group || !txt || !tips_text || !g_wakeup_view || radio_id >= WAKEUP_MODE_MAX) {
        LISAUI_LOGE(TAG, "Invalid parameters for add_radio_group_item");
        return NULL;
    }
    
    lv_obj_t *radio_bg = lv_obj_create(group);  
    if (!radio_bg) {
        LISAUI_LOGE(TAG, "Failed to create radio_bg");
        return NULL;
    }
    
    lv_obj_set_size(radio_bg, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_border_width(radio_bg, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(radio_bg, lv_color_hex(0x24242f), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(radio_bg, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(radio_bg, 15, LV_PART_MAIN | LV_STATE_DEFAULT);
    
    // 存储radio item信息
    g_wakeup_view->radio_items[radio_id].radio_bg = radio_bg;
    g_wakeup_view->radio_items[radio_id].radio_id = radio_id;
    
    // 添加点击事件
    lv_obj_add_event_cb(radio_bg, radio_group_bg_event_handler, LV_EVENT_CLICKED, 
                        (void *)&g_wakeup_view->radio_items[radio_id].radio_id);
    lv_obj_set_style_text_color(radio_bg, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    
    // 创建checkbox
    lv_obj_t *obj = lv_checkbox_create(radio_bg);
    if (!obj) {
        LISAUI_LOGE(TAG, "Failed to create checkbox");
        lv_obj_del(radio_bg);
        return NULL;
    }
    
    g_wakeup_view->radio_items[radio_id].radio = obj;
    lv_obj_set_size(obj, LV_PCT(80), LV_SIZE_CONTENT);
    lv_checkbox_set_text(obj, txt);
    lv_obj_set_style_text_font(obj, &lv_font_notosans_cs_medium_14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_style(obj, &style_radio, LV_PART_INDICATOR);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    
    // 创建描述文本
    lv_obj_t *tip_text = lv_label_create(radio_bg);
    if (!tip_text) {
        LISAUI_LOGE(TAG, "Failed to create tip_text");
        lv_obj_del(radio_bg);
        return NULL;
    }
    
    g_wakeup_view->radio_items[radio_id].tip_text = tip_text;
    lv_obj_align_to(tip_text, obj, LV_ALIGN_BOTTOM_LEFT, 30, 25);
    lv_obj_set_size(tip_text, LV_PCT(80), LV_SIZE_CONTENT);
    lv_label_set_text(tip_text, tips_text);
    lv_obj_set_style_text_font(tip_text, &lv_font_notosans_cs_medium_14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(tip_text, lv_color_hex(0xBCBCBC), LV_PART_MAIN | LV_STATE_DEFAULT);
    
    // 禁用标签滑动
    lv_obj_clear_flag(tip_text, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(tip_text, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(tip_text, LV_DIR_NONE);
    
    // 安全递增索引
    if (g_wakeup_view->radio_group_index < WAKEUP_MODE_MAX) {
    g_wakeup_view->radio_group_index++;
    }
    
    LISAUI_LOGI(TAG, "Successfully created radio item %d: %s", radio_id, txt);
    return obj;
}

lv_obj_t *page_setting_wakeup_create(lv_obj_t *parent, void* userdata)
{
    (void)userdata; // 避免未使用参数警告
    
    LISAUI_LOGI(TAG, "=== Starting wakeup setting page creation ===");
    LISAUI_LOGI(TAG, "Parent: %p", parent);
    
    // 分配页面视图内存
    page_wakeup_view_t *view = lv_mem_alloc(sizeof(page_wakeup_view_t));
    if (!view) {
        LISAUI_LOGE(TAG, "Failed to allocate memory for wakeup view");
        return NULL;
    }
    LISAUI_LOGI(TAG, "Memory allocated successfully, view: %p", view);
    
    memset(view, 0, sizeof(page_wakeup_view_t));
    g_wakeup_view = view;
    
    // 创建页面容器
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    lv_obj_set_style_border_width(page, 0, 0);
    
    view->scr = page;
    
    // 创建返回图标
    view->back_icon = lv_img_create(page);
    if (view->back_icon) {
        lv_img_set_src(view->back_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_icon_back));
        lv_obj_align(view->back_icon, LV_ALIGN_TOP_LEFT, 10, 10);
        lv_obj_add_flag(view->back_icon, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(view->back_icon, back_btn_event_cb, LV_EVENT_CLICKED, NULL);
        LISAUI_LOGI(TAG, "Back icon created successfully");
    } else {
        LISAUI_LOGE(TAG, "Failed to create back icon");
    }
    
    // 添加页面标题
    view->title_label = lv_label_create(page);
    if (view->title_label) {
        lv_label_set_text(view->title_label, "唤醒交互");
        lv_obj_set_style_text_color(view->title_label, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_text_font(view->title_label, &lv_font_chinese_18, LV_PART_MAIN);
        lv_obj_align(view->title_label, LV_ALIGN_TOP_LEFT, 45, 15);
        LISAUI_LOGI(TAG, "Title label created successfully");
    } else {
        LISAUI_LOGE(TAG, "Failed to create title label");
    }
    
    // 创建radio group
    view->radio_group = create_radio_group(page);
    if (!view->radio_group) {
        LISAUI_LOGE(TAG, "Failed to create radio group");
        return page; // 返回基本页面，不添加选项
    }
    view->radio_group_index = 0;
    
    LISAUI_LOGI(TAG, "Radio group created, adding items...");
    
    // 添加三个选项
    if (add_radio_group_item(view->radio_group, "按键唤醒", "通过K1按键长按进行唤醒和对话", 0)) {
        LISAUI_LOGI(TAG, "Added radio item 0");
    }
    
    if (add_radio_group_item(view->radio_group, "语音唤醒（单轮对话）", "通过唤醒词'小聆小聆'唤醒，一次唤醒一轮对话", 1)) {
        LISAUI_LOGI(TAG, "Added radio item 1");
    }
    
    if (add_radio_group_item(view->radio_group, "语音唤醒（多轮对话）", "通过'小聆小聆'唤醒，支持多轮对话", 2)) {
        LISAUI_LOGI(TAG, "Added radio item 2");
    }
    
    // 读取当前交互模式并设置UI显示
    lisa_aiui_interactive_mode_e current_interactive_mode = lisa_aiui_get_interactive_mode();
    view->current_mode = interactive_mode_to_wakeup_mode(current_interactive_mode);
    
    // 安全检查模式值
    if (view->current_mode < WAKEUP_MODE_MAX) {
        update_radio_buttons(view->current_mode);
        
        const char *mode_names[] = {"按键唤醒", "语音唤醒（单轮对话）", "语音唤醒（多轮对话）"};
        if (view->current_mode < sizeof(mode_names)/sizeof(mode_names[0])) {
            LISAUI_LOGI(TAG, "Current wakeup mode: %s", mode_names[view->current_mode]);
        } else {
            LISAUI_LOGI(TAG, "Current wakeup mode: %d (unknown)", view->current_mode);
        }
    } else {
        LISAUI_LOGE(TAG, "Invalid wakeup mode: %d, setting to default (BUTTON)", view->current_mode);
        view->current_mode = WAKEUP_MODE_BUTTON;
        update_radio_buttons(view->current_mode);
        LISAUI_LOGI(TAG, "Set to default mode: 按键唤醒");
    }
    
    return page;
}

void page_setting_wakeup_destroy(lv_obj_t *page)
{
    LISAUI_LOGI(TAG, "Destroying wakeup setting page: %p", page);
    
    if (page) {
        // 清理全局变量
        if (g_wakeup_view) {
            if (g_wakeup_view->scr == page) {
                // 清理所有radio item的引用
                for (int i = 0; i < WAKEUP_MODE_MAX; i++) {
                    g_wakeup_view->radio_items[i].radio = NULL;
                    g_wakeup_view->radio_items[i].tip_text = NULL;
                    g_wakeup_view->radio_items[i].radio_bg = NULL;
                }
                
                g_wakeup_view->scr = NULL;
                g_wakeup_view->back_icon = NULL;
                g_wakeup_view->title_label = NULL;
                g_wakeup_view->radio_group = NULL;
                
                lv_mem_free(g_wakeup_view);
                g_wakeup_view = NULL;
                LISAUI_LOGI(TAG, "Freed wakeup view memory");
            }
        }
        
        lv_obj_del(page);
        LISAUI_LOGI(TAG, "Page destroyed successfully");
    }
}

// 页面管理函数
static struct lisaui_page *create(struct lisaui_page *page)
{
    if (!page) return NULL;
    
    page->view = page_setting_wakeup_create(NULL, page->page_data);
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
        page_setting_wakeup_destroy(page->view);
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
    
    // 页面显示时重新读取当前交互模式并更新UI显示
    if (g_wakeup_view) {
        lisa_aiui_interactive_mode_e current_interactive_mode = lisa_aiui_get_interactive_mode();
        wakeup_mode_t current_mode = interactive_mode_to_wakeup_mode(current_interactive_mode);
        
        // 更新UI显示
        g_wakeup_view->current_mode = current_mode;
        update_radio_buttons(current_mode);
        
        const char *mode_names[] = {"按键唤醒", "语音唤醒（单轮对话）", "语音唤醒（多轮对话）"};
        LISAUI_LOGI(TAG, "Show page with current wakeup mode: %s", mode_names[current_mode]);
    }
    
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
    
    // 更新页面时重新读取当前交互模式
    if (g_wakeup_view) {
        lisa_aiui_interactive_mode_e current_interactive_mode = lisa_aiui_get_interactive_mode();
        wakeup_mode_t current_mode = interactive_mode_to_wakeup_mode(current_interactive_mode);
        
        if (current_mode != g_wakeup_view->current_mode) {
            g_wakeup_view->current_mode = current_mode;
            update_radio_buttons(current_mode);
            LISAUI_LOGI(TAG, "Updated wakeup mode display to: %d", current_mode);
        }
    }
    
    LISAUI_LOGI(TAG, "Update %s page data", page->cname);
    return LISAUI_ERR_OK;
}

// 页面注册结构
static const lisaui_page_t setting_wakeup_page = {
    .group_index = LISAUI_GROUP_INDEX_SETTING,
    .page_index = LISAUI_GROUP_SETTING_PAGE_INDEX_WAKEUP,
    .cname = "setting.wakeup",
    .view = NULL,
    .page_data = NULL,
    .attribute = {.type = LISAUI_PAGE_TYPE_DATA_PAGE},
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

LISAUI_PAGE_EXPORT(setting_wakeup_page);
