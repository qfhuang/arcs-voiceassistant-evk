#include "shell.h"
#include "chip.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "timers.h"

#include "PowerManager.h"
#include "boot_config.h"
#include "boot_mem_chunk.h"
#include "adb/adb_sync_ext_disk.h"
#include "disk/disk_access.h"
#include "lsfs.h"
#include "sha256.h"

#define ROOT_CMD (1 << 0)
#define SHA256_BUF_CNT 2

SHELL_EXPORT_USER(ROOT_CMD, root, listenai, root);

#ifdef BOOT_RECOVERY_SHELL_CMDS_UNIT_TEST
#define BOOT_RECOVERY_SHELL_TESTABLE
#else
#define BOOT_RECOVERY_SHELL_TESTABLE static
#endif

static uint8_t boot_upgrade_mode;
static uint32_t boot_handshake_ok;
static uint8_t boot_need_handshake;
static uint8_t boot_handshake_timeout_backup;

extern int boot_watchdog_feed(void);

bool boot_handshake_is_need(void)
{
    return boot_need_handshake != 0;
}

bool boot_handshake_is_ok(void)
{
    return boot_handshake_ok != 0;
}

void boot_handshake(bool ok)
{
    boot_handshake_ok = ok ? 1u : 0u;
}

static void boot_upgrade_mode_set(bool enter)
{
    boot_upgrade_mode = enter ? 1u : 0u;
}

uint8_t boot_upgrade_mode_get(void)
{
    return boot_upgrade_mode;
}

static bool boot_recovery_shell_arg_match(const char *arg, const char *full)
{
    if (arg == NULL || full == NULL || arg[0] == '\0') {
        return false;
    }

    return strncmp(full, arg, strlen(arg)) == 0;
}

BOOT_RECOVERY_SHELL_TESTABLE int boot_recovery_shell_upgrade_command(int argc, char *argv[])
{
    Shell *sh = shellGetCurrent();

    if (argc != 2) {
        shellPrint(sh, "Usage: upgrade [enter/exit/status]\r\n");
        return -1;
    }

    if (boot_recovery_shell_arg_match(argv[1], "enter")) {
        shellPrint(sh, "upgrade enter successfully\r\n");
        boot_upgrade_mode_set(true);
        return 0;
    }

    if (boot_recovery_shell_arg_match(argv[1], "exit")) {
        shellPrint(sh, "upgrade exit successfully\r\n");
        boot_upgrade_mode_set(false);
        return 0;
    }

    if (boot_recovery_shell_arg_match(argv[1], "status")) {
        shellPrint(sh, "upgrade status: %s\r\n",
                   boot_upgrade_mode_get() ? "enter" : "exit");
        return 0;
    }

    shellPrint(sh, "Usage: upgrade [enter/exit/status]\r\n");
    return -1;
}
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(ROOT_CMD) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                     SHELL_CMD_DISABLE_RETURN,
                 upgrade, boot_recovery_shell_upgrade_command, upgrade boot);

static bool boot_recovery_shell_raw_disk_access(const char *path)
{
    return path != NULL && strncmp(path, "/RAW/", strlen("/RAW/")) == 0;
}

BOOT_RECOVERY_SHELL_TESTABLE int boot_recovery_shell_raw_disk_get_info_by_path(char *path, char **name,
                                                                                uint64_t *addr, uint64_t *size)
{
    char *disk_end;
    char *addr_token;
    char *size_token;
    char *endptr = NULL;

    if (path == NULL || name == NULL || addr == NULL || size == NULL) {
        return -1;
    }

    if (strncmp(path, "/RAW/", strlen("/RAW/")) != 0) {
        return -1;
    }

    *addr = 0;
    *size = 0;
    *name = path + strlen("/RAW/");
    if ((*name)[0] == '\0') {
        return -1;
    }

    disk_end = strchr(*name, '/');
    if (disk_end == NULL || disk_end == *name) {
        return -1;
    }
    *disk_end = '\0';

    addr_token = disk_end + 1;
    size_token = strchr(addr_token, '/');
    if (size_token == NULL || size_token == addr_token) {
        return -1;
    }
    *size_token = '\0';
    size_token++;
    if (size_token[0] == '\0' || strchr(size_token, '/') != NULL) {
        return -1;
    }

    *addr = strtoull(addr_token, &endptr, 16);
    if (endptr == addr_token || *endptr != '\0') {
        return -1;
    }

    *size = strtoull(size_token, &endptr, 16);
    if (endptr == size_token || *endptr != '\0' || *size == 0u) {
        return -1;
    }

    return 0;
}

