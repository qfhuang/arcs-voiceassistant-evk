/**
 * @file vendor.c
 * @brief vendor_storage 相关 shell 命令: SN / BT MAC 读写, vendor_storage 整片擦除。
 *
 * WiFi MAC 的读写命令(vendor_mac_write/read)由 src/middleware/vendor_storage/
 * 内部注册, 本文件补齐 SN / BT MAC 通道和整片擦除入口, 不引入新的 vendor_ops API。
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lisa_device.h"
#include "lisa_flash.h"
#include "shell.h"

#include "vendor_ops.h"

#define TAG "vendor_cli"
#include "lisa_log.h"

/* SN 字符串最大长度(含结束符), 固定缓冲, 保证 write/read 用同一 size */
#define VENDOR_CLI_SN_MAX_LEN  32

static int cmd_vendor_sn_write(int argc, char **argv)
{
    if (argc < 2) {
        LOGE("Usage: vendor_sn_write <sn_string>");
        return -1;
    }

    size_t len = strnlen(argv[1], VENDOR_CLI_SN_MAX_LEN);
    if (len == 0 || len >= VENDOR_CLI_SN_MAX_LEN) {
        LOGE("SN length must be in [1, %d)", VENDOR_CLI_SN_MAX_LEN);
        return -1;
    }

    char buf[VENDOR_CLI_SN_MAX_LEN] = {0};
    memcpy(buf, argv[1], len);
    if (vendor_storage_write(VENDOR_SN_ID, buf, sizeof(buf)) < 0) {
        LOGE("Failed to write SN");
        return -1;
    }
    LOGI("SN written: %s", argv[1]);
    return 0;
}

static int cmd_vendor_sn_read(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    char sn[VENDOR_CLI_SN_MAX_LEN] = {0};

    if (vendor_storage_read(VENDOR_SN_ID, sn, sizeof(sn)) < 0) {
        LOGE("Failed to read SN");
        return -1;
    }
    sn[sizeof(sn) - 1] = '\0';
    LOGI("SN: %s", sn);
    return 0;
}

static int cmd_vendor_bt_mac_write(int argc, char **argv)
{
    if (argc < 2) {
        LOGE("Usage: vendor_bt_mac_write <XX:XX:XX:XX:XX:XX>");
        return -1;
    }

    uint8_t mac[6];
    if (sscanf(argv[1], "%02hhx:%02hhx:%02hhx:%02hhx:%02hhx:%02hhx",
               &mac[0], &mac[1], &mac[2],
               &mac[3], &mac[4], &mac[5]) != 6) {
        LOGE("Invalid BT MAC format");
        return -1;
    }

    if (vendor_storage_write(VENDOR_BT_MAC_ID, mac, sizeof(mac)) < 0) {
        LOGE("Failed to write BT MAC");
        return -1;
    }
    LOGI("BT MAC written: %02x:%02x:%02x:%02x:%02x:%02x",
         mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return 0;
}

static int cmd_vendor_bt_mac_read(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    uint8_t mac[6];

    if (vendor_storage_read(VENDOR_BT_MAC_ID, mac, sizeof(mac)) < 0) {
        LOGE("Failed to read BT MAC");
        return -1;
    }
    LOGI("BT MAC: %02x:%02x:%02x:%02x:%02x:%02x",
         mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return 0;
}

static int cmd_vendor_storage_erase(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    lisa_device_t *flash = lisa_device_get("flash0");
    if (!flash || !lisa_device_ready(flash)) {
        LOGE("Flash device not ready");
        return -1;
    }

    if (lisa_flash_erase(flash, CONFIG_VENDOR_STORAGE_OFFSET,
                         (uint32_t)CONFIG_VENDOR_STORAGE_SIZE) < 0) {
        LOGE("Failed to erase vendor storage");
        return -1;
    }
    LOGI("Vendor storage erased (MAC & SN cleared)");
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vendor_sn_write, cmd_vendor_sn_write, "Write device SN");
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vendor_sn_read, cmd_vendor_sn_read, "Read device SN");
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vendor_bt_mac_write, cmd_vendor_bt_mac_write, "Write BT mac (XX:XX:XX:XX:XX:XX)");
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vendor_bt_mac_read, cmd_vendor_bt_mac_read, "Read BT mac");
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vendor_storage_erase, cmd_vendor_storage_erase, "Erase whole vendor storage (MAC+SN+BT)");
