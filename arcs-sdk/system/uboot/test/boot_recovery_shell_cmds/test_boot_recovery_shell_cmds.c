#include "unity.h"

#ifdef RUN_TEST
#undef RUN_TEST
#endif
#define RUN_TEST(TestFunc, TestLineNum) UnityDefaultTestRun(TestFunc, #TestFunc, TestLineNum)

#include <stdbool.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "boot_config.h"
#include "boot_mem_chunk.h"
#include "adb/adb_sync_ext_disk.h"
#include "chip.h"
#include "lsfs.h"
#include "queue.h"
#include "sha256.h"
#include "shell.h"
#include "timers.h"
#include "disk/disk_access.h"

void boot_recovery_shell_reset_state_for_test(void);
int boot_recovery_shell_upgrade_command(int argc, char *argv[]);
int boot_recovery_shell_info_command(int argc, char *argv[]);
int boot_recovery_shell_sha256_command(int argc, char *argv[]);
void boot_handshake_detect_init(void);

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    uint32_t state[8];
    uint64_t bit_len;
    uint8_t buffer[64];
    size_t buffer_len;
} sha256_state_t;

typedef struct {
    sha256_done_cb_t callback;
    void *user_data;
    sha256_state_t state;
} test_sha256_ctx_t;

struct test_queue {
    size_t length;
    size_t count;
    void **items;
};

typedef struct {
    const char *path;
    const uint8_t *data;
    size_t size;
} test_file_t;

static Shell g_shell;
static char g_shell_output[8192];
static size_t g_shell_output_len;

static chip_aon_ctrl_t g_aon_ctrl_regs;
static chip_aon_iomux_t g_aon_iomux_regs;
static chip_cmn_sys_t g_cmn_sys_regs;
chip_aon_ctrl_t *IP_AON_CTRL = &g_aon_ctrl_regs;
chip_aon_iomux_t *IP_AON_IOMUX = &g_aon_iomux_regs;
chip_cmn_sys_t *IP_CMN_SYS = &g_cmn_sys_regs;

static size_t g_timer_create_calls;
static size_t g_watchdog_feed_calls;

static uint8_t g_chunk_storage[2][MEM_CHUNK_SIZE];
static bool g_chunk_in_use[ARRAY_LEN(g_chunk_storage)];

static uint32_t g_sector_size;
static uint8_t g_disk_storage[4096];
static size_t g_disk_size;
static uint64_t g_last_read_sector;
static uint32_t g_last_read_count;

static uint8_t g_small_file_data[] = "boot recovery quoted sha256";
static uint8_t g_large_file_data[MEM_CHUNK_SIZE + 257];
static test_file_t g_files[] = {
    { "/SD:/adb/payload-small.txt", g_small_file_data, sizeof(g_small_file_data) - 1u },
    { "/SD:/adb/payload-large.bin", g_large_file_data, sizeof(g_large_file_data) },
};

static const uint32_t k_sha256_init[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
};

static const uint32_t k_sha256_round[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

void adb_sync_raw_flash_stats_get(struct adb_sync_raw_flash_stats *stats)
{
    if (stats != NULL) {
        memset(stats, 0, sizeof(*stats));
    }
}

static uint32_t rotr32(uint32_t value, uint32_t shift)
{
    return (value >> shift) | (value << (32u - shift));
}

static void sha256_state_init(sha256_state_t *state)
{
    memcpy(state->state, k_sha256_init, sizeof(k_sha256_init));
    state->bit_len = 0;
    state->buffer_len = 0;
}

static void sha256_transform(sha256_state_t *state, const uint8_t block[64])
{
    uint32_t w[64];
    uint32_t a;
    uint32_t b;
    uint32_t c;
    uint32_t d;
    uint32_t e;
    uint32_t f;
    uint32_t g;
    uint32_t h;

    for (size_t i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) |
               ((uint32_t)block[i * 4 + 3]);
    }

    for (size_t i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7u) ^ rotr32(w[i - 15], 18u) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17u) ^ rotr32(w[i - 2], 19u) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    a = state->state[0];
    b = state->state[1];
    c = state->state[2];
    d = state->state[3];
    e = state->state[4];
    f = state->state[5];
    g = state->state[6];
    h = state->state[7];

    for (size_t i = 0; i < 64; ++i) {
        uint32_t s1 = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + s1 + ch + k_sha256_round[i] + w[i];
        uint32_t s0 = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = s0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state->state[0] += a;
    state->state[1] += b;
    state->state[2] += c;
    state->state[3] += d;
    state->state[4] += e;
    state->state[5] += f;
    state->state[6] += g;
    state->state[7] += h;
}

