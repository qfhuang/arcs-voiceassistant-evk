#include <string.h>

#include "sys_init.h"
#include "pdk_msg.h"
#include "app_datas.h"
#include "pdk_player_comm.h"

#include "tone.h"
#include "app_player.h"
#include "lisa_mem.h"
#include <stdio.h>

#include "FreeRTOS.h"
#include "task.h"

#define TAG "platform"
#include "lisa_log.h"

static void send_tone_cmd(int tone_id)
{
    player_cmd_t cmd = {.cmd = PLAYER_CMD_PLAY_TONE, .tone_id = tone_id};
    pdk_player_send_cmd(&cmd);
}

static int pick_random_tone(const int *tones, int count)
{
    return tones[xTaskGetTickCount() % count];
}

void pdk_player_play_msg(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    struct app_datas *app_datas = get_app_datas();

    if (app_datas == NULL) {
        LOGW("Invalid app_datas");
        return;
    }
    switch (msg_id) {
    case PDK_MSG_WAKEUP_KEYWORD: {
        static const int wakeup_tones[] = {TONE_ID_0, TONE_ID_122, TONE_ID_123, TONE_ID_124};
        send_tone_cmd(pick_random_tone(wakeup_tones, 4));
    } break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_SUCCESS:
        send_tone_cmd(TONE_ID_1);
        break;
    case PDK_MSG_CLOUD_CLOUD_AUTH_FAILED:
    case PDK_MSG_WIFI_DISCONNECTED:
        send_tone_cmd(TONE_ID_2);
        break;
    case PDK_MSG_CLOUD_TTS_URL: {
        if (data == NULL) {
            LOGE("Invalid data");
        } else {
            LOGI("Ready to play tts url: %s", (char *)data);
            player_cmd_t cmd = {.cmd = PLAYER_CMD_PLAY_TTS};
            int ret = snprintf(cmd.tts_url, sizeof(cmd.tts_url), "%s", (char *)data);
            if (ret >= sizeof(cmd.tts_url)) {
                LOGW("TTS URL truncated: %d bytes", ret);
            }
            pdk_player_send_cmd(&cmd);
        }
    } break;
    case PDK_MSG_BLE_CONNECT_DONE:
        send_tone_cmd(TONE_ID_10);
        break;
    case PDK_MSG_RECOGNIZED_SESSION_FINISH: {
        static const int finish_tones[] = {TONE_ID_118, TONE_ID_119, TONE_ID_120, TONE_ID_121};
        send_tone_cmd(pick_random_tone(finish_tones, 4));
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

void pdk_player_ready(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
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

    pdk_msg_sub(PDK_MSG_RECOGNIZED_SESSION_FINISH, pdk_player_play_msg, NULL);
}

static int pdk_player_init(void)
{
    LISA_LOGI(TAG, "pdk_player_init");

    pdk_msg_sub(PDK_MSG_PLATFORM_READY, pdk_player_ready, NULL);

    return 0;
}

SYS_INIT(pdk_player_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
