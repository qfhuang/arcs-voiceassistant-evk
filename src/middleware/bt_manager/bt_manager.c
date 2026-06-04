#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "bt_manager.h"
#include "pdk_msg.h"
#include "lisa_bluetooth.h"
#include "bt_avrcp.h"
#include "lisa_kv.h"
#include "workqueue.h"

#if CONFIG_ACMF_CARD_BT
#include "acmf_bt.h"
#endif

#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"

#define TAG "bt_mgr"
#include "lisa_log.h"

/* Kconfig bool options set to n are omitted from autoconf.h. */
#ifndef CONFIG_MIDDLEWARE_BT_MANAGER_AUTO_RECONNECT_DEFAULT
#define CONFIG_MIDDLEWARE_BT_MANAGER_AUTO_RECONNECT_DEFAULT 0
#endif

/* ======== Extern SDK functions not in public headers ======== */
extern uint8_t app_bt_conn_cancel(void);
extern uint8_t app_bt_inq_stop(void);
extern int bt_vintf_init(void);

/* ======== KV Keys ======== */
#define KV_BT_AUTO_CONNECT        "bt_auto_connect"
#define KV_BT_LAST_ADDR           "bt_last_addr"
#define KV_BT_LAST_NAME           "bt_last_name"
#define KV_BT_RECONNECT_COUNT     "bt_reconnect_count"
#define KV_BT_RECONNECT_LIMIT     "bt_reconnect_limit"
#define KV_BT_RECONNECT_ADDR_BASE "bt_reconnect_addr"
#define KV_BT_RECONNECT_NAME_BASE "bt_reconnect_name"
#define KV_BT_RECONNECT_ADDR_TYPE_BASE "bt_reconnect_addr_type"
#define KV_BT_RECONNECT_CONN_TYPE_BASE "bt_reconnect_conn_type"
#define KV_BT_RECONNECT_CLK_OFF_BASE   "bt_reconnect_clk_off"
#define KV_BT_RECONNECT_PAGE_SCAN_BASE "bt_reconnect_page_scan"
#define KV_BT_CONNECT_TIMEOUT_S   "bt_connect_timeout_s"

#define BT_RECONNECT_PERIOD_MS      1000U
#define BT_RECONNECT_DEVICE_MIN     1
#define BT_RECONNECT_DEVICE_MAX     5
#define BT_TARGET_RECONNECT_MAX_RETRY 5
#define BT_CONNECT_TIMEOUT_DEFAULT_S 8
#define BT_CONNECT_TIMEOUT_MIN_S    1
#define BT_CONNECT_TIMEOUT_MAX_S    600
#define BT_CONNECT_TYPE_SCAN_RESULT 2
#define BT_PAGE_SCAN_REP_MODE_DEFAULT 0
#define BT_CLASSIC_SCAN_DISABLED    0
#define BT_CLASSIC_SCAN_PAGE        2

typedef struct {
    char name[64];
    char addr[18];
    uint8_t addr_type;
    uint8_t conn_type;
    uint16_t clk_off;
    uint8_t page_scan_rep_mode;
    bool has_reconnect_params;
} bt_saved_device_t;

enum bt_reconnect_mode {
    BT_RECONNECT_MODE_NONE = 0,
    BT_RECONNECT_MODE_BOOT,
    BT_RECONNECT_MODE_RUNTIME,
    BT_RECONNECT_MODE_TARGET,
};

enum bt_manual_connect_type {
    BT_MANUAL_CONNECT_NONE = 0,
    BT_MANUAL_CONNECT_SCAN,
    BT_MANUAL_CONNECT_DIRECT,
};

static void reconnect_stop(void);
static void reconnect_start(enum bt_reconnect_mode mode);
static void reconnect_start_target(const char *addr);
static void reconnect_schedule_attempt(void);
static void connect_timeout_stop(void);
static void connect_timeout_start(void);
static void reconnect_target_clear(void);
static bool saved_devices_apply_limit(void);
static int connect_submit_scan(const char *mac_addr);
static int connect_submit_direct(const char *mac_addr);
static int connect_submit_saved(const bt_saved_device_t *dev);
static int request_manual_connect(const char *mac_addr, bool direct);
static void manual_connect_schedule(TickType_t delay_ticks);
static void saved_devices_load(void);
static void saved_devices_persist(void);
static void saved_devices_upsert(const char *addr, const char *name);
static void saved_devices_remove(const char *addr);
static void saved_devices_clear(void);
static bool saved_devices_find_name(const char *addr, char *name, size_t name_size);
static void clear_pending_connect_addr(void);
static void source_connectable_set(bool enable);
static void notify_profile_state_change(int changed_profile);
static void notify_bt_event(int event);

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
static TimerHandle_t s_reconnect_timer = NULL;
static TimerHandle_t s_connect_timer = NULL;
static bool s_has_a2dp = false;
static bool s_has_hfp = false;
static int s_support_a2dp = -1;
static int s_support_hfp = -1;
static bool s_scanning = false;
static bool s_local_disconnect_pending = false;
static char s_pending_connect_addr[18] = {0};
static bt_saved_device_t s_saved_devices[BT_RECONNECT_DEVICE_MAX] = {0};
static int s_saved_device_count = 0;
static int s_reconnect_device_limit = CONFIG_MIDDLEWARE_BT_MANAGER_RECONNECT_DEVICE_COUNT;
static int s_connect_timeout_s = BT_CONNECT_TIMEOUT_DEFAULT_S;
static int s_reconnect_next_index = 0;
static TickType_t s_reconnect_deadline = 0;
static enum bt_reconnect_mode s_reconnect_mode = BT_RECONNECT_MODE_NONE;
static bool s_reconnect_window_timed_out = false;
static char s_reconnect_target_addr[18] = {0};
static int s_reconnect_target_retries_left = 0;
static workqueue_t *s_reconnect_wq = NULL;
static volatile int s_reconnect_work_pending = 0;
static volatile int s_connect_timeout_work_pending = 0;
static enum bt_manual_connect_type s_manual_connect_type = BT_MANUAL_CONNECT_NONE;
static char s_manual_connect_addr[18] = {0};
static volatile int s_manual_connect_work_pending = 0;
#if CONFIG_BT_CLASSIC_ROLE_SOURCE
static bool s_source_connectable_desired = false;
static bool s_source_connectable_active = false;
static volatile int s_source_connectable_work_pending = 0;
#endif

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
#endif

static int source_connectable_apply(bool enable)
{
#if CONFIG_BT_CLASSIC_ROLE_SOURCE
    uint8_t scan_mode;
    uint8_t ret;

    s_source_connectable_desired = enable;

    if (s_source_connectable_active == enable) {
        return 0;
    }

    scan_mode = enable ? BT_CLASSIC_SCAN_PAGE : BT_CLASSIC_SCAN_DISABLED;
    ret = lisa_bt_scan(scan_mode);
    if (ret == 0) {
        LISA_LOGW(TAG, "Source page scan %s submit failed",
                  enable ? "enable" : "disable");
        return -1;
    }

    s_source_connectable_active = enable;
    LISA_LOGI(TAG, "Source page scan %s for sink reconnect",
              enable ? "enabled" : "disabled");
    return 0;
#else
    (void)enable;
    return 0;
#endif
}

static void source_connectable_work(void *param)
{
    bool desired;

    (void)param;

    desired = s_source_connectable_desired;
    s_source_connectable_work_pending = 0;
    (void)source_connectable_apply(desired);
}

