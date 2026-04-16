#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "lisa_log.h"

#include "sys_init.h"
#include "pdk_msg.h"

static uint32_t last_vad_recv_time = 0;

static void pdk_vad_recv(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    last_vad_recv_time = xTaskGetTickCount();
}

static void pdk_online_cmd_recv(void *unused, uint32_t msg_id, void *data, uint32_t len, void *user_data)
{
    pdk_msg_cloud_recognized_command_t *msg_cmd = (pdk_msg_cloud_recognized_command_t *)data;
    uint32_t now = xTaskGetTickCount();
    LOGI("voice online cmd trace, cmd: %s, context id: %s, elapsed time: %d", msg_cmd->command, msg_cmd->context.id, now - last_vad_recv_time);
}

static int pdk_online_cmd_trace_init(void)
{
    LOGI("pdk_online_cmd_trace_init");

    pdk_msg_sub(PDK_MSG_CLOUD_RECOGNIZED_COMMAND, pdk_online_cmd_recv, NULL);
    pdk_msg_sub(PDK_MSG_CLOUD_VAD, pdk_vad_recv, NULL);

    return 0;
}

SYS_INIT(pdk_online_cmd_trace_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
