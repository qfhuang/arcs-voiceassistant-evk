#ifndef ACMF_BT_H
#define ACMF_BT_H

enum {
    ACMF_BT_PROFILE_A2DP = 0,
    ACMF_BT_PROFILE_HFP = 1,
};

/* Profile management */
int acmf_bt_set_profile(int profile);
int acmf_bt_get_profile(void);

/* Dynamic lifecycle — call from bt_manager on connect/disconnect */
int acmf_bt_register(void);
int acmf_bt_unregister(void);

#endif /* ACMF_BT_H */