static void boot_recovery_shell_sha256_update_callback(void *ctx, const uint8_t *data,
                                                       uint32_t len, void *user_data)
{
    QueueHandle_t inq = (QueueHandle_t)user_data;

    (void)ctx;
    (void)len;
    if (inq != NULL) {
        xQueueSend(inq, &data, portMAX_DELAY);
    }
}

static void boot_recovery_shell_print_progress(Shell *sh, uint64_t done, uint64_t total,
                                               uint8_t *last_progress)
{
    uint8_t progress;

    if (sh == NULL || total == 0u || last_progress == NULL) {
        return;
    }

    progress = (uint8_t)((done * 100u) / total);
    if (progress != *last_progress) {
        *last_progress = progress;
        shellPrint(sh, "[%3d%%]\r", progress);
    }
}

static int boot_recovery_shell_sha256_calc_file(Shell *sh, const char *path,
                                                uint8_t sha256_out[32], bool show_progress)
{
    struct lsfs_file_t file;
    QueueHandle_t inq = NULL;
    void *sha_ctx = NULL;
    uint8_t *buffers[SHA256_BUF_CNT] = {0};
    uint8_t last_progress = 0;
    uint64_t file_size = 0;
    uint64_t read_total = 0;
    off_t file_size_signed;
    bool file_opened = false;
    int err = -1;

    printf("boot adb: sha256 file open path=%s\n", path);
    lsfs_file_t_init(&file);
    if (lsfs_open(&file, path, LSFS_O_READ) != 0) {
        shellPrint(sh, "lsfs open error, path:%s\n", path);
        goto out;
    }
    file_opened = true;
    printf("boot adb: sha256 file opened path=%s\n", path);

    if (lsfs_seek(&file, 0, LSFS_SEEK_END) != 0) {
        shellPrint(sh, "lsfs seek end error, path:%s\n", path);
        goto out;
    }

    file_size_signed = lsfs_tell(&file);
    if (file_size_signed < 0) {
        shellPrint(sh, "lsfs tell error, path:%s\n", path);
        goto out;
    }
    file_size = (uint64_t)file_size_signed;
    printf("boot adb: sha256 file size=%llu path=%s\n",
           (unsigned long long)file_size, path);

    if (lsfs_seek(&file, 0, LSFS_SEEK_SET) != 0) {
        shellPrint(sh, "lsfs seek reset error, path:%s\n", path);
        goto out;
    }

    inq = xQueueCreate(SHA256_BUF_CNT, sizeof(void *));
    if (inq == NULL) {
        shellPrint(sh, "sha256 file queue create failed\n");
        goto out;
    }

    for (size_t i = 0; i < SHA256_BUF_CNT; ++i) {
        buffers[i] = boot_mem_large_chunk_get((uint32_t)portMAX_DELAY);
        if (buffers[i] == NULL) {
            shellPrint(sh, "sha256 file buff malloc failed\n");
            goto out;
        }
        xQueueSend(inq, &buffers[i], portMAX_DELAY);
    }

    sha_ctx = sha256_init(boot_recovery_shell_sha256_update_callback, inq);
    if (sha_ctx == NULL) {
        shellPrint(sh, "sha256 file init failed\n");
        goto out;
    }

    if (sha256_start(sha_ctx) != 0) {
        shellPrint(sh, "sha256 file start failed\n");
        goto out;
    }
    printf("boot adb: sha256 file hash start path=%s\n", path);

    for (;;) {
        uint8_t *buffer = NULL;
        ssize_t read_len;

        if (xQueueReceive(inq, &buffer, portMAX_DELAY) != pdTRUE || buffer == NULL) {
            shellPrint(sh, "sha256 file queue receive failed\n");
            goto out;
        }

        read_len = lsfs_read(&file, buffer, MEM_CHUNK_SIZE);
        if (read_len < 0) {
            shellPrint(sh, "lsfs read error, path:%s\n", path);
            goto out;
        }

        if (read_len == 0) {
            xQueueSend(inq, &buffer, portMAX_DELAY);
            break;
        }

        if (sha256_update(sha_ctx, buffer, (uint32_t)read_len) != 0) {
            shellPrint(sh, "sha256 file update failed\n");
            goto out;
        }

        read_total += (uint64_t)read_len;
        boot_watchdog_feed();
        if (show_progress) {
            boot_recovery_shell_print_progress(sh, read_total, file_size, &last_progress);
        }
    }

    if (sha256_final(sha_ctx, sha256_out) != 0) {
        shellPrint(sh, "sha256 file final failed\n");
        goto out;
    }
    printf("boot adb: sha256 file hash final path=%s\n", path);

    if (show_progress && file_size != 0u && last_progress != 100u) {
        shellPrint(sh, "[%3d%%]\r", 100);
    }

    err = 0;

out:
    if (sha_ctx != NULL) {
        sha256_free(sha_ctx);
    }

    if (inq != NULL) {
        vQueueDelete(inq);
    }

    for (size_t i = 0; i < SHA256_BUF_CNT; ++i) {
        if (buffers[i] != NULL) {
            boot_mem_large_chunk_put(buffers[i]);
        }
    }

    if (file_opened) {
        lsfs_close(&file);
    }

    return err;
}

