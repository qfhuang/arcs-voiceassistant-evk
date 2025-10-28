#include <stdint.h>
#include <string.h>

#include "lvgl.h"
#include "platform.h"
#include "lisaui_common.h"
#include "lisaui_stack_page.h"
#include "lisaui_group.h"
#include "lisaui_manager.h"

#include "assets/assets_res.h"
#include "../launcher_pages.h"
#include "lisa_ui_src_base.h"
#include "lisa_ui_assets.h"
#include "user_groups.h"
#include "lisaui_log.h"
#include "../../group_launcher.h"

#include "lisa_ui_scr_setting_main.h"
#include "lisa_ui_src_base.h"
#include "lisa_ui_scr_setting_net.h"
#include "lisa_ui_scr_setting_common.h"
#include "lisa_ui_scr_setting_wakeup.h"
#include "lisa_ui_scr_kb_input.h"
#include "lisa_ui_toast.h"
#include "ebus/ebus.h"
#include "lisaui_user_data.h"
#include "page_setting_pages.h"

#define TAG "launcher.page.setting"

#define SETTING_ITEM_COMMON_INDEX  (0)
#define SETTING_ITEM_WIFI_INDEX    (1)
#define SETTING_ITEM_MODE_INDEX (2)
#define SETTING_ITEM_CLOCK_INDEX   (3)
#define SETTING_ITEM_MAX_NUMBER    (4)

struct setting_item {
    char *name;
    void *icon;
    lv_obj_t *scr;
    lv_obj_t *(*create)(lv_obj_t *parent,void* userdata);
};

typedef struct{
    lv_obj_t *scr;
    lv_obj_t *back_icon;   /**< 返回图标 */
}page_view_t;

// 使用独立的页面文件，函数在page_setting_pages.h中声明

struct setting_item *setting_items[SETTING_ITEM_MAX_NUMBER] = {
    [SETTING_ITEM_COMMON_INDEX] = &(struct setting_item){"基础设置", &LISA_UI_ASSETS_IMG_DSC(img_png_icon_basics), NULL, page_setting_common_create},
    [SETTING_ITEM_WIFI_INDEX] = &(struct setting_item){"网络设置", &LISA_UI_ASSETS_IMG_DSC(img_png_icon_wifi), NULL, page_setting_network_create},
    [SETTING_ITEM_MODE_INDEX] = &(struct setting_item){"唤醒交互", &LISA_UI_ASSETS_IMG_DSC(img_png_icon_wake_up), NULL, page_setting_wakeup_create},
    [SETTING_ITEM_CLOCK_INDEX] = &(struct setting_item){"闹钟设置", &LISA_UI_ASSETS_IMG_DSC(img_png_icon_alarm), NULL, page_setting_clock_create},
};

static void setting_item_click_cb(const char *name, void *user_data)
{
    LISAUI_LOGI(TAG, "Setting item click:%s", name);
    
    for (int i = 0; i < SETTING_ITEM_MAX_NUMBER; i++) {
        if (0 == strcmp(name, setting_items[i]->name)) {
            LISAUI_LOGI(TAG, "Creating and switching to setting page: %s", name);
            
            // 创建对应的设置页面
            if (setting_items[i]->create) {
                lv_obj_t *new_page = setting_items[i]->create(NULL, user_data);
                if (new_page) {
                    // 使用动画切换到新页面
                    lv_scr_load_anim(new_page, LV_SCR_LOAD_ANIM_MOVE_LEFT, 300, 0, false);
                    LISAUI_LOGI(TAG, "Successfully switched to %s page", name);
                } else {
                    LISAUI_LOGE(TAG, "Failed to create %s page", name);
                }
            } else {
                LISAUI_LOGE(TAG, "No create function for %s", name);
            }
            break;
        }
    }
}

static lv_obj_t *setting_net_create(lv_obj_t *parent,void* userdata)
{
    LISAUI_LOGI(TAG, "Creating network setting page");
    // 创建简单的网络设置页面
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, "网络设置页面\n\n这里可以配置WiFi等网络设置");
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_center(label);
    return page;
}

static lv_obj_t *setting_common_create(lv_obj_t *parent,void* userdata)
{
    LISAUI_LOGI(TAG, "Creating common setting page");
    // 创建简单的基础设置页面
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, "基础设置页面\n\n这里可以调节音量、麦克风增益等基础设置");
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_center(label);
    return page;
}

