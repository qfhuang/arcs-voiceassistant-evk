#include <stdint.h>
#include <string.h>

#include "ebus/ebus.h"
#include "lvgl.h"

#include "platform.h"
#include "lisaui_common.h"
#include "lisaui_stack_page.h"
#include "lisaui_group.h"
#include "lisaui_manager.h"

#include "assets/assets_res.h"
#include "launcher_pages.h"
#include "lisa_ui_src_base.h"
#include "lisa_ui_assets.h"
#include "user_groups.h"
#include "lisaui_log.h"
#include "lisaui_user_data.h"
#include "lisa_display.h"
#include "wifi_manager/wifi_manager.h"
#include "qrcode_manager.h"

#include "../group_launcher.h"

#define TAG "launcher.page.info"
LV_IMG_DECLARE(ble_qr);
// 全局状态变量
static bool g_info_page_active = false;

// 函数声明
static void auto_return_timer_cb(lv_timer_t *timer);
static void wifi_check_timer_cb(lv_timer_t *timer);
bool is_info_page_active(void);
void set_info_page_active(bool active);

typedef struct {
    lv_obj_t *screen;
    lv_obj_t *label;           /* 二维码下方的文本标签 */
    lv_obj_t *top_label;       /* 二维码上方的文本标签（额度用完时使用） */
    lv_obj_t *g_ble_qr_img;
    lv_timer_t *auto_return_timer;
    lv_timer_t *wifi_check_timer;
    ebus_chn_t *ebus_ch_base_event;
    lv_img_dsc_t qr_img_desc;  /* 云端二维码图片描述符 */
} page_view_t;