static void source_connectable_set(bool enable)
{
#if CONFIG_BT_CLASSIC_ROLE_SOURCE
    s_source_connectable_desired = enable;

    if (!s_reconnect_wq) {
        return;
    }

    if (s_source_connectable_work_pending) {
        return;
    }

    s_source_connectable_work_pending = 1;
    if (workqueue_submit(s_reconnect_wq, source_connectable_work, NULL, 0) != 0) {
        s_source_connectable_work_pending = 0;
        LISA_LOGW(TAG, "Source page scan work submit failed");
    }
#else
    (void)enable;
#endif
}

static void fill_profile_state(bt_profile_state_t *state)
{
    if (!state) {
        return;
    }

    state->a2dp = s_has_a2dp ? 1 : 0;
    state->hfp = s_has_hfp ? 1 : 0;
}

static void fill_profile_info(bt_profile_info_t *info)
{
    if (!info) {
        return;
    }

    info->a2dp_support = s_support_a2dp;
    info->hfp_support = s_support_hfp;
    info->a2dp_state = s_has_a2dp ? 1 : 0;
    info->hfp_state = s_has_hfp ? 1 : 0;
}

static void notify_profile_state_change(int changed_profile)
{
    bt_profile_state_t state;

    if (!s_cbs.on_profile_state_change) {
        return;
    }

    fill_profile_state(&state);
    s_cbs.on_profile_state_change(&state, changed_profile);
}

static void notify_bt_event(int event)
{
    if (event < 0) {
        return;
    }

    if (s_cbs.on_event) {
        s_cbs.on_event(event);
    }
    pdk_msg_pub(PDK_MSG_BT_EVENT, &event, sizeof(event));
}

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

static int disconnect_connected_by_addr(void)
{
    gap_bdaddr_t addr = {0};

    if (addr_str_to_bytes(s_connected_dev.addr, addr.addr) != 0) {
        LISA_LOGE(TAG, "Invalid connected address: %s", s_connected_dev.addr);
        return -1;
    }

    addr.addr_type = 0; /* BT Classic */
    return lisa_bluetooth_disconnect_by_addr(&addr);
}

static void build_saved_addr_key(int index, char *out, size_t out_size)
{
    snprintf(out, out_size, "%s_%d", KV_BT_RECONNECT_ADDR_BASE, index);
}

static void build_saved_name_key(int index, char *out, size_t out_size)
{
    snprintf(out, out_size, "%s_%d", KV_BT_RECONNECT_NAME_BASE, index);
}

static void build_saved_param_key(const char *base, int index, char *out, size_t out_size)
{
    snprintf(out, out_size, "%s_%d", base, index);
}

static void clear_pending_connect_addr(void)
{
    s_pending_connect_addr[0] = '\0';
}

static bool is_valid_reconnect_device_limit(int count)
{
    return count >= BT_RECONNECT_DEVICE_MIN &&
           count <= BT_RECONNECT_DEVICE_MAX;
}

static bool is_valid_connect_timeout_s(int timeout_s)
{
    return timeout_s >= BT_CONNECT_TIMEOUT_MIN_S &&
           timeout_s <= BT_CONNECT_TIMEOUT_MAX_S;
}

static void clear_manual_connect_request(void)
{
    s_manual_connect_type = BT_MANUAL_CONNECT_NONE;
    s_manual_connect_addr[0] = '\0';
}

static bool has_manual_connect_request(void)
{
    return s_manual_connect_type != BT_MANUAL_CONNECT_NONE &&
           s_manual_connect_addr[0] != '\0';
}

static int saved_devices_find_index(const char *addr)
{
    if (!addr || !addr[0]) {
        return -1;
    }

    for (int i = 0; i < s_saved_device_count; i++) {
        if (strcmp(s_saved_devices[i].addr, addr) == 0) {
            return i;
        }
    }

    return -1;
}

static bool saved_devices_find_name(const char *addr, char *name, size_t name_size)
{
    int index;

    if (!addr || !name || name_size == 0) {
        return false;
    }

    index = saved_devices_find_index(addr);
    if (index < 0 || !s_saved_devices[index].name[0]) {
        return false;
    }

    strncpy(name, s_saved_devices[index].name, name_size - 1);
    name[name_size - 1] = '\0';
    return true;
}

static bool saved_conn_params_valid(int addr_type, int conn_type, int clk_off,
                                    int page_scan_rep_mode)
{
    return addr_type >= 0 && addr_type <= 1 &&
           conn_type >= 0 && conn_type <= 2 &&
           clk_off >= 0 && clk_off <= 0xFFFF &&
           page_scan_rep_mode >= 0 && page_scan_rep_mode <= 0xFF;
}

static void saved_device_set_reconnect_params(bt_saved_device_t *dev,
                                              const gap_bdaddr_t *addr,
                                              uint8_t conn_type,
                                              uint16_t clk_off,
                                              uint8_t page_scan_rep_mode)
{
    if (!dev || !addr) {
        return;
    }

    dev->addr_type = addr->addr_type;
    dev->conn_type = conn_type;
    dev->clk_off = clk_off;
    dev->page_scan_rep_mode = page_scan_rep_mode;
    dev->has_reconnect_params = true;
}

static bool saved_device_find_discovery_params(const char *addr,
                                               gap_bdaddr_t *bdaddr,
                                               uint16_t *clk_off,
                                               uint8_t *page_scan_rep_mode)
{
    const lisa_bt_discovery_info_t *list = NULL;
    uint8_t count = 0;
    uint8_t target[6];

    if (!addr || addr_str_to_bytes(addr, target) != 0) {
        return false;
    }

    lisa_bluetooth_get_discovered_devices(&list, &count);
    for (int i = 0; i < count; i++) {
        if (memcmp(list[i].addr.addr, target, sizeof(target)) == 0) {
            if (bdaddr) {
                *bdaddr = list[i].addr;
            }
            if (clk_off) {
                *clk_off = list[i].clk_off;
            }
            if (page_scan_rep_mode) {
                *page_scan_rep_mode = list[i].mode;
            }
            return true;
        }
    }

    return false;
}

static void saved_devices_update_reconnect_params(const char *addr,
                                                  const gap_bdaddr_t *bdaddr,
                                                  uint8_t conn_type,
                                                  uint16_t clk_off,
                                                  uint8_t page_scan_rep_mode)
{
    int index;

    if (!bdaddr) {
        return;
    }

    index = saved_devices_find_index(addr);
    if (index < 0) {
        return;
    }

    if (s_saved_devices[index].has_reconnect_params &&
        s_saved_devices[index].addr_type == bdaddr->addr_type &&
        s_saved_devices[index].conn_type == conn_type &&
        s_saved_devices[index].clk_off == clk_off &&
        s_saved_devices[index].page_scan_rep_mode == page_scan_rep_mode) {
        return;
    }

    saved_device_set_reconnect_params(&s_saved_devices[index], bdaddr, conn_type,
                                      clk_off, page_scan_rep_mode);
    saved_devices_persist();
}