static void sha256_state_update(sha256_state_t *state, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        state->buffer[state->buffer_len++] = data[i];
        if (state->buffer_len == sizeof(state->buffer)) {
            sha256_transform(state, state->buffer);
            state->bit_len += 512u;
            state->buffer_len = 0;
        }
    }
}

static void sha256_state_final(sha256_state_t *state, uint8_t out[32])
{
    uint64_t total_bits = state->bit_len + ((uint64_t)state->buffer_len * 8u);

    state->buffer[state->buffer_len++] = 0x80u;
    if (state->buffer_len > 56u) {
        while (state->buffer_len < 64u) {
            state->buffer[state->buffer_len++] = 0u;
        }
        sha256_transform(state, state->buffer);
        state->buffer_len = 0;
    }

    while (state->buffer_len < 56u) {
        state->buffer[state->buffer_len++] = 0u;
    }

    for (size_t i = 0; i < 8; ++i) {
        state->buffer[63u - i] = (uint8_t)(total_bits >> (i * 8u));
    }
    sha256_transform(state, state->buffer);

    for (size_t i = 0; i < 8; ++i) {
        out[i * 4] = (uint8_t)(state->state[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(state->state[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(state->state[i] >> 8);
        out[i * 4 + 3] = (uint8_t)state->state[i];
    }
}

static void sha256_hex(const uint8_t *data, size_t len, char out[65])
{
    uint8_t digest[32];
    sha256_state_t state;

    sha256_state_init(&state);
    sha256_state_update(&state, data, len);
    sha256_state_final(&state, digest);

    for (size_t i = 0; i < 32; ++i) {
        sprintf(out + (i * 2), "%02x", digest[i]);
    }
    out[64] = '\0';
}

Shell *shellGetCurrent(void)
{
    return &g_shell;
}

void shellPrint(Shell *sh, const char *fmt, ...)
{
    va_list args;
    int written;

    (void)sh;
    va_start(args, fmt);
    written = vsnprintf(g_shell_output + g_shell_output_len,
                        sizeof(g_shell_output) - g_shell_output_len,
                        fmt, args);
    va_end(args);

    if (written > 0) {
        size_t remaining = sizeof(g_shell_output) - g_shell_output_len;
        g_shell_output_len += (size_t)written < remaining ? (size_t)written : remaining - 1u;
    }
}

TimerHandle_t xTimerCreate(const char *name, TickType_t period, BaseType_t auto_reload,
                           void *timer_id, TimerCallbackFunction_t callback)
{
    (void)name;
    (void)period;
    (void)auto_reload;
    (void)timer_id;
    (void)callback;
    g_timer_create_calls++;
    return (TimerHandle_t)0x1;
}

BaseType_t xTimerStart(TimerHandle_t timer, TickType_t ticks_to_wait)
{
    (void)timer;
    (void)ticks_to_wait;
    return pdTRUE;
}

BaseType_t xTimerStop(TimerHandle_t timer, TickType_t ticks_to_wait)
{
    (void)timer;
    (void)ticks_to_wait;
    return pdTRUE;
}

QueueHandle_t xQueueCreate(size_t length, size_t item_size)
{
    struct test_queue *queue;

    if (item_size != sizeof(void *)) {
        return NULL;
    }

    queue = calloc(1, sizeof(*queue));
    if (queue == NULL) {
        return NULL;
    }

    queue->items = calloc(length, sizeof(void *));
    if (queue->items == NULL) {
        free(queue);
        return NULL;
    }

    queue->length = length;
    return queue;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t ticks_to_wait)
{
    (void)ticks_to_wait;
    if (queue == NULL || item == NULL || queue->count >= queue->length) {
        return pdFALSE;
    }

    queue->items[queue->count++] = *(void * const *)item;
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks_to_wait)
{
    (void)ticks_to_wait;
    if (queue == NULL || item == NULL || queue->count == 0u) {
        return pdFALSE;
    }

    *(void **)item = queue->items[0];
    memmove(queue->items, queue->items + 1, (queue->count - 1u) * sizeof(void *));
    queue->count--;
    return pdTRUE;
}

void vQueueDelete(QueueHandle_t queue)
{
    if (queue != NULL) {
        free(queue->items);
        free(queue);
    }
}

int disk_access_init(const char *name)
{
    return (strcmp(name, "FLASH") == 0) ? 0 : -1;
}

int disk_access_ioctl(const char *name, uint8_t cmd, void *buff)
{
    if (strcmp(name, "FLASH") != 0 || cmd != DISK_IOCTL_GET_SECTOR_SIZE || buff == NULL) {
        return -1;
    }

    *(uint32_t *)buff = g_sector_size;
    return 0;
}

int disk_access_read(const char *name, uint8_t *data, uint64_t start_sector, uint32_t num_sector)
{
    size_t offset;
    size_t len;

    if (strcmp(name, "FLASH") != 0 || data == NULL || g_sector_size == 0u) {
        return -1;
    }

    offset = (size_t)(start_sector * g_sector_size);
    len = (size_t)(num_sector * g_sector_size);
    if (offset > g_disk_size || len > g_disk_size || (offset + len) > g_disk_size) {
        return -1;
    }

    g_last_read_sector = start_sector;
    g_last_read_count = num_sector;
    memcpy(data, g_disk_storage + offset, len);
    return 0;
}

int lsfs_open(struct lsfs_file_t *fp, const char *file_name, lsfs_mode_t flags)
{
    (void)flags;
    if (fp == NULL || file_name == NULL) {
        return -1;
    }

    for (size_t i = 0; i < ARRAY_LEN(g_files); ++i) {
        if (strcmp(file_name, g_files[i].path) == 0) {
            fp->data = g_files[i].data;
            fp->size = g_files[i].size;
            fp->pos = 0;
            fp->open = 1;
            return 0;
        }
    }

    return -1;
}

int lsfs_close(struct lsfs_file_t *fp)
{
    if (fp == NULL || !fp->open) {
        return -1;
    }

    fp->open = 0;
    return 0;
}

ssize_t lsfs_read(struct lsfs_file_t *fp, void *ptr, size_t size)
{
    size_t remain;
    size_t read_len;

    if (fp == NULL || !fp->open || ptr == NULL) {
        return -1;
    }

    remain = fp->size - fp->pos;
    read_len = size < remain ? size : remain;
    memcpy(ptr, fp->data + fp->pos, read_len);
    fp->pos += read_len;
    return (ssize_t)read_len;
}

int lsfs_seek(struct lsfs_file_t *fp, off_t offset, int whence)
{
    size_t new_pos;

    if (fp == NULL || !fp->open) {
        return -1;
    }

    if (whence == LSFS_SEEK_SET) {
        new_pos = (size_t)offset;
    } else if (whence == LSFS_SEEK_CUR) {
        new_pos = fp->pos + (size_t)offset;
    } else if (whence == LSFS_SEEK_END) {
        new_pos = fp->size + (size_t)offset;
    } else {
        return -1;
    }

    if (new_pos > fp->size) {
        return -1;
    }

    fp->pos = new_pos;
    return 0;
}

off_t lsfs_tell(struct lsfs_file_t *fp)
{
    if (fp == NULL || !fp->open) {
        return -1;
    }

    return (off_t)fp->pos;
}

void *boot_mem_large_chunk_get(uint32_t timeout_ms)
{
    (void)timeout_ms;
    for (size_t i = 0; i < ARRAY_LEN(g_chunk_storage); ++i) {
        if (!g_chunk_in_use[i]) {
            g_chunk_in_use[i] = true;
            return g_chunk_storage[i];
        }
    }

    return NULL;
}

void boot_mem_large_chunk_put(void *ptr)
{
    for (size_t i = 0; i < ARRAY_LEN(g_chunk_storage); ++i) {
        if (ptr == g_chunk_storage[i]) {
            g_chunk_in_use[i] = false;
            return;
        }
    }
}

void *sha256_init(sha256_done_cb_t callback, void *user_data)
{
    test_sha256_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (ctx == NULL) {
        return NULL;
    }

    ctx->callback = callback;
    ctx->user_data = user_data;
    sha256_state_init(&ctx->state);
    return ctx;
}

int sha256_start(void *ctx)
{
    return ctx == NULL ? -1 : 0;
}

int sha256_update(void *ctx, const void *data, uint32_t len)
{
    test_sha256_ctx_t *hash = (test_sha256_ctx_t *)ctx;
    if (hash == NULL || data == NULL) {
        return -1;
    }

    sha256_state_update(&hash->state, data, len);
    if (hash->callback != NULL) {
        hash->callback(ctx, data, len, hash->user_data);
    }
    return 0;
}

int sha256_final(void *ctx, uint8_t out[32])
{
    test_sha256_ctx_t *hash = (test_sha256_ctx_t *)ctx;
    if (hash == NULL || out == NULL) {
        return -1;
    }

    sha256_state_final(&hash->state, out);
    return 0;
}

void sha256_free(void *ctx)
{
    free(ctx);
}

int boot_watchdog_feed(void)
{
    g_watchdog_feed_calls++;
    return 0;
}

static void reset_shell_output(void)
{
    memset(g_shell_output, 0, sizeof(g_shell_output));
    g_shell_output_len = 0;
}

static void fill_large_file_fixture(void)
{
    for (size_t i = 0; i < sizeof(g_large_file_data); ++i) {
        g_large_file_data[i] = (uint8_t)((i * 37u) & 0xffu);
    }
}

static void fill_raw_fixture(void)
{
    g_sector_size = 512u;
    g_disk_size = sizeof(g_disk_storage);
    for (size_t i = 0; i < g_disk_size; ++i) {
        g_disk_storage[i] = (uint8_t)((i * 11u) & 0xffu);
    }
}

static void set_boot_info(uint8_t reason, uint8_t handshake_timeout)
{
    union {
        struct boot_info info;
        uint32_t raw;
    } bits = {0};

    bits.info.recover_reason = reason;
    bits.info.handshake_timeout = handshake_timeout;
    IP_AON_CTRL->REG_AON_DIG_RSVD4.all = bits.raw;
}

void setUp(void)
{
    memset(&g_aon_ctrl_regs, 0, sizeof(g_aon_ctrl_regs));
    memset(&g_aon_iomux_regs, 0, sizeof(g_aon_iomux_regs));
    memset(&g_cmn_sys_regs, 0, sizeof(g_cmn_sys_regs));
    memset(g_chunk_in_use, 0, sizeof(g_chunk_in_use));
    g_timer_create_calls = 0u;
    g_watchdog_feed_calls = 0u;
    g_last_read_sector = 0u;
    g_last_read_count = 0u;
    reset_shell_output();
    fill_large_file_fixture();
    fill_raw_fixture();
    boot_recovery_shell_reset_state_for_test();
}

void tearDown(void)
{
}

void test_info_reason_reports_reason_and_handshake_timeout_backup(void)
{
    char *argv[] = { "info", "reason" };

    set_boot_info(RECOVER_REASON_SOFT_REQ, 1u);
    boot_handshake_detect_init();
    reset_shell_output();

    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_info_command(2, argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "reason: 1, handshake_timeout: 1\r\n") == 0);
    TEST_ASSERT_EQUAL_UINT32(1u, g_timer_create_calls);
}

void test_info_rejects_missing_subcommand(void)
{
    char *argv[] = { "info" };

    TEST_ASSERT_EQUAL_UINT32(-1, boot_recovery_shell_info_command(1, argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "Usage: info [reason|rawflash]\r\n") == 0);
}

void test_upgrade_contract_stays_root_gated_and_reports_status(void)
{
    char *status_argv[] = { "upgrade", "status" };
    char *enter_argv[] = { "upgrade", "enter" };
    char *exit_argv[] = { "upgrade", "exit" };

    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_upgrade_command(2, status_argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "upgrade status: exit\r\n") == 0);

    reset_shell_output();
    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_upgrade_command(2, enter_argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "upgrade enter successfully\r\n") == 0);

    reset_shell_output();
    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_upgrade_command(2, status_argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "upgrade status: enter\r\n") == 0);

    reset_shell_output();
    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_upgrade_command(2, exit_argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "upgrade exit successfully\r\n") == 0);
}