static lv_obj_t *setting_wakeup_create(lv_obj_t *parent,void* userdata)
{
    LISAUI_LOGI(TAG, "Creating wakeup setting page");
    // 创建简单的唤醒交互页面
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, "唤醒交互页面\n\n这里可以设置唤醒词、交互模式等");
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_center(label);
    return page;
}

static lv_obj_t *setting_clock_create(lv_obj_t *parent,void* userdata)
{
    LISAUI_LOGI(TAG, "Creating clock setting page");
    // 创建简单的时钟设置页面
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    
    lv_obj_t *label = lv_label_create(page);
    lv_label_set_text(label, "时钟设置页面\n\n这里可以设置时间、日期、时区等");
    lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_center(label);
    return page;
}

/**
 * @brief 返回按钮点击事件处理
 */
static void back_btn_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        LISAUI_LOGI(TAG, "Back button clicked, returning to primary page");
        
        // 返回主页面
        lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER,
                                 GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                                 LISAUI_GROUP_LAUNCHER_PAGE_INDEX_PRIMARY,
                                 LISAUI_PAGE_SAVE_TO_HISTORY);
    }
}

static void setting_item_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    
    if (code == LV_EVENT_CLICKED) {
        int index = (int)(intptr_t)lv_event_get_user_data(e);
        if (index >= 0 && index < SETTING_ITEM_MAX_NUMBER) {
            LISAUI_LOGI(TAG, "Setting item clicked: %s", setting_items[index]->name);
            
            // 根据设置项类型跳转到对应的独立页面
            int target_page_index = -1;
            if (index == 0) { // 基础设置
                target_page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING_COMMON;
            } else if (index == 1) { // 网络设置
                target_page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING_NETWORK;
            } else if (index == 2) { // 唤醒交互 
                target_page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING_WAKEUP;
            } else if (index == 3) { // 时钟设置 
                target_page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING_CLOCK;
            }
            
            if (target_page_index != -1) {
                // 使用页面管理器跳转到独立注册的子页面
                lisaui_err_t result = lisaui_manager_group_enter(
                    LISAUI_GROUP_INDEX_LAUNCHER,
                    GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                    target_page_index,
                    LISAUI_PAGE_SAVE_TO_HISTORY
                );
                
                if (result == LISAUI_ERR_OK) {
                    LISAUI_LOGI(TAG, "Successfully switched to %s page", setting_items[index]->name);
                } else {
                    LISAUI_LOGE(TAG, "Failed to switch to %s page, error: %d", setting_items[index]->name, result);
                }
            } else {
                LISAUI_LOGE(TAG, "No page mapping for setting item: %s", setting_items[index]->name);
            }
        } else {
            LISAUI_LOGE(TAG, "Invalid setting item index: %d", index);
        }
    }
}

