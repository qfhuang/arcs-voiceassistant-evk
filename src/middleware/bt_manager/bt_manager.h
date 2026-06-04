#ifndef __BT_MANAGER_H__
#define __BT_MANAGER_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 蓝牙连接状态 (matches +BTSTATE URC) */
enum bt_conn_state {
    BT_STATE_DISCONNECTED = 0,
    BT_STATE_CONNECTING = 1,
    BT_STATE_CONNECTED = 2,
    BT_STATE_CONNECT_FAILED = 3,
};

/* 断连原因 */
enum bt_disconn_reason {
    BT_REASON_LOCAL = 0,
    BT_REASON_REMOTE = 1,
    BT_REASON_TIMEOUT = 2,
    BT_REASON_LINK_LOSS = 3,
};

/* 播放状态 */
enum bt_play_state {
    BT_PLAY_STOP = 0,
    BT_PLAY_PLAYING = 1,
    BT_PLAY_PAUSED = 2,
};

/* Profile 类型 */
enum bt_manager_profile {
    BT_MANAGER_PROFILE_A2DP = 0,
    BT_MANAGER_PROFILE_HFP = 1,
    BT_MANAGER_PROFILE_ALL = 2,
};

/* 耳机事件 */
enum bt_headset_event {
    BT_EVT_PLAY_PAUSE = 0,
    BT_EVT_NEXT = 1,
    BT_EVT_PREV = 2,
    BT_EVT_VOL_UP = 3,
    BT_EVT_VOL_DOWN = 4,
};

/* 已连接设备信息 */
typedef struct {
    char name[64];
    char addr[18]; /* "XX:XX:XX:XX:XX:XX" */
    int type;      /* 0=未知, 1=耳机, 2=音箱, 3=其他音频 */
    int battery;   /* 0-100, -1=不支持 */
} bt_device_info_t;

/* 扫描结果 */
typedef struct {
    int index;
    char name[64];
    char addr[18]; /* "XX:XX:XX:XX:XX:XX" */
    int rssi;
    int type;      /* 固定为1(耳机) */
} bt_scan_result_t;

/* 已保存的配对/回连设备信息 */
typedef struct {
    char name[64];
    char addr[18]; /* "XX:XX:XX:XX:XX:XX" */
} bt_paired_device_info_t;

/* A2DP/HFP profile 连接状态。1=已连接/当前可用，0=未连接/不可用 */
typedef struct {
    int a2dp;
    int hfp;
} bt_profile_state_t;

/* A2DP/HFP profile 支持能力 + 当前连接状态。
 * support: -1=未完成协商, 0=协商失败/不支持, 1=协商成功/支持 */
typedef struct {
    int a2dp_support;
    int hfp_support;
    int a2dp_state;
    int hfp_state;
} bt_profile_info_t;

/* 回调类型 */
typedef void (*bt_scan_result_cb_t)(const bt_scan_result_t *result);
typedef void (*bt_scan_done_cb_t)(int count);
typedef void (*bt_state_change_cb_t)(int state, const char *addr, const char *name, int reason);
typedef void (*bt_event_cb_t)(int event);
typedef void (*bt_profile_state_change_cb_t)(const bt_profile_state_t *state,
                                             int changed_profile);

typedef struct {
    bt_scan_result_cb_t on_scan_result;
    bt_scan_done_cb_t on_scan_done;
    bt_state_change_cb_t on_state_change;
    bt_event_cb_t on_event;
    bt_profile_state_change_cb_t on_profile_state_change;
} bt_manager_callbacks_t;

int bt_manager_init(const bt_manager_callbacks_t *cbs);
int bt_manager_scan_start(int timeout_sec);
int bt_manager_scan_stop(void);
int bt_manager_connect(const char *mac_addr);
int bt_manager_connect_direct(const char *mac_addr);
int bt_manager_disconnect(void);
int bt_manager_get_connected_info(bt_device_info_t *info);
bool bt_manager_is_connected(void);
int bt_manager_delete_paired(const char *mac_addr);
int bt_manager_delete_all_paired(void);
int bt_manager_get_paired_count(void);
int bt_manager_get_paired_info(int index, bt_paired_device_info_t *info);
int bt_manager_set_reconnect_device_count(int count);
int bt_manager_get_reconnect_device_count(void);
int bt_manager_set_reconnect_timeout_s(int timeout_s);
int bt_manager_get_reconnect_timeout_s(void);
int bt_manager_set_reconnect_enable(bool enable);
bool bt_manager_get_reconnect_enable(void);
int bt_manager_set_auto_connect(bool enable);
bool bt_manager_get_auto_connect(void);
bool bt_manager_get_mic_support(void);
int bt_manager_get_profile_state(bt_profile_state_t *state);
int bt_manager_get_profile_info(bt_profile_info_t *info);
/* 播放状态跟踪（仅状态 + ebus 通知，音频由 ACMF 管理） */
int bt_manager_set_play_state(int state);
int bt_manager_get_play_state(void);

#ifdef __cplusplus
}
#endif

#endif /* __BT_MANAGER_H__ */