void test_sha256_hashes_large_file_path_without_full_buffering(void)
{
    char expected[65];
    char command_output[160];
    char *argv[] = { "sha256", "/SD:/adb/payload-large.bin" };

    sha256_hex(g_large_file_data, sizeof(g_large_file_data), expected);
    snprintf(command_output, sizeof(command_output), "%s /SD:/adb/payload-large.bin\r\n", expected);

    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_sha256_command(2, argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, command_output) == 0);
    TEST_ASSERT_TRUE(g_watchdog_feed_calls >= 2u);
}

void test_sha256_hashes_raw_flash_path(void)
{
    char expected[65];
    char command_output[160];
    char *argv[] = { "sha256", "/RAW/FLASH/0/200" };

    sha256_hex(g_disk_storage, 0x200u, expected);
    snprintf(command_output, sizeof(command_output), "%s /RAW/FLASH/0/200\r\n", expected);

    TEST_ASSERT_EQUAL_UINT32(0, boot_recovery_shell_sha256_command(2, argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, command_output) == 0);
    TEST_ASSERT_TRUE(g_last_read_sector == 0u);
    TEST_ASSERT_EQUAL_UINT32(1u, g_last_read_count);
}

void test_sha256_rejects_missing_path(void)
{
    char *argv[] = { "sha256" };

    TEST_ASSERT_EQUAL_UINT32(-1, boot_recovery_shell_sha256_command(1, argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "Usage: sha256 <path> [-p]\r\n") == 0);
}

