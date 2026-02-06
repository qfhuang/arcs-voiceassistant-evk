/**
 ****************************************************************************************
 *
 * @file bt_ble_if.h
 *
 * @brief Header file - BT STACK INTERFACE.
 *
 * Copyright (C) ListenAI 2020-2099
 *
 *
 ****************************************************************************************
 */

#ifndef BT_BLE_IF_H_
#define BT_BLE_IF_H_

/*
 * INCLUDE FILES
 ****************************************************************************************
 */
//#include "os_task_init.h"
/*
 * DEFINES
 ****************************************************************************************
 */
#define BLE_VOICE_SIMULATOR  (0)

typedef struct ble_gen_adv
{
    /// user adv data length, if 0, use adv gen data.
    uint8_t  user_data_len;
    /// user adv data.
    uint8_t  *user_data;
    /// scan rsp data length.
    uint8_t  rsp_data_len;
    /// scan rsp data.
    uint8_t  *rsp_data;
}ble_gen_adv_t;

typedef struct ble_dir_adv
{
    uint8_t  peer_addr[6];
}ble_dir_adv_t;

typedef struct ble_adv_cfg
{
    /// adv number,max BLE_ACTIVITY_ADV_MAX.
    uint8_t  adv_id;
    /// adv type, @see enum gapm_adv_type.
    uint8_t  adv_type;
    /// adv discover mode, @see enum gapm_adv_disc_mode.
    uint8_t  disc_mode;
    /// adv flags, @see enum gap_adv_filter_policy.
    uint8_t  adv_filter;
    /// adv flags, @see enum gapm_adv_flag.
    uint16_t flags;
    /// min interval,1:625us,Must be greater than 20ms.
    uint16_t intv_min;
    /// max interval,1:625us,Must be greater than 20ms.
    uint16_t intv_max;

    union
    {
        ble_gen_adv_t gen_adv;
        ble_dir_adv_t dir_adv;
    } adv_param;

} ble_adv_cfg_t;

/*
 * ENUMERATIONS
 ****************************************************************************************
 */


/*
 * GLOBAL VARIABLE DECLARATIONS
 ****************************************************************************************
 */


/// @} BT STACK
#endif // BT_BLE_IF_H_
