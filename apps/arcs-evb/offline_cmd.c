#include <string.h>

#include "pdk_msg.h"
#include "sys_init.h"
#include "service_led.h"
#include "tone.h"
#include "pdk_player_comm.h"
#include "ui/apps/llm/models/model_offline_intent_words.h"
#define TAG "offline.cmd"
#include "lisa_log.h"

static void offline_cmd_play_tone(int tone_id)
{
    player_cmd_t player_cmd = {
        .cmd = PLAYER_CMD_PLAY_TONE,
        .tone_id = tone_id,
    };

    if (pdk_player_send_cmd(&player_cmd) != 0) {
        LISA_LOGW(TAG, "offline cmd tone queue full, tone id: %d", tone_id);
    }
}

static void offline_cmd_msg(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    (void)unused;
    (void)msg_id;
    (void)len;
    (void)user_data;

    if (data == NULL) {
        LISA_LOGW(TAG, "offline cmd is null");
        return;
    }

    const char *cmd = NULL;
    if (len >= sizeof(pdk_msg_cloud_recognized_command_t)) {
        pdk_msg_cloud_recognized_command_t *cmd_data = (pdk_msg_cloud_recognized_command_t *)data;
        cmd = cmd_data->command;
    } else {
        cmd = (const char *)data;
    }

    if (cmd == NULL || cmd[0] == '\0') {
        LISA_LOGW(TAG, "offline cmd content is empty");
        return;
    }

    model_voice_offline_intent_t intent;
    int tone_id = -1;
    if (model_offline_intent_words_match(cmd, &intent, &tone_id)) {
        LISA_LOGI(TAG, "offline intent matched: %s, intent: %d, tone id: %d", cmd, (int)intent, tone_id);
        offline_cmd_play_tone(tone_id);
        return;
    }

    if (strcmp(cmd, "kai deng") == 0 || strcmp(cmd, "\u5f00\u706f") == 0) {
        LISA_LOGI(TAG, "offline cmd matched: %s", cmd);
        service_led_on();
        offline_cmd_play_tone(TONE_ID_3);
        return;
    }

    LISA_LOGI(TAG, "offline cmd ignored: %s", cmd);
}

static int offline_cmd_init(void)
{
    pdk_msg_sub(PDK_MSG_RECOGNIZED_OFFLINE_COMMAND, offline_cmd_msg, NULL);
    return 0;
}

SYS_INIT(offline_cmd_init, SYS_INIT_LEVEL_PRE_APPLICATION, 95);