static int boot_recovery_shell_sha256_calc_disk(Shell *sh, const char *disk_name,
                                                uint64_t addr, uint64_t size,
                                                uint8_t sha256_out[32], bool show_progress)
{
    QueueHandle_t inq = NULL;
    void *sha_ctx = NULL;
    uint8_t *buffers[SHA256_BUF_CNT] = {0};
    uint8_t last_progress = 0;
    uint32_t sec_size = 0;
    uint32_t buff_size = 0;
    uint64_t target_size = addr + size;
    uint64_t start_addr = addr;
    int err = -1;

    if (disk_access_init(disk_name) != 0) {
        shellPrint(sh, "disk access init error, disk name:%s\n", disk_name);
        return -1;
    }

    if (disk_access_ioctl(disk_name, DISK_IOCTL_GET_SECTOR_SIZE, &sec_size) != 0) {
        shellPrint(sh, "disk access get sector size error, disk name:%s\n", disk_name);
        return -1;
    }

    if (sec_size == 0u || addr % sec_size != 0u) {
        shellPrint(sh, "addr is not align with sec_size, addr:0x%llx, sec_size:%llx\n",
                   addr, (uint64_t)sec_size);
        return -1;
    }

    buff_size = (MEM_CHUNK_SIZE / sec_size) * sec_size;
    if (buff_size == 0u) {
        shellPrint(sh, "sha256 disk buff_size invalid, sec_size:%llu\n", (uint64_t)sec_size);
        return -1;
    }

    inq = xQueueCreate(SHA256_BUF_CNT, sizeof(void *));
    if (inq == NULL) {
        shellPrint(sh, "sha256 disk queue create failed\n");
        goto out;
    }

    for (size_t i = 0; i < SHA256_BUF_CNT; ++i) {
        buffers[i] = boot_mem_large_chunk_get((uint32_t)portMAX_DELAY);
        if (buffers[i] == NULL) {
            shellPrint(sh, "sha256 disk buff malloc failed\n");
            goto out;
        }
        xQueueSend(inq, &buffers[i], portMAX_DELAY);
    }

    sha_ctx = sha256_init(boot_recovery_shell_sha256_update_callback, inq);
    if (sha_ctx == NULL) {
        shellPrint(sh, "sha256 disk init failed\n");
        goto out;
    }

    if (sha256_start(sha_ctx) != 0) {
        shellPrint(sh, "sha256 disk start failed\n");
        goto out;
    }

    while (addr < target_size) {
        uint8_t *buffer = NULL;
        uint64_t read_len = target_size - addr;
        uint32_t actual_len;
        uint32_t sector_count;

        if (xQueueReceive(inq, &buffer, portMAX_DELAY) != pdTRUE || buffer == NULL) {
            shellPrint(sh, "sha256 disk queue receive failed\n");
            goto out;
        }

        if (read_len > buff_size) {
            read_len = buff_size;
        }

        sector_count = (uint32_t)(read_len / sec_size);
        if (sector_count == 0u) {
            sector_count = 1u;
            actual_len = (uint32_t)read_len;
        } else {
            actual_len = sector_count * sec_size;
        }

        if (disk_access_read(disk_name, buffer, addr / sec_size, sector_count) != 0) {
            shellPrint(sh, "disk access read error, disk name:%s\n", disk_name);
            goto out;
        }

        if (sha256_update(sha_ctx, buffer, actual_len) != 0) {
            shellPrint(sh, "sha256 disk update failed\n");
            goto out;
        }

        addr += (uint64_t)sector_count * sec_size;
        boot_watchdog_feed();
        if (show_progress) {
            boot_recovery_shell_print_progress(sh, addr - start_addr, size, &last_progress);
        }
    }

    if (sha256_final(sha_ctx, sha256_out) != 0) {
        shellPrint(sh, "sha256 disk final failed\n");
        goto out;
    }

    if (show_progress && last_progress != 100u) {
        shellPrint(sh, "[%3d%%]\r", 100);
    }

    err = 0;

out:
    if (sha_ctx != NULL) {
        sha256_free(sha_ctx);
    }

    if (inq != NULL) {
        vQueueDelete(inq);
    }

    for (size_t i = 0; i < SHA256_BUF_CNT; ++i) {
        if (buffers[i] != NULL) {
            boot_mem_large_chunk_put(buffers[i]);
        }
    }

    return err;
}

