#include "stdint.h"
#include "stddef.h"

#include "lisa_log.h"
#include "pdk_msg.h"
#include "sys_init.h"

#include "app_datas.h"

#define TAG "voice.app.net"

static void pdk_network_ip_ready(void *unused, uint32_t evt, void *data, uint32_t len, void *user_data)
{
    LOGI("pdk_network_ip_ready, evt=0x%x", evt);
    struct app_datas *app_datas = get_app_datas();
    assert(app_datas != NULL);

    /* Historical field name; for 4G ECM it also means generic network IP is ready. */
    app_datas->wifi_connected = 1;

#if CONFIG_LISA_SNTP
    network_probe_start();
#endif
}

static void pdk_wifi_disconnected(void *unused, uint32_t evt, void *data, uint32_t len, void *user_data)
{
    LOGI("pdk_wifi_disconnected");
    struct app_datas *app_datas = get_app_datas();
    assert(app_datas != NULL);

    app_datas->wifi_connected = 0;
    app_datas->network_connected = 0;
}

int pdk_wifi_evt_init(void)
{
    LOGI("pdk_wifi_evt_init");

    pdk_msg_sub(PDK_MSG_WIFI_IP_GOT, pdk_network_ip_ready, NULL);
    pdk_msg_sub(PDK_MSG_SYSTEM_NETWORK_IP_READY, pdk_network_ip_ready, NULL);
    pdk_msg_sub(PDK_MSG_WIFI_DISCONNECTED, pdk_wifi_disconnected, NULL);
    pdk_msg_sub(PDK_MSG_SYSTEM_NETWORK_DISCONNECTED, pdk_wifi_disconnected, NULL);

    return 0;
}

SYS_INIT(pdk_wifi_evt_init, SYS_INIT_LEVEL_PRE_APPLICATION, 50);
