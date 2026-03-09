#include <string.h>

#include "sys_init.h"
#include "voice_msg.h"
#include "app_datas.h"
#include "voice_player_comm.h"

#include "tone.h"
#include "app_player.h"
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "service_alarm.h"
#define TAG "voice_player"
#include "lisa_log.h"
#include "lisa_mem.h"

// 从 comm 模块获取播放器实例
extern app_player_t *tone_player;
extern app_player_t *tts_player;
extern app_player_t *music_player;
extern app_player_t *alert_player;

/* TTS播放任务：在独立线程中执行，避免阻塞ebus */
static void tts_play_task(void *param)
{
    char *url = (char *)param;
    LOGI("tts_play_task started, url: %s", url);
    app_player_play(tts_player, url);
    lisa_mem_free(url);
    LOGI("tts_play_task finished");
    vTaskDelete(NULL);
}

void voice_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{

    struct app_datas *app_datas = get_app_datas();

    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case VOICE_MSG_WAKEUP_BUTTON_START: {
        if ((app_datas->voice_work_mode & VOICE_WORK_MODE_BUTTON_WAKEUP) == 0) {
            return;
        }

        if (!app_datas->can_wakeup) {
            return;
        }

        /* 提前标记tts_expected，防止stop TTS释放焦点后music被自动恢复 */
        voice_player_set_tts_expected(true);
        /* 唤醒时停止上一次的TTS播放，并清除pending_url防止旧TTS复活 */
        app_player_stop(tts_player);

        if (app_datas->voice_cloud_connected == 1) {
            app_player_play(tone_player, app_tone_get_url(TONE_ID_0));
        } else {
            if (app_datas->auth_failed) {
                app_player_play(tone_player, app_tone_get_url(TONE_ID_7));
            } else {
                app_player_play(tone_player, app_tone_get_url(TONE_ID_5));
            }
        }
    } break;
    case VOICE_MSG_WAKEUP_KEYWORD: {
        if ((app_datas->voice_work_mode & VOICE_WORK_MODE_VOICE_WAKEUP) == 0) {
            return;
        }

        if (!app_datas->can_wakeup) {
            return;
        }

        /* 提前标记tts_expected，防止stop TTS释放焦点后music被自动恢复 */
        voice_player_set_tts_expected(true);
        /* 唤醒时停止上一次的TTS播放，并清除pending_url防止旧TTS复活 */
        app_player_stop(tts_player);

        app_player_play(tone_player, app_tone_get_url(TONE_ID_0));
    } break;
    case VOICE_MSG_CLOUD_CLOUD_AUTH_SUCCESS: {
        app_datas->auth_failed = 0;
        app_player_play(tone_player, app_tone_get_url(TONE_ID_1));
    } break;
    case VOICE_MSG_CLOUD_CLOUD_AUTH_FAILED: {
        app_datas->auth_failed = 1;
        app_player_play(tone_player, app_tone_get_url(TONE_ID_7));
    } break;
    case VOICE_MSG_WIFI_DISCONNECTED: {
        app_player_play(tone_player, app_tone_get_url(TONE_ID_2));
    } break;
    case VOICE_MSG_CLOUD_TTS_URL: {
        if (data == NULL) {
            LOGE("Invalid data");
        } else {
            LOGI("Ready to play tts url: %s", (char *)data);
            /* 将TTS播放移到独立任务，避免阻塞ebus线程 */
            /* app_player_core_play内部同步等待HTTP prepare最多5秒 */
            char *url_copy = lisa_mem_alloc(strlen((char *)data) + 1);
            if (url_copy) {
                strcpy(url_copy, (char *)data);
                BaseType_t ret = xTaskCreate(tts_play_task, "tts_play", 2048, url_copy, 5, NULL);
                if (ret != pdPASS) {
                    LOGE("Failed to create tts play task, fallback to sync play");
                    lisa_mem_free(url_copy);
                    app_player_play(tts_player, (char *)data);
                }
            } else {
                LOGE("Failed to alloc url copy, fallback to sync play");
                app_player_play(tts_player, (char *)data);
            }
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
        voice_player_set_music_user_paused(false);
        app_player_resume(music_player);
    } break;
    case VOICE_MSG_PLAY_CONTROL_PAUSE: {
        voice_player_set_music_user_paused(true);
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

/**
 * @brief 播放器事件回调
 */
static void tts_event_callback(app_player_t *player, app_player_event_t event, void *user_data)
{
    LOGI("tts player, event: %d", event);

    if (event == APP_PLAYER_EVENT_PLAYING) {
        voice_msg_pub(VOICE_MSG_PLAYER_TTS_PLAYING, NULL, 0);
    } else if (event == APP_PLAYER_EVENT_PAUSED) {
        voice_msg_pub(VOICE_MSG_PLAYER_TTS_PAUSED, NULL, 0);
    } else if (event == APP_PLAYER_EVENT_COMPLETED) {
        voice_msg_pub(VOICE_MSG_PLAYER_TTS_STOPED, NULL, 0);
    }

}


static void voice_alarm_trigger(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct service_alarm *alarm = (struct service_alarm *)data;
    if (alarm == NULL) {
        LOGE("voice_alarm_trigger, alarm is null");
        return;
    }

    LOGI("alarm trigered, timestamp: %llu, text: %s", alarm->timestamp, alarm->text);

    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL || app_datas->voice_cloud_connected == 0) {
        LOGI("voice_alarm_trigger, cloud is not connect, use local tone to play.");
        app_player_play(tone_player, app_tone_get_url(TONE_ID_6));
        return;
    }

    if (alarm->text[0] == 0) {
        LOGI("voice_alarm_trigger, alarm text len is 0, use local tone to play.");
        app_player_play(tone_player, app_tone_get_url(TONE_ID_6));
        return;
    }

    char *tts_text = lisa_mem_alloc(256);
    if (tts_text == NULL) {
        LOGW("voice_alarm_trigger, tts text malloc falid, use local tone to play.");
        app_player_play(tone_player, app_tone_get_url(TONE_ID_6));
        return;
    }

    snprintf(tts_text, 256, "你有一个 %s 的提醒, 请不要忘记哦!", alarm->text);
    voice_cloud_tts_synth(tts_text);
    lisa_mem_free(tts_text);
}

static void voice_player_mcp_chat_exit(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("voice_player_mcp_chat_exit, stop content player");
    voice_player_set_music_user_paused(true);
    app_player_stop(tts_player);
    app_player_stop(music_player);
}

void voice_player_ready(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LISA_LOGI(TAG, "voice_player_ready");
    voice_msg_sub(VOICE_MSG_WAKEUP_BUTTON_START, voice_player_play_msg, NULL);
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
    voice_msg_sub(VOICE_MSG_ALARM_TRIGGER, voice_alarm_trigger, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_MCP_CHAT_EXIT, voice_player_mcp_chat_exit, NULL);

    app_player_register_callback(tts_player, tts_event_callback, "TTS");
}

static int voice_player_init(void)
{
    LISA_LOGI(TAG, "voice_player_init");

    voice_msg_sub(VOICE_MSG_PLATFORM_READY, voice_player_ready, NULL);

    return 0;
}

SYS_INIT(voice_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
