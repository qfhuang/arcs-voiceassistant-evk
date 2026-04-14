#include <stdio.h>
#include <string.h>

#include "bt_manager.h"
#include "pdk_msg.h"
#include "lisa_bluetooth.h"
#include "bt_avrcp.h"
#include "lisa_kv.h"

#if CONFIG_ACMF_CARD_BT
#include "acmf_bt.h"
#include "workqueue.h"
#endif

#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"

#define TAG "bt_mgr"
#include "lisa_log.h"

/* ======== Extern SDK functions not in public headers ======== */
extern uint8_t app_bt_conn(gap_bdaddr_t addr, uint8_t type, uint16_t clk_off,
                           uint8_t page_scan_rep_mode);
extern uint8_t app_bt_disconnect(uint8_t conidx, uint8_t reason);
extern uint8_t app_bt_inq_stop(void);
extern int bt_vintf_init(void);

/* ======== KV Keys ======== */
#define KV_BT_AUTO_CONNECT "bt_auto_connect"
#define KV_BT_LAST_ADDR    "bt_last_addr"
#define KV_BT_LAST_NAME    "bt_last_name"

/* ======== State ======== */
static bt_manager_callbacks_t s_cbs = {0};
static int s_conn_state = BT_STATE_DISCONNECTED;
static bt_device_info_t s_connected_dev = {0};
static int s_play_state = BT_PLAY_STOP;
static bool s_auto_connect = false;
static int s_scan_count = 0;
static uint8_t s_conidx = 0xFF; /* 无效连接索引 */
static bool s_initialized = false;
static TimerHandle_t s_scan_timer = NULL;
static bool s_has_a2dp = false;
static bool s_has_hfp = false;

#if CONFIG_ACMF_CARD_BT
static workqueue_t *s_acmf_wq = NULL;

static void acmf_bt_register_work(void *param)
{
    (void)param;
    acmf_bt_register();
}

static void acmf_bt_unregister_work(void *param)
{
    (void)param;
    acmf_bt_unregister();
}

static void acmf_bt_set_profile_work(void *param)
{
    int profile = (int)(intptr_t)param;
    acmf_bt_set_profile(profile);
}
#endif

/* ======== Address helpers ======== */

static void addr_bytes_to_str(const uint8_t addr[6], char *out)
{
    snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
             addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
}

static int addr_str_to_bytes(const char *str, uint8_t out[6])
{
    unsigned int a[6];
    if (sscanf(str, "%02X:%02X:%02X:%02X:%02X:%02X",
               &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 6) {
        return -1;
    }
    for (int i = 0; i < 6; i++) {
        out[i] = (uint8_t)a[i];
    }
    return 0;
}

/* ======== Scan timer callback ======== */

static void scan_timer_cb(TimerHandle_t timer)
{
    LISA_LOGI(TAG, "Scan timeout, stopping");
    app_bt_inq_stop();

    if (s_cbs.on_scan_done) {
        s_cbs.on_scan_done(s_scan_count);
    }
    pdk_msg_pub(PDK_MSG_BT_SCAN_DONE, &s_scan_count, sizeof(s_scan_count));
}

/* ======== Discovery callback ======== */

static void on_discovery(const lisa_bt_discovery_info_t *info)
{
    if (!info) {
        return;
    }

    bt_scan_result_t result = {0};
    result.index = s_scan_count++;
    result.rssi = info->rssi;
    result.type = 1; /* 固定耳机类型 */

    if (info->name_len > 0) {
        int len = info->name_len < (int)sizeof(result.name) - 1 ? info->name_len : (int)sizeof(result.name) - 1;
        memcpy(result.name, info->name, len);
        result.name[len] = '\0';
    }

    addr_bytes_to_str(info->addr.addr, result.addr);

    LISA_LOGI(TAG, "Discovered[%d]: %s %s rssi=%d", result.index, result.name, result.addr, result.rssi);

    if (s_cbs.on_scan_result) {
        s_cbs.on_scan_result(&result);
    }
    pdk_msg_pub(PDK_MSG_BT_SCAN_RESULT, &result, sizeof(result));
}

/* ======== Connection callbacks ======== */

static void on_bt_connected(uint8_t conidx, uint16_t conhdl, const gap_bdaddr_t *peer_addr)
{
    s_conidx = conidx;
    s_conn_state = BT_STATE_CONNECTED;

    addr_bytes_to_str(peer_addr->addr, s_connected_dev.addr);
    s_connected_dev.type = 1;
    s_connected_dev.battery = -1;

    /* 尝试从扫描列表获取设备名 */
    const lisa_bt_discovery_info_t *list = NULL;
    uint8_t count = 0;
    lisa_bluetooth_get_discovered_devices(&list, &count);
    for (int i = 0; i < count; i++) {
        if (memcmp(list[i].addr.addr, peer_addr->addr, 6) == 0 && list[i].name_len > 0) {
            int len = list[i].name_len < (int)sizeof(s_connected_dev.name) - 1
                          ? list[i].name_len
                          : (int)sizeof(s_connected_dev.name) - 1;
            memcpy(s_connected_dev.name, list[i].name, len);
            s_connected_dev.name[len] = '\0';
            break;
        }
    }

    LISA_LOGI(TAG, "Connected: %s [%s]", s_connected_dev.name, s_connected_dev.addr);

    /* 保存配对信息到 KV */
    lisa_kv_set_string(KV_BT_LAST_ADDR, s_connected_dev.addr);
    if (s_connected_dev.name[0]) {
        lisa_kv_set_string(KV_BT_LAST_NAME, s_connected_dev.name);
    }

    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_CONNECTED, s_connected_dev.addr, s_connected_dev.name, 0);
    }