static lisaui_page_t *create(lisaui_page_t *page)
{
    page_view_t *view = NULL;

    view = lisaui_malloc(sizeof(page_view_t));
    if(view == NULL){
        LISAUI_LOGE(TAG,"Create %s page view failed,no memory!",page->cname,__FUNCTION__,__LINE__);
        goto _ERR;
    }

    // 创建屏幕对象
    view->scr = lv_obj_create(NULL);
    if (!view->scr) {
        LISAUI_LOGE(TAG, "Failed to create screen object");
        goto _ERR;
    }
    
    // 验证创建的对象
    if (!lv_obj_is_valid(view->scr)) {
        LISAUI_LOGE(TAG, "Created screen object is invalid");
        goto _ERR;
    }
    
    // 设置屏幕为全屏黑色背景
    lv_obj_set_size(view->scr, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(view->scr, lv_color_black(), 0);
    lv_obj_set_style_border_width(view->scr, 0, 0);
    
    // 创建左上角返回图标 - 直接使用图标，不使用按钮
    view->back_icon = lv_img_create(view->scr);
    if (view->back_icon) {
        lv_img_set_src(view->back_icon, &LISA_UI_ASSETS_IMG_DSC(img_png_icon_close));
        lv_obj_align(view->back_icon, LV_ALIGN_TOP_LEFT, 10, 10);
        lv_obj_add_flag(view->back_icon, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(view->back_icon, back_btn_event_cb, LV_EVENT_CLICKED, NULL);
        
        LISAUI_LOGI(TAG, "Back icon created in settings page");
    }
    
    // 创建2x2网格布局 - 调整卡片大小更小
    lv_coord_t card_width = 140;
    lv_coord_t card_height = 55;
    lv_coord_t margin = 10;
    lv_coord_t start_x = (LV_HOR_RES - (2 * card_width + margin)) / 2;
    lv_coord_t start_y = 45;
    
    // 添加设置项卡片
    for (int i = 0; i < SETTING_ITEM_MAX_NUMBER; i++) {
        // 计算卡片位置 (2x2 网格)
        int row = i / 2;
        int col = i % 2;
        lv_coord_t x = start_x + col * (card_width + margin);
        lv_coord_t y = start_y + row * (card_height + margin);
        
        // 创建卡片容器
        lv_obj_t *card = lv_obj_create(view->scr);
        lv_obj_set_size(card, card_width, card_height);
        lv_obj_set_pos(card, x, y);
        lv_obj_set_style_bg_color(card, lv_color_hex(0x404040), LV_PART_MAIN);
        lv_obj_set_style_border_width(card, 0, LV_PART_MAIN);
        lv_obj_set_style_radius(card, 15, LV_PART_MAIN);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(card, setting_item_event_cb, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        
        // 创建图标 - 向左移动
        lv_obj_t *icon = lv_img_create(card);
        lv_img_set_src(icon, setting_items[i]->icon);
        lv_obj_align(icon, LV_ALIGN_LEFT_MID, 0, 0);
        
        // 创建文字标签
        lv_obj_t *label = lv_label_create(card);
        lv_label_set_text(label, setting_items[i]->name);
        lv_obj_set_style_text_color(label, lv_color_white(), LV_PART_MAIN);
        lv_obj_set_style_text_font(label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN);
        lv_obj_align(label, LV_ALIGN_RIGHT_MID, -10, 0);
    }
    
    page->view = view;
    LISAUI_LOGI(TAG,"Setting main page create success:%p",page);

    return page;

_ERR:
    if(NULL != view){
        lisaui_free(view);
    }
    return NULL;
}

static lisaui_err_t destroy(lisaui_page_t *page)
{
    if (!page) {
        LISAUI_LOGE(TAG, "Invalid page pointer for destroy");
        return LISAUI_ERR_INVALID_PARAM;
    }
    
    if (page->view) {
        page_view_t *view = (page_view_t *)page->view;
        if (view->scr) {
            lv_obj_del(view->scr);
            view->scr = NULL;
        }

        lisaui_free(view);
        page->view = NULL;
    }

    LISAUI_LOGI(TAG, "Destroy %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t show(lisaui_page_t *page)
{
    if (!page) {
        LISAUI_LOGE(TAG, "Invalid page pointer for show");
        return LISAUI_ERR_INVALID_PARAM;
    }
    
    page_view_t *view = (page_view_t *)page->view;
    if (!view) {
        LISAUI_LOGE(TAG, "Page view not created");
        return LISAUI_ERR_INVALID_PARAM;
    }

    if (!view->scr) {
        LISAUI_LOGE(TAG, "Screen object is NULL");
        return LISAUI_ERR_INVALID_PARAM;
    }

    // 加载屏幕前进行额外验证
    if (!lv_obj_is_valid(view->scr)) {
        LISAUI_LOGE(TAG, "Screen object is invalid before loading");
        return LISAUI_ERR_INVALID_PARAM;
    }

    // 使用延时加载避免竞态条件
    lv_scr_load_anim(view->scr, LV_SCR_LOAD_ANIM_NONE, 0, 0, false);
    
    LISAUI_LOGI(TAG, "Show %s page", page->cname);
    return LISAUI_ERR_OK;
}

static lisaui_err_t close(lisaui_page_t *page){
    if (!page) {
    
        LISAUI_LOGE(TAG, "Invalid page pointer for close");
        return LISAUI_ERR_INVALID_PARAM;
    }
    
    page_view_t *view = (page_view_t *)page->view;
    if (!view) {
    
        LISAUI_LOGE(TAG, "Page %s view not created",page->cname);
        return LISAUI_ERR_INVALID_PARAM;
    }
    
    LISAUI_LOGI(TAG, "Setting page closed");
    return LISAUI_ERR_OK;
}

static lisaui_err_t update_data(lisaui_page_t *page,void *data){
    
    LISAUI_LOGI(TAG, "Update %s page data",page->cname);
    return LISAUI_ERR_OK;
}

static const lisaui_page_t setting_page = {
    .group_index = LISAUI_GROUP_INDEX_LAUNCHER,
    .page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_SETTING,
    .cname = "launcher.setting",
    .view = NULL,
    .page_data = NULL,
    .attribute ={.type = LISAUI_PAGE_TYPE_DATA_PAGE},
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

LISAUI_PAGE_EXPORT(setting_page);