static lisaui_page_t *create(lisaui_page_t *page)
{
    LISAUI_LOGI(TAG, "create info page");

    page_view_t *view = NULL;

    view = lisaui_malloc(sizeof(page_view_t));
    if (!view) {
        LISAUI_LOGE(TAG, "failed to allocate page view");
        return NULL;
    }
    memset(view, 0, sizeof(page_view_t));

    // 创建屏幕对象
    view->screen = lv_obj_create(NULL);
    if (!view->screen) {
        LISAUI_LOGE(TAG, "failed to create screen object");
        lisaui_free(view);
        return NULL;
    }

    // 验证创建的对象
    if (!lv_obj_is_valid(view->screen)) {
        LISAUI_LOGE(TAG, "created screen object is invalid");
        lisaui_free(view);
        return NULL;
    }

    // 设置屏幕为全屏黑色背景
    lv_obj_set_size(view->screen, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(view->screen, lv_color_black(), 0);
    lv_obj_set_style_border_width(view->screen, 0, 0);

    view->g_ble_qr_img = lv_img_create(view->screen);
    
    /* 获取二维码状态和图片 */
    qrcode_status_e status = qrcode_manager_get_status();
    uint32_t qr_image_size = 0;
    const uint16_t *qr_image_data = qrcode_manager_get_image(&qr_image_size);
    
    /* 根据状态选择显示的二维码和文本 */
    const char *top_text = NULL;     /* 二维码上方文本 */
    const char *bottom_text = NULL;  /* 二维码下方文本 */
    
    if (qr_image_data && qr_image_size > 0) {
        LISAUI_LOGI(TAG, "Using cloud QR code image (size: %u bytes)", qr_image_size);
        
        /* 从PSRAM加载RGB565二维码图片到LVGL */
        /* 设置图片描述符属性 - RGB565格式，168x168像素 */
        memset(&view->qr_img_desc, 0, sizeof(lv_img_dsc_t));
        view->qr_img_desc.header.always_zero = 0;
        view->qr_img_desc.header.w = 168;  /* 图片宽度 */
        view->qr_img_desc.header.h = 168;  /* 图片高度 */
        view->qr_img_desc.header.cf = LV_IMG_CF_TRUE_COLOR;  /* RGB565格式 */
        view->qr_img_desc.data_size = qr_image_size;
        view->qr_img_desc.data = (const uint8_t *)qr_image_data;
        
        /* 设置图片源为描述符 */
        lv_img_set_src(view->g_ble_qr_img, &view->qr_img_desc);
        LISAUI_LOGI(TAG, "Cloud QR code image loaded successfully");
        
        /* 根据状态设置提示文本 */
        if (status == QR_STATUS_OUT_OF_LIMIT) {
            /* 额度用完：上方显示云端返回的错误消息，下方显示提示 */
            const char *error_msg = qrcode_manager_get_error_message();
            top_text = error_msg ? error_msg : "今日交互额度已用完";  /* 使用云端消息，如果没有则使用默认 */
            bottom_text = "微信扫码开通会员获取更多交互额度";
        } else {
            /* 正常联网：只在上方显示提示 */
            top_text = "请使用微信扫码修改配置";
            bottom_text = NULL;
        }
    } else {
        LISAUI_LOGI(TAG, "Using local BLE QR code");
        lv_img_set_src(view->g_ble_qr_img, &ble_qr);
        
        /* 未联网状态：只在上方显示提示 */
        top_text = "当前网络未连接\n请使用微信扫码配网";
        bottom_text = NULL;
    }
    
    lv_obj_align(view->g_ble_qr_img, LV_ALIGN_CENTER, 0, 0);

    /* 创建二维码上方的文本标签 */
    view->top_label = lv_label_create(view->screen);
    if (!view->top_label) {
        LISAUI_LOGE(TAG, "failed to create top label object");
        lv_obj_del(view->screen);
        lisaui_free(view);
        return NULL;
    }
    lv_label_set_text(view->top_label, top_text ? top_text : "");
    lv_obj_set_style_text_color(view->top_label, lv_color_white(), 0);
    lv_obj_set_style_text_font(view->top_label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(view->top_label, LV_TEXT_ALIGN_CENTER, 0);  /* 文本居中对齐 */
    lv_obj_align_to(view->top_label, view->g_ble_qr_img, LV_ALIGN_OUT_TOP_MID, 0, -10);

    /* 创建二维码下方的文本标签（仅额度用完时显示） */
    view->label = lv_label_create(view->screen);
    if (!view->label) {
        LISAUI_LOGE(TAG, "failed to create bottom label object");
        lv_obj_del(view->screen);
        lisaui_free(view);
        return NULL;
    }
    if (bottom_text) {
        lv_label_set_text(view->label, bottom_text);
        lv_obj_set_style_text_color(view->label, lv_color_white(), 0);
        lv_obj_set_style_text_font(view->label, &lv_font_notosans_cs_medium_14, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_align(view->label, LV_TEXT_ALIGN_CENTER, 0);  /* 文本居中对齐 */
        lv_obj_align_to(view->label, view->g_ble_qr_img, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);
    } else {
        /* 如果没有下方文本，隐藏标签 */
        lv_obj_add_flag(view->label, LV_OBJ_FLAG_HIDDEN);
    }

    // 初始化定时器为NULL
    view->auto_return_timer = NULL;
    view->wifi_check_timer = NULL;
    
    view->ebus_ch_base_event = ebus_chn_bind(LISAUI_EBUS_NAME, LISAUI_EBUS_CH_BASE_EVENT_NAME);
    if (view->ebus_ch_base_event != NULL) {
        ebus_message_subscribe( view->ebus_ch_base_event ,
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_U2M_SETTING_HOME_UPDATE,
                        NULL, 
                        view);

    }
    page->view = view;
    LISAUI_LOGI(TAG, "info page created successfully %p", view->screen);
    //
    LISAUI_LOGI(TAG, "info page created successfully!!! %p", view->screen);
    return page;
}
static lisaui_err_t destroy(lisaui_page_t *page)
{
    LISAUI_LOGI(TAG, "destroy info page");

    if (page && page->view) {
        page_view_t *view = (page_view_t *)page->view;

        // 清理定时器
        if (view->auto_return_timer) {
            lv_timer_del(view->auto_return_timer);
            view->auto_return_timer = NULL;
        }
        if (view->wifi_check_timer) {
            lv_timer_del(view->wifi_check_timer);
            view->wifi_check_timer = NULL;
        }

        if (view->screen) {
            lv_obj_del(view->screen);
        }
        lisaui_free(view);
        page->view = NULL;
    }

    // 重置页面激活状态（语音唤醒等场景可能直接调用destroy而不调用close）
    g_info_page_active = false;
    LISAUI_LOGI(TAG, "Info page destroyed, active state reset");

    return LISAUI_ERR_OK;
}
// 自动返回定时器回调函数
static void auto_return_timer_cb(lv_timer_t *timer)
{
    LISAUI_LOGI(TAG, "Auto return timer expired, returning to home page");
    
    // 重置状态
    g_info_page_active = false;
    
    // 返回主页面
    lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER, GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                               LISAUI_GROUP_LAUNCHER_PAGE_INDEX_PRIMARY, 0);
   
    // 定时器会被自动删除，因为是一次性定时器
}

// WiFi状态检查定时器回调函数
static void wifi_check_timer_cb(lv_timer_t *timer)
{
    page_view_t *view = (page_view_t *)timer->user_data;
    
    if (!view) {
        LISAUI_LOGE(TAG, "Invalid view in wifi check timer");
        return;
    }
    
    wifi_mgr_connection_status_t wifi_status = wifi_mgr_sta_get_status();
    
    if (wifi_status == WIFI_MGR_STA_CONNECTED && !view->auto_return_timer) {
        /* 检查二维码状态 - 如果是额度用完，不启动自动返回定时器 */
        qrcode_status_e qr_status = qrcode_manager_get_status();
        if (qr_status == QR_STATUS_OUT_OF_LIMIT) {
            LISAUI_LOGI(TAG, "WiFi connected but QR status is OUT_OF_LIMIT, staying on info page");
            // 停止WiFi检查定时器，但不启动自动返回定时器
            lv_timer_del(view->wifi_check_timer);
            view->wifi_check_timer = NULL;
            return;
        }
        
        // WiFi已连接且非额度用完状态，启动自动返回定时器
        view->auto_return_timer = lv_timer_create(auto_return_timer_cb, 10000, NULL);
        if (view->auto_return_timer) {
            lv_timer_set_repeat_count(view->auto_return_timer, 1); // 一次性定时器
            LISAUI_LOGI(TAG, "WiFi connected during info page display, auto return timer started (10s)");
            
            // 停止WiFi检查定时器，因为已经启动了自动返回定时器
            lv_timer_del(view->wifi_check_timer);
            view->wifi_check_timer = NULL;
        } else {
            LISAUI_LOGE(TAG, "Failed to create auto return timer");
            // 继续检查WiFi状态，不删除wifi_check_timer
        }
    }
}

void _ui_screen_change(lv_obj_t *target, lv_scr_load_anim_t fademode, int spd, int delay)
{
    lv_scr_load_anim(target, fademode, spd, delay, false);
}

static lisaui_err_t show(lisaui_page_t *page)
{
    LISAUI_LOGI(TAG, "show info page ,%p", page);

    if (!page) {
        LISAUI_LOGE(TAG, "Invalid page pointer for show");
        set_info_page_active(false);  /* 重置状态 */
        return LISAUI_ERR_INVALID_PARAM;
    }

    page_view_t *view = (page_view_t *)page->view;
    if (!view) {
        LISAUI_LOGE(TAG, "Page view not created");
        set_info_page_active(false);  /* 重置状态 */
        return LISAUI_ERR_INVALID_PARAM;
    }

    if (!view->screen) {
        LISAUI_LOGE(TAG, "Screen object is NULL");
        set_info_page_active(false);  /* 重置状态 */
        return LISAUI_ERR_INVALID_PARAM;
    }

    // 加载屏幕前进行额外验证
    if (!lv_obj_is_valid(view->screen)) {
        LISAUI_LOGE(TAG, "Screen object is invalid before loading");
        set_info_page_active(false);  /* 重置状态 */
        return LISAUI_ERR_INVALID_PARAM;
    }

    // 设置页面激活状态
    set_info_page_active(true);

    // 使用延时加载避免竞态条件
    lv_scr_load_anim(view->screen, LV_SCR_LOAD_ANIM_NONE, 0, 0, false);
    
    /* 检查二维码状态 - 如果是额度用完，不启动自动返回定时器 */
    qrcode_status_e qr_status = qrcode_manager_get_status();
    if (qr_status == QR_STATUS_OUT_OF_LIMIT) {
        LISAUI_LOGI(TAG, "QR code status is OUT_OF_LIMIT, staying on info page until wakeup");
        // 额度用完状态，不启动任何定时器，只能通过语音唤醒退出
        return LISAUI_ERR_OK;
    }
    
    // 无论WiFi是否连接，都启动10秒自动返回定时器
    // 用户可以通过语音唤醒提前退出
    if (!view->auto_return_timer) {
        view->auto_return_timer = lv_timer_create(auto_return_timer_cb, 10000, NULL);
        lv_timer_set_repeat_count(view->auto_return_timer, 1); // 一次性定时器
        
        wifi_mgr_connection_status_t wifi_status = wifi_mgr_sta_get_status();
        if (wifi_status == WIFI_MGR_STA_CONNECTED) {
            LISAUI_LOGI(TAG, "WiFi connected, auto return timer started (10s)");
        } else {
            LISAUI_LOGI(TAG, "WiFi not connected, auto return timer started (10s), will close regardless of WiFi status");
        }
    }
    
    LISAUI_LOGI(TAG, "info page shown");

    return LISAUI_ERR_OK;
}
static lisaui_err_t close(lisaui_page_t *page)
{
    LISAUI_LOGI(TAG, "close info page");

    if (!page) {
        LISAUI_LOGE(TAG, "Invalid page pointer for close");
        return LISAUI_ERR_INVALID_PARAM;
    }

    page_view_t *view = (page_view_t *)page->view;
    if (!view) {
        LISAUI_LOGE(TAG, "Page view not created");
        return LISAUI_ERR_INVALID_PARAM;
    }

    // 清理定时器并重置状态
    if (view->auto_return_timer) {
        lv_timer_del(view->auto_return_timer);
        view->auto_return_timer = NULL;
        LISAUI_LOGI(TAG, "Auto return timer deleted");
    }
    if (view->wifi_check_timer) {
        lv_timer_del(view->wifi_check_timer);
        view->wifi_check_timer = NULL;
        LISAUI_LOGI(TAG, "WiFi check timer deleted");
    }
    
    // 重置页面状态
    g_info_page_active = false;
    ebus_message_pub(view->ebus_ch_base_event, LISAUI_EBUS_CH_EVENT_U2M_SETTING_HOME_UPDATE, NULL, 0);
    // 页面关闭时不需要特殊处理，框架会自动切换屏幕
    LISAUI_LOGI(TAG, "info page closed");

    return LISAUI_ERR_OK;
}

static lisaui_err_t update_data(lisaui_page_t *page, void *data)
{
    // 暂时不需要数据更新功能
    return LISAUI_ERR_OK;
}

lisaui_page_t page_info = {
    .cname = "page_info",
    .group_index = LISAUI_GROUP_INDEX_LAUNCHER,
    .page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_INFO,
    .view = NULL,
    .page_data = NULL,
    .attribute =
        {
            .type = LISAUI_PAGE_TYPE_DATA_PAGE,
        },
    .flags = 0,
    .create = create,
    .destroy = destroy,
    .show = show,
    .close = close,
    .update_data = update_data,
};

// 提供给外部模块的接口函数
bool is_info_page_active(void)
{
    return g_info_page_active;
}

void set_info_page_active(bool active)
{
    g_info_page_active = active;
    LISAUI_LOGI(TAG, "Info page active state set to: %d", active);
}

LISAUI_PAGE_EXPORT(page_info);