#if CONFIG_ACMF_CARD_BT
    if (s_acmf_wq) {
        workqueue_submit(s_acmf_wq, acmf_bt_register_work, NULL, 0);
    }
#endif

    pdk_msg_pub(PDK_MSG_BT_STATE_CHANGED, NULL, 0);
}

static void on_bt_disconnected(uint8_t conidx, uint16_t conhdl, uint16_t reason)
{
    if (conidx != s_conidx) {
        return;
    }

    int disc_reason = BT_REASON_REMOTE;
    /* 映射 HCI reason 到简单原因码 */
    if (reason == 0x16) { /* local host terminated */
        disc_reason = BT_REASON_LOCAL;
    } else if (reason == 0x08) { /* connection timeout */
        disc_reason = BT_REASON_TIMEOUT;
    } else if (reason == 0x04) { /* page timeout / link loss */
        disc_reason = BT_REASON_LINK_LOSS;
    }

    char addr_copy[18];
    strncpy(addr_copy, s_connected_dev.addr, sizeof(addr_copy) - 1);
    addr_copy[sizeof(addr_copy) - 1] = '\0';

    LISA_LOGI(TAG, "Disconnected: %s reason=%d(0x%02x)", addr_copy, disc_reason, reason);

    s_play_state = BT_PLAY_STOP;
    s_has_a2dp = false;
    s_has_hfp = false;

#if CONFIG_ACMF_CARD_BT
    if (s_acmf_wq) {
        workqueue_submit(s_acmf_wq, acmf_bt_unregister_work, NULL, 0);
    }
#endif

    s_conn_state = BT_STATE_DISCONNECTED;
    s_conidx = 0xFF;
    memset(&s_connected_dev, 0, sizeof(s_connected_dev));

    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_DISCONNECTED, addr_copy, NULL, disc_reason);
    }
    pdk_msg_pub(PDK_MSG_BT_STATE_CHANGED, NULL, 0);
}

/* ======== AVRCP key event callback ======== */

static void on_avrcp_key(uint8_t conidx, uint8_t key_id)
{
    int event = -1;

    switch (key_id) {
    case BT_AVRCP_KEY_ID_PLAY:
    case BT_AVRCP_KEY_ID_PAUSE:
        event = BT_EVT_PLAY_PAUSE;
        break;
    case BT_AVRCP_KEY_ID_FORWARD:
        event = BT_EVT_NEXT;
        break;
    case BT_AVRCP_KEY_ID_BACKWARD:
        event = BT_EVT_PREV;
        break;
    case BT_AVRCP_KEY_ID_VOLUME_UP:
        event = BT_EVT_VOL_UP;
        break;
    case BT_AVRCP_KEY_ID_VOLUME_DOWN:
        event = BT_EVT_VOL_DOWN;
        break;
    default:
        LISA_LOGI(TAG, "Unhandled AVRCP key: 0x%02x", key_id);
        return;
    }

    LISA_LOGI(TAG, "AVRCP event: %d (key=0x%02x)", event, key_id);

    if (s_cbs.on_event) {
        s_cbs.on_event(event);
    }
    pdk_msg_pub(PDK_MSG_BT_EVENT, &event, sizeof(event));
}

/* ======== Profile connection callback ======== */

