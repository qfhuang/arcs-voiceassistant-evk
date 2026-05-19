#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "kv_user.h"
#include "lisa_ble_api.h"
#include "lisa_kv.h"
#include "netcfg_ble.h"

#define BLE_AUTH_INFO_PRODUCT_ID_FALLBACK "00000000-0000-0000-0000-000000000000"
#define BLE_AUTH_INFO_DEVICE_ID_FALLBACK  "0000000000000000"

#if defined(CONFIG_CLOUD_PRODUCT_ID_DEFAULT)
#define BLE_AUTH_INFO_DEFAULT_PRODUCT_ID CONFIG_CLOUD_PRODUCT_ID_DEFAULT
#else
#define BLE_AUTH_INFO_DEFAULT_PRODUCT_ID BLE_AUTH_INFO_PRODUCT_ID_FALLBACK
#endif

static uint16_t evb_ble_auth_info_reply(uint8_t conidx)
{
    char product_id[64];
    char device_id[32];
    char auth_info[256];
    char *pid = NULL;
    char *did = NULL;
    uint32_t *id_1 = (uint32_t *)0x48600208;
    uint32_t *id_2 = (uint32_t *)0x4860020c;
    uint8_t id_buffer[8];

    memset(product_id, 0, sizeof(product_id));
    memset(device_id, 0, sizeof(device_id));
    memset(auth_info, 0, sizeof(auth_info));

    if (lisa_kv_get_string(KV_KEY_USER_PID, &pid) == 0 && pid != NULL && pid[0] != '\0') {
        snprintf(product_id, sizeof(product_id), "%s", pid);
        lisa_kv_free(pid);
    } else {
        if (pid != NULL)
            lisa_kv_free(pid);
        snprintf(product_id, sizeof(product_id), "%s", BLE_AUTH_INFO_DEFAULT_PRODUCT_ID);
    }

    if (lisa_kv_get_string(KV_KEY_USER_DEVICE_ID, &did) == 0 && did != NULL && did[0] != '\0') {
        snprintf(device_id, sizeof(device_id), "%s", did);
        lisa_kv_free(did);
    } else {
        if (did != NULL)
            lisa_kv_free(did);

        if (*id_1 == 0 && *id_2 == 0) {
            snprintf(device_id, sizeof(device_id), "%s", BLE_AUTH_INFO_DEVICE_ID_FALLBACK);
        } else {
            memcpy(id_buffer, id_1, sizeof(uint32_t));
            memcpy(id_buffer + 4, id_2, sizeof(uint32_t));
            snprintf(device_id, sizeof(device_id), "%02x%02x%02x%02x%02x%02x%02x%02x",
                     id_buffer[0], id_buffer[1], id_buffer[2], id_buffer[3],
                     id_buffer[4], id_buffer[5], id_buffer[6], id_buffer[7]);
        }
    }

    snprintf(auth_info, sizeof(auth_info),
             "{\"code\":0,\"product_id\":\"%s\",\"device_id\":\"%s\"}",
             product_id, device_id);
    return (uint16_t)lisa_ble_netcfg_send_custom_data(conidx, strlen(auth_info), (uint8_t *)auth_info);
}

static uint16_t evb_ble_custom_op_handler(uint8_t conidx, uint16_t op)
{
    if (op != NETCFG_BLE_AUTH_INFO)
        return NETCFG_BLE_ERR;

    return evb_ble_auth_info_reply(conidx);
}

void evb_ble_auth_info_init(void)
{
    lisa_ble_netcfg_set_custom_op_handler(evb_ble_custom_op_handler);
}
