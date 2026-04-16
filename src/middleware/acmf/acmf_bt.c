/**
 * Copyright (c) 2026, LISTENAI
 *
 * ACMF Bluetooth coordination layer.
 *
 * Manages BT profile state (A2DP / HFP) and BT sound card lifecycle.
 * card_bt reads the profile via acmf_bt_get_profile() during open.
 * bt_manager calls acmf_bt_register/unregister on connect/disconnect.
 */

#include "acmf_bt.h"
#include "acmf.h"
#include "bt_manager.h"

#define TAG "acmf_bt"
#include <lisa_log.h>

/* card_bt internal functions */
extern void acmf_card_bt_init(void);
extern acmf_card_t *acmf_card_bt_register(acmf_cap_t caps);

static int s_bt_profile = ACMF_BT_PROFILE_A2DP;
static acmf_card_t *s_bt_card = NULL;

/* ================================================================== */
/*  Profile management                                                 */
/* ================================================================== */

int acmf_bt_set_profile(int profile)
{
    if (profile != ACMF_BT_PROFILE_A2DP && profile != ACMF_BT_PROFILE_HFP) {
        return -1;
    }

    s_bt_profile = profile;
    LISA_LOGI(TAG, "profile set to %s",
              profile == ACMF_BT_PROFILE_HFP ? "HFP" : "A2DP");

    /* Update registered card caps so default proxy re-routes correctly.
     * HFP = bidirectional (INPUT|OUTPUT), A2DP = output only. */
    if (s_bt_card) {
        acmf_cap_t new_caps = (profile == ACMF_BT_PROFILE_HFP)
                                  ? (ACMF_CAP_INPUT | ACMF_CAP_OUTPUT)
                                  : ACMF_CAP_OUTPUT;
        acmf_card_update_caps(s_bt_card, new_caps);
    }

    return 0;
}

int acmf_bt_get_profile(void)
{
    return s_bt_profile;
}

/* ================================================================== */
/*  Dynamic lifecycle                                                  */
/* ================================================================== */

int acmf_bt_register(void)
{
    if (s_bt_card) {
        LISA_LOGW(TAG, "already registered");
        return 0;
    }

    acmf_card_bt_init();

    acmf_cap_t caps = (s_bt_profile == ACMF_BT_PROFILE_HFP)
                          ? (ACMF_CAP_INPUT | ACMF_CAP_OUTPUT)
                          : ACMF_CAP_OUTPUT;

    s_bt_card = acmf_card_bt_register(caps);
    if (!s_bt_card) {
        LISA_LOGE(TAG, "register failed");
        return -1;
    }

    LISA_LOGI(TAG, "registered (caps=0x%x)", caps);
    return 0;
}

int acmf_bt_unregister(void)
{
    if (!s_bt_card) {
        return 0;
    }

    int ret = acmf_card_unregister(s_bt_card);
    s_bt_card = NULL;

    LISA_LOGI(TAG, "unregistered");
    return ret;
}