static void saved_devices_persist(void)
{
    char addr_key[32];
    char name_key[32];
    char param_key[40];

    lisa_kv_set_int(KV_BT_RECONNECT_COUNT, s_saved_device_count);

    for (int i = 0; i < BT_RECONNECT_DEVICE_MAX; i++) {
        build_saved_addr_key(i, addr_key, sizeof(addr_key));
        build_saved_name_key(i, name_key, sizeof(name_key));

        if (i < s_saved_device_count && s_saved_devices[i].addr[0]) {
            lisa_kv_set_string(addr_key, s_saved_devices[i].addr);
            if (s_saved_devices[i].name[0]) {
                lisa_kv_set_string(name_key, s_saved_devices[i].name);
            } else {
                lisa_kv_del(name_key);
            }

            if (s_saved_devices[i].has_reconnect_params) {
                build_saved_param_key(KV_BT_RECONNECT_ADDR_TYPE_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_set_int(param_key, s_saved_devices[i].addr_type);
                build_saved_param_key(KV_BT_RECONNECT_CONN_TYPE_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_set_int(param_key, s_saved_devices[i].conn_type);
                build_saved_param_key(KV_BT_RECONNECT_CLK_OFF_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_set_int(param_key, s_saved_devices[i].clk_off);
                build_saved_param_key(KV_BT_RECONNECT_PAGE_SCAN_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_set_int(param_key, s_saved_devices[i].page_scan_rep_mode);
            } else {
                build_saved_param_key(KV_BT_RECONNECT_ADDR_TYPE_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_del(param_key);
                build_saved_param_key(KV_BT_RECONNECT_CONN_TYPE_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_del(param_key);
                build_saved_param_key(KV_BT_RECONNECT_CLK_OFF_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_del(param_key);
                build_saved_param_key(KV_BT_RECONNECT_PAGE_SCAN_BASE, i,
                                      param_key, sizeof(param_key));
                lisa_kv_del(param_key);
            }
        } else {
            lisa_kv_del(addr_key);
            lisa_kv_del(name_key);
            build_saved_param_key(KV_BT_RECONNECT_ADDR_TYPE_BASE, i,
                                  param_key, sizeof(param_key));
            lisa_kv_del(param_key);
            build_saved_param_key(KV_BT_RECONNECT_CONN_TYPE_BASE, i,
                                  param_key, sizeof(param_key));
            lisa_kv_del(param_key);
            build_saved_param_key(KV_BT_RECONNECT_CLK_OFF_BASE, i,
                                  param_key, sizeof(param_key));
            lisa_kv_del(param_key);
            build_saved_param_key(KV_BT_RECONNECT_PAGE_SCAN_BASE, i,
                                  param_key, sizeof(param_key));
            lisa_kv_del(param_key);
        }
    }

    if (s_saved_device_count > 0) {
        lisa_kv_set_string(KV_BT_LAST_ADDR, s_saved_devices[0].addr);
        if (s_saved_devices[0].name[0]) {
            lisa_kv_set_string(KV_BT_LAST_NAME, s_saved_devices[0].name);
        } else {
            lisa_kv_del(KV_BT_LAST_NAME);
        }
    } else {
        lisa_kv_del(KV_BT_LAST_ADDR);
        lisa_kv_del(KV_BT_LAST_NAME);
    }
}

static bool saved_devices_apply_limit(void)
{
    if (s_saved_device_count <= s_reconnect_device_limit) {
        return false;
    }

    for (int i = s_reconnect_device_limit; i < BT_RECONNECT_DEVICE_MAX; i++) {
        memset(&s_saved_devices[i], 0, sizeof(s_saved_devices[i]));
    }

    s_saved_device_count = s_reconnect_device_limit;
    s_reconnect_next_index = 0;
    return true;
}

static void saved_devices_load_legacy(void)
{
    char *saved_addr = NULL;
    char *saved_name = NULL;
    uint8_t addr_bytes[6];

    if (lisa_kv_get_string(KV_BT_LAST_ADDR, &saved_addr) != 0 ||
        !saved_addr || addr_str_to_bytes(saved_addr, addr_bytes) != 0) {
        goto done;
    }

    strncpy(s_saved_devices[0].addr, saved_addr, sizeof(s_saved_devices[0].addr) - 1);
    s_saved_devices[0].addr[sizeof(s_saved_devices[0].addr) - 1] = '\0';

    if (lisa_kv_get_string(KV_BT_LAST_NAME, &saved_name) == 0 && saved_name) {
        strncpy(s_saved_devices[0].name, saved_name, sizeof(s_saved_devices[0].name) - 1);
        s_saved_devices[0].name[sizeof(s_saved_devices[0].name) - 1] = '\0';
    }

    s_saved_device_count = 1;

done:
    if (saved_addr) {
        lisa_kv_free(saved_addr);
    }
    if (saved_name) {
        lisa_kv_free(saved_name);
    }
}

static void saved_devices_load(void)
{
    int stored_count = 0;
    int kv_ret;
    bool need_persist = false;

    memset(s_saved_devices, 0, sizeof(s_saved_devices));
    s_saved_device_count = 0;
    s_reconnect_next_index = 0;

    kv_ret = lisa_kv_get_int(KV_BT_RECONNECT_COUNT, &stored_count);
    if (kv_ret == 0 && stored_count > 0) {
        char addr_key[32];
        char name_key[32];
        char param_key[40];

        if (stored_count > BT_RECONNECT_DEVICE_MAX) {
            stored_count = BT_RECONNECT_DEVICE_MAX;
            need_persist = true;
        }

        for (int i = 0; i < stored_count; i++) {
            char *addr = NULL;
            char *name = NULL;
            uint8_t addr_bytes[6];
            int addr_type;
            int conn_type;
            int clk_off;
            int page_scan_rep_mode;
            int saved_index;

            build_saved_addr_key(i, addr_key, sizeof(addr_key));
            build_saved_name_key(i, name_key, sizeof(name_key));

            if (lisa_kv_get_string(addr_key, &addr) != 0 ||
                !addr || addr_str_to_bytes(addr, addr_bytes) != 0) {
                need_persist = true;
                if (addr) {
                    lisa_kv_free(addr);
                }
                continue;
            }

            saved_index = s_saved_device_count;

            strncpy(s_saved_devices[saved_index].addr, addr,
                    sizeof(s_saved_devices[saved_index].addr) - 1);
            s_saved_devices[saved_index].addr[sizeof(s_saved_devices[saved_index].addr) - 1] = '\0';

            if (lisa_kv_get_string(name_key, &name) == 0 && name) {
                strncpy(s_saved_devices[saved_index].name, name,
                        sizeof(s_saved_devices[saved_index].name) - 1);
                s_saved_devices[saved_index].name[sizeof(s_saved_devices[saved_index].name) - 1] = '\0';
            }

            build_saved_param_key(KV_BT_RECONNECT_ADDR_TYPE_BASE, i,
                                  param_key, sizeof(param_key));
            if (lisa_kv_get_int(param_key, &addr_type) == 0) {
                build_saved_param_key(KV_BT_RECONNECT_CONN_TYPE_BASE, i,
                                      param_key, sizeof(param_key));
                if (lisa_kv_get_int(param_key, &conn_type) == 0) {
                    build_saved_param_key(KV_BT_RECONNECT_CLK_OFF_BASE, i,
                                          param_key, sizeof(param_key));
                    if (lisa_kv_get_int(param_key, &clk_off) == 0) {
                        build_saved_param_key(KV_BT_RECONNECT_PAGE_SCAN_BASE, i,
                                              param_key, sizeof(param_key));
                        if (lisa_kv_get_int(param_key, &page_scan_rep_mode) == 0 &&
                            saved_conn_params_valid(addr_type, conn_type, clk_off,
                                                    page_scan_rep_mode)) {
                            s_saved_devices[saved_index].addr_type = (uint8_t)addr_type;
                            s_saved_devices[saved_index].conn_type = (uint8_t)conn_type;
                            s_saved_devices[saved_index].clk_off = (uint16_t)clk_off;
                            s_saved_devices[saved_index].page_scan_rep_mode =
                                (uint8_t)page_scan_rep_mode;
                            s_saved_devices[saved_index].has_reconnect_params = true;
                        } else {
                            need_persist = true;
                        }
                    } else {
                        need_persist = true;
                    }
                } else {
                    need_persist = true;
                }
            }

            s_saved_device_count++;

            lisa_kv_free(addr);
            if (name) {
                lisa_kv_free(name);
            }
        }

        if (s_saved_device_count != stored_count) {
            need_persist = true;
        }
    } else if (kv_ret != 0) {
        saved_devices_load_legacy();
        need_persist = (s_saved_device_count > 0);
    }

    if (saved_devices_apply_limit()) {
        need_persist = true;
    }

    if (need_persist) {
        saved_devices_persist();
    }
}

static void saved_devices_upsert(const char *addr, const char *name)
{
    bt_saved_device_t entry = {0};
    gap_bdaddr_t discovery_addr = {0};
    uint16_t discovery_clk_off = 0;
    uint8_t discovery_page_scan_rep_mode = BT_PAGE_SCAN_REP_MODE_DEFAULT;
    int index;
    int move_count;
    uint8_t addr_bytes[6];

    if (!addr || addr_str_to_bytes(addr, addr_bytes) != 0) {
        return;
    }

    strncpy(entry.addr, addr, sizeof(entry.addr) - 1);
    entry.addr[sizeof(entry.addr) - 1] = '\0';
    if (name && name[0]) {
        strncpy(entry.name, name, sizeof(entry.name) - 1);
        entry.name[sizeof(entry.name) - 1] = '\0';
    }

    if (saved_device_find_discovery_params(addr, &discovery_addr, &discovery_clk_off,
                                           &discovery_page_scan_rep_mode)) {
        saved_device_set_reconnect_params(&entry, &discovery_addr,
                                          BT_CONNECT_TYPE_SCAN_RESULT,
                                          discovery_clk_off,
                                          discovery_page_scan_rep_mode);
    }

    index = saved_devices_find_index(addr);
    if (index >= 0) {
        if (!entry.name[0]) {
            strncpy(entry.name, s_saved_devices[index].name, sizeof(entry.name) - 1);
            entry.name[sizeof(entry.name) - 1] = '\0';
        }
        if (!entry.has_reconnect_params && s_saved_devices[index].has_reconnect_params) {
            entry.addr_type = s_saved_devices[index].addr_type;
            entry.conn_type = s_saved_devices[index].conn_type;
            entry.clk_off = s_saved_devices[index].clk_off;
            entry.page_scan_rep_mode = s_saved_devices[index].page_scan_rep_mode;
            entry.has_reconnect_params = true;
        }

        if (index > 0) {
            memmove(&s_saved_devices[1], &s_saved_devices[0],
                    sizeof(s_saved_devices[0]) * index);
        }
        s_saved_devices[0] = entry;
    } else {
        move_count = s_saved_device_count;
        if (move_count >= s_reconnect_device_limit) {
            move_count = s_reconnect_device_limit - 1;
        }

        if (move_count > 0) {
            memmove(&s_saved_devices[1], &s_saved_devices[0],
                    sizeof(s_saved_devices[0]) * move_count);
        }

        s_saved_devices[0] = entry;
        if (s_saved_device_count < s_reconnect_device_limit) {
            s_saved_device_count++;
        }
    }

    s_reconnect_next_index = 0;
    saved_devices_persist();
}

static void saved_devices_remove(const char *addr)
{
    int index;

    index = saved_devices_find_index(addr);
    if (index < 0) {
        return;
    }

    if (index < s_saved_device_count - 1) {
        memmove(&s_saved_devices[index], &s_saved_devices[index + 1],
                sizeof(s_saved_devices[0]) * (s_saved_device_count - index - 1));
    }

    s_saved_device_count--;
    memset(&s_saved_devices[s_saved_device_count], 0, sizeof(s_saved_devices[0]));
    s_reconnect_next_index = 0;
    saved_devices_persist();

    if (s_saved_device_count == 0) {
        reconnect_stop();
    }
}

static void saved_devices_clear(void)
{
    memset(s_saved_devices, 0, sizeof(s_saved_devices));
    s_saved_device_count = 0;
    s_reconnect_next_index = 0;
    saved_devices_persist();
    reconnect_stop();
}

static bool reconnect_boot_window_expired(void)
{
    if (s_reconnect_mode != BT_RECONNECT_MODE_BOOT || s_reconnect_deadline == 0) {
        return false;
    }

    return (int32_t)(xTaskGetTickCount() - s_reconnect_deadline) >= 0;
}

static bool reconnect_can_attempt(void)
{
    return s_reconnect_mode != BT_RECONNECT_MODE_NONE &&
           s_auto_connect &&
           s_saved_device_count > 0 &&
           !s_scanning &&
           s_conn_state != BT_STATE_CONNECTED &&
           s_conn_state != BT_STATE_CONNECTING;
}

static void reconnect_target_clear(void)
{
    s_reconnect_target_addr[0] = '\0';
    s_reconnect_target_retries_left = 0;
}

static void reconnect_attempt_next(void)
{
    const char *addr;
    const bt_saved_device_t *saved_dev = NULL;

    if (!reconnect_can_attempt()) {
        return;
    }

    if (s_reconnect_mode == BT_RECONNECT_MODE_TARGET) {
        int attempt_index;

        if (!s_reconnect_target_addr[0]) {
            reconnect_stop();
            return;
        }

        if (s_reconnect_target_retries_left <= 0) {
            LISA_LOGI(TAG, "Target reconnect stopped: %s retry exhausted",
                      s_reconnect_target_addr);
            reconnect_stop();
            return;
        }

        addr = s_reconnect_target_addr;
        int saved_index = saved_devices_find_index(addr);
        if (saved_index >= 0) {
            saved_dev = &s_saved_devices[saved_index];
        }
        attempt_index = BT_TARGET_RECONNECT_MAX_RETRY - s_reconnect_target_retries_left + 1;
        s_reconnect_target_retries_left--;
        LISA_LOGI(TAG, "Target reconnect try %d/%d: %s",
                  attempt_index, BT_TARGET_RECONNECT_MAX_RETRY, addr);
    } else {
        if (s_reconnect_next_index >= s_saved_device_count) {
            s_reconnect_next_index = 0;
        }

        saved_dev = &s_saved_devices[s_reconnect_next_index];
        addr = saved_dev->addr;
        s_reconnect_next_index = (s_reconnect_next_index + 1) % s_saved_device_count;

        if (!addr[0]) {
            return;
        }

        LISA_LOGI(TAG, "Auto reconnect try: %s", addr);
    }

    if (saved_dev && saved_dev->has_reconnect_params &&
        connect_submit_saved(saved_dev) == 0) {
        return;
    }

    if (connect_submit_direct(addr) != 0) {
        LISA_LOGW(TAG, "Auto reconnect submit failed: %s", addr);
    }
}

static void reconnect_work(void *param)
{
    (void)param;

    reconnect_attempt_next();
    s_reconnect_work_pending = 0;
}

static void reconnect_schedule_attempt(void)
{
    if (!s_reconnect_wq || s_reconnect_work_pending) {
        return;
    }

    s_reconnect_work_pending = 1;
    if (workqueue_submit(s_reconnect_wq, reconnect_work, NULL, 0) != 0) {
        s_reconnect_work_pending = 0;
        LISA_LOGW(TAG, "Auto reconnect work submit failed");
    }
}

static void manual_connect_work(void *param)
{
    int ret;

    (void)param;

    s_manual_connect_work_pending = 0;

    if (!has_manual_connect_request()) {
        return;
    }

    if (s_conn_state == BT_STATE_CONNECTED || s_conn_state == BT_STATE_CONNECTING) {
        manual_connect_schedule(pdMS_TO_TICKS(200));
        return;
    }

    if (s_manual_connect_type == BT_MANUAL_CONNECT_DIRECT) {
        ret = connect_submit_direct(s_manual_connect_addr);
    } else {
        ret = connect_submit_scan(s_manual_connect_addr);
    }

    if (ret != 0) {
        LISA_LOGW(TAG, "Manual connect submit failed: %s", s_manual_connect_addr);
    }

    clear_manual_connect_request();
}

static void manual_connect_schedule(TickType_t delay_ticks)
{
    if (!s_reconnect_wq || !has_manual_connect_request() || s_manual_connect_work_pending) {
        return;
    }

    s_manual_connect_work_pending = 1;
    if (workqueue_submit(s_reconnect_wq, manual_connect_work, NULL, delay_ticks) != 0) {
        s_manual_connect_work_pending = 0;
        LISA_LOGW(TAG, "Manual connect work submit failed");
    }
}

static void connect_timeout_work(void *param)
{
    char addr_copy[18] = {0};

    (void)param;

    s_connect_timeout_work_pending = 0;

    if (s_conn_state != BT_STATE_CONNECTING) {
        return;
    }

    if (s_pending_connect_addr[0]) {
        strncpy(addr_copy, s_pending_connect_addr, sizeof(addr_copy) - 1);
        addr_copy[sizeof(addr_copy) - 1] = '\0';
    }

    app_bt_conn_cancel();
    s_conn_state = BT_STATE_CONNECT_FAILED;
    s_conidx = 0xFF;
    s_has_a2dp = false;
    s_has_hfp = false;
    clear_pending_connect_addr();

    LISA_LOGW(TAG, "Connect timeout: %s", addr_copy[0] ? addr_copy : "unknown");

    source_connectable_set(true);

    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_CONNECT_FAILED,
                              addr_copy[0] ? addr_copy : NULL, NULL, BT_REASON_TIMEOUT);
    }
    pdk_msg_pub(PDK_MSG_BT_STATE_CHANGED, NULL, 0);
}

static void connect_timeout_cb(TimerHandle_t timer)
{
    (void)timer;

    if (!s_reconnect_wq || s_connect_timeout_work_pending) {
        return;
    }

    s_connect_timeout_work_pending = 1;
    if (workqueue_submit(s_reconnect_wq, connect_timeout_work, NULL, 0) != 0) {
        s_connect_timeout_work_pending = 0;
        LISA_LOGW(TAG, "Connect timeout work submit failed");
    }
}

static void connect_timeout_stop(void)
{
    s_connect_timeout_work_pending = 0;

    if (s_connect_timer &&
        xTimerIsTimerActive(s_connect_timer) != pdFALSE) {
        xTimerStop(s_connect_timer, 0);
    }
}

static void connect_timeout_start(void)
{
    uint32_t timeout_ms;

    if (!s_connect_timer) {
        return;
    }

    timeout_ms = (uint32_t)s_connect_timeout_s * 1000U;
    xTimerChangePeriod(s_connect_timer, pdMS_TO_TICKS(timeout_ms), 0);
    xTimerStart(s_connect_timer, 0);
}

static void reconnect_timer_cb(TimerHandle_t timer)
{
    (void)timer;

    if (!s_auto_connect || s_saved_device_count <= 0) {
        reconnect_stop();
        return;
    }

    if (reconnect_boot_window_expired()) {
        s_reconnect_window_timed_out = true;
        LISA_LOGI(TAG, "Boot auto reconnect window expired");
        reconnect_stop();
        return;
    }

    reconnect_schedule_attempt();
}

static void reconnect_stop(void)
{
    s_reconnect_mode = BT_RECONNECT_MODE_NONE;
    s_reconnect_deadline = 0;
    s_reconnect_work_pending = 0;
    reconnect_target_clear();

    if (s_reconnect_timer &&
        xTimerIsTimerActive(s_reconnect_timer) != pdFALSE) {
        xTimerStop(s_reconnect_timer, 0);
    }
}

static void reconnect_start(enum bt_reconnect_mode mode)
{
    if (!s_reconnect_timer || !s_auto_connect || s_saved_device_count <= 0) {
        return;
    }

    s_reconnect_window_timed_out = false;
    reconnect_target_clear();

    if (mode == BT_RECONNECT_MODE_BOOT) {
        s_reconnect_mode = BT_RECONNECT_MODE_BOOT;
        s_reconnect_deadline = xTaskGetTickCount() +
                               pdMS_TO_TICKS(CONFIG_MIDDLEWARE_BT_MANAGER_BOOT_RECONNECT_TIME_S * 1000U);
        s_reconnect_next_index = 0;
    } else {
        if (s_reconnect_mode == BT_RECONNECT_MODE_NONE) {
            s_reconnect_next_index = 0;
        }
        s_reconnect_mode = BT_RECONNECT_MODE_RUNTIME;
        s_reconnect_deadline = 0;
    }

    xTimerChangePeriod(s_reconnect_timer, pdMS_TO_TICKS(BT_RECONNECT_PERIOD_MS), 0);
    if (xTimerIsTimerActive(s_reconnect_timer) == pdFALSE) {
        xTimerStart(s_reconnect_timer, 0);
    }

    if (mode == BT_RECONNECT_MODE_BOOT) {
        reconnect_schedule_attempt();
    }
}

static void reconnect_start_target(const char *addr)
{
    if (!s_reconnect_timer || !s_auto_connect || !addr || !addr[0]) {
        return;
    }

    s_reconnect_window_timed_out = false;

    if (s_reconnect_mode == BT_RECONNECT_MODE_TARGET &&
        strcmp(s_reconnect_target_addr, addr) == 0) {
        if (s_reconnect_target_retries_left <= 0) {
            LISA_LOGI(TAG, "Target reconnect stopped: %s retry exhausted", addr);
            reconnect_stop();
            return;
        }
    } else {
        strncpy(s_reconnect_target_addr, addr, sizeof(s_reconnect_target_addr) - 1);
        s_reconnect_target_addr[sizeof(s_reconnect_target_addr) - 1] = '\0';
        s_reconnect_target_retries_left = BT_TARGET_RECONNECT_MAX_RETRY;
        LISA_LOGI(TAG, "Target reconnect start: %s max retry=%d",
                  addr, BT_TARGET_RECONNECT_MAX_RETRY);
    }

    s_reconnect_mode = BT_RECONNECT_MODE_TARGET;
    s_reconnect_deadline = 0;
    if (xTimerIsTimerActive(s_reconnect_timer) == pdFALSE) {
        xTimerStart(s_reconnect_timer, 0);
    }
}

/* ======== Scan timer callback ======== */

static void scan_timer_cb(TimerHandle_t timer)
{
    (void)timer;

    LISA_LOGI(TAG, "Scan timeout, stopping");
    s_scanning = false;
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
    saved_devices_update_reconnect_params(result.addr, &info->addr,
                                          BT_CONNECT_TYPE_SCAN_RESULT,
                                          info->clk_off,
                                          info->mode);

    LISA_LOGI(TAG, "Discovered[%d]: %s %s rssi=%d", result.index, result.name, result.addr, result.rssi);

    if (s_cbs.on_scan_result) {
        s_cbs.on_scan_result(&result);
    }
    pdk_msg_pub(PDK_MSG_BT_SCAN_RESULT, &result, sizeof(result));
}

/* ======== Connection callbacks ======== */

static void on_bt_connected(uint8_t conidx, uint16_t conhdl, const gap_bdaddr_t *peer_addr)
{
    (void)conhdl;

    source_connectable_set(false);

    s_local_disconnect_pending = false;
    s_conidx = conidx;
    s_conn_state = BT_STATE_CONNECTING;
    s_has_a2dp = false;
    s_has_hfp = false;
    s_support_a2dp = -1;
    s_support_hfp = -1;
    memset(&s_connected_dev, 0, sizeof(s_connected_dev));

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

    if (!s_connected_dev.name[0]) {
        saved_devices_find_name(s_connected_dev.addr, s_connected_dev.name,
                                sizeof(s_connected_dev.name));
    }

    LISA_LOGI(TAG, "ACL connected, waiting profile: %s [%s]",
              s_connected_dev.name, s_connected_dev.addr);
    connect_timeout_start();
}

static void on_bt_disconnected(uint8_t conidx, uint16_t conhdl, uint16_t reason)
{
    bool connect_failed = (s_conn_state == BT_STATE_CONNECTING);
    bool manual_connect_pending = has_manual_connect_request();
    bool had_profile;
    char addr_copy[18] = {0};
    int disc_reason;

    (void)conhdl;

    if (!connect_failed && conidx != s_conidx) {
        return;
    }

    /* 映射 HCI reason 到简单原因码 */
    disc_reason = BT_REASON_REMOTE;
    if (s_local_disconnect_pending || reason == 0x16) { /* local host terminated */
        disc_reason = BT_REASON_LOCAL;
    } else if (reason == 0x08 || reason == 0x22) { /* connection/LMP response timeout */
        disc_reason = BT_REASON_TIMEOUT;
    } else if (reason == 0x04) { /* page timeout / link loss */
        disc_reason = BT_REASON_LINK_LOSS;
    }

    if (connect_failed) {
        connect_timeout_stop();
        if (s_pending_connect_addr[0]) {
            strncpy(addr_copy, s_pending_connect_addr, sizeof(addr_copy) - 1);
            addr_copy[sizeof(addr_copy) - 1] = '\0';
        }
        clear_pending_connect_addr();
        clear_manual_connect_request();
        s_manual_connect_work_pending = 0;
        s_local_disconnect_pending = false;
        s_conidx = 0xFF;
        s_conn_state = BT_STATE_CONNECT_FAILED;
        s_has_a2dp = false;
        s_has_hfp = false;
        s_support_a2dp = -1;
        s_support_hfp = -1;
        memset(&s_connected_dev, 0, sizeof(s_connected_dev));

        LISA_LOGI(TAG, "Connect failed: %s reason=%d(0x%02x)",
                  addr_copy[0] ? addr_copy : "unknown", disc_reason, reason);

        source_connectable_set(true);

        if (s_cbs.on_state_change) {
            s_cbs.on_state_change(BT_STATE_CONNECT_FAILED,
                                  addr_copy[0] ? addr_copy : NULL, NULL, disc_reason);
        }
        pdk_msg_pub(PDK_MSG_BT_STATE_CHANGED, NULL, 0);

        if (s_reconnect_window_timed_out) {
            LISA_LOGI(TAG, "Reconnect window already expired, stop retry after failed connect");
            return;
        }

        if (s_auto_connect && disc_reason != BT_REASON_LOCAL &&
            s_reconnect_mode == BT_RECONNECT_MODE_NONE) {
            reconnect_start(BT_RECONNECT_MODE_RUNTIME);
        }
        return;
    }

    connect_timeout_stop();
    strncpy(addr_copy, s_connected_dev.addr, sizeof(addr_copy) - 1);
    addr_copy[sizeof(addr_copy) - 1] = '\0';
    had_profile = s_has_a2dp || s_has_hfp;

    LISA_LOGI(TAG, "Disconnected: %s reason=%d(0x%02x)", addr_copy, disc_reason, reason);

    s_play_state = BT_PLAY_STOP;
    s_has_a2dp = false;
    s_has_hfp = false;
    s_support_a2dp = -1;
    s_support_hfp = -1;

#if CONFIG_ACMF_CARD_BT
    if (s_acmf_wq) {
        workqueue_submit(s_acmf_wq, acmf_bt_unregister_work, NULL, 0);
    }
#endif

    s_conn_state = BT_STATE_DISCONNECTED;
    s_conidx = 0xFF;
    clear_pending_connect_addr();
    s_local_disconnect_pending = false;
    memset(&s_connected_dev, 0, sizeof(s_connected_dev));

    source_connectable_set(true);

    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_DISCONNECTED, addr_copy, NULL, disc_reason);
    }
    pdk_msg_pub(PDK_MSG_BT_STATE_CHANGED, NULL, 0);

    if (had_profile) {
        notify_profile_state_change(BT_MANAGER_PROFILE_ALL);
    }

    if (manual_connect_pending) {
        manual_connect_schedule(0);
        return;
    }

    if (!s_auto_connect) {
        reconnect_stop();
        return;
    }

    if (disc_reason == BT_REASON_LOCAL) {
        reconnect_stop();
        return;
    }

    if (disc_reason == BT_REASON_REMOTE) {
        if (s_reconnect_mode == BT_RECONNECT_MODE_BOOT) {
            LISA_LOGI(TAG, "Remote disconnect during auto reconnect, continue reconnect flow");
            return;
        }
        LISA_LOGI(TAG, "Remote disconnect, auto reconnect skipped");
        reconnect_stop();
        return;
    }

    reconnect_start_target(addr_copy);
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
    notify_bt_event(event);
}

/* ======== Profile connection callback ======== */

static void on_bt_profile(uint8_t conidx, int profile, bool connected)
{
    bool was_connected;
    bool old_a2dp;
    bool old_hfp;
    int old_support_a2dp;
    int old_support_hfp;

    if (conidx != s_conidx) {
        return;
    }

    was_connected = (s_conn_state == BT_STATE_CONNECTED);
    old_a2dp = s_has_a2dp;
    old_hfp = s_has_hfp;
    old_support_a2dp = s_support_a2dp;
    old_support_hfp = s_support_hfp;

    if (profile == LISA_BT_PROFILE_A2DP) {
        if (connected) {
            s_has_a2dp = true;
            s_support_a2dp = 1;
        } else {
            if (!s_has_a2dp && s_support_a2dp < 0) {
                s_support_a2dp = 0;
            }
            s_has_a2dp = false;
        }
        LISA_LOGI(TAG, "A2DP %s", connected ? "connected" : "disconnected");
    } else if (profile == LISA_BT_PROFILE_HFP) {
        if (connected) {
            s_has_hfp = true;
            s_support_hfp = 1;
        } else {
            if (!s_has_hfp && s_support_hfp < 0) {
                s_support_hfp = 0;
            }
            s_has_hfp = false;
        }
        LISA_LOGI(TAG, "HFP %s", connected ? "connected" : "disconnected");
    }

    if (!was_connected && connected && (s_has_a2dp || s_has_hfp)) {
        if (s_reconnect_mode != BT_RECONNECT_MODE_BOOT) {
            reconnect_stop();
        }
        connect_timeout_stop();
        clear_pending_connect_addr();
        clear_manual_connect_request();
        s_manual_connect_work_pending = 0;
        s_local_disconnect_pending = false;
        s_conn_state = BT_STATE_CONNECTED;

        LISA_LOGI(TAG, "Connected: %s [%s]", s_connected_dev.name, s_connected_dev.addr);

        /* 保存回连设备列表到 KV（最近连接设备优先） */
        saved_devices_upsert(s_connected_dev.addr, s_connected_dev.name);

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

#if CONFIG_ACMF_CARD_BT
    /* Profile 链路的连接/断开仅代表对端设备此刻支持哪些 profile，
     * 不代表当前要使用哪个。这里只更新声卡的能力位图（同步、非阻塞），
     * 实际 profile 切换由用户在使用时通过 acmf_bt_set_profile() 触发。 */
    {
        uint32_t caps = 0;
        if (s_has_a2dp) caps |= ACMF_BT_PROFILE_CAP_A2DP;
        if (s_has_hfp)  caps |= ACMF_BT_PROFILE_CAP_HFP;
        acmf_bt_set_profile_caps(caps);
    }
#endif

    if (was_connected &&
        (old_a2dp != s_has_a2dp ||
         old_hfp != s_has_hfp ||
         old_support_a2dp != s_support_a2dp ||
         old_support_hfp != s_support_hfp)) {
        if (profile == LISA_BT_PROFILE_A2DP) {
            notify_profile_state_change(BT_MANAGER_PROFILE_A2DP);
        } else if (profile == LISA_BT_PROFILE_HFP) {
            notify_profile_state_change(BT_MANAGER_PROFILE_HFP);
        }
    }
}

/* ======== Public API ======== */

int bt_manager_init(const bt_manager_callbacks_t *cbs)
{
    int auto_val;
    int count_val;
    int timeout_val;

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

    s_reconnect_wq = workqueue_create("bt_reconn", 5, 4, 4096);
    if (!s_reconnect_wq) {
        LISA_LOGE(TAG, "Failed to create reconnect workqueue");
    }

    /* 从 KV 读取自动回连设置 */
    s_auto_connect = CONFIG_MIDDLEWARE_BT_MANAGER_AUTO_RECONNECT_DEFAULT;
    auto_val = s_auto_connect ? 1 : 0;
    if (lisa_kv_get_int(KV_BT_AUTO_CONNECT, &auto_val) == 0) {
        s_auto_connect = (auto_val != 0);
    }

    s_reconnect_device_limit = CONFIG_MIDDLEWARE_BT_MANAGER_RECONNECT_DEVICE_COUNT;
    count_val = s_reconnect_device_limit;
    if (lisa_kv_get_int(KV_BT_RECONNECT_LIMIT, &count_val) == 0 &&
        is_valid_reconnect_device_limit(count_val)) {
        s_reconnect_device_limit = count_val;
    } else {
        lisa_kv_set_int(KV_BT_RECONNECT_LIMIT, s_reconnect_device_limit);
    }

    s_connect_timeout_s = BT_CONNECT_TIMEOUT_DEFAULT_S;
    timeout_val = s_connect_timeout_s;
    if (lisa_kv_get_int(KV_BT_CONNECT_TIMEOUT_S, &timeout_val) == 0 &&
        is_valid_connect_timeout_s(timeout_val)) {
        s_connect_timeout_s = timeout_val;
    } else {
        lisa_kv_set_int(KV_BT_CONNECT_TIMEOUT_S, s_connect_timeout_s);
    }

    saved_devices_load();

    /* 创建扫描超时定时器 */
    s_scan_timer = xTimerCreate("bt_scan", pdMS_TO_TICKS(10000), pdFALSE, NULL, scan_timer_cb);
    s_reconnect_timer = xTimerCreate("bt_reconn", pdMS_TO_TICKS(BT_RECONNECT_PERIOD_MS),
                                     pdTRUE, NULL, reconnect_timer_cb);
    s_connect_timer = xTimerCreate("bt_conn_to",
                                   pdMS_TO_TICKS((uint32_t)s_connect_timeout_s * 1000U),
                                   pdFALSE, NULL, connect_timeout_cb);

    s_initialized = true;
    source_connectable_set(true);

    if (s_auto_connect && s_saved_device_count > 0) {
        LISA_LOGI(TAG, "Boot auto reconnect enabled, saved devices=%d", s_saved_device_count);
        reconnect_start(BT_RECONNECT_MODE_BOOT);
    }

    LISA_LOGI(TAG, "bt_manager initialized");
    return 0;
}

int bt_manager_scan_start(int timeout_sec)
{
    if (timeout_sec < 1 || timeout_sec > 30) {
        return -1;
    }

    s_scan_count = 0;
    s_scanning = true;

    /* 设置扫描超时 */
    xTimerChangePeriod(s_scan_timer, pdMS_TO_TICKS(timeout_sec * 1000), 0);
    xTimerStart(s_scan_timer, 0);

    /* lisa_bluetooth_inquiry_start returns btos_send_event result:
     * pdTRUE(1) = success (message queued), pdFALSE(0) = queue full */
    int ret = lisa_bluetooth_inquiry_start(GAPM_DISC_TYPE_GEN_DISC, 20);
    if (ret == 0) {
        LISA_LOGE(TAG, "inquiry_start failed: queue full");
        s_scanning = false;
        xTimerStop(s_scan_timer, 0);
        return -1;
    }

    LISA_LOGI(TAG, "Scan started, timeout=%ds", timeout_sec);
    return 0;
}

int bt_manager_scan_stop(void)
{
    s_scanning = false;
    xTimerStop(s_scan_timer, 0);
    app_bt_inq_stop();

    if (s_cbs.on_scan_done) {
        s_cbs.on_scan_done(s_scan_count);
    }
    pdk_msg_pub(PDK_MSG_BT_SCAN_DONE, &s_scan_count, sizeof(s_scan_count));

    LISA_LOGI(TAG, "Scan stopped, found %d devices", s_scan_count);
    return 0;
}

static int connect_submit_scan(const char *mac_addr)
{
    int submit_ret;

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
            strncpy(s_pending_connect_addr, mac_addr, sizeof(s_pending_connect_addr) - 1);
            s_pending_connect_addr[sizeof(s_pending_connect_addr) - 1] = '\0';
            s_conn_state = BT_STATE_CONNECTING;
            source_connectable_apply(false);

            if (s_cbs.on_state_change) {
                s_cbs.on_state_change(BT_STATE_CONNECTING, mac_addr, NULL, 0);
            }

            s_scanning = false;
            app_bt_inq_stop();
            saved_devices_update_reconnect_params(mac_addr, &list[i].addr,
                                                  BT_CONNECT_TYPE_SCAN_RESULT,
                                                  list[i].clk_off,
                                                  list[i].mode);
            submit_ret = lisa_bluetooth_connect_by_index((uint8_t)i);
            if (submit_ret != 0) {
                connect_timeout_stop();
                clear_pending_connect_addr();
                s_conn_state = BT_STATE_DISCONNECTED;
                source_connectable_apply(true);
                LISA_LOGE(TAG, "lisa_bluetooth_connect_by_index failed for %s ret=%d",
                          mac_addr, submit_ret);
                return -1;
            }
            connect_timeout_start();
            return 0;
        }
    }

    LISA_LOGW(TAG, "Device %s not found in scan results, fallback to direct connect", mac_addr);
    return connect_submit_direct(mac_addr);
}

static int connect_submit_saved(const bt_saved_device_t *dev)
{
    gap_bdaddr_t addr = {0};
    uint8_t target[6];
    int submit_ret;

    if (!dev || !dev->addr[0] || !dev->has_reconnect_params) {
        return -1;
    }

    if (s_conn_state == BT_STATE_CONNECTED || s_conn_state == BT_STATE_CONNECTING) {
        LISA_LOGW(TAG, "Already connected/connecting");
        return -1;
    }

    if (addr_str_to_bytes(dev->addr, target) != 0) {
        LISA_LOGE(TAG, "Invalid MAC address: %s", dev->addr);
        return -1;
    }

    memcpy(addr.addr, target, sizeof(target));
    addr.addr_type = dev->addr_type;

    strncpy(s_pending_connect_addr, dev->addr, sizeof(s_pending_connect_addr) - 1);
    s_pending_connect_addr[sizeof(s_pending_connect_addr) - 1] = '\0';
    s_conn_state = BT_STATE_CONNECTING;
    source_connectable_apply(false);

    s_scanning = false;
    app_bt_inq_stop();
    LISA_LOGI(TAG, "Reconnect with saved params: %s addr_type=%u type=%u clk_off=0x%04x page_scan=%u",
              dev->addr, dev->addr_type, dev->conn_type, dev->clk_off,
              dev->page_scan_rep_mode);
    submit_ret = lisa_bluetooth_connect_by_addr(&addr);
    if (submit_ret != 0) {
        connect_timeout_stop();
        clear_pending_connect_addr();
        s_conn_state = BT_STATE_DISCONNECTED;
        source_connectable_apply(true);
        LISA_LOGE(TAG, "lisa_bluetooth_connect_by_addr failed for %s ret=%d",
                  dev->addr, submit_ret);
        return -1;
    }

    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_CONNECTING, dev->addr, NULL, 0);
    }

    connect_timeout_start();
    return 0;
}