BOOT_RECOVERY_SHELL_TESTABLE int boot_recovery_shell_info_command(int argc, char *argv[])
{
    Shell *sh = shellGetCurrent();
    struct boot_info *info = (struct boot_info *)&IP_AON_CTRL->REG_AON_DIG_RSVD4.all;
    struct adb_sync_raw_flash_stats raw_flash_stats;

    if (argc == 2 && boot_recovery_shell_arg_match(argv[1], "reason")) {
        shellPrint(sh, "reason: %d, handshake_timeout: %d\r\n",
                   info->recover_reason, boot_handshake_timeout_backup);
        return 0;
    }

    if (argc == 2 && boot_recovery_shell_arg_match(argv[1], "rawflash")) {
        adb_sync_raw_flash_stats_get(&raw_flash_stats);
        shellPrint(sh, "rawflash bytes=%llu total_ms=%u erase_ms=%u write_ms=%u\r\n",
                   (unsigned long long)raw_flash_stats.bytes,
                   raw_flash_stats.total_ms,
                   raw_flash_stats.erase_ms,
                   raw_flash_stats.write_ms);
        return 0;
    }

    shellPrint(sh, "Usage: info [reason|rawflash]\r\n");
    return -1;
}
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                     SHELL_CMD_DISABLE_RETURN,
                 info, boot_recovery_shell_info_command, info boot);