static void on_bt_profile(uint8_t conidx, int profile, bool connected)
{
    if (profile == LISA_BT_PROFILE_A2DP) {
        s_has_a2dp = connected;
        LISA_LOGI(TAG, "A2DP %s", connected ? "connected" : "disconnected");
    } else if (profile == LISA_BT_PROFILE_HFP) {
        s_has_hfp = connected;
        LISA_LOGI(TAG, "HFP %s", connected ? "connected" : "disconnected");
    }

#if CONFIG_ACMF_CARD_BT
    /* HFP 连接 → 切换为 HFP profile（双向，有 mic）
     * HFP 断开 → 回退到 A2DP profile（仅输出） */
    if (s_acmf_wq) {
        int acmf_profile = s_has_hfp ? ACMF_BT_PROFILE_HFP : ACMF_BT_PROFILE_A2DP;
        workqueue_submit(s_acmf_wq, acmf_bt_set_profile_work,
                         (void *)(intptr_t)acmf_profile, 0);
    }
#endif
}

/* ======== Public API ======== */

int bt_manager_init(const bt_manager_callbacks_t *cbs)
{
    if (s_initialized) {
        return 0;
    }

    if (cbs) {
        s_cbs = *cbs;
    }

    /* 注册 BT Classic 连接/断连/AVRCP/Profile 回调 */
    lisa_bt_classic_register_conn_cb(on_bt_connected);
    lisa_bt_classic_register_disc_cb(on_bt_disconnected);
    lisa_bt_classic_register_avrcp_cb(on_avrcp_key);
    lisa_bt_classic_register_profile_cb(on_bt_profile);

    /* 注册设备发现回调 */
    lisa_bluetooth_register_discovery_callback(on_discovery);

    /* 初始化音频框架 */
    bt_vintf_init();

#if CONFIG_ACMF_CARD_BT
    /* ACMF 操作可能阻塞（如 vintf_profile_open），不能在 BT Task 中同步执行，
     * 使用独立 workqueue 异步处理 */
    s_acmf_wq = workqueue_create("bt_acmf", 5, 4, 2048);
    if (!s_acmf_wq) {
        LISA_LOGE(TAG, "Failed to create ACMF workqueue");
    }
#endif

    /* 从 KV 读取自动回连设置 */
    int auto_val = 0;
    if (lisa_kv_get_int(KV_BT_AUTO_CONNECT, &auto_val) == 0) {
        s_auto_connect = (auto_val != 0);
    }

    /* 创建扫描超时定时器 */
    s_scan_timer = xTimerCreate("bt_scan", pdMS_TO_TICKS(10000), pdFALSE, NULL, scan_timer_cb);

    /* 自动回连 */
    if (s_auto_connect) {
        char *last_name = NULL;
        if (lisa_kv_get_string(KV_BT_LAST_NAME, &last_name) == 0 && last_name) {
            LISA_LOGI(TAG, "Auto-connect to: %s", last_name);
            /* 需要先扫描再连接 */
            lisa_kv_free(last_name);
        }
    }

    s_initialized = true;
    LISA_LOGI(TAG, "bt_manager initialized");
    return 0;
}

int bt_manager_scan_start(int timeout_sec)
{
    if (timeout_sec < 1 || timeout_sec > 30) {
        return -1;
    }

    s_scan_count = 0;

    /* 设置扫描超时 */
    xTimerChangePeriod(s_scan_timer, pdMS_TO_TICKS(timeout_sec * 1000), 0);
    xTimerStart(s_scan_timer, 0);

    /* lisa_bluetooth_inquiry_start returns btos_send_event result:
     * pdTRUE(1) = success (message queued), pdFALSE(0) = queue full */
    int ret = lisa_bluetooth_inquiry_start(GAPM_DISC_TYPE_GEN_DISC, 20);
    if (ret == 0) {
        LISA_LOGE(TAG, "inquiry_start failed: queue full");
        xTimerStop(s_scan_timer, 0);
        return -1;
    }

    LISA_LOGI(TAG, "Scan started, timeout=%ds", timeout_sec);
    return 0;
}

int bt_manager_scan_stop(void)
{
    xTimerStop(s_scan_timer, 0);
    app_bt_inq_stop();

    if (s_cbs.on_scan_done) {
        s_cbs.on_scan_done(s_scan_count);
    }
    pdk_msg_pub(PDK_MSG_BT_SCAN_DONE, &s_scan_count, sizeof(s_scan_count));

    LISA_LOGI(TAG, "Scan stopped, found %d devices", s_scan_count);
    return 0;
}