static int connect_submit_direct(const char *mac_addr)
{
    gap_bdaddr_t addr = {0};
    uint8_t target[6];
    int submit_ret;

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

    strncpy(s_pending_connect_addr, mac_addr, sizeof(s_pending_connect_addr) - 1);
    s_pending_connect_addr[sizeof(s_pending_connect_addr) - 1] = '\0';
    s_conn_state = BT_STATE_CONNECTING;
    source_connectable_apply(false);

    s_scanning = false;
    app_bt_inq_stop();
    LISA_LOGI(TAG, "Connecting to %s by address", mac_addr);
    submit_ret = lisa_bluetooth_connect_by_addr(&addr);
    if (submit_ret != 0) {
        connect_timeout_stop();
        clear_pending_connect_addr();
        s_conn_state = BT_STATE_DISCONNECTED;
        source_connectable_apply(true);
        LISA_LOGE(TAG, "lisa_bluetooth_connect_by_addr failed for %s ret=%d",
                  mac_addr, submit_ret);
        return -1;
    }

    if (s_cbs.on_state_change) {
        s_cbs.on_state_change(BT_STATE_CONNECTING, mac_addr, NULL, 0);
    }

    connect_timeout_start();
    return 0;
}

static int request_manual_connect(const char *mac_addr, bool direct)
{
    uint8_t target[6];
    uint8_t cancel_ret;
    uint8_t disconnect_ret;

    if (!mac_addr) {
        return -1;
    }

    if (addr_str_to_bytes(mac_addr, target) != 0) {
        LISA_LOGE(TAG, "Invalid MAC address: %s", mac_addr);
        return -1;
    }

    reconnect_stop();

    strncpy(s_manual_connect_addr, mac_addr, sizeof(s_manual_connect_addr) - 1);
    s_manual_connect_addr[sizeof(s_manual_connect_addr) - 1] = '\0';
    s_manual_connect_type = direct ? BT_MANUAL_CONNECT_DIRECT : BT_MANUAL_CONNECT_SCAN;

    if (s_conn_state == BT_STATE_CONNECTED) {
        reconnect_stop();
        connect_timeout_stop();
        s_local_disconnect_pending = true;
        LISA_LOGI(TAG, "Manual connect override, disconnect current and switch to %s", mac_addr);
        disconnect_ret = disconnect_connected_by_addr();
        if (disconnect_ret != 0) {
            clear_manual_connect_request();
            s_local_disconnect_pending = false;
            LISA_LOGE(TAG, "lisa_bluetooth_disconnect_by_addr failed for %s", mac_addr);
            return -1;
        }
        return 0;
    }

    if (s_conn_state == BT_STATE_CONNECTING) {
        reconnect_stop();
        connect_timeout_stop();
        LISA_LOGI(TAG, "Manual connect override, cancel current and switch to %s", mac_addr);
        cancel_ret = app_bt_conn_cancel();
        if (cancel_ret == 0) {
            clear_manual_connect_request();
            LISA_LOGE(TAG, "app_bt_conn_cancel enqueue failed for %s", mac_addr);
            return -1;
        }

        s_conn_state = BT_STATE_DISCONNECTED;
        s_conidx = 0xFF;
        s_has_a2dp = false;
        s_has_hfp = false;
        s_local_disconnect_pending = false;
        clear_pending_connect_addr();
        manual_connect_schedule(pdMS_TO_TICKS(300));
        return 0;
    }

    manual_connect_schedule(0);
    return 0;
}

