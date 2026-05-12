#include <string.h>

#include "sys_init.h"
#include "pdk_msg.h"
#include "app_datas.h"
#include "pdk_player_comm.h"

#include "tone.h"
#include "app_player.h"
#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "lisa_mem.h"
#include "service_alarm.h"

#define TAG "pdk_player"
#include "lisa_log.h"

// tts_event_callback 仍需要访问 tts_player（它是 app_player 回调，不在 ebus 上下文）
extern app_player_t *tts_player;

static int send_tone_cmd(int tone_id)
{
    player_cmd_t cmd = {.cmd = PLAYER_CMD_PLAY_TONE, .tone_id = tone_id};
    int ret = pdk_player_send_cmd(&cmd);
    if (ret != 0) {
        LOGW("tone cmd queue failed, tone id: %d", tone_id);
    }
    return ret;
}

static int get_wakeup_tone_id(void)
{
    static uint32_t s_wakeup_tone_seq;
    uint32_t seed = (uint32_t)xTaskGetTickCount() + s_wakeup_tone_seq++;

    return TONE_ID_0 + (seed % 3U);
}

void pdk_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    player_cmd_t cmd = {0};

    if (msg_id == PDK_MSG_WAKEUP_TIMEOUT) {
        LISA_LOGI(TAG, "wakeup timeout, play tone id: %d", TONE_ID_36);
        send_tone_cmd(TONE_ID_36);
        return;
    }

    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case PDK_MSG_WAKEUP_BUTTON_START: {
        if ((app_datas->pdk_work_mode & PDK_WORK_MODE_BUTTON_WAKEUP) == 0)
            return;
        if (!app_datas->can_wakeup)
            return;

        send_tone_cmd(get_wakeup_tone_id());
    } break;
    case PDK_MSG_WAKEUP_KEYWORD: {
        if ((app_datas->pdk_work_mode & PDK_WORK_MODE_VOICE_WAKEUP) == 0)
            return;
        if (!app_datas->can_wakeup)
            return;

        send_tone_cmd(get_wakeup_tone_id());
    } break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS:
        app_datas->auth_failed = 0;
        send_tone_cmd(TONE_ID_30);
        break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_FAILED:
        app_datas->auth_failed = 1;
        send_tone_cmd(TONE_ID_34);
        break;
    case PDK_MSG_WIFI_DISCONNECTED:
        send_tone_cmd(TONE_ID_32);
        break;
    case PDK_MSG_CLOUD_TTS_URL: {
        if (data == NULL) {
            LOGE("Invalid data");
        } else {
            LOGI("Ready to play tts url: %s", (char *)data);
            cmd.cmd = PLAYER_CMD_PLAY_TTS;
            int ret = snprintf(cmd.tts_url, sizeof(cmd.tts_url), "%s", (char *)data);
            if (ret >= sizeof(cmd.tts_url)) {
                LOGW("TTS URL truncated: %d bytes", ret);
            }
            pdk_player_send_cmd(&cmd);
        }
    } break;
    default:
        break;
    }
}

static void pdk_player_audio_item(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct pdk_msg_audio_items *items = (struct pdk_msg_audio_items *)data;
    if (items == NULL) {
        LOGE("Invalid data");
        return;
    }

    if (items->cnt == 0 || items->cnt > MAX_PLAYLIST_SIZE) {
        LOGE("Invalid cnt: %u (max %d)", items->cnt, MAX_PLAYLIST_SIZE);
        return;
    }

    // 动态分配 items 副本，由 player task 释放
    size_t items_size = items->cnt * sizeof(struct pdk_msg_audio_item);
    struct pdk_msg_audio_item *items_copy = lisa_mem_alloc(items_size);
    if (items_copy == NULL) {
        LOGE("Failed to alloc playlist items copy");
        return;
    }
    memcpy(items_copy, items->items, items_size);

    player_cmd_t cmd = {0};
    cmd.cmd = PLAYER_CMD_PLAY_ARRAY;
    cmd.playlist.items = items_copy;
    cmd.playlist.count = items->cnt;

    if (pdk_player_send_cmd(&cmd) != 0) {
        lisa_mem_free(items_copy);
    }
}

