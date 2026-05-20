#include "stdint.h"
#include "stddef.h"

#define TAG "voice.app.wakeup"
#include "pdk_msg.h"
#include "app_datas.h"
#include "sys_init.h"

#include "pdk_cloud.h"

#include "lisa_log.h"

static bool is_valid_keyword(char *keyword)
{
    if (keyword == NULL) {
        return false;
    }

    return true;
}

static bool start_voice_cloud(struct app_datas *app_datas)
{
    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return false;
    }

    if (app_datas->pdk_cloud_connected == 0) {
        LOGW("Voice cloud not connected");
        return false;
    }

    if (app_datas->can_wakeup == 0) {
        LOGI("ignore wakeup msg");
        return false;
    }

    const char *keywords[] = {"小优小优", "小奥同学", "你好小奥"};
    struct pdk_cloud_chat_config chat_config = {
        .full_duplex = app_datas->full_duplex,
        .timeout_ms = app_datas->full_duplex_timeout_ms,
        .oneshot = app_datas->oneshot,
        .words = (char **)keywords,
        .words_cnt = 3,
    };

    return pdk_cloud_chat_start(&chat_config) == 0;
}

static void pdk_wakeup_keyword(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("pdk_wakeup_keyword, keyword: %s", (char *)data);
    struct app_datas *app_datas = get_app_datas();

    if (!is_valid_keyword((char *)data)) {
        LOGW("Invalid keyword: %s", (char *)data);
        return;
    }

    if ((app_datas->pdk_work_mode & PDK_WORK_MODE_VOICE_WAKEUP) == 0) {
        LOGW("ignore wakeup evt, voice work mode: %d", app_datas->pdk_work_mode);
        return;
    }

    start_voice_cloud(app_datas);
}

static void pdk_wakeup_button_event(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)len;
    (void)user_data;

    if (data == NULL || len < sizeof(pdk_msg_button_evt_t)) {
        LOGW("Invalid button evt payload");
        return;
    }

    pdk_msg_button_evt_t *evt = (pdk_msg_button_evt_t *)data;
    LOGI("button evt id=%d action=%d", evt->button_id, evt->action);

    /* only k1 (button0) is configured for PTT */
    if (evt->button_id != 0) {
        LOGI("ignore button_id=%d", evt->button_id);
        return;
    }

    if (evt->action == PDK_MSG_BUTTON_ACTION_PRESS_DOWN) {
        pdk_msg_pub(PDK_MSG_WAKEUP_BUTTON_START, NULL, 0);
    } else if (evt->action == PDK_MSG_BUTTON_ACTION_SHORT_UP
        || evt->action == PDK_MSG_BUTTON_ACTION_LONG_UP
        || evt->action == PDK_MSG_BUTTON_ACTION_LONG_HOLD_UP) {
        pdk_msg_pub(PDK_MSG_WAKEUP_BUTTON_STOP, NULL, 0);
    }
}

static void pdk_msg_btn_wakeup_start(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL) {
        return;
    }

    if ((app_datas->pdk_work_mode & PDK_WORK_MODE_BUTTON_WAKEUP) == 0) {
        LOGW("ignore button evt, voice work mode: %d", app_datas->pdk_work_mode);
        return;
    }

    if (!app_datas->can_wakeup) {
        return;
    }

    if (!app_datas->pdk_cloud_connected) {
        return;
    }

    pdk_cloud_audio_recognition_start();
}

static void pdk_msg_btn_wakeup_stop(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL) {
        return;
    }

    if ((app_datas->pdk_work_mode & PDK_WORK_MODE_BUTTON_WAKEUP) == 0) {
        LOGW("ignore button evt, voice work mode: %d", app_datas->pdk_work_mode);
        return;
    }

    if (!app_datas->can_wakeup) {
        return;
    }

    if (!app_datas->pdk_cloud_connected) {
        return;
    }

    pdk_cloud_audio_recognition_stop();
}

int pdk_wakeup_evt_init(void)
{
    pdk_msg_sub(PDK_MSG_WAKEUP_KEYWORD, pdk_wakeup_keyword, NULL);
    pdk_msg_sub(PDK_MSG_BUTTON_CHANGE, pdk_wakeup_button_event, NULL);
    pdk_msg_sub(PDK_MSG_WAKEUP_BUTTON_START, pdk_msg_btn_wakeup_start, NULL);
    pdk_msg_sub(PDK_MSG_WAKEUP_BUTTON_STOP, pdk_msg_btn_wakeup_stop, NULL);

    return 0;
}

SYS_INIT(pdk_wakeup_evt_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