BOOT_RECOVERY_SHELL_TESTABLE int boot_recovery_shell_sha256_command(int argc, char *argv[])
{
    Shell *sh = shellGetCurrent();
    bool show_progress = false;
    char *path_cpy;
    char *disk_name = NULL;
    uint64_t addr = 0;
    uint64_t size = 0;
    uint8_t sha256_out[32];
    char sha256_str[65];
    int ret = -1;

    printf("boot adb: sha256 cmd argc=%d path=%s\n",
           argc,
           argc > 1 && argv[1] != NULL ? argv[1] : "<none>");

    if (argc < 2) {
        shellPrint(sh, "Usage: sha256 <path> [-p]\r\n");
        return -1;
    }

    if (argc > 2 && strcmp(argv[2], "-p") == 0) {
        show_progress = true;
    }

    path_cpy = malloc(strlen(argv[1]) + 1u);
    if (path_cpy == NULL) {
        shellPrint(sh, "malloc failed\r\n");
        return -1;
    }
    strcpy(path_cpy, argv[1]);

    if (boot_recovery_shell_raw_disk_access(argv[1])) {
        if (boot_recovery_shell_raw_disk_get_info_by_path(path_cpy, &disk_name, &addr, &size) != 0) {
            shellPrint(sh, "Usage: sha256 </RAW/diskname/addr/size>\r\n");
            goto out;
        }

        if (boot_recovery_shell_sha256_calc_disk(sh, disk_name, addr, size, sha256_out,
                                                 show_progress) != 0) {
            shellPrint(sh, "path %s sha256 calc failed\r\n", argv[1]);
            goto out;
        }
    } else {
        if (boot_recovery_shell_sha256_calc_file(sh, argv[1], sha256_out, show_progress) != 0) {
            shellPrint(sh, "path %s sha256 calc failed\r\n", argv[1]);
            goto out;
        }
    }

    for (size_t i = 0; i < 32; ++i) {
        sprintf(sha256_str + (i * 2), "%02x", sha256_out[i]);
    }
    sha256_str[64] = '\0';
    shellPrint(sh, "%s %s\r\n", sha256_str, argv[1]);
    ret = 0;

out:
    free(path_cpy);
    return ret;
}
SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) |
                     SHELL_CMD_DISABLE_RETURN,
                 sha256, boot_recovery_shell_sha256_command, sha256);

static void conn_timer_callback(TimerHandle_t xTimer)
{
    struct boot_info *info = (struct boot_info *)&IP_AON_CTRL->REG_AON_DIG_RSVD4.all;

    xTimerStop(xTimer, 0);

    if (boot_handshake_is_ok()) {
        /* A successful recovery handshake clears the retry marker so the next
         * soft reboot returns to the normal boot path.
         */
        info->handshake_timeout = 0;
        printf("boot handshake ok, nothing to do\n");
        return;
    }

    printf("boot handshake timeout\n");
    printf("ready to power off!\n");
    vTaskDelay(pdMS_TO_TICKS(20));

    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all &= ~(0b1111 << 21);
    IP_AON_IOMUX->REG_PAD_AON_GPIOB_03.all |= (0b1010 << 21);
    vTaskDelay(pdMS_TO_TICKS(20));

    printf("ready to reboot!\n");
    info->recover_reason = RECOVER_REASON_AP_WDT_TIMEOUT;
    info->req = 1;
    info->handshake_timeout = 1;

    vTaskDelay(pdMS_TO_TICKS(20));
    __HAL_PMU_WholeChip_RST_ENABLE();

    while (1) {
    }
}

void boot_handshake_detect_init(void)
{
    struct boot_info *info = (struct boot_info *)&IP_AON_CTRL->REG_AON_DIG_RSVD4.all;
    TimerHandle_t timer;

    boot_handshake_timeout_backup = info->handshake_timeout;
    if (info->recover_reason != RECOVER_REASON_AP_WDT_TIMEOUT &&
        info->handshake_timeout != 1) {
        return;
    }

    printf("boot enter by ap wdt timeout or handshake timeout, wait for 3 seconds\n");
    boot_need_handshake = 1;

    timer = xTimerCreate("conn-timer", pdMS_TO_TICKS(3 * 1000), pdFALSE, NULL,
                         conn_timer_callback);
    if (timer == NULL) {
        printf("main task: create timer failed\n");
        __builtin_trap();
        return;
    }

    xTimerStart(timer, 0);
}

#ifdef BOOT_RECOVERY_SHELL_CMDS_UNIT_TEST
void boot_recovery_shell_reset_state_for_test(void)
{
    boot_upgrade_mode = 0u;
    boot_handshake_ok = 0u;
    boot_need_handshake = 0u;
    boot_handshake_timeout_backup = 0u;
}
#endif