int bt_manager_connect(const char *mac_addr)
{
    return request_manual_connect(mac_addr, false);
}

int bt_manager_connect_direct(const char *mac_addr)
{
    return request_manual_connect(mac_addr, true);
}

int bt_manager_disconnect(void)
{
    if (s_conn_state != BT_STATE_CONNECTED) {
        return -1;
    }

    reconnect_stop();
    connect_timeout_stop();
    s_local_disconnect_pending = true;
    LISA_LOGI(TAG, "Disconnecting conidx=%d", s_conidx);
    if (disconnect_connected_by_addr() != 0) {
        s_local_disconnect_pending = false;
        return -1;
    }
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
    if (!mac_addr) {
        return -1;
    }

    saved_devices_remove(mac_addr);
    return 0;
}

int bt_manager_delete_all_paired(void)
{
    saved_devices_clear();
    return 0;
}

int bt_manager_get_paired_count(void)
{
    return s_saved_device_count;
}

int bt_manager_get_paired_info(int index, bt_paired_device_info_t *info)
{
    if (!info || index < 0 || index >= s_saved_device_count) {
        return -1;
    }

    memset(info, 0, sizeof(*info));
    strncpy(info->addr, s_saved_devices[index].addr, sizeof(info->addr) - 1);
    info->addr[sizeof(info->addr) - 1] = '\0';
    strncpy(info->name, s_saved_devices[index].name, sizeof(info->name) - 1);
    info->name[sizeof(info->name) - 1] = '\0';

    return 0;
}