int bt_manager_connect(const char *mac_addr)
{
    if (!mac_addr) {
        return -1;
    }

    if (s_conn_state == BT_STATE_CONNECTED || s_conn_state == BT_STATE_CONNECTING) {
        LISA_LOGW(TAG, "Already connected/connecting");
        return -1;
    }

    /* 在已发现设备列表中查找匹配的 MAC 地址 */
    uint8_t target[6];
    if (addr_str_to_bytes(mac_addr, target) != 0) {
        LISA_LOGE(TAG, "Invalid MAC address: %s", mac_addr);
        return -1;
    }

    const lisa_bt_discovery_info_t *list = NULL;
    uint8_t count = 0;
    lisa_bluetooth_get_discovered_devices(&list, &count);

    for (int i = 0; i < count; i++) {
        if (memcmp(list[i].addr.addr, target, 6) == 0) {
            LISA_LOGI(TAG, "Found device, connecting to %s", mac_addr);
            s_conn_state = BT_STATE_CONNECTING;

            if (s_cbs.on_state_change) {
                s_cbs.on_state_change(BT_STATE_CONNECTING, mac_addr, NULL, 0);
            }

            app_bt_inq_stop();
            app_bt_conn(list[i].addr, 2, list[i].clk_off, 0);
            return 0;
        }
    }

    LISA_LOGE(TAG, "Device %s not found in scan results", mac_addr);
    return -1;
}

int bt_manager_connect_direct(const char *mac_addr)
{
    gap_bdaddr_t addr = {0};
    uint8_t target[6];
    uint8_t submit_ret;

    if (!mac_addr) {
        LISA_LOGE(TAG, "bt_manager_connect_direct got NULL mac");
        return -1;
    }

    if (s_conn_state == BT_STATE_CONNECTED || s_conn_state == BT_STATE_CONNECTING) {
        LISA_LOGW(TAG, "Already connected/connecting");
        return -1;
    }

    if (addr_str_to_bytes(mac_addr, target) != 0) {
        LISA_LOGE(TAG, "Invalid MAC address: %s", mac_addr);
        return -1;
    }

    memcpy(addr.addr, target, sizeof(target));
    addr.addr_type = 0;

    app_bt_inq_stop();
    LISA_LOGI(TAG, "Direct connecting to %s without scan result", mac_addr);
    submit_ret = app_bt_conn(addr, 0, 0, 0);
    if (submit_ret == 0) {
        LISA_LOGE(TAG, "app_bt_conn enqueue failed for %s", mac_addr);
        return -1;
    }

    s_conn_state = BT_STATE_CONNECTING;
    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_CONNECTING, mac_addr, NULL, 0);
    }

    return 0;
}

int bt_manager_disconnect(void)
{
    if (s_conn_state != BT_STATE_CONNECTED) {
        return -1;
    }

    LISA_LOGI(TAG, "Disconnecting conidx=%d", s_conidx);
    app_bt_disconnect(s_conidx, 0x13); /* 0x13 = remote user terminated */
    return 0;
}

int bt_manager_get_connected_info(bt_device_info_t *info)
{
    if (!info || s_conn_state != BT_STATE_CONNECTED) {
        return -1;
    }
    *info = s_connected_dev;
    return 0;
}

bool bt_manager_is_connected(void)
{
    return s_conn_state == BT_STATE_CONNECTED;
}

int bt_manager_delete_paired(const char *mac_addr)
{
    /* 当前简化实现：仅清除 KV 中保存的配对信息 */
    char *saved_addr = NULL;
    if (lisa_kv_get_string(KV_BT_LAST_ADDR, &saved_addr) == 0 && saved_addr) {
        if (strcmp(saved_addr, mac_addr) == 0) {
            lisa_kv_del(KV_BT_LAST_ADDR);
            lisa_kv_del(KV_BT_LAST_NAME);
        }
        lisa_kv_free(saved_addr);
    }
    return 0;
}

int bt_manager_delete_all_paired(void)
{
    lisa_kv_del(KV_BT_LAST_ADDR);
    lisa_kv_del(KV_BT_LAST_NAME);
    return 0;
}

int bt_manager_set_auto_connect(bool enable)
{
    s_auto_connect = enable;
    lisa_kv_set_int(KV_BT_AUTO_CONNECT, enable ? 1 : 0);
    LISA_LOGI(TAG, "Auto-connect: %s", enable ? "enabled" : "disabled");
    return 0;
}

bool bt_manager_get_auto_connect(void)
{
    return s_auto_connect;
}

bool bt_manager_get_mic_support(void)
{
    return s_has_hfp;
}

int bt_manager_set_play_state(int state)
{
    if (state < BT_PLAY_STOP || state > BT_PLAY_PAUSED) {
        return -1;
    }

    int old_state = s_play_state;
    s_play_state = state;

    LISA_LOGI(TAG, "Play state: %d -> %d", old_state, state);

    pdk_msg_pub(PDK_MSG_BT_PLAY_STATE_CHANGED, &s_play_state, sizeof(s_play_state));
    return 0;
}

int bt_manager_get_play_state(void)
{
    return s_play_state;
}
