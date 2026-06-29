#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "cmd.h"
#include "shell.h"

#include "FreeRTOS.h"
#include "sys/reboot.h"
#include "chip.h"
#include "Driver_GPIO.h"
#include "IOMuxManager.h"
#include "task.h"
#include "uboot_ota_api.h"

#define OTA_SD_PREFIX "/SD:/"
#define OTA_TF_PATH_MAX UBOOT_OTA_PATH_MAX
#define OTA_TF_FS_PATH_MAX (OTA_TF_PATH_MAX + 5u)

#ifndef CONFIG_APP_OTA_DEFAULT_TF_PATH
#define CONFIG_APP_OTA_DEFAULT_TF_PATH "download/update.txz"
#endif

#ifndef CONFIG_APP_OTA_LOG_DRAIN_DELAY_MS
#define CONFIG_APP_OTA_LOG_DRAIN_DELAY_MS 200
#endif

static int ota_source_is_flash(void)
{
#if defined(CONFIG_APP_OTA_SOURCE_FLASH)
    return 1;
#else
    return 0;
#endif
}

static const char *ota_configured_source_name(void)
{
    return ota_source_is_flash() ? "flash" : "tf";
}

static const char *ota_default_tf_path(void)
{
    return CONFIG_APP_OTA_DEFAULT_TF_PATH;
}

static void ota_flush_log(void)
{
    vTaskDelay(pdMS_TO_TICKS(CONFIG_APP_OTA_LOG_DRAIN_DELAY_MS));
}

static void ota_keep_power_latch_before_reset(void)
{
    GPIO_SetDir(GPIOB(), (1u << 3), CSK_GPIO_DIR_OUTPUT);
    GPIO_PinWrite(GPIOB(), (1u << 3), 1);

    AON_IOMuxManager_PinConfigure(CSK_IOMUX_PAD_B, 3, CSK_AON_IOMUX_FUNC_NORMAL);
    IOMuxManager_PinForce(CSK_IOMUX_PAD_B, 3, HAL_IOMUX_FORCE_OUT_HIGH);
    AON_IOMuxManager_PinForce(CSK_IOMUX_PAD_B, 3, HAL_IOMUX_FORCE_OUT_HIGH);

    /* Keep PB3/PWR_LOCK driven high across the software-reset window. */
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all &= ~(0b1111 << 21);
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all |= (0b1110 << 21);
    __COMPILER_BARRIER();
}

static int ota_path_is_unsafe(const char *path)
{
    size_t len;

    if (path == NULL || path[0] == '\0') {
        return 1;
    }

    len = strlen(path);
    if (strcmp(path, "..") == 0 || strncmp(path, "../", 3u) == 0) {
        return 1;
    }

    return strstr(path, "/../") != NULL ||
           (len >= 3u && strcmp(path + len - 3u, "/..") == 0);
}

static int ota_normalize_tf_path(const char *input, char *out, size_t out_size)
{
    const char *path = input;
    size_t len;

    if (out == NULL || out_size == 0u) {
        return -1;
    }

    if (path == NULL || path[0] == '\0') {
        path = ota_default_tf_path();
    }

    if (strncmp(path, OTA_SD_PREFIX, strlen(OTA_SD_PREFIX)) == 0) {
        path += strlen(OTA_SD_PREFIX);
    } else if (path[0] == '/') {
        path += 1;
    }

    if (ota_path_is_unsafe(path) != 0) {
        out[0] = '\0';
        return -1;
    }

    len = strlen(path);
    if (len == 0u || len >= OTA_TF_PATH_MAX || len >= out_size) {
        out[0] = '\0';
        return -1;
    }

    memcpy(out, path, len + 1u);
    return 0;
}

static int ota_make_tf_fs_path(const char *input, char *out, size_t out_size)
{
    char request_path[OTA_TF_PATH_MAX];
    int written;

    if (out == NULL || out_size == 0u) {
        return -1;
    }

    if (ota_normalize_tf_path(input, request_path, sizeof(request_path)) != 0) {
        out[0] = '\0';
        return -1;
    }

    written = snprintf(out, out_size, OTA_SD_PREFIX "%s", request_path);
    if (written < 0 || (size_t)written >= out_size) {
        out[0] = '\0';
        return -1;
    }

    return 0;
}