int bt_manager_set_reconnect_device_count(int count)
{
    if (!is_valid_reconnect_device_limit(count)) {
        return -1;
    }

    s_reconnect_device_limit = count;
    lisa_kv_set_int(KV_BT_RECONNECT_LIMIT, count);

    if (saved_devices_apply_limit()) {
        saved_devices_persist();
    }

    if (s_saved_device_count == 0) {
        reconnect_stop();
    } else if (s_auto_connect && s_initialized &&
               s_conn_state != BT_STATE_CONNECTED) {
        reconnect_start(BT_RECONNECT_MODE_RUNTIME);
    }

    LISA_LOGI(TAG, "Auto reconnect device limit: %d", count);
    return 0;
}

int bt_manager_get_reconnect_device_count(void)
{
    return s_reconnect_device_limit;
}

int bt_manager_set_reconnect_timeout_s(int timeout_s)
{
    if (!is_valid_connect_timeout_s(timeout_s)) {
        return -1;
    }

    s_connect_timeout_s = timeout_s;
    lisa_kv_set_int(KV_BT_CONNECT_TIMEOUT_S, timeout_s);

    if (s_conn_state == BT_STATE_CONNECTING) {
        connect_timeout_start();
    }

    LISA_LOGI(TAG, "Auto reconnect timeout: %ds", timeout_s);
    return 0;
}

