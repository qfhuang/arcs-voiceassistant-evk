#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "lisa_log.h"

#include "sys_init.h"
#include "voice_msg.h"

static uint32_t last_vad_recv_time = 0;

static void voice_vad_recv(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    last_vad_recv_time = xTaskGetTickCount();
}

static void voice_online_cmd_recv(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    uint32_t now = xTaskGetTickCount();
    LOGI("voice online cmd trace, cmd: %s, elapsed time: %d", (char *)data, now - last_vad_recv_time);
}

static int voice_online_cmd_trace_init(void)
{
    LOGI("voice_online_cmd_trace_init");

    voice_msg_sub(VOICE_MSG_CLOUD_RECOGNIZED_COMMAND, voice_online_cmd_recv, NULL);
    voice_msg_sub(VOICE_MSG_CLOUD_VAD, voice_vad_recv, NULL);

    return 0;
}

SYS_INIT(voice_online_cmd_trace_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
