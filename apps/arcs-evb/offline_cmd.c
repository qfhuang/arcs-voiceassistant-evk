#include <string.h>

#include "voice_msg.h"
#include "sys_init.h"
#include "service_led.h"
#include "tone.h"
#include "app_tone.h"
#include "app_player.h"
#define TAG "offline.cmd"
#include "lisa_log.h"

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

    char *cmd = (char *)data;
    
    extern app_player_t *tone_player;
    app_player_play(tone_player, app_tone_get_url(TONE_ID_12));

    if (strcmp(cmd, "kai deng") == 0 || strcmp(cmd, "\u5f00\u706f") == 0) {
        LISA_LOGI(TAG, "offline cmd matched: %s", cmd);
        service_led_on();
        return;
    }

    LISA_LOGI(TAG, "offline cmd ignored: %s", cmd);
}

static int offline_cmd_init(void)
{
    voice_msg_sub(VOICE_MSG_RECOGNIZED_OFFLINE_COMMAND, offline_cmd_msg, NULL);
    return 0;
}

SYS_INIT(offline_cmd_init, SYS_INIT_LEVEL_PRE_APPLICATION, 95);
