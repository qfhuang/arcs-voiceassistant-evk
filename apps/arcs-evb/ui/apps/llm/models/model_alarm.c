/**
 * @file model_alarm.c
 * @brief Alarm data model implementation
 */

#include "model_alarm.h"

#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <time.h>
#include <sys/time.h>

#include "lisa_ui.h"
#include "lisa_ui_invoke.h"
#include "lisa_ui_nav_scr_ids.h"

#ifdef LISA_UI_PLATFORM_ARCS
#include "pdk_msg.h"
#if CONFIG_MIDDLEWARE_ALARM
#include "service_alarm.h"
#endif
#include "app_datas.h"
#endif

#define TAG "model_alarm"

/**
 * @brief Alarm model context
 */
typedef struct {
    alarm_data_t data;
    char event_text[128];
    bool initialized;
    bool is_ringing; /* 闹钟是否正在响铃 */
} alarm_model_ctx_t;

static alarm_model_ctx_t g_alarm_ctx = {0};

bool model_alarm_is_ringing(void)
{
    return g_alarm_ctx.is_ringing;
}

void model_alarm_set_ringing(bool ringing)
{
    g_alarm_ctx.is_ringing = ringing;
}

#if defined(LISA_UI_PLATFORM_ARCS) && CONFIG_MIDDLEWARE_ALARM
static void on_alarm_create_event(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)user_data;

    struct service_alarm *alarm = (struct service_alarm *)data;

    LISA_UI_LOGI("Model: Alarm created - timestamp: %llu", alarm->timestamp);

    LISA_UI_INVOKE_UI_ARG_PTR(alarm, sizeof(struct service_alarm), {
        g_alarm_ctx.data.timestamp = _invoke_alarm->timestamp;
        g_alarm_ctx.event_text[0] = '\0';
        g_alarm_ctx.initialized = true;

        if (lisa_ui_nav_scr_get_top_id() == LISA_UI_NAV_SCR_ID_ALARM_SUCCESS) {
            LISA_UI_LOGI("Already on alarm success page, skipping navigation");
            return;
        }
        lisa_ui_nav_scr_nav_to(LISA_UI_NAV_SCR_ID_ALARM_SUCCESS);
    });
}

static void on_alarm_trigger_event(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)user_data;

    struct service_alarm *alarm = (struct service_alarm *)data;
    
#ifdef LISA_UI_PLATFORM_ARCS
    struct app_datas *app_datas = get_app_datas();
    if (app_datas) {
        LISA_UI_LOGI("Model: Before setting - can_wakeup=%d, pdk_work_mode=%d",
                     app_datas->can_wakeup, app_datas->pdk_work_mode);
        app_datas->can_wakeup = true;
        app_datas->pdk_work_mode |= PDK_WORK_MODE_VOICE_WAKEUP;
        LISA_UI_LOGI("Model: After setting - can_wakeup=%d, pdk_work_mode=%d",
                     app_datas->can_wakeup, app_datas->pdk_work_mode);
    } else {
        LISA_UI_LOGE("Model: Failed to get app_datas!");
    }
#endif
    
    LISA_UI_INVOKE_UI_ARG_PTR(alarm, sizeof(struct service_alarm), {
        LISA_UI_LOGI("Model: Alarm triggered - timestamp: %llu", _invoke_alarm->timestamp);
        g_alarm_ctx.data.timestamp = _invoke_alarm->timestamp;
        g_alarm_ctx.event_text[0] = '\0';
        g_alarm_ctx.initialized = true;
        g_alarm_ctx.is_ringing = true;

        if (lisa_ui_nav_scr_get_top_id() == LISA_UI_NAV_SCR_ID_ALARM_RING) {
            LISA_UI_LOGI("Already on alarm ring page, skipping navigation");
            return;
        }

        LISA_UI_LOGI("Model: Navigating to alarm ring page");
        lisa_ui_nav_scr_nav_to(LISA_UI_NAV_SCR_ID_ALARM_RING);
    });
}
#endif

int model_alarm_init(void)
{
    if (g_alarm_ctx.initialized) {
        return 0;
    }

    LISA_UI_LOGI("Initializing alarm model");

#if defined(LISA_UI_PLATFORM_ARCS) && CONFIG_MIDDLEWARE_ALARM
    pdk_msg_sub(PDK_MSG_ALARM_CREATE, on_alarm_create_event, NULL);
    pdk_msg_sub(PDK_MSG_ALARM_TRIGGER, on_alarm_trigger_event, NULL);
#endif

    g_alarm_ctx.initialized = true;

    LISA_UI_LOGI("Alarm model initialized");
    return 0;
}

