#include <string.h>

#include "sys_init.h"
#include "voice_msg.h"
#include "app_datas.h"
#include "app_player.h"
#include "voice_cloud.h"

#include "tone.h"
#include "player_mgr.h"

#include "FreeRTOS.h"
#include "task.h"

#define TAG "platform"
#include "lisa_log.h"

static bool s_network_reconnect_pending = false;
static bool s_network_disconnect_tone_played = false; /* 是否播放过断网提示音 */
static bool s_tts_playing = false;

static void voice_player_play_session_finish_tone(void)
{
    uint32_t audio_idx = xTaskGetTickCount() % 4;

    if (audio_idx == 0) {
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_118), 0);
    } else if (audio_idx == 1) {
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_119), 0);
    } else if (audio_idx == 2) {
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_120), 0);
    } else {
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_121), 0);
    }
}

static void voice_player_on_tts_status(int player_id, uint16_t status, void *arg)
{
    (void)player_id;
    (void)arg;

    if (status == APP_PLAYER_PREPARING || status == PLAYER_EVT_PLAYING) {
        s_tts_playing = true;
    } else {
        s_tts_playing = false;
    }

    LOGI("tts playing: %d", s_tts_playing);
}

void voice_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{

    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case VOICE_MSG_WAKEUP_KEYWORD: {

        uint32_t audio_idx = xTaskGetTickCount() % 4;
        if(audio_idx == 0){
            player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_0), 0);
        }
        else if (audio_idx == 1) {
            player_mgr_play(AIP, app_tone_get_url(TONE_ID_122), 0);
        } else if(audio_idx == 2){
            player_mgr_play(AIP, app_tone_get_url(TONE_ID_123), 0);
        }
        else {
            player_mgr_play(AIP, app_tone_get_url(TONE_ID_124), 0);
        }
      
    } break;
    case VOICE_MSG_CLOUD_CLOUD_AUTH_SUCCESS: {
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_1), 0);
    } break;
    case VOICE_MSG_CLOUD_CLOUD_AUTH_FAILED: {
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_2), 0);
    } break;
    case VOICE_MSG_WIFI_DISCONNECTED: {
        s_network_reconnect_pending = true;
        if (voice_cloud_is_chatting()) {
            s_network_disconnect_tone_played = true;
            player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_2), 0);
        }
    } break;
    case VOICE_MSG_SYSTEM_NETWORK_PROBE_FAIL: {
        if (!s_network_reconnect_pending) {
            s_network_reconnect_pending = true;
            if (voice_cloud_is_chatting()) {
                s_network_disconnect_tone_played = true;
                player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_2), 0);
            }
        }
    } break;
    case VOICE_MSG_SYSTEM_NETWORK_PROBE_SUCCESS: {
        if (s_network_reconnect_pending) {
            s_network_reconnect_pending = false;
            if (s_network_disconnect_tone_played) {
                s_network_disconnect_tone_played = false;
                player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_1), 0);
            }
        }
    } break;
    case VOICE_MSG_CLOUD_TTS_URL: {
        if (data == NULL) {
            LOGE("Invalid data");
        } else {
            LOGI("Ready to play tts url: %s", (char *)data);
            s_tts_playing = true;
            player_mgr_play(TTS, (char *)data, 0);
        }
    } break;
    case VOICE_MSG_CLOUD_SESSION_FINISHED: {
        LOGI("voice player deal session finished, tts is playing: %d", s_tts_playing);
        if (!s_tts_playing) {
            voice_player_play_session_finish_tone();
        }
    } break;
    case VOICE_MSG_CLOUD_CHAT_INTERRUPTED: {
        LOGI("voice player deal cloud chat interrupted during online session");
        player_mgr_play(LOCAL, app_tone_get_url(TONE_ID_5), 0);
    } break;
    case VOICE_MSG_RECOGNIZED_SESSION_FINISH: {
        voice_player_play_session_finish_tone();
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

    audio_out_t *list = (audio_out_t *)lisa_mem_calloc(items->cnt, sizeof(audio_out_t));
    if (list == NULL) {
        LOGE("Failed to allocate memory");
        return;
    }

    for (int i = 0; i < items->cnt; i++) {
        if (voice_msg_audio_item_is_url(&items->items[i])) {
            strncpy(list[i].m_url, items->items[i].url, sizeof(list[i].m_url) - 1);
        } else {
            strncpy(list[i].mid, items->items[i].id, sizeof(list[i].mid) - 1);
        }
        strncpy(list[i].m_name, items->items[i].name, sizeof(list[i].m_name) - 1);
    }

    player_mgr_play_array(CONTENT, list, items->cnt);

    lisa_mem_free(list);
}

static void voice_player_play_control(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    switch (msg_id) {
    case VOICE_MSG_PLAY_CONTROL_PLAY: {
        player_mgr_resume(CONTENT);
    } break;
    case VOICE_MSG_PLAY_CONTROL_PAUSE: {
        player_mgr_pause(CONTENT);
    } break;
    case VOICE_MSG_PLAY_CONTROL_NEXT: {
        player_mgr_play_next(CONTENT);
    } break;
    case VOICE_MSG_PLAY_CONTROL_PREVIOUS: {
        player_mgr_play_prev(CONTENT);
    } break;
    case VOICE_MSG_PLAY_CONTROL_REPLAY: {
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
    voice_msg_sub(VOICE_MSG_SYSTEM_NETWORK_PROBE_FAIL, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_SYSTEM_NETWORK_PROBE_SUCCESS, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_TTS_URL, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_AUDIO_ITEM, voice_player_audio_item, NULL);

    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_PLAY, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_PAUSE, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_NEXT, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_PREVIOUS, voice_player_play_control, NULL);
    voice_msg_sub(VOICE_MSG_PLAY_CONTROL_REPLAY, voice_player_play_control, NULL);

    voice_msg_sub(VOICE_MSG_RECOGNIZED_SESSION_FINISH, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_SESSION_FINISHED, voice_player_play_msg, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_CHAT_INTERRUPTED, voice_player_play_msg, NULL);
    player_mgr_register_status_cb(TTS, voice_player_on_tts_status, NULL);
    
}

static int voice_player_init(void)
{
    LISA_LOGI(TAG, "voice_player_init");

    voice_msg_sub(VOICE_MSG_PLATFORM_READY, voice_player_ready, NULL);

    return 0;
}

SYS_INIT(voice_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