static void pdk_player_play_control(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    player_cmd_type_t cmd_type;

    switch (msg_id) {
    case PDK_MSG_PLAY_CONTROL_PLAY:     cmd_type = PLAYER_CMD_MUSIC_RESUME; break;
    case PDK_MSG_PLAY_CONTROL_PAUSE:    cmd_type = PLAYER_CMD_MUSIC_PAUSE;  break;
    case PDK_MSG_PLAY_CONTROL_NEXT:     cmd_type = PLAYER_CMD_MUSIC_NEXT;   break;
    case PDK_MSG_PLAY_CONTROL_PREVIOUS: cmd_type = PLAYER_CMD_MUSIC_PREV;   break;
    case PDK_MSG_PLAY_CONTROL_REPLAY:   cmd_type = PLAYER_CMD_MUSIC_REPLAY; break;
    default:
        return;
    }

    player_cmd_t cmd = {.cmd = cmd_type};
    pdk_player_send_cmd(&cmd);
}

/**
 * @brief 播放器事件回调（app_player 回调，不在 ebus 上下文，保持不变）
 */
static void tts_event_callback(app_player_t *player, app_player_event_t event, void *user_data)
{
    LOGI("tts player, event: %d", event);

    if (event == APP_PLAYER_EVENT_PLAYING) {
        pdk_msg_pub(PDK_MSG_PLAYER_TTS_PLAYING, NULL, 0);
    } else if (event == APP_PLAYER_EVENT_PAUSED) {
        pdk_msg_pub(PDK_MSG_PLAYER_TTS_PAUSED, NULL, 0);
    } else if (event == APP_PLAYER_EVENT_COMPLETED) {
        pdk_msg_pub(PDK_MSG_PLAYER_TTS_STOPED, NULL, 0);
    }
}


static void pdk_alarm_trigger(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct service_alarm *alarm = (struct service_alarm *)data;
    if (alarm == NULL) {
        LOGE("pdk_alarm_trigger, alarm is null");
        return;
    }

    LOGI("alarm trigered, timestamp: %llu, text: %s", alarm->timestamp, alarm->text);

    struct app_datas *app_datas = get_app_datas();
    if (app_datas == NULL || app_datas->pdk_cloud_connected == 0) {
        LOGI("cloud not connected, falling back to local tone");
        goto play_tone;
    }

    if (alarm->text[0] == '\0') {
        LOGI("alarm text empty, falling back to local tone");
        goto play_tone;
    }

    char *tts_text = lisa_mem_alloc(256);
    if (tts_text == NULL) {
        LOGW("tts text alloc failed, falling back to local tone");
        goto play_tone;
    }

    snprintf(tts_text, 256, "你有一个 %s 的提醒, 请不要忘记哦!", alarm->text);
    pdk_cloud_tts_synth(tts_text);
    lisa_mem_free(tts_text);
    return;

play_tone:
    send_tone_cmd(TONE_ID_33);
}

static void pdk_player_mcp_chat_exit(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LOGI("pdk_player_mcp_chat_exit, stop content player");
    player_cmd_t stop_tts = {.cmd = PLAYER_CMD_STOP_TTS};
    player_cmd_t stop_music = {.cmd = PLAYER_CMD_STOP_MUSIC};
    pdk_player_send_cmd(&stop_tts);
    pdk_player_send_cmd(&stop_music);
}

void pdk_player_ready(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    LISA_LOGI(TAG, "pdk_player_ready");
    pdk_msg_sub(PDK_MSG_WAKEUP_BUTTON_START, pdk_player_play_msg, NULL);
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
    pdk_msg_sub(PDK_MSG_ALARM_TRIGGER, pdk_alarm_trigger, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_MCP_CHAT_EXIT, pdk_player_mcp_chat_exit, NULL);

    app_player_register_callback(tts_player, tts_event_callback, "TTS");
}

static int pdk_player_init(void)
{
    LISA_LOGI(TAG, "pdk_player_init");

    pdk_msg_sub(PDK_MSG_WAKEUP_TIMEOUT, pdk_player_play_msg, NULL);
    pdk_msg_sub(PDK_MSG_PLATFORM_READY, pdk_player_ready, NULL);

    return 0;
}

SYS_INIT(pdk_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