static int ota_check_tf(const char *path)
{
    char fs_path[OTA_TF_FS_PATH_MAX];
    FILE *fp;

    if (ota_make_tf_fs_path(path, fs_path, sizeof(fs_path)) != 0) {
        return -1;
    }

    fp = fopen(fs_path, "rb");
    if (fp == NULL) {
        return -1;
    }

    fclose(fp);
    return 0;
}

static const char *ota_source_name(uboot_ota_source_t source)
{
    switch (source) {
    case UBOOT_OTA_SOURCE_FLASH:
        return "flash";
    case UBOOT_OTA_SOURCE_TF:
        return "tf";
    default:
        return "unknown";
    }
}

static const char *ota_reason_name(uboot_ota_failure_reason_t reason)
{
    switch (reason) {
    case UBOOT_OTA_FAILURE_NONE:
        return "none";
    case UBOOT_OTA_FAILURE_BAD_REQUEST:
        return "bad_request";
    case UBOOT_OTA_FAILURE_SOURCE_UNAVAILABLE:
        return "source_unavailable";
    case UBOOT_OTA_FAILURE_SOURCE_IO:
        return "source_io";
    case UBOOT_OTA_FAILURE_PACKAGE_INVALID:
        return "package_invalid";
    case UBOOT_OTA_FAILURE_MANIFEST_INVALID:
        return "manifest_invalid";
    case UBOOT_OTA_FAILURE_IMAGE_MISSING:
        return "image_missing";
    case UBOOT_OTA_FAILURE_IMAGE_VERIFY_FAILED:
        return "image_verify_failed";
    case UBOOT_OTA_FAILURE_APPLY_FAILED:
        return "apply_failed";
    case UBOOT_OTA_FAILURE_INTERNAL:
        return "internal";
    default:
        return "unknown";
    }
}

static const char *ota_detail_name(uboot_ota_failure_detail_t detail)
{
    switch (detail) {
    case UBOOT_OTA_FAILURE_DETAIL_NONE:
        return "none";
    case UBOOT_OTA_FAILURE_DETAIL_REQUEST_CONVERT_FAILED:
        return "request_convert_failed";
    case UBOOT_OTA_FAILURE_DETAIL_FLASH_RANGE_INVALID:
        return "flash_range_invalid";
    case UBOOT_OTA_FAILURE_DETAIL_TF_PATH_INVALID:
        return "tf_path_invalid";
    case UBOOT_OTA_FAILURE_DETAIL_TF_OPEN_FAILED:
        return "tf_open_failed";
    case UBOOT_OTA_FAILURE_DETAIL_SOURCE_READ_FAILED:
        return "source_read_failed";
    case UBOOT_OTA_FAILURE_DETAIL_PACKAGE_FORMAT_UNSUPPORTED:
        return "package_format_unsupported";
    case UBOOT_OTA_FAILURE_DETAIL_PACKAGE_TRUNCATED:
        return "package_truncated";
    case UBOOT_OTA_FAILURE_DETAIL_TAR_PARSE_FAILED:
        return "tar_parse_failed";
    case UBOOT_OTA_FAILURE_DETAIL_MANIFEST_MISSING:
        return "manifest_missing";
    case UBOOT_OTA_FAILURE_DETAIL_MANIFEST_PARSE_FAILED:
        return "manifest_parse_failed";
    case UBOOT_OTA_FAILURE_DETAIL_MANIFEST_SCHEMA_INVALID:
        return "manifest_schema_invalid";
    case UBOOT_OTA_FAILURE_DETAIL_IMAGE_ENTRY_MISSING:
        return "image_entry_missing";
    case UBOOT_OTA_FAILURE_DETAIL_IMAGE_INCOMPLETE:
        return "image_incomplete";
    case UBOOT_OTA_FAILURE_DETAIL_IMAGE_MD5_NOT_VERIFIED:
        return "image_md5_not_verified";
    case UBOOT_OTA_FAILURE_DETAIL_IMAGE_MD5_MISMATCH:
        return "image_md5_mismatch";
    case UBOOT_OTA_FAILURE_DETAIL_PARTITION_NOT_FOUND:
        return "partition_not_found";
    case UBOOT_OTA_FAILURE_DETAIL_FLASH_ERASE_FAILED:
        return "flash_erase_failed";
    case UBOOT_OTA_FAILURE_DETAIL_FLASH_WRITE_FAILED:
        return "flash_write_failed";
    case UBOOT_OTA_FAILURE_DETAIL_FLASH_VERIFY_FAILED:
        return "flash_verify_failed";
    case UBOOT_OTA_FAILURE_DETAIL_UNKNOWN:
        return "unknown";
    default:
        return "unknown";
    }
}