void test_sha256_rejects_malformed_raw_tuple(void)
{
    char *argv[] = { "sha256", "/RAW/FLASH/nothex/200" };

    TEST_ASSERT_EQUAL_UINT32(-1, boot_recovery_shell_sha256_command(2, argv));
    TEST_ASSERT_TRUE(strcmp(g_shell_output, "Usage: sha256 </RAW/diskname/addr/size>\r\n") == 0);
}

void test_sha256_rejects_missing_file_path(void)
{
    char *argv[] = { "sha256", "/SD:/adb/missing.bin" };

    TEST_ASSERT_EQUAL_UINT32(-1, boot_recovery_shell_sha256_command(2, argv));
    TEST_ASSERT_TRUE(strstr(g_shell_output, "path /SD:/adb/missing.bin sha256 calc failed") != NULL);
}

void test_sha256_rejects_unaligned_raw_region(void)
{
    char *argv[] = { "sha256", "/RAW/FLASH/1/200" };

    TEST_ASSERT_EQUAL_UINT32(-1, boot_recovery_shell_sha256_command(2, argv));
    TEST_ASSERT_TRUE(strstr(g_shell_output, "addr is not align with sec_size") != NULL);
    TEST_ASSERT_TRUE(strstr(g_shell_output, "path /RAW/FLASH/1/200 sha256 calc failed") != NULL);
}

int main(void)
{
    UnityBegin("system/uboot/test/boot_recovery_shell_cmds/test_boot_recovery_shell_cmds.c");

    RUN_TEST(test_info_reason_reports_reason_and_handshake_timeout_backup, __LINE__);
    RUN_TEST(test_info_rejects_missing_subcommand, __LINE__);
    RUN_TEST(test_upgrade_contract_stays_root_gated_and_reports_status, __LINE__);
    RUN_TEST(test_sha256_hashes_large_file_path_without_full_buffering, __LINE__);
    RUN_TEST(test_sha256_hashes_raw_flash_path, __LINE__);
    RUN_TEST(test_sha256_rejects_missing_path, __LINE__);
    RUN_TEST(test_sha256_rejects_malformed_raw_tuple, __LINE__);
    RUN_TEST(test_sha256_rejects_missing_file_path, __LINE__);
    RUN_TEST(test_sha256_rejects_unaligned_raw_region, __LINE__);

    return UnityEnd();
}
