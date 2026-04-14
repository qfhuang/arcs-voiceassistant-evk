#include <string.h>

#include "sys_init.h"
#include "pdk_msg.h"
#include "app_datas.h"
#include "pdk_player_comm.h"

#include "app_tone.h"
#include "tone.h"
#include "app_player.h"

#include "FreeRTOS.h"
#include "task.h"

#define TAG "ebike.player"
#include "lisa_log.h"

// 从 comm 模块获取播放器实例
extern app_player_t *tone_player;
extern app_player_t *tts_player;
extern app_player_t *music_player;

static void pdk_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                  void *user_data)
{
    struct app_datas *app_datas = get_app_datas();
    int ret = 0;
    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case PDK_MSG_WAKEUP_KEYWORD: {
        LOGI("Wakeup keyword detected");
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_0));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS: {
        LOGI("Cloud auth success");
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_1));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_FAILED: {
        LOGI("Cloud auth failed");
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_2));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case PDK_MSG_WIFI_DISCONNECTED: {
        LOGI("WiFi disconnected");
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_5));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case PDK_MSG_CLOUD_TTS_URL: {
        if (data != NULL) {
            LOGI("Play TTS url: %s", (char *)data);
            app_player_play(tts_player, (char *)data);
        }
    } break;
    default:
        break;
    }
}

static void pdk_player_audio_item(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                    void *user_data)
{
    struct pdk_msg_audio_items *items = (struct pdk_msg_audio_items *)data;
    if (items == NULL) {
        LOGE("Invalid data");
        return;
    }

    if (items->cnt == 0) {
        LOGE("Invalid cnt");
        return;
    }

    pdk_player_play_array(items->items, items->cnt);
}

static void pdk_player_play_control(void *unused, uint32_t msg_id, void *data, uint32_t len,
                                      void *user_data)
{
    switch (msg_id) {
    case PDK_MSG_PLAY_CONTROL_PLAY:
        app_player_resume(music_player);
        break;
    case PDK_MSG_PLAY_CONTROL_PAUSE:
        app_player_pause(music_player);
        break;
    case PDK_MSG_PLAY_CONTROL_NEXT:
        pdk_player_play_next();
        break;
    case PDK_MSG_PLAY_CONTROL_PREVIOUS:
        pdk_player_play_prev();
        break;
    case PDK_MSG_PLAY_CONTROL_REPLAY:
        pdk_player_replay_current();
        break;
    default:
        break;
    }
}

static void pdk_player_ready(void *unused, uint32_t msg_id, void *data, uint32_t len,
                               void *user_data)
{
    LISA_LOGI(TAG, "pdk_player_ready");
    pdk_msg_sub(PDK_MSG_WAKEUP_KEYWORD, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_CLOUD_AUTH_FAILED, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_WIFI_DISCONNECTED, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_TTS_URL, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_AUDIO_ITEM, pdk_player_audio_item, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_PLAY, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_PAUSE, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_NEXT, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_PREVIOUS, pdk_player_play_control, NULL);
    pdk_msg_sub(PDK_MSG_PLAY_CONTROL_REPLAY, pdk_player_play_control, NULL);
}

static int pdk_player_init(void)
{
    LISA_LOGI(TAG, "pdk_player_init");
    pdk_msg_sub(PDK_MSG_PLATFORM_READY, pdk_player_ready, NULL);
    return 0;
}

SYS_INIT(pdk_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
