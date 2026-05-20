#include <stdint.h>
#include <stddef.h>

#include "ble_adv_data.h"

/*
 * The phone provisioning app filters devices by their advertising payload.
 * Keep this exactly aligned with the working wifi_ble_netcfg sample first;
 * avoid adding scan response data or a 31-byte ADV payload until verified.
 */
static const uint8_t s_ble_netcfg_adv_data[] = {
    BLE_AD_MFG_DATA(18,
        0xab, 0x0a, 0xa1, 0xdc, 0xa8, 0x76, 0x83, 0x65,
        0x73, 0x83, 0x72, 0x65, 0x82, 0x67, 0x83, 0x68,
        0x00, 0x78),
    BLE_AD_COMPLETE_NAME(4, 'A', 'R', 'C', 'S'),
};

const uint8_t *lisa_bt_get_adv_data(uint8_t *len)
{
    if (len != NULL) {
        *len = sizeof(s_ble_netcfg_adv_data);
    }

    return s_ble_netcfg_adv_data;
}
