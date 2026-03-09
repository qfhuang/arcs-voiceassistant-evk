#include <string.h>

#include "sys_init.h"
#include "voice_msg.h"
#include "app_datas.h"
#include "voice_player_comm.h"

#include "tone.h"
#include "app_player.h"

#include "FreeRTOS.h"
#include "task.h"

#define TAG "platform"
#include "lisa_log.h"

// 从 comm 模块获取播放器实例
extern app_player_t *tone_player;
extern app_player_t *tts_player;
extern app_player_t *music_player;
extern app_player_t *alert_player;

void voice_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{

    struct app_datas *app_datas = get_app_datas();
    int ret = 0;
    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case VOICE_MSG_WAKEUP_KEYWORD: {
        voice_player_set_tts_expected(true);
        uint32_t audio_idx = xTaskGetTickCount() % 4;
        if(audio_idx == 0){
            ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_0));
        }
        else if (audio_idx == 1) {
            ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_122));
        } else if(audio_idx == 2){
            ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_123));
        }
        else {
            ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_124));
        }

        if(ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
      
    } break;
    case VOICE_MSG_CLOUD_CLOUD_AUTH_SUCCESS: {
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_1));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case VOICE_MSG_CLOUD_CLOUD_AUTH_FAILED: {
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_2));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case VOICE_MSG_WIFI_DISCONNECTED: {
        ret = app_player_play(tone_player, app_tone_get_url(TONE_ID_2));
        if (ret != APP_PLAYER_OK) {
            LOGE("Failed to play tone");
        }
    } break;
    case VOICE_MSG_CLOUD_TTS_URL: {
        if (data == NULL) {
            LOGE("Invalid data");
        } else {
            LOGI("Ready to play tts url: %s", (char *)data);
            app_player_play(tts_player, (char *)data);
        }
    } break;
    case VOICE_MSG_BLE_CONNECT_DONE: {
        app_player_play(tone_player, app_tone_get_url(TONE_ID_10));
    } break;
    case VOICE_MSG_RECOGNIZED_SESSION_FINISH: {
        uint32_t audio_idx = xTaskGetTickCount() % 4;
        if (audio_idx == 0) {
            app_player_play(tone_player, app_tone_get_url(TONE_ID_118));
        } else if (audio_idx == 1) {
            app_player_play(tone_player, app_tone_get_url(TONE_ID_119));
        } else if(audio_idx == 2){
            app_player_play(tone_player, app_tone_get_url(TONE_ID_120));
        }
        else {
            app_player_play(tone_player, app_tone_get_url(TONE_ID_121));
        }
    } break;
    default:
        break;
    }
}


static void voice_player_audio_item(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct voice_msg_audio_items *items = (struct voice_msg_audio_items *)data;
    if (items == NULL) {
        LOGE("Invalid data");
        return;
    }

    if (items->cnt == 0) {
        LOGE("Invalid cnt");
        return;
    }

    // 使用新的播放列表接口
    voice_player_play_array(items->items, items->cnt);
}

static void voice_player_play_control(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    switch (msg_id) {
    case VOICE_MSG_PLAY_CONTROL_PLAY: {
        app_player_resume(music_player);
    } break;
    case VOICE_MSG_PLAY_CONTROL_PAUSE: {
        app_player_pause(music_player);
    } break;
    case VOICE_MSG_PLAY_CONTROL_NEXT: {
        voice_player_play_next();
    } break;
    case VOICE_MSG_PLAY_CONTROL_PREVIOUS: {
        voice_player_play_prev();
    } break;
    case VOICE_MSG_PLAY_CONTROL_REPLAY: {
        // 重新播放当前歌曲
        voice_player_replay_current();
    } break;
    default:
        break;
    }
}

void voice_player_ready(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LISA_LOGI(TAG, "voice_player_ready");
    voice_msg_sub(VOICE_MSG_WAKEUP_KEYWORD, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_CLOUD_AUTH_SUCCESS, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_CLOUD_AUTH_FAILED, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_WIFI_DISCONNECTED, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_TTS_URL, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_AUDIO_ITEM, voice_player_audio_item, NULL);

    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_PLAY, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_PAUSE, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_NEXT, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_PREVIOUS, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_REPLAY, voice_player_play_control, NULL);

    voice_msg_sub(VOICE_MSG_RECOGNIZED_SESSION_FINISH, voice_player_play_msg, NULL);

}

static int voice_player_init(void)
{
    LISA_LOGI(TAG, "voice_player_init");

    voice_msg_sub(VOICE_MSG_PLATFORM_READY, voice_player_ready, NULL);

    return 0;
}

SYS_INIT(voice_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
