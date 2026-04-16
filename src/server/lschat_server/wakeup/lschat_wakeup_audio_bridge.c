#include "lschat_wakeup_audio_bridge.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pdk_cloud.h"
#include "wakeup_service.h"

static bool s_registered = false;

static void lschat_wakeup_audio_bridge_forward(const void *data, int len)
{
    if (data == NULL || len <= 0) {
        return;
    }

    pdk_cloud_chat_send_audio((uint8_t *)data, len);
}

static struct wakeup_service_audio_out_node s_audio_out_node = {
    .cb = lschat_wakeup_audio_bridge_forward,
};

int lschat_wakeup_audio_bridge_init(void)
{
    int ret;

    if (s_registered) {
        return 0;
    }

    ret = wakeup_service_audio_out_cb_register(&s_audio_out_node);
    if (ret == 0) {
        s_registered = true;
    }
    return ret;
}

int lschat_wakeup_audio_bridge_deinit(void)
{
    int ret;

    if (!s_registered) {
        return 0;
    }

    ret = wakeup_service_audio_out_cb_unregister(&s_audio_out_node);
    if (ret == 0) {
        s_registered = false;
    }
    return ret;
}