int bt_manager_get_reconnect_timeout_s(void)
{
    return s_connect_timeout_s;
}

int bt_manager_set_reconnect_enable(bool enable)
{
    s_auto_connect = enable;
    lisa_kv_set_int(KV_BT_AUTO_CONNECT, enable ? 1 : 0);

    if (!enable) {
        reconnect_stop();
    } else if (s_initialized &&
               s_conn_state != BT_STATE_CONNECTED &&
               s_saved_device_count > 0) {
        reconnect_start(BT_RECONNECT_MODE_RUNTIME);
    }

    LISA_LOGI(TAG, "Auto reconnect: %s", enable ? "enabled" : "disabled");
    return 0;
}

bool bt_manager_get_reconnect_enable(void)
{
    return s_auto_connect;
}

int bt_manager_set_auto_connect(bool enable)
{
    return bt_manager_set_reconnect_enable(enable);
}

bool bt_manager_get_auto_connect(void)
{
    return bt_manager_get_reconnect_enable();
}

bool bt_manager_get_mic_support(void)
{
    return s_has_hfp;
}

int bt_manager_get_profile_state(bt_profile_state_t *state)
{
    if (!state) {
        return -1;
    }

    fill_profile_state(state);
    return 0;
}

int bt_manager_get_profile_info(bt_profile_info_t *info)
{
    if (!info) {
        return -1;
    }

    fill_profile_info(info);
    return 0;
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
