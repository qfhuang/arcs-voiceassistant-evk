/**
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdbool.h>

#include "lisaui_log.h"
#include "lisaui_type.h"
#include "assets/assets_res.h"
#include "lisaui_group.h"
#include "lisaui_group_base.h"
#include "lisaui_manager.h"
#include "platform.h"
#include "pages/launcher_pages.h"
#include "pages/page_info.h"
#include "user_groups.h"
#include "group_launcher.h"
#include "ebus/ebus.h"
#include "lisaui_user_data.h"
#include "widgets/llm/lisa_ui_llm_primary.h"

static const char *TAG = "group.launcher";

// ebus通道全局变量
static ebus_chn_t *ebus_ch_base_event = NULL;

/**
 * @brief ebus事件处理函数 - 处理页面切换事件
 */
static int event_page_toggle_handler(ebus_chn_t *chn, uint32_t code, void *message, uint32_t msg_size, void *user_data)
{
    (void)chn;
    (void)user_data;
    LISAUI_LOGI(TAG, "Received page toggle event via ebus, code: %d (CAMERA_SHOW=%d)", 
               code, LISAUI_EBUS_CH_EVENT_M2U_CAMERA_IMAGE_SHOW);
    
    switch (code) {
        case LISAUI_EBUS_CH_EVENT_U2M_PAGE_INFO_TOGGLE:
            // 调用页面切换逻辑
            lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER, GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                LISAUI_GROUP_LAUNCHER_PAGE_INDEX_INFO, LISAUI_PAGE_SAVE_TO_HISTORY);
            break;
        case LISAUI_EBUS_CH_EVENT_U2M_PAGE_ALARM_SUCCESS_SHOW:
            // 显示闹钟设置成功页面
            {
                LISAUI_LOGI(TAG, "DEBUG: Received alarm success event - message: %p, msg_size: %d, expected_size: %zu", 
                           message, msg_size, sizeof(lisaui_alarm_time_params_t));
                
                // 先创建页面
                lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER, GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                    LISAUI_GROUP_LAUNCHER_PAGE_INDEX_ALARM_SUCCESS, LISAUI_PAGE_SAVE_TO_HISTORY);
                
                // 然后更新时间显示
                lisaui_alarm_time_params_t *params = (lisaui_alarm_time_params_t *)message;
                if (params && msg_size == sizeof(lisaui_alarm_time_params_t)) {
                    LISAUI_LOGI(TAG, "Updating alarm success page - time: %s, date: %s", 
                               params->alarm_time, params->alarm_date);
                    
                    // 更新闹钟成功页面的时间显示
                    extern void update_alarm_success_time(const char *alarm_time, const char *alarm_date);
                    update_alarm_success_time(params->alarm_time, params->alarm_date);
                } else {
                    LISAUI_LOGI(TAG, "No time params available - params: %p, msg_size: %d", 
                               params, msg_size);
                }
                
                // 释放内存（使用exram_free）
                if (params) {
                    exram_free(params);
                }
            }
            break;
        case LISAUI_EBUS_CH_EVENT_M2U_CAMERA_IMAGE_SHOW:
            // 显示拍照图片
            {
                LISAUI_LOGI(TAG, "Camera image show event received, code=%d, msg_size=%d, message=%p", 
                           code, msg_size, message);
                lisaui_camera_image_params_t *params = (lisaui_camera_image_params_t *)message;
                if (params && msg_size == sizeof(lisaui_camera_image_params_t)) {
                    LISAUI_LOGI(TAG, "Showing camera image: params=%p, buffer=%p, %dx%d", 
                               params, params->rgb565_data, params->width, params->height);
                    
                    // 获取主页面UI对象
                    lv_obj_t *llm_ui = page_primary_get_ui_object();
                    if (llm_ui) {
                        lisa_ui_llm_primary_show_camera_image(llm_ui, params->rgb565_data, 
                                                             params->width, params->height);
                    } else {
                        LISAUI_LOGW(TAG, "Primary page UI not available");
                    }
                } else {
                    LISAUI_LOGW(TAG, "Invalid params or msg_size: params=%p, msg_size=%d, expected=%zu",
                               params, msg_size, sizeof(lisaui_camera_image_params_t));
                }
                
                // 释放exram动态分配的内存
                if (params) {
                    exram_free(params);
                }
            }
            break;
        case LISAUI_EBUS_CH_EVENT_M2U_CAMERA_IMAGE_HIDE:
            // 隐藏拍照图片
            {
                LISAUI_LOGI(TAG, "Hiding camera image");
                
                // 获取主页面UI对象
                lv_obj_t *llm_ui = page_primary_get_ui_object();
                if (llm_ui) {
                    lisa_ui_llm_primary_hide_camera_image(llm_ui);
                } else {
                    LISAUI_LOGW(TAG, "Primary page UI not available");
                }
            }
            break;
        case LISAUI_EBUS_CH_EVENT_U2M_PAGE_ALARM_RING_SHOW:
            // 显示闹钟响起页面
            {
                // 先创建页面
                lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER, GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                    LISAUI_GROUP_LAUNCHER_PAGE_INDEX_ALARM_RING, LISAUI_PAGE_SAVE_TO_HISTORY);
                
                // 然后更新时间显示
                lisaui_alarm_time_params_t *params = (lisaui_alarm_time_params_t *)message;
                if (params && msg_size == sizeof(lisaui_alarm_time_params_t)) {
                    LISAUI_LOGI(TAG, "Updating alarm ring page - time: %s, date: %s", 
                               params->alarm_time, params->alarm_date);
                    
                    // 更新闹钟响起页面的时间显示
                    extern void update_alarm_ring_time(const char *alarm_time, const char *alarm_date);
                    update_alarm_ring_time(params->alarm_time, params->alarm_date);
                } else {
                    LISAUI_LOGI(TAG, "No time params available for alarm ring page");
                }
                
                // 释放内存（使用exram_free）
                if (params) {
                    exram_free(params);
                }
            }
            break;
        case LISAUI_EBUS_CH_EVENT_U2M_SETTING_HOME_UPDATE:
            lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER, GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                LISAUI_GROUP_LAUNCHER_PAGE_INDEX_PRIMARY, LISAUI_PAGE_SAVE_TO_HISTORY);
            break;
        default:
            LISAUI_LOGW(TAG, "Unknown event code: %d", code);
            break;
    }
    
    return 0;
}