static const char *ota_arg_path(int argc, char **argv)
{
    return (argc > 0) ? argv[0] : NULL;
}

static int ota_parse_u32(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed;

    if (text == NULL || text[0] == '\0' || text[0] == '-' || value == NULL) {
        return -1;
    }

    parsed = strtoul(text, &end, 0);
    if (end == text || end == NULL || *end != '\0' || parsed > UINT32_MAX) {
        return -1;
    }

    *value = (uint32_t)parsed;
    return 0;
}

static int ota_flash_args(int argc, char **argv, uint32_t *offset, uint32_t *size)
{
    uint32_t parsed_offset;
    uint32_t parsed_size;

    if (argc != 2 ||
        ota_parse_u32(argv[0], &parsed_offset) != 0 ||
        ota_parse_u32(argv[1], &parsed_size) != 0) {
        return -1;
    }

    if (parsed_size == 0U) {
        return -1;
    }

    *offset = parsed_offset;
    *size = parsed_size;
    return 0;
}

static int ota_cmd_check(int argc, char **argv)
{
    const char *input = ota_arg_path(argc, argv);
    char request_path[OTA_TF_PATH_MAX];
    char fs_path[OTA_TF_FS_PATH_MAX];

    if (ota_source_is_flash()) {
        uint32_t offset;
        uint32_t size;

        if (ota_flash_args(argc, argv, &offset, &size) != 0) {
            printf("invalid flash OTA package args: ota check <offset> <size>\n");
            return -1;
        }

        printf("OTA flash package ready: offset=0x%lx size=0x%lx\n",
               (unsigned long)offset, (unsigned long)size);
        return 0;
    }

    if (ota_normalize_tf_path(input, request_path, sizeof(request_path)) != 0 ||
        ota_make_tf_fs_path(input, fs_path, sizeof(fs_path)) != 0) {
        printf("invalid OTA TF path\n");
        return -1;
    }

    if (ota_check_tf(input) != 0) {
        printf("OTA package not found: %s\n", fs_path);
        return -1;
    }

    printf("OTA package ready: request=%s fs=%s\n", request_path, fs_path);
    return 0;
}

static int ota_cmd_request(int argc, char **argv)
{
    const char *input = ota_arg_path(argc, argv);
    char request_path[OTA_TF_PATH_MAX];
    int ret;

    if (ota_source_is_flash()) {
        uint32_t offset;
        uint32_t size;

        if (ota_flash_args(argc, argv, &offset, &size) != 0) {
            printf("invalid flash OTA package args: ota request <offset> <size>\n");
            return -1;
        }

        ret = uboot_ota_start_from_flash(offset, size);
        if (ret != 0) {
            printf("OTA flash request failed: %d\n", ret);
            return ret;
        }

        printf("OTA flash request saved: offset=0x%lx size=0x%lx\n",
               (unsigned long)offset, (unsigned long)size);
        return 0;
    }

    if (ota_normalize_tf_path(input, request_path, sizeof(request_path)) != 0) {
        printf("invalid OTA TF path\n");
        return -1;
    }

    ret = uboot_ota_start_from_tf(request_path);
    if (ret != 0) {
        printf("OTA request failed: %d\n", ret);
        return ret;
    }

    printf("OTA request saved: tf path=%s\n", request_path);
    return 0;
}