void model_alarm_set_data(const alarm_data_t *data)
{
    if (!data) {
        LISA_UI_LOGE("Invalid alarm data");
        return;
    }

    g_alarm_ctx.data = *data;

    LISA_UI_LOGI("Alarm data set - timestamp: %llu", (unsigned long long)data->timestamp);
}

int model_alarm_get_data(alarm_data_t *data)
{
    if (!data) {
        LISA_UI_LOGE("Invalid output parameter");
        return -1;
    }

    if (!g_alarm_ctx.initialized) {
        LISA_UI_LOGW("Alarm model not initialized");
        return -1;
    }

    *data = g_alarm_ctx.data;
    return 0;
}

const char *model_alarm_get_event_text(void)
{
    return g_alarm_ctx.event_text;
}

int model_alarm_get_time_info(uint64_t timestamp, alarm_time_info_t *info)
{
    if (!info) {
        LISA_UI_LOGE("Invalid parameter");
        return -1;
    }

    struct timeval tv;
    time_t current_time = time(NULL);
    if (gettimeofday(&tv, NULL) == 0) {
        current_time = tv.tv_sec;
    }

    time_t alarm_time = (time_t)timestamp;

    struct tm alarm_tm_struct;
    struct tm *alarm_tm = localtime_r(&alarm_time, &alarm_tm_struct);

    if (!alarm_tm) {
        LISA_UI_LOGE("Failed to convert timestamp");
        return -1;
    }

    info->year = alarm_tm->tm_year + 1900;
    info->month = alarm_tm->tm_mon + 1;
    info->day = alarm_tm->tm_mday;
    info->hour = alarm_tm->tm_hour;
    info->minute = alarm_tm->tm_min;

    int64_t local_ts = (int64_t)timestamp + (int64_t)8 * 3600;
    int64_t days_since_epoch = local_ts / 86400;
    info->weekday = (int)((4 + (days_since_epoch % 7) + 7) % 7);

    int64_t alarm_local_days = ((int64_t)timestamp + (int64_t)8 * 3600) / 86400;
    int64_t current_local_days = ((int64_t)current_time + (int64_t)8 * 3600) / 86400;
    int64_t day_diff = alarm_local_days - current_local_days;

    info->is_today = (day_diff == 0);
    info->is_tomorrow = (day_diff == 1);

    return 0;
}

int model_alarm_delete_by_timestamp(uint64_t timestamp)
{
#if defined(LISA_UI_PLATFORM_ARCS) && CONFIG_MIDDLEWARE_ALARM
    int r = ls_alarm_delete_by_timestamp(timestamp);
    return r;
#else
    (void)timestamp;
#endif
    return 0;
}

void model_alarm_free(void *alarms)
{
    if (alarms) {
        lisa_ui_free(alarms);
    }
}

alarm_data_t *model_alarm_get_all(uint32_t *cnt)
{
    if (!cnt) {
        LISA_UI_LOGE("Invalid parameter: cnt is NULL");
        return NULL;
    }

#if defined(LISA_UI_PLATFORM_ARCS) && CONFIG_MIDDLEWARE_ALARM

    if (!service_alarm_init_done()) {
        *cnt = 0;
        return NULL;
    }

    uint32_t alarm_count = 0;
    struct service_alarm *service_alarms = service_alarm_get_all(&alarm_count);

    *cnt = alarm_count;

    if (alarm_count == 0 || service_alarms == NULL) {
        return NULL;
    }

    // Allocate memory for alarm_data_t array
    alarm_data_t *alarms = lisa_ui_malloc(sizeof(alarm_data_t) * alarm_count);
    if (alarms == NULL) {
        LISA_UI_LOGE("Failed to allocate memory for alarms");
        lisa_mem_free(service_alarms);
        *cnt = 0;
        return NULL;
    }

    // Convert service_alarm to alarm_data_t
    for (uint32_t i = 0; i < alarm_count; i++) {
        alarms[i].timestamp = service_alarms[i].timestamp;
        LISA_UI_LOGI("alarm %d, timestamp:%llu", i, alarms[i].timestamp);
    }

    // Free the service_alarm array
    lisa_mem_free(service_alarms);

    LISA_UI_LOGI("Got %u alarms", alarm_count);
    return alarms;
#else
    *cnt = 0;
    return NULL;
#endif
}