static lisaui_err_t group_launcher_setup(lisaui_group_t *group)
{
    //
        
    // 注册ebus事件处理
    ebus_ch_base_event = ebus_chn_bind(LISAUI_EBUS_NAME, LISAUI_EBUS_CH_BASE_EVENT_NAME);
    if (ebus_ch_base_event != NULL) {
        ebus_message_subscribe(ebus_ch_base_event, 
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_U2M_PAGE_INFO_TOGGLE,
                        event_page_toggle_handler, 
                        NULL);
        
        ebus_message_subscribe(ebus_ch_base_event, 
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_U2M_PAGE_ALARM_SUCCESS_SHOW,
                        event_page_toggle_handler, 
                        NULL);
        
        ebus_message_subscribe(ebus_ch_base_event, 
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_U2M_PAGE_ALARM_RING_SHOW,
                        event_page_toggle_handler, 
                        NULL);
        
        ebus_message_subscribe(ebus_ch_base_event, 
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_U2M_SETTING_HOME_UPDATE,
                        event_page_toggle_handler, 
                        NULL);
        
        ebus_message_subscribe(ebus_ch_base_event, 
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_M2U_CAMERA_IMAGE_SHOW,
                        event_page_toggle_handler, 
                        NULL);
        
        ebus_message_subscribe(ebus_ch_base_event, 
                        EBUS_SUBSCRIBER_TYPE_SYNC, 
                        LISAUI_EBUS_CH_EVENT_M2U_CAMERA_IMAGE_HIDE,
                        event_page_toggle_handler, 
                        NULL);
        
        LISAUI_LOGI(TAG, "ebus channel subscribed successfully (info + alarm + home + camera events)");
    } else {
        LISAUI_LOGW(TAG, "failed to bind ebus channel");
    }
    
    return GROUP_BASE_SETUP_DEFAULT(group);
}

static lisaui_err_t group_launcher_cleanup(lisaui_group_t *group)
{
    return GROUP_BASE_CLEANUP_DEFAULT(group);
}

static lisaui_err_t group_launcher_enter(lisaui_group_t *group, lisaui_group_enter_page_method_t method, int page_index,
                                         uint32_t flags)
{
    return GROUP_BASE_ENTER_DEFAULT(group, method, page_index, flags);
}

static lisaui_err_t group_launcher_exit(lisaui_group_t *group)
{
    return GROUP_BASE_EXIT_DEFAULT(group);
}

static group_icon_t icon_res = {
    .hidden_icon = true,
    .title = "Launcher",
    .res = NULL,
    .zoom = GROUP_ICON_ZOOM(0),
};

static lisaui_group_t group_launcher = {
    .setup = group_launcher_setup,
    .cleanup = group_launcher_cleanup,
    .enter = group_launcher_enter,
    .exit = group_launcher_exit,
    .main_page_index = LISAUI_GROUP_LAUNCHER_PAGE_INDEX_PRIMARY,
    .info =
        {
            .name = "launcher",
            .package_name = "com.listenai.lisaui.launcher",
            .id = LISAUI_GROUP_INDEX_LAUNCHER,
            .type = LISAUI_GROUP_TYPE_LAUNCHER,
            .keep_in_stack = true,
        },
    .icon = &icon_res,

    .page_stack = NULL,
    .private_data = NULL,
};

static lisaui_err_t group_launcher_init(void)
{
    LISAUI_LOGI(TAG, "%s", __FUNCTION__);
    lisaui_manager_group_register(&group_launcher);
    lisaui_manager_group_enter(LISAUI_GROUP_INDEX_LAUNCHER, GROUP_ENTER_PAGE_METHOD_FIX_PAGE_INDEX,
                               LISAUI_GROUP_LAUNCHER_PAGE_INDEX_PRIMARY,0);
    return LISAUI_ERR_OK;
}

LISAUI_GROUP_REGISTER(group_launcher, group_launcher_init, 1);
