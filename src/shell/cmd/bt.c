#include "stdint.h"
#include "stdio.h"
#include "string.h"
#include "stdlib.h"
#include "stddef.h"

#include "shell.h"
#include "cmd.h"
#include "bt_manager.h"

#define TAG "shell-bt"
#include "lisa_log.h"

/* ======== Static state ======== */
static bool s_bt_inited = false;

/* ======== Callbacks ======== */
static void shell_on_scan_result(const bt_scan_result_t *result)
{
    printf("[%d] %s (%s) RSSI:%d Type:%d\n", result->index, result->name, result->addr,
           result->rssi, result->type);
}

static void shell_on_scan_done(int count)
{
    printf("Scan done, found %d device(s)\n", count);
}

static void shell_on_state_change(int state, const char *addr, const char *name, int reason)
{
    const char *state_str;
    switch (state) {
    case BT_STATE_DISCONNECTED:
        state_str = "DISCONNECTED";
        break;
    case BT_STATE_CONNECTING:
        state_str = "CONNECTING";
        break;
    case BT_STATE_CONNECTED:
        state_str = "CONNECTED";
        break;
    case BT_STATE_CONNECT_FAILED:
        state_str = "CONNECT_FAILED";
        break;
    default:
        state_str = "UNKNOWN";
        break;
    }
    printf("BT state: %s, addr: %s, name: %s, reason: %d\n", state_str, addr ? addr : "N/A",
           name ? name : "N/A", reason);
}

static void shell_on_event(int event)
{
    const char *evt_str;
    switch (event) {
    case BT_EVT_PLAY_PAUSE:
        evt_str = "PLAY_PAUSE";
        break;
    case BT_EVT_NEXT:
        evt_str = "NEXT";
        break;
    case BT_EVT_PREV:
        evt_str = "PREV";
        break;
    case BT_EVT_VOL_UP:
        evt_str = "VOL_UP";
        break;
    case BT_EVT_VOL_DOWN:
        evt_str = "VOL_DOWN";
        break;
    case BT_EVT_CALL_ACCEPT:
        evt_str = "CALL_ACCEPT";
        break;
    case BT_EVT_CALL_REJECT:
        evt_str = "CALL_REJECT";
        break;
    default:
        evt_str = "UNKNOWN";
        break;
    }
    printf("BT event: %s (%d)\n", evt_str, event);
}

static bt_manager_callbacks_t s_shell_cbs = {
    .on_scan_result = shell_on_scan_result,
    .on_scan_done = shell_on_scan_done,
    .on_state_change = shell_on_state_change,
    .on_event = shell_on_event,
};

static int ensure_bt_init(void)
{
    if (s_bt_inited) {
        return 0;
    }
    /* bt_manager_init() is idempotent (s_initialized guard inside).
     * If app layer already called it, this returns 0 but shell callbacks
     * are silently dropped — acceptable since bt_manager publishes ebus
     * messages regardless. Shell callbacks are supplementary output only. */
    int ret = bt_manager_init(&s_shell_cbs);
    if (ret != 0) {
        printf("bt_manager_init failed: %d\n", ret);
        return ret;
    }
    s_bt_inited = true;
    LISA_LOGI(TAG, "bt_manager initialized from shell");
    return 0;
}

/* ======== bt_scan [timeout_sec] ======== */
static int bt_scan_handler(int argc, char **argv)
{
    if (ensure_bt_init() != 0) {
        return -1;
    }

    int timeout = 10;
    if (argc >= 2) {
        timeout = atoi(argv[1]);
        if (timeout <= 0) {
            printf("Invalid timeout, using default 10s\n");
            timeout = 10;
        }
    }

    printf("Starting BT scan for %d seconds...\n", timeout);
    int ret = bt_manager_scan_start(timeout);
    if (ret != 0) {
        printf("bt_manager_scan_start failed: %d\n", ret);
        return -1;
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, bt_scan,
                 bt_scan_handler, scan bluetooth devices [timeout_sec]);

/* ======== bt_scan_stop ======== */
static int bt_scan_stop_handler(int argc, char **argv)
{
    if (ensure_bt_init() != 0) {
        return -1;
    }

    int ret = bt_manager_scan_stop();
    if (ret != 0) {
        printf("bt_manager_scan_stop failed: %d\n", ret);
        return -1;
    }
    printf("BT scan stopped\n");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 bt_scan_stop, bt_scan_stop_handler, stop bluetooth scan);

/* ======== bt_connect <mac_addr> ======== */
static int bt_connect_handler(int argc, char **argv)
{
    if (ensure_bt_init() != 0) {
        return -1;
    }

    if (argc < 2) {
        printf("Usage: bt_connect <XX:XX:XX:XX:XX:XX>\n");
        return -1;
    }

    const char *mac = argv[1];

    /* Basic MAC format validation: 17 chars, colons at positions 2,5,8,11,14 */
    bool valid = (strlen(mac) == 17);
    if (valid) {
        for (int i = 0; i < 17; i++) {
            if (i == 2 || i == 5 || i == 8 || i == 11 || i == 14) {
                if (mac[i] != ':') {
                    valid = false;
                    break;
                }
            }
        }
    }

    if (!valid) {
        printf("Invalid MAC format. Expected: XX:XX:XX:XX:XX:XX\n");
        return -1;
    }

    printf("Connecting to %s...\n", mac);
    int ret = bt_manager_connect(mac);
    if (ret != 0) {
        printf("bt_manager_connect failed: %d\n", ret);
        return -1;
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, bt_connect,
                 bt_connect_handler, connect to bluetooth device <mac_addr>);

/* ======== bt_disconnect ======== */
static int bt_disconnect_handler(int argc, char **argv)
{
    if (ensure_bt_init() != 0) {
        return -1;
    }

    int ret = bt_manager_disconnect();
    if (ret != 0) {
        printf("bt_manager_disconnect failed: %d\n", ret);
        return -1;
    }
    printf("BT disconnect requested\n");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 bt_disconnect, bt_disconnect_handler, disconnect bluetooth);

/* ======== bt_status ======== */
static int bt_status_handler(int argc, char **argv)
{
    printf("=== BT Status ===\n");

    /* Connection */
    bool connected = bt_manager_is_connected();
    printf("Connection: %s\n", connected ? "CONNECTED" : "DISCONNECTED");

    if (connected) {
        bt_device_info_t info;
        if (bt_manager_get_connected_info(&info) == 0) {
            printf("  Name:    %s\n", info.name);
            printf("  Address: %s\n", info.addr);
            printf("  Type:    %d\n", info.type);
            if (info.battery >= 0) {
                printf("  Battery: %d%%\n", info.battery);
            } else {
                printf("  Battery: N/A\n");
            }
        }
    }

    /* Play state */
    int play = bt_manager_get_play_state();
    const char *play_str;
    switch (play) {
    case BT_PLAY_STOP:
        play_str = "STOP";
        break;
    case BT_PLAY_PLAYING:
        play_str = "PLAYING";
        break;
    case BT_PLAY_PAUSED:
        play_str = "PAUSED";
        break;
    default:
        play_str = "UNKNOWN";
        break;
    }
    printf("Play state: %s\n", play_str);

    /* Auto-connect */
    printf("Auto-connect: %s\n", bt_manager_get_auto_connect() ? "ON" : "OFF");

    printf("=================\n");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN, bt_status,
                 bt_status_handler, show bluetooth status);