static int ota_cmd_start(int argc, char **argv)
{
    const char *input = ota_arg_path(argc, argv);
    char request_path[OTA_TF_PATH_MAX];
    int ret;

    if (ota_source_is_flash()) {
        uint32_t offset;
        uint32_t size;

        if (ota_flash_args(argc, argv, &offset, &size) != 0) {
            printf("invalid flash OTA package args: ota start <offset> <size>\n");
            return -1;
        }

        printf("Starting flash OTA: offset=0x%lx size=0x%lx\n",
               (unsigned long)offset, (unsigned long)size);
        ret = uboot_ota_start_from_flash(offset, size);
        if (ret != 0) {
            printf("OTA flash start failed: %d\n", ret);
            return ret;
        }

        ota_flush_log();
        ota_keep_power_latch_before_reset();
        sys_reboot(SYS_REBOOT_SOFT);
        return 0;
    }

    if (ota_normalize_tf_path(input, request_path, sizeof(request_path)) != 0) {
        printf("invalid OTA TF path\n");
        return -1;
    }

    printf("Starting TF OTA: %s\n", request_path);
    ret = ota_check_tf(input);
    if (ret != 0) {
        printf("OTA package not found\n");
        return ret;
    }

    ret = uboot_ota_start_from_tf(request_path);
    if (ret != 0) {
        printf("OTA start failed: %d\n", ret);
        return ret;
    }

    ota_flush_log();
    ota_keep_power_latch_before_reset();
    sys_reboot(SYS_REBOOT_SOFT);
    return 0;
}

static int ota_cmd_failure(int argc, char **argv)
{
    uboot_ota_failure_info_t info;
    int ret;

    (void)argc;
    (void)argv;

    ret = uboot_ota_get_last_failure(&info);
    if (ret != 0) {
        printf("get OTA failure failed: %d\n", ret);
        return ret;
    }

    printf("source: %s (%d)\n", ota_source_name(info.source), (int)info.source);
    printf("reason: %s (%d)\n", ota_reason_name(info.reason), (int)info.reason);
    printf("detail: %s (%d)\n", ota_detail_name(info.detail), (int)info.detail);
    return 0;
}
static int ota_cmd_reboot(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("soft rebooting without OTA request\n");
    ota_flush_log();
    ota_keep_power_latch_before_reset();
    sys_reboot(SYS_REBOOT_SOFT);
    return 0;
}
static int ota_cmd_help(int argc, char **argv);
static const struct listen_cmd_t g_ota_cmds[] = {
    {"check", ota_cmd_check, "ota check [tf_path] | ota check <offset> <size>"},
    {"request", ota_cmd_request, "ota request [tf_path] | ota request <offset> <size>"},
    {"start", ota_cmd_start, "ota start [tf_path] | ota start <offset> <size>"},
    {"failure", ota_cmd_failure, "ota failure"},
    {"reboot", ota_cmd_reboot, "ota reboot"},
    {"help", ota_cmd_help, NULL},
};

static int ota_cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("configured source: %s\n", ota_configured_source_name());
    if (ota_source_is_flash()) {
        printf("flash args: offset and size are required\n");
    } else {
        printf("default tf path: %s\n", ota_default_tf_path());
    }
    for (size_t i = 0; i < sizeof(g_ota_cmds) / sizeof(g_ota_cmds[0]); ++i) {
        if (g_ota_cmds[i].help != NULL) {
            printf("%-12s: %s\n", g_ota_cmds[i].name, g_ota_cmds[i].help);
        }
    }
    return 0;
}

static int ota_cmd_handler(int argc, char **argv)
{
    if (argc < 2) {
        return ota_cmd_help(argc, argv);
    }

    for (size_t i = 0; i < sizeof(g_ota_cmds) / sizeof(g_ota_cmds[0]); ++i) {
        if (strcmp(g_ota_cmds[i].name, argv[1]) == 0) {
            return g_ota_cmds[i].exec(argc - 2, argv + 2);
        }
    }

    return ota_cmd_help(argc, argv);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 ota, ota_cmd_handler, OTA command group);